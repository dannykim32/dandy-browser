// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_UPDATER_H_
#define PERSONAL_SITE_PROTECTION_UPDATER_H_

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "net/base/backoff_entry.h"
#include "personal/site_protection_list.h"
#include "personal/site_protection_store.h"
#include "url/gurl.h"

namespace base {
class Clock;
}
namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace personal::protection {

// Ed25519 through Chromium's crypto library.
bool VerifyEd25519(std::span<const uint8_t, 32> key,
                   std::string_view message,
                   std::span<const uint8_t, 64> signature);

// Downloads one public signed file for the whole browser, never per tab, Space
// or profile. Nothing about browsing reaches this class, so nothing about
// browsing can reach the request. A failure leaves the current list in place.
//
// Development only. See docs/SITE_PROTECTION.md for what a release needs.
class Updater {
 public:
  struct Key {
    std::string id;
    std::array<uint8_t, 32> key;
  };
  struct Config {
    Config();
    Config(Config&&);
    ~Config();
    GURL url;
    std::vector<Key> keys;
    base::FilePath directory;  // Owned by this class. Created when needed.
  };
  // What one attempt did. Only kInstalled calls `install`.
  enum class Outcome { kOffline, kFailed, kUnchanged, kInstalled };

  Updater(Config config,
          scoped_refptr<network::SharedURLLoaderFactory> factory,
          const base::Clock* clock,
          base::RepeatingCallback<void(Update)> install);
  Updater(const Updater&) = delete;
  Updater& operator=(const Updater&) = delete;
  ~Updater();

  // Installs the saved list if it still passes every check, then schedules
  // downloads. `loaded` reports whether a saved list was installed.
  void Start(base::OnceCallback<void(bool)> loaded = base::DoNothing());
  void FetchForTesting(base::OnceCallback<void(Outcome)> done);
  base::TimeDelta NextDelayForTesting() const { return timer_.GetCurrentDelay(); }

 private:
  // Both read and write files, so neither may run on the UI thread.
  static std::optional<Update> Load(const base::FilePath& directory,
                                    const std::vector<Key>& keys,
                                    int64_t now);
  static Accepted Check(const base::FilePath& directory,
                        const std::vector<Key>& keys,
                        std::optional<Stamp> active,
                        int64_t now,
                        std::string body);

  void Loaded(base::OnceCallback<void(bool)> done, std::optional<Update> update);
  void Fetch();
  void Downloaded(std::optional<std::string> body);
  void Checked(Accepted accepted);
  void Finish(Outcome outcome);
  void Install(Update update);

  const Config config_;
  const scoped_refptr<network::SharedURLLoaderFactory> factory_;
  const raw_ptr<const base::Clock> clock_;
  const base::RepeatingCallback<void(Update)> install_;
  const scoped_refptr<base::SequencedTaskRunner> files_;
  net::BackoffEntry backoff_;
  base::OneShotTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::OnceCallback<void(Outcome)> done_;
  bool busy_ = false;
  std::optional<Stamp> active_;
  base::WeakPtrFactory<Updater> weak_{this};
};

// Does nothing unless both development switches name a loopback URL and a key.
// Compiled into the browser only with dandy_site_protection_dev_updates=true.
// Returns true if this call started reading the saved list. `loaded` then runs
// later, after any saved list was installed.
bool StartDevelopmentUpdatesOnce(base::RepeatingCallback<void(Update)> install,
                                 base::OnceClosure loaded);

}  // namespace personal::protection
#endif  // PERSONAL_SITE_PROTECTION_UPDATER_H_
