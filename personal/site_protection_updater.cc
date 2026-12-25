// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_updater.h"

#include <algorithm>
#include <utility>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/default_clock.h"
#include "chrome/browser/browser_process.h"
#include "chrome/common/chrome_paths.h"
#include "crypto/keypair.h"
#include "crypto/sign.h"
#include "net/base/load_flags.h"
#include "net/base/network_change_notifier.h"
#include "net/base/url_util.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"

namespace personal::protection {
namespace {
constexpr char kListFile[] = "list";
constexpr char kFloorFile[] = "floor";
constexpr size_t kMaxFloorBytes = 128;
constexpr auto kInterval = base::Hours(24);
constexpr auto kSpread = base::Hours(4);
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
    return directory.Append(file == File::kList ? kListFile : kFloorFile);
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
                 base::RepeatingCallback<void(Update)> install)
    : config_(std::move(config)),
      factory_(std::move(factory)),
      clock_(clock),
      install_(std::move(install)),
      files_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})),
      backoff_(&kBackoff) {}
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
  // Starting the browser repeatedly must not mean downloading repeatedly.
  const auto due =
      base::Time::FromTimeT(active_ ? active_->collected : 0) + kInterval;
  const auto wait =
      std::clamp(due - clock_->Now(), base::TimeDelta(), kInterval);
  timer_.Start(
      FROM_HERE,
      wait + base::RandTimeDelta(base::Minutes(1), base::Minutes(6)), this,
      &Updater::Fetch);
  std::move(done).Run(found);
}

void Updater::FetchForTesting(base::OnceCallback<void(Outcome)> done) {
  done_ = std::move(done);
  Fetch();
}

void Updater::Fetch() {
  if (busy_) {
    return;
  }
  busy_ = true;
  timer_.Stop();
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
      trigger: "Daily, only in development builds with a loopback fixture."
      data: "Fixed URL and application name. No sites, hashes or identifiers."
      destination: OTHER
      destination_other: "A developer's loopback server"
    }
    policy {
      cookies_allowed: NO
      setting: "Off unless a development build receives two command line switches."
      policy_exception_justification: "Development feature of Dandy."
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
  base::TimeDelta wait = kOfflineRetry + base::RandTimeDeltaUpTo(kOfflineRetry);
  if (outcome == Outcome::kFailed) {
    backoff_.InformOfRequest(false);
    wait = backoff_.GetTimeUntilRelease();
  } else if (outcome != Outcome::kOffline) {
    backoff_.Reset();
    wait = kInterval + base::RandTimeDeltaUpTo(kSpread);
  }
  timer_.Start(FROM_HERE, wait, this, &Updater::Fetch);
  if (done_) {
    std::move(done_).Run(outcome);
  }
}

void Updater::Install(Update update) {
  active_ = update.stamp();
  install_.Run(std::move(update));
}

bool StartDevelopmentUpdatesOnce(base::RepeatingCallback<void(Update)> install,
                                 base::OnceClosure loaded) {
  static bool started = false;
  if (std::exchange(started, true)) {
    return false;
  }
  const auto& command = *base::CommandLine::ForCurrentProcess();
  Updater::Config config;
  config.url =
      GURL(command.GetSwitchValueASCII("dandy-site-protection-dev-url"));
  Updater::Key key{.id = "development"};
  if (!config.url.SchemeIsHTTPOrHTTPS() || !net::IsLocalhost(config.url) ||
      !base::HexStringToSpan(
          command.GetSwitchValueASCII("dandy-site-protection-dev-key"),
          key.key) ||
      !base::PathService::Get(chrome::DIR_USER_DATA, &config.directory)) {
    return false;
  }
  config.keys.push_back(std::move(key));
  config.directory = config.directory.Append("Dandy Site Protection Development");
  static base::NoDestructor<std::unique_ptr<Updater>> updater;
  *updater = std::make_unique<Updater>(
      std::move(config), g_browser_process->shared_url_loader_factory(),
      base::DefaultClock::GetInstance(), std::move(install));
  (*updater)->Start(base::IgnoreArgs<bool>(std::move(loaded)));
  return true;
}

}  // namespace personal::protection
