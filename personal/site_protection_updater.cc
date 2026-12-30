// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_updater.h"

#include <algorithm>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/rand_util.h"
#include "base/task/thread_pool.h"
#include "base/time/clock.h"
#include "chrome/browser/browser_process.h"
#include "components/prefs/pref_service.h"
#include "crypto/keypair.h"
#include "crypto/sign.h"
#include "net/base/load_flags.h"
#include "net/base/network_change_notifier.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"

namespace personal::protection {
namespace {
constexpr char kListFile[] = "list";
constexpr char kFloorFile[] = "floor";
constexpr size_t kMaxFloorBytes = 128;
constexpr auto kInterval = base::Seconds(kCheckInterval);
constexpr auto kSpread = base::Seconds(kCheckSpread);
constexpr auto kOfflineRetry = base::Minutes(30);

constexpr net::BackoffEntry::Policy kBackoff = {
    .num_errors_to_ignore = 0,
    .initial_delay_ms = 15 * 60 * 1000,
    .multiply_factor = 2,
    .jitter_factor = 0.3,
    .maximum_backoff_ms = 12 * 60 * 60 * 1000,
    .entry_lifetime_ms = -1,
    .always_use_initial_delay = false,
};

std::vector<TrustedKey> Views(const std::vector<Updater::Key>& keys) {
  std::vector<TrustedKey> views;
  for (const auto& key : keys) {
    views.push_back({key.id, key.key});
  }
  return views;
}

Storage FilesIn(const base::FilePath& directory) {
  auto path = [directory](File file) {
    return directory.AppendASCII(file == File::kList ? kListFile : kFloorFile);
  };
  return {
      .read = [path](File file) -> std::optional<std::string> {
        std::string text;
        if (!base::ReadFileToStringWithMaxSize(
                path(file), &text,
                file == File::kList ? kMaxUpdateBytes : kMaxFloorBytes)) {
          return std::nullopt;
        }
        return text;
      },
      .write =
          [path, directory](File file, std::string_view text) {
            return base::CreateDirectory(directory) &&
                   base::ImportantFileWriter::WriteFileAtomically(path(file),
                                                                  text);
          },
  };
}
}  // namespace

bool VerifyEd25519(std::span<const uint8_t, 32> key,
                   std::string_view message,
                   std::span<const uint8_t, 64> signature) {
  return crypto::sign::Verify(
      crypto::sign::ED25519,
      crypto::keypair::PublicKey::FromEd25519PublicKey(key),
      base::as_byte_span(message), signature);
}

Updater::Config::Config() = default;
Updater::Config::Config(Config&&) = default;
Updater::Config::~Config() = default;

Updater::Updater(Config config,
                 scoped_refptr<network::SharedURLLoaderFactory> factory,
                 const base::Clock* clock,
                 base::RepeatingCallback<bool()> allowed,
                 base::RepeatingCallback<void(Update)> install,
                 base::RepeatingClosure checked)
    : config_(std::move(config)),
      factory_(std::move(factory)),
      clock_(clock),
      allowed_(std::move(allowed)),
      install_(std::move(install)),
      checked_(std::move(checked)),
      files_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})),
      backoff_(&kBackoff),
      timer_(clock, nullptr) {}
Updater::~Updater() = default;

// static
std::optional<Update> Updater::Load(const base::FilePath& directory,
                                    const std::vector<Key>& keys,
                                    int64_t now) {
  return LoadSaved(FilesIn(directory), Views(keys), now, &VerifyEd25519);
}

// static
Accepted Updater::Check(const base::FilePath& directory,
                        const std::vector<Key>& keys,
                        std::optional<Stamp> active,
                        int64_t now,
                        std::string body) {
  return Accept(FilesIn(directory), Views(keys), active, now, std::move(body),
                &VerifyEd25519);
}

void Updater::Start(base::OnceCallback<void(bool)> loaded) {
  // The first page may be waiting. Chromium holds back BEST_EFFORT work until
  // startup is over, so `files_` could not answer in time. Nothing else touches
  // these files until Loaded() starts the timer.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&Updater::Load, config_.directory, config_.keys,
                     clock_->Now().ToTimeT()),
      base::BindOnce(&Updater::Loaded, weak_.GetWeakPtr(), std::move(loaded)));
}

void Updater::Loaded(base::OnceCallback<void(bool)> done,
                     std::optional<Update> update) {
  const bool found = update.has_value();
  if (found) {
    Install(std::move(*update));
  }
  loaded_ = true;
  Reconsider();
  std::move(done).Run(found);
}

void Updater::Reconsider() {
  if (!allowed_.Run()) {
    timer_.Stop();
    // Dropping the loader cancels the request. A complete download that is
    // already being checked is kept.
    if (loader_) {
      loader_.reset();
      Finish(Outcome::kNotAllowed);
    }
  } else if (loaded_ && !busy_ && !timer_.IsRunning()) {
    ScheduleFirst();
  }
}

void Updater::ScheduleFirst() {
  const int64_t now = clock_->Now().ToTimeT();
  const int64_t next = g_browser_process->local_state()
                           ->GetTime(kNextCheckPref)
                           .ToTimeT();
  Schedule(base::Seconds(FirstWait(
      next, active_ && active_->UsableAt(now), now, base::RandDouble())));
}

void Updater::Schedule(base::TimeDelta wait) {
  timer_.Start(FROM_HERE, clock_->Now() + wait, this, &Updater::Fetch);
}

std::optional<base::TimeDelta> Updater::NextDelayForTesting() const {
  return timer_.IsRunning()
             ? std::optional(timer_.desired_run_time() - clock_->Now())
             : std::nullopt;
}

void Updater::FetchForTesting(base::OnceCallback<void(Outcome)> done) {
  done_ = std::move(done);
  Fetch();
}

void Updater::Fetch() {
  if (busy_) {
    return;
  }
  timer_.Stop();
  if (!allowed_.Run()) {
    Finish(Outcome::kNotAllowed);
    return;
  }
  busy_ = true;
  if (net::NetworkChangeNotifier::IsOffline()) {
    Finish(Outcome::kOffline);
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = config_.url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->redirect_mode = network::mojom::RedirectMode::kError;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  // No cache validators, which could otherwise act as an identifier.
  request->load_flags = net::LOAD_DO_NOT_SAVE_COOKIES | net::LOAD_DISABLE_CACHE;
  request->skip_service_worker = true;
  // The same for everyone. It names no version, system or installation.
  request->headers.SetHeader("User-Agent", "DandyBrowser-SiteProtection");
  constexpr auto annotation =
      net::DefineNetworkTrafficAnnotation("dandy_site_protection_list", R"(
    semantics {
      sender: "Dandy site protection"
      description: "Download the same signed public phishing list for local matching."
      trigger: "About once a day, after someone turns on automatic list updates."
      data: "Fixed URL and application name. No sites, hashes or identifiers."
      destination: OTHER
      destination_other: "The public host named in Settings"
    }
    policy {
      cookies_allowed: NO
      setting: "Settings, Privacy and resources. Off by default."
      policy_exception_justification: "Dandy has no enterprise policies."
    })");
  loader_ = network::SimpleURLLoader::Create(std::move(request), annotation);
  loader_->SetTimeoutDuration(base::Seconds(60));
  loader_->DownloadToString(
      factory_.get(),
      base::BindOnce(&Updater::Downloaded, weak_.GetWeakPtr()),
      kMaxUpdateBytes);
}

void Updater::Downloaded(std::optional<std::string> body) {
  loader_.reset();
  if (!body) {
    Finish(Outcome::kFailed);
    return;
  }
  files_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&Updater::Check, config_.directory, config_.keys,
                     active_, clock_->Now().ToTimeT(),
                     std::move(*body)),
      base::BindOnce(&Updater::Checked, weak_.GetWeakPtr()));
}

void Updater::Checked(Accepted accepted) {
  switch (accepted.verdict) {
    case Accepted::Verdict::kRejected:
      Finish(Outcome::kFailed);
      return;
    case Accepted::Verdict::kNotNeeded:
      Finish(Outcome::kUnchanged);
      return;
    case Accepted::Verdict::kSaved:
      Install(std::move(*accepted.update));
      Finish(Outcome::kInstalled);
      return;
  }
}

void Updater::Finish(Outcome outcome) {
  busy_ = false;
  if (outcome != Outcome::kNotAllowed) {
    base::TimeDelta wait =
        kOfflineRetry + base::RandTimeDeltaUpTo(kOfflineRetry);
    PrefService* prefs = g_browser_process->local_state();
    if (outcome == Outcome::kFailed) {
      backoff_.InformOfRequest(false);
      wait = backoff_.GetTimeUntilRelease();
    } else if (outcome != Outcome::kOffline) {
      backoff_.Reset();
      wait = kInterval + base::RandTimeDeltaUpTo(kSpread);
      prefs->SetTime(kLastCheckPref, clock_->Now());
    }
    prefs->SetTime(kNextCheckPref, clock_->Now() + wait);
    if (allowed_.Run()) {
      Schedule(wait);
    }
    checked_.Run();
  }
  if (done_) {
    std::move(done_).Run(outcome);
  }
}

void Updater::Install(Update update) {
  active_ = update.stamp();
  install_.Run(std::move(update));
}

}  // namespace personal::protection
