// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_updates.h"

#include <memory>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/default_clock.h"
#include "chrome/browser/browser_process.h"
#include "chrome/common/chrome_paths.h"
#include "components/prefs/pref_service.h"
#include "net/base/url_util.h"
#include "personal/updates.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace personal::protection {
namespace {
#include "personal/site_protection_channel.inc"

// The host someone agreed to contact. Empty until then.
constexpr char kAgreedHostPref[] = "personal.site_protection.agreed_host";

#if defined(DANDY_SITE_PROTECTION_DEV_UPDATES)
std::optional<Updater::Config> DevelopmentConfig(
    const base::CommandLine& command) {
  Updater::Config config;
  config.url =
      GURL(command.GetSwitchValueASCII("dandy-site-protection-dev-url"));
  Updater::Key key{.id = "development"};
  if (!config.url.SchemeIsHTTPOrHTTPS() || !net::IsLocalhost(config.url) ||
      !base::HexStringToSpan(
          command.GetSwitchValueASCII("dandy-site-protection-dev-key"),
          key.key) ||
      !base::PathService::Get(chrome::DIR_USER_DATA, &config.directory)) {
    return std::nullopt;
  }
  config.keys.push_back(std::move(key));
  config.directory =
      config.directory.AppendASCII("Dandy Site Protection Development");
  return config;
}
#endif

std::optional<Updater::Config> FindConfig() {
  const auto& command = *base::CommandLine::ForCurrentProcess();
#if defined(DANDY_SITE_PROTECTION_DEV_UPDATES)
  if (auto config = DevelopmentConfig(command)) {
    return config;
  }
#endif
  // Automated browsers must not add traffic to the public host.
  if (command.HasSwitch("headless") || command.HasSwitch("test-type") ||
      command.HasSwitch("enable-automation")) {
    return std::nullopt;
  }
  auto channel = OpenChannel(kChannelUrl, kChannelKeys);
  Updater::Config config;
  if (!channel ||
      !base::PathService::Get(chrome::DIR_USER_DATA, &config.directory)) {
    return std::nullopt;
  }
  config.url = GURL(channel->url);
  config.keys = std::move(channel->keys);
  config.directory = config.directory.AppendASCII("Dandy Site Protection");
  return config;
}

bool AppUpdatesOff() {
  // A build without the app updater has no such preference to respect.
  return updates::Available() && !updates::Automatic();
}

struct State {
  State() : config(FindConfig()) { host = config ? HostOf(*config) : ""; }
  static std::string HostOf(const Updater::Config& config) {
    return std::string(config.url.host());
  }

  std::optional<Updater::Config> config;  // Empty once `updater` owns it.
  std::string host;
  bool started = false;
  base::RepeatingCallback<bool()> app_updates_off =
      base::BindRepeating(&AppUpdatesOff);
  base::CallbackListSubscription app_updates_changed;
  base::RepeatingClosureList changed;
  std::unique_ptr<Updater> updater;
};
State& GetState() {
  static base::NoDestructor<State> state;
  return *state;
}

bool Allowed() {
  return GetAutomaticStatus().state == Automatic::kOn;
}

void Reconsider() {
  State& state = GetState();
  if (state.updater) {
    state.updater->Reconsider();
  }
  state.changed.Notify();
}
}  // namespace

AutomaticStatus GetAutomaticStatus() {
  const State& state = GetState();
  const PrefService* prefs = g_browser_process->local_state();
  return {AutomaticState(state.host, prefs->GetString(kAgreedHostPref),
                         state.app_updates_off.Run()),
          state.host, prefs->GetTime(kLastCheckPref),
          !prefs->GetTime(kNextCheckPref).is_null()};
}

void SetAutomatic(bool on) {
  const State& state = GetState();
  if (state.host.empty()) {
    return;
  }
  g_browser_process->local_state()->SetString(
      kAgreedHostPref, on ? std::string_view(state.host) : "");
  Reconsider();
}

base::CallbackListSubscription ObserveAutomatic(
    base::RepeatingClosure changed) {
  return GetState().changed.Add(std::move(changed));
}

bool StartUpdatesOnce(base::RepeatingCallback<void(Update)> install,
                      base::OnceClosure loaded) {
  State& state = GetState();
  if (state.started || !state.config) {
    return false;
  }
  state.started = true;
  // This also starts the app updater, whose preference is needed below.
  state.app_updates_changed =
      updates::Observe(base::BindRepeating(&Reconsider));
  state.updater = std::make_unique<Updater>(
      std::move(*state.config), g_browser_process->shared_url_loader_factory(),
      base::DefaultClock::GetInstance(), base::BindRepeating(&Allowed),
      std::move(install),
      base::BindRepeating([] { GetState().changed.Notify(); }));
  state.config.reset();
  state.updater->Start(base::IgnoreArgs<bool>(std::move(loaded)));
  return true;
}

void SetChannelForTesting(std::optional<Updater::Config> config,
                          base::RepeatingCallback<bool()> app_updates_off) {
  State& state = GetState();
  state.updater.reset();
  state.app_updates_changed = {};
  state.started = false;
  state.host = config ? State::HostOf(*config) : "";
  state.config.reset();
  if (config) {
    state.config.emplace(std::move(*config));
  }
  state.app_updates_off = app_updates_off
                              ? std::move(app_updates_off)
                              : base::BindRepeating(&AppUpdatesOff);
  state.changed.Notify();
}

Updater* GetUpdaterForTesting() {
  return GetState().updater.get();
}

}  // namespace personal::protection
