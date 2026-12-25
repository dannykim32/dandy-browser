// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_LIST_H_
#define PERSONAL_SITE_PROTECTION_LIST_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Which phishing list is usable, and how a downloaded one is read. This core
// uses only the standard library so tests/test_site_protection_list.py can run
// it without a Chromium checkout. Times are seconds since the Unix epoch and
// always come from the caller.
namespace personal::protection {

inline constexpr int64_t kDay = 24 * 60 * 60;
// Runtime limits. Release staging has its own, stricter seven-day limit.
inline constexpr int64_t kOutdatedAfter = 14 * kDay;
inline constexpr int64_t kUnusableAfter = 30 * kDay;
inline constexpr int64_t kMaxClockSkew = kDay;

inline constexpr size_t kMaxUpdateBytes = 2 * 1024 * 1024;
inline constexpr size_t kKeyDigits = 32;  // 128-bit SHA-256 prefix, in hex.

enum class Health { kUnavailable, kOutdated, kActive };
enum class Source { kNone, kBundled, kUpdate };

// Exclusive at 30 days, inclusive at one day ahead.
Health HealthAt(int64_t collected, int64_t now);

// A pinned Ed25519 key. Keys ship with the browser, never with a list.
struct TrustedKey {
  std::string_view id;
  std::span<const uint8_t, 32> key;
};
// Must be a maintained Ed25519 implementation. See site_protection_updater.cc.
using VerifySignature =
    std::function<bool(std::span<const uint8_t, 32> key,
                       std::string_view message,
                       std::span<const uint8_t, 64> signature)>;

// The newest version ever accepted, and the key that signed it. Retiring a key
// also retires its floor, so a stolen key cannot block its replacement.
struct Floor {
  std::string key_id;
  int64_t version = 0;
};

// A list whose signature, structure and dates were all checked by Open().
class Update {
 public:
  Update(Update&&);
  Update& operator=(Update&&);
  ~Update();

  // Returns nothing unless every check passes. Reads only the signature line
  // before the signature has been verified.
  static std::optional<Update> Open(std::string file,
                                    std::span<const TrustedKey> keys,
                                    const Floor& floor,
                                    int64_t now,
                                    const VerifySignature& verify);

  bool Contains(std::string_view key) const;
  bool UsableAt(int64_t now) const;
  int64_t version() const { return version_; }
  int64_t collected() const { return collected_; }
  size_t count() const { return count_; }
  const std::string& key_id() const { return key_id_; }
  // Untrusted as markup. Escape before showing.
  std::string_view notices() const;
  const std::string& file() const { return file_; }

 private:
  Update();
  std::string file_;
  std::string key_id_;
  int64_t version_ = 0;
  int64_t collected_ = 0;
  int64_t expires_ = 0;
  size_t count_ = 0;
  size_t notices_at_ = 0;
  size_t notices_size_ = 0;
  size_t hosts_at_ = 0;
};

// The one answer shared by navigation checks and Settings.
struct Selection {
  Source source = Source::kNone;
  Health health = Health::kUnavailable;
  int64_t collected = 0;
};
Selection Select(int64_t bundled_collected, const Update* update, int64_t now);

// True if `candidate` should replace `active`. An equal version never does.
bool Replaces(const Update& candidate, const Update* active);

}  // namespace personal::protection
#endif  // PERSONAL_SITE_PROTECTION_LIST_H_
