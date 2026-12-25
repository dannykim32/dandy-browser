// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_list.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "personal/site_protection_policy.h"
#include "personal/site_protection_store.h"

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
  std::string tail = {};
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

std::string MakeFile(const Spec& s, const std::string& hosts = Hosts()) {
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
    return Select(
        bundled, update ? std::optional(update->stamp()) : std::nullopt, now);
  };
  auto update = Open(MakeFile({}));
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
  auto expired = Open(MakeFile(brief));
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
  auto update = Open(MakeFile({}));
  CHECK(update && update->count() == 100 && update->stamp().version == 5);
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

  const std::string good = MakeFile({});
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
    return !Open(MakeFile(spec));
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
  CHECK(!Open(MakeFile({}, swapped)));
  auto repeated = hosts.substr(0, 33) + hosts.substr(0, 33) + hosts.substr(66);
  CHECK(!Open(MakeFile({}, repeated)));
  hosts[40] = 'A';
  CHECK(!Open(MakeFile({}, hosts)));
}

void Authentication() {
  // The verifier sees the pinned key and every byte after the first line. A
  // failed signature stops everything that follows.
  const auto file = MakeFile({.key = "b", .signature = "0f" + std::string(126, 'a')});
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
  CHECK(Open(MakeFile({}), {"a", 5}));
  CHECK(!Open(MakeFile({}), {"a", 6}));
  // Another pinned key cannot be used to go back.
  CHECK(!Open(MakeFile({}), {"b", 6}));
  // A retired key's floor goes with it.
  CHECK(Open(MakeFile({}), {"retired", 6}));
}

void Replacing() {
  const Stamp five{5, kNow - kDay, kNow + 29 * kDay};
  CHECK(Replaces(five, std::nullopt, kNow));
  CHECK(!Replaces(five, five, kNow));
  // Newer data, or a correction to the same data.
  CHECK(Replaces({6, kNow, kNow + kDay}, five, kNow));
  CHECK(Replaces({6, five.collected, five.expires}, five, kNow));
  CHECK(!Replaces({4, kNow, kNow + kDay}, five, kNow));
  // A higher version with older data waits until the current list is unusable.
  const Stamp older{6, five.collected - 1, kNow + 20 * kDay};
  CHECK(!Replaces(older, five, kNow));
  const Stamp brief{5, five.collected, kNow + kDay};
  CHECK(!Replaces(older, brief, kNow + kDay - 1));
  CHECK(Replaces(older, brief, kNow + kDay));
}

void Changing() {
  // Between reported changes the answer must stay the same, and following them
  // must visit every answer.
  const std::vector<std::optional<Stamp>> updates{
      std::nullopt, Stamp{1, kNow + 5 * kDay, kNow + 9 * kDay},
      Stamp{1, kNow - 5 * kDay, kNow + 25 * kDay}};
  for (const auto& update : updates) {
    int64_t now = kNow - 3 * kDay;
    auto next = NextChange(kNow, update, now);
    int changes = 0;
    for (int64_t time = now; time < kNow + 40 * kDay; time += 1800) {
      while (next && *next <= time) {
        now = *next;
        next = NextChange(kNow, update, now);
        CHECK(!next || *next > now);
        ++changes;
      }
      const auto expected = Select(kNow, update, time);
      const auto held = Select(kNow, update, now);
      CHECK(expected.source == held.source && expected.health == held.health &&
            expected.collected == held.collected);
    }
    CHECK(!next && changes >= 3);
  }
  CHECK(NextChange(kNow, std::nullopt, kNow) == kNow + kOutdatedAfter);
  CHECK(!NextChange(kNow, std::nullopt, kNow + kUnusableAfter));
}

// Two files in memory. A failing write leaves the old contents, as an atomic
// replacement does.
struct Disk {
  std::map<File, std::string> files;
  std::set<File> failing;
  Storage storage() {
    return {[this](File file) -> std::optional<std::string> {
              auto found = files.find(file);
              return found == files.end() ? std::nullopt
                                          : std::optional(found->second);
            },
            [this](File file, std::string_view text) {
              if (failing.contains(file)) {
                return false;
              }
              files[file] = text;
              return true;
            }};
  }
};

// One browser session: the list in memory plus the files.
struct Session {
  explicit Session(Disk& disk) : disk(disk) {}
  using Verdict = Accepted::Verdict;
  static bool Trust(std::span<const uint8_t, 32>, std::string_view,
                    std::span<const uint8_t, 64>) {
    return true;
  }
  void Start() { active = LoadSaved(disk.storage(), kKeys, now, &Trust); }
  Verdict Receive(std::string file) {
    auto result =
        Accept(disk.storage(), kKeys,
               active ? std::optional(active->stamp()) : std::nullopt, now,
               std::move(file), &Trust);
    CHECK(result.update.has_value() == (result.verdict == Verdict::kSaved));
    if (result.update) {
      active = std::move(result.update);
    }
    return result.verdict;
  }
  int64_t version() const { return active ? active->stamp().version : 0; }
  Disk& disk;
  int64_t now = kNow;
  std::optional<Update> active;
};

// Each version lists one host of its own, sorted after the shared ones.
std::string Marker(int version) {
  return "f" + std::to_string(version) + std::string(30, '0');
}
std::string Version(int version, int64_t collected, int64_t lifetime = 30 * kDay) {
  Spec spec;
  spec.version = std::to_string(version);
  spec.collected = collected;
  spec.lifetime = lifetime;
  return MakeFile(spec, Hosts(99) + Marker(version) + "\n");
}

void FresherListSurvives() {
  constexpr int64_t kBundled = kNow - 20 * kDay;
  Disk disk;
  Session session(disk);
  auto check_five = [&] {
    CHECK(session.version() == 5 && session.active->Contains(Marker(5)));
    const auto chosen = Select(kBundled, session.active->stamp(), session.now);
    CHECK(chosen.source == Source::kUpdate && chosen.collected == kNow - kDay);
  };
  CHECK(session.Receive(Version(5, kNow - kDay)) == Session::Verdict::kSaved);
  const auto before = disk.files;
  const auto six = Version(6, kNow - 10 * kDay);
  CHECK(session.Receive(six) == Session::Verdict::kNotNeeded);
  check_five();
  CHECK(disk.files == before && disk.files[File::kFloor] == "a 5");
  session.Start();
  check_five();
  // Memory alone protects it when the saved copy is gone, and the reverse.
  disk.files.erase(File::kList);
  CHECK(session.Receive(six) == Session::Verdict::kNotNeeded);
  CHECK(!disk.files.contains(File::kList));
  disk.files = before;
  session.active.reset();
  CHECK(session.Receive(six) == Session::Verdict::kNotNeeded);
  CHECK(disk.files == before);

  // An intentional correction, then an ordinary upgrade.
  session.Start();
  CHECK(session.Receive(Version(7, kNow - kDay)) == Session::Verdict::kSaved);
  CHECK(session.active->Contains(Marker(7)) &&
        !session.active->Contains(Marker(5)));
  CHECK(session.Receive(Version(8, kNow)) == Session::Verdict::kSaved);
  CHECK(session.Receive(Version(8, kNow)) == Session::Verdict::kNotNeeded);
  CHECK(session.Receive(Version(7, kNow)) == Session::Verdict::kRejected);
  session.Start();
  CHECK(session.version() == 8 && disk.files[File::kFloor] == "a 8");
}

void ExpiredListRecovers() {
  Disk disk;
  Session session(disk);
  CHECK(session.Receive(Version(5, kNow - kDay, 2 * kDay)) ==
        Session::Verdict::kSaved);
  const auto six = Version(6, kNow - 10 * kDay);
  CHECK(session.Receive(six) == Session::Verdict::kNotNeeded);
  session.now = kNow + kDay;
  CHECK(session.Receive(six) == Session::Verdict::kSaved);
  CHECK(session.version() == 6);
}

void FailedWrites() {
  Disk disk;
  Session session(disk);
  CHECK(session.Receive(Version(5, kNow - kDay)) == Session::Verdict::kSaved);

  // The list was not saved, so nothing changed.
  disk.failing = {File::kList};
  CHECK(session.Receive(Version(6, kNow)) == Session::Verdict::kRejected);
  CHECK(session.version() == 5 && disk.files[File::kFloor] == "a 5");
  session.Start();
  CHECK(session.version() == 5);

  // The list was saved and the floor was not. That counts as installed, now and
  // after a restart, and the older version stays out.
  disk.failing = {File::kFloor};
  CHECK(session.Receive(Version(6, kNow)) == Session::Verdict::kSaved);
  CHECK(session.version() == 6 && disk.files[File::kFloor] == "a 5");
  CHECK(session.Receive(Version(5, kNow)) == Session::Verdict::kRejected);
  session.Start();
  CHECK(session.version() == 6 && disk.files[File::kFloor] == "a 5");
  CHECK(session.Receive(Version(5, kNow)) == Session::Verdict::kRejected);

  // The next read repairs it.
  disk.failing.clear();
  session.Start();
  CHECK(disk.files[File::kFloor] == "a 6");
  // From here the floor holds even without the list.
  disk.files.erase(File::kList);
  session.Start();
  CHECK(!session.active);
  CHECK(session.Receive(Version(5, kNow)) == Session::Verdict::kRejected);
  CHECK(session.Receive(Version(6, kNow)) == Session::Verdict::kSaved);

  // A damaged floor is ignored and rewritten from the list.
  for (const char* damaged : {"", "a", "a ", " 6", "a -6", "a 9999999999999999",
                              "a 6x"}) {
    disk.files[File::kFloor] = damaged;
    session.Start();
    CHECK(session.version() == 6 && disk.files[File::kFloor] == "a 6");
  }
}

std::string Read(const char* path) {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), {}};
}
}  // namespace

// With no arguments, runs the contract. With UPDATE PAYLOAD NOW KEY..., opens a
// file written by the Python tool and prints what C++ made of it.
void Agreement() {
  CHECK(AutomaticState("", "", false) == Automatic::kUnavailable);
  CHECK(AutomaticState("", "old.example.org", false) ==
        Automatic::kUnavailable);
  CHECK(AutomaticState("a.example.org", "", false) == Automatic::kOff);
  // Agreement to one host does not carry over to another.
  CHECK(AutomaticState("a.example.org", "b.example.org", false) ==
        Automatic::kOff);
  CHECK(AutomaticState("a.example.org", "a.example.org", true) ==
        Automatic::kPaused);
  CHECK(AutomaticState("a.example.org", "a.example.org", false) ==
        Automatic::kOn);
}

void Waiting() {
  // Never at once, so starting the browser is not itself a request.
  CHECK(FirstWait(0, false, kNow, 0) == kStartDelay);
  CHECK(FirstWait(0, true, kNow, 1) == kStartDelay + kStartSpread);
  // Restarting does not bring the next request forward.
  CHECK(FirstWait(kNow + 1000, true, kNow, 0) == 1000 + kStartDelay);
  CHECK(FirstWait(kNow - 1000, true, kNow, 0) == kStartDelay);
  // Without a list there is no reason to wait.
  CHECK(FirstWait(kNow + 1000, false, kNow, 0) == kStartDelay);
  // A clock that was years ahead cannot postpone updates for years.
  CHECK(FirstWait(kNow + 900 * kDay, true, kNow, 0) ==
        kCheckInterval + kCheckSpread + kStartDelay);
}

int main(int argc, char** argv) {
  if (argc == 4 && std::string(argv[1]) == "channel") {
    const auto channel = OpenChannel(argv[2], argv[3]);
    if (!channel) {
      std::cout << "off";
      return 0;
    }
    std::cout << channel->host << std::flush;
    for (const auto& key : channel->keys) {
      std::cout << ' ' << key.id << ' ' << std::flush;
      for (uint8_t byte : key.key) {
        std::printf("%02x", byte);
      }
      std::fflush(stdout);
    }
    return 0;
  }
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
    std::cout << update->stamp().version << ' ' << update->count() << ' '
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
  Replacing();
  Changing();
  FresherListSurvives();
  ExpiredListRecovers();
  FailedWrites();
  Agreement();
  Waiting();
  std::cout << "Site protection list contract passed" << std::endl;
}
