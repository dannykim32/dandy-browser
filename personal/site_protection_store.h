// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_STORE_H_
#define PERSONAL_SITE_PROTECTION_STORE_H_

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "personal/site_protection_list.h"

// Saving downloaded lists. Standard library only, like the list core, so the
// offline suite can run this code with writes that really fail.
namespace personal::protection {

enum class File { kList, kFloor };

// `write` must replace the whole file or leave the old one in place.
struct Storage {
  std::function<std::optional<std::string>(File)> read;
  std::function<bool(File, std::string_view)> write;
};

// Replacing the list file is the single commit point. The floor only records
// what that file already proves, so losing a floor write is repaired the next
// time the list is read. It matters once the list file itself is gone.

// The saved list, if it passes every check again. Also repairs the floor.
std::optional<Update> LoadSaved(const Storage& storage,
                                std::span<const TrustedKey> keys,
                                int64_t now,
                                const VerifySignature& verify);

struct Accepted {
  enum class Verdict {
    kRejected,   // Not authentic, not usable, a rollback, or not saved.
    kNotNeeded,  // Genuine, but it would not replace what is already there.
    kSaved,      // Committed. `update` is set and a restart will load it.
  };
  Verdict verdict = Verdict::kRejected;
  std::optional<Update> update;
};
// `active` is the list in memory. The saved copy is checked as well, because
// either one can be missing while the other is good.
Accepted Accept(const Storage& storage,
                std::span<const TrustedKey> keys,
                const std::optional<Stamp>& active,
                int64_t now,
                std::string file,
                const VerifySignature& verify);

}  // namespace personal::protection
#endif  // PERSONAL_SITE_PROTECTION_STORE_H_
