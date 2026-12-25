// Copyright 2026 Personal Chromium Authors.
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
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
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

Floor ReadFloor(const base::FilePath& directory) {
  std::string text;
  Floor floor;
  if (!base::ReadFileToStringWithMaxSize(directory.Append(kFloorFile), &text,
                                         128)) {
    return floor;
  }
  auto parts = base::SplitString(text, " ", base::KEEP_WHITESPACE,
                                 base::SPLIT_WANT_ALL);
  int64_t version = 0;
  if (parts.size() == 2 && base::StringToInt64(parts[1], &version) &&
      version > 0) {
    floor = {parts[0], version};
  }
  return floor;
}

bool WriteFloor(const base::FilePath& directory, const Update& update) {
  return base::ImportantFileWriter::WriteFileAtomically(
      directory.Append(kFloorFile),
      base::StrCat(
          {update.key_id(), " ", base::NumberToString(update.version())}));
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
std::optional<Update> Updater::LoadSaved(const base::FilePath& directory,
                                         const std::vector<Key>& keys,
                                         int64_t now) {
  std::string file;
  if (!base::ReadFileToStringWithMaxSize(directory.Append(kListFile), &file,
                                         kMaxUpdateBytes)) {
    return std::nullopt;
  }
  // A saved file is trusted no more than a downloaded one.
  const Floor floor = ReadFloor(directory);
  auto update =
      Update::Open(std::move(file), Views(keys), floor, now, &VerifyEd25519);
  // The browser may have stopped between saving the list and its version.
  if (update &&
      (floor.version != update->version() || floor.key_id != update->key_id())) {
    WriteFloor(directory, *update);
  }
  return update;
}

// static
Updater::Accepted Updater::Accept(const base::FilePath& directory,
                                  const std::vector<Key>& keys,
                                  int64_t active_version,
                                  int64_t now,
                                  std::string body) {
  auto update = Update::Open(std::move(body), Views(keys), ReadFloor(directory),
                             now, &VerifyEd25519);
  if (!update || update->version() < active_version) {
    return {};
  }
  if (update->version() == active_version) {
    return {.valid = true};
  }
  // Save the list first. If the browser stops here, the old floor still admits
  // the new list. The reverse order could reject the only saved copy. If
  // saving fails, keep the previous list rather than one that a restart could
  // roll back.
  if (!base::CreateDirectory(directory) ||
      !base::ImportantFileWriter::WriteFileAtomically(
          directory.Append(kListFile), update->file()) ||
      !WriteFloor(directory, *update)) {
    return {};
  }
  return {.valid = true, .update = std::move(update)};
}

void Updater::Start(base::OnceCallback<void(bool)> loaded) {
  files_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&Updater::LoadSaved, config_.directory, config_.keys,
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
  const auto due = base::Time::FromTimeT(active_collected_) + kInterval;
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
      base::BindOnce(&Updater::Accept, config_.directory, config_.keys,
                     active_version_, clock_->Now().ToTimeT(),
                     std::move(*body)),
      base::BindOnce(&Updater::Checked, weak_.GetWeakPtr()));
}

void Updater::Checked(Accepted accepted) {
  if (!accepted.valid) {
    Finish(Outcome::kFailed);
    return;
  }
  const bool installed = accepted.update.has_value();
  if (installed) {
    Install(std::move(*accepted.update));
  }
  Finish(installed ? Outcome::kInstalled : Outcome::kUnchanged);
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
  active_version_ = update.version();
  active_collected_ = update.collected();
  install_.Run(std::move(update));
}

void StartDevelopmentUpdatesOnce(
    base::RepeatingCallback<void(Update)> install) {
  static bool started = false;
  if (std::exchange(started, true)) {
    return;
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
    return;
  }
  config.keys.push_back(std::move(key));
  config.directory = config.directory.Append("Dandy Site Protection Development");
  static base::NoDestructor<std::unique_ptr<Updater>> updater;
  *updater = std::make_unique<Updater>(
      std::move(config), g_browser_process->shared_url_loader_factory(),
      base::DefaultClock::GetInstance(), std::move(install));
  (*updater)->Start();
}

}  // namespace personal::protection
