// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_list.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>

using namespace personal::protection;

#define CHECK(condition)                                         \
  do {                                                           \
    if (!(condition)) {                                          \
      std::cerr << __LINE__ << ": " << #condition << std::endl;  \
      std::exit(1);                                              \
    }                                                            \
  } while (false)

namespace {
constexpr int64_t kNow = 1798000000;
constexpr std::array<uint8_t, 32> kKeyA{1};
constexpr std::array<uint8_t, 32> kKeyB{2};
const std::array<TrustedKey, 2> kKeys{TrustedKey{"a", kKeyA},
                                      TrustedKey{"b", kKeyB}};

struct Spec {
  std::string key = "a";
  std::string signature = std::string(128, '0');
  std::string magic = "DANDY-SITE-PROTECTION 1";
  std::string version = "5";
  int64_t collected = kNow;
  int64_t lifetime = 30 * kDay;
  std::string count = "100";
  std::string source = "One " + std::string(64, 'a') + " https://one.test/";
  std::string notices = "notice <b>\n";
  std::string tail;
};

std::string Hosts(int count = 100) {
  std::string result;
  char line[34];
  for (int i = 0; i < count; ++i) {
    std::snprintf(line, sizeof(line), "%032x\n", i * 2 + 1);
    result += line;
  }
  return result;
}

std::string File(const Spec& s, const std::string& hosts = Hosts()) {
  return "signature: " + s.key + " " + s.signature + "\n" + s.magic +
         "\nversion: " + s.version +
         "\ncollected: " + std::to_string(s.collected) +
         "\nexpires: " + std::to_string(s.collected + s.lifetime) +
         "\ncount: " + s.count + "\nsource: " + s.source +
         "\nsource: " + s.source +
         "\nnotices: " + std::to_string(s.notices.size()) + "\n" + s.notices +
         hosts + s.tail;
}

std::optional<Update> Open(std::string file,
                           Floor floor = {},
                           int64_t now = kNow) {
  return Update::Open(std::move(file), kKeys, floor, now,
                      [](auto, auto, auto) { return true; });
}

void Dates() {
  CHECK(HealthAt(kNow, kNow) == Health::kActive);
  CHECK(HealthAt(kNow, kNow + 14 * kDay - 1) == Health::kActive);
  CHECK(HealthAt(kNow, kNow + 14 * kDay) == Health::kOutdated);
  CHECK(HealthAt(kNow, kNow + 30 * kDay - 1) == Health::kOutdated);
  CHECK(HealthAt(kNow, kNow + 30 * kDay) == Health::kUnavailable);
  CHECK(HealthAt(kNow, kNow - kDay) == Health::kActive);
  CHECK(HealthAt(kNow, kNow - kDay - 1) == Health::kUnavailable);
}

void Selecting() {
  auto pick = [](int64_t bundled, const std::optional<Update>& update,
                 int64_t now) {
    return Select(bundled, update ? &*update : nullptr, now);
  };
  auto update = Open(File({}));
  CHECK(update);
  auto result = pick(kNow - kDay, update, kNow);
  CHECK(result.source == Source::kUpdate && result.collected == kNow);
  // A newer or equally old bundled list wins while it is usable.
  CHECK(pick(kNow, update, kNow).source == Source::kBundled);
  CHECK(pick(kNow + 1, update, kNow).source == Source::kBundled);
  // A bundled list dated too far ahead cannot hide a usable update.
  CHECK(pick(kNow + 2 * kDay, update, kNow).source == Source::kUpdate);

  Spec brief;
  brief.lifetime = kDay;
  auto expired = Open(File(brief));
  CHECK(expired);
  result = pick(kNow - kDay, expired, kNow + kDay);
  CHECK(result.source == Source::kBundled && result.health == Health::kActive);
  result = pick(kNow - 29 * kDay, expired, kNow + kDay - 1);
  CHECK(result.source == Source::kUpdate);
  // Nothing usable is reported as nothing, with no date to misread.
  result = pick(kNow - 30 * kDay, expired, kNow + kDay);
  CHECK(result.source == Source::kNone && result.collected == 0 &&
        result.health == Health::kUnavailable);
  CHECK(pick(kNow, std::nullopt, kNow).source == Source::kBundled);
}

void Reading() {
  auto update = Open(File({}));
  CHECK(update && update->count() == 100 && update->version() == 5);
  CHECK(update->notices() == "notice <b>\n" && update->key_id() == "a");
  char key[33];
  for (int i = 0; i <= 200; ++i) {
    std::snprintf(key, sizeof(key), "%032x", i);
    CHECK(update->Contains(key) == (i % 2 == 1));
  }
  CHECK(!update->Contains("") && !update->Contains(std::string(32, 'f')));
  CHECK(!update->Contains(std::string(33, '0')));
  // Lookups must survive a move, since offsets refer to the owned text.
  auto moved = std::move(*update);
  CHECK(moved.Contains(std::string(31, '0') + "1"));

  const std::string good = File({});
  for (size_t size = 0; size < good.size(); ++size) {
    CHECK(!Open(good.substr(0, size)));
  }
  CHECK(!Open(good + "\n"));
  CHECK(!Open(good + std::string(kMaxUpdateBytes, 'a')));
}

void Rejecting() {
  auto bad = [](auto change) {
    Spec spec;
    change(spec);
    return !Open(File(spec));
  };
  CHECK(bad([](Spec& s) { s.key = "c"; }));
  CHECK(bad([](Spec& s) { s.signature.pop_back(); }));
  CHECK(bad([](Spec& s) { s.signature[0] = 'G'; }));
  CHECK(bad([](Spec& s) { s.magic = "DANDY-SITE-PROTECTION 2"; }));
  for (auto version : {"0", "-1", "05", "+5", "", "5 ", "1000000000000000"}) {
    CHECK(bad([&](Spec& s) { s.version = version; }));
  }
  for (auto count : {"99", "101", "50001", "999999999999999"}) {
    CHECK(bad([&](Spec& s) { s.count = count; }));
  }
  CHECK(bad([](Spec& s) { s.lifetime = 0; }));
  CHECK(bad([](Spec& s) { s.lifetime = 30 * kDay + 1; }));
  CHECK(bad([](Spec& s) { s.collected = kNow + kDay + 1; }));
  CHECK(bad([](Spec& s) { s.collected = kNow - 30 * kDay; }));
  CHECK(bad([](Spec& s) { s.source = "One https://one.test/"; }));
  CHECK(bad([](Spec& s) { s.notices = ""; }));
  CHECK(bad([](Spec& s) { s.notices = std::string(64 * 1024 + 1, 'n'); }));

  auto hosts = Hosts();
  auto swapped = hosts.substr(33, 33) + hosts.substr(0, 33) + hosts.substr(66);
  CHECK(!Open(File({}, swapped)));
  auto repeated = hosts.substr(0, 33) + hosts.substr(0, 33) + hosts.substr(66);
  CHECK(!Open(File({}, repeated)));
  hosts[40] = 'A';
  CHECK(!Open(File({}, hosts)));
}

void Authentication() {
  // The verifier sees the pinned key and every byte after the first line. A
  // failed signature stops everything that follows.
  const auto file = File({.key = "b", .signature = "0f" + std::string(126, 'a')});
  int calls = 0;
  auto verify = [&](bool answer) {
    return [&, answer](std::span<const uint8_t, 32> key, std::string_view text,
                       std::span<const uint8_t, 64> signature) {
      ++calls;
      CHECK(key[0] == 2 && signature[0] == 0x0f && signature[63] == 0xaa);
      CHECK(text == std::string_view(file).substr(file.find('\n') + 1));
      return answer;
    };
  };
  CHECK(Update::Open(file, kKeys, {}, kNow, verify(true)));
  CHECK(!Update::Open(file, kKeys, {}, kNow, verify(false)));
  CHECK(calls == 2);
  CHECK(!Update::Open(file, {}, {}, kNow, verify(true)));
  CHECK(calls == 2);
}

void Rollback() {
  CHECK(Open(File({}), {"a", 5}));
  CHECK(!Open(File({}), {"a", 6}));
  // Another pinned key cannot be used to go back.
  CHECK(!Open(File({}), {"b", 6}));
  // A retired key's floor goes with it.
  CHECK(Open(File({}), {"retired", 6}));
  auto five = Open(File({}));
  Spec next;
  next.version = "6";
  auto six = Open(File(next));
  CHECK(Replaces(*five, nullptr) && Replaces(*six, &*five));
  CHECK(!Replaces(*five, &*five) && !Replaces(*five, &*six));
}

std::string Read(const char* path) {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), {}};
}
}  // namespace

// With no arguments, runs the contract. With UPDATE PAYLOAD NOW KEY..., opens a
// file written by the Python tool and prints what C++ made of it.
int main(int argc, char** argv) {
  if (argc >= 4) {
    const auto payload = Read(argv[2]);
    const std::array<TrustedKey, 1> keys{TrustedKey{"test-key", kKeyA}};
    auto update = Update::Open(
        Read(argv[1]), keys, {}, std::atoll(argv[3]),
        [&](auto, std::string_view text, auto) { return text == payload; });
    if (!update) {
      std::cout << "rejected" << std::endl;
      return 0;
    }
    std::cout << update->version() << ' ' << update->count() << ' '
              << update->notices().size();
    for (int i = 4; i < argc; ++i) {
      std::cout << ' ' << update->Contains(argv[i]);
    }
    std::cout << std::endl;
    return 0;
  }
  Dates();
  Selecting();
  Reading();
  Rejecting();
  Authentication();
  Rollback();
  std::cout << "Site protection list contract passed" << std::endl;
}
