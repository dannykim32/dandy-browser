// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
//
// A tiny installed browser for scripts/site_protection_publish.py rehearse. It
// runs the production rules for accepting, saving and reading lists. OpenSSL
// checks signatures here, where the browser uses Chromium's crypto library.
//
//   client accept|version|contains <folder> <now> [argument] -- <id>=<hex key>...
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "personal/site_protection_store.h"

using namespace personal::protection;
namespace fs = std::filesystem;

namespace {
std::optional<std::string> Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  return std::string(std::istreambuf_iterator<char>(file), {});
}

bool Write(const fs::path& path, std::string_view text) {
  const fs::path pending = path.string() + ".new";
  std::ofstream(pending, std::ios::binary) << text;
  std::error_code error;
  fs::rename(pending, path, error);
  return !error;
}

// Every path is made here, so nothing downloaded reaches the shell.
bool Verify(const fs::path& folder,
            std::span<const uint8_t, 32> key,
            std::string_view message,
            std::span<const uint8_t, 64> signature) {
  constexpr unsigned char kHeader[] = {0x30, 0x2a, 0x30, 0x05, 0x06, 0x03,
                                       0x2b, 0x65, 0x70, 0x03, 0x21, 0x00};
  std::string der(std::begin(kHeader), std::end(kHeader));
  der.append(key.begin(), key.end());
  if (!Write(folder / "key", der) || !Write(folder / "message", message) ||
      !Write(folder / "signature",
             std::string(signature.begin(), signature.end()))) {
    return false;
  }
  const std::string at = "'" + folder.string() + "/";
  return std::system(("openssl pkeyutl -verify -rawin -pubin -keyform DER "
                      "-inkey " + at + "key' -in " + at + "message' -sigfile " +
                      at + "signature' >/dev/null 2>&1")
                         .c_str()) == 0;
}
}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  const std::string& action = args.at(0);
  const fs::path folder = args.at(1);
  const int64_t now = std::atoll(args.at(2).c_str());
  std::vector<std::pair<std::string, std::array<uint8_t, 32>>> pinned;
  size_t i = 3;
  while (args.at(i) != "--") {
    ++i;
  }
  for (++i; i < args.size(); ++i) {
    const size_t equals = args[i].find('=');
    auto& key = pinned.emplace_back(args[i].substr(0, equals),
                                    std::array<uint8_t, 32>{});
    for (size_t byte = 0; byte < 32; ++byte) {
      key.second[byte] = static_cast<uint8_t>(
          std::stoi(args[i].substr(equals + 1 + byte * 2, 2), nullptr, 16));
    }
  }
  std::vector<TrustedKey> keys;
  for (const auto& key : pinned) {
    keys.push_back({key.first, key.second});
  }
  const auto path = [&](File file) {
    return folder / (file == File::kList ? "list" : "floor");
  };
  const Storage storage{
      [&](File file) { return Read(path(file)); },
      [&](File file, std::string_view text) { return Write(path(file), text); }};
  const VerifySignature verify = [&](auto key, auto message, auto signature) {
    return Verify(folder, key, message, signature);
  };

  auto active = LoadSaved(storage, keys, now, verify);
  if (action == "contains") {
    std::cout << (active && active->Contains(args.at(3)) ? "yes" : "no");
    return 0;
  }
  if (action == "accept") {
    auto accepted =
        Accept(storage, keys,
               active ? std::optional(active->stamp()) : std::nullopt, now,
               Read(args.at(3)).value(), verify);
    switch (accepted.verdict) {
      case Accepted::Verdict::kRejected:
        std::cout << "rejected ";
        break;
      case Accepted::Verdict::kNotNeeded:
        std::cout << "not needed ";
        break;
      case Accepted::Verdict::kSaved:
        std::cout << "saved ";
        active = std::move(accepted.update);
        break;
    }
  }
  std::cout << (active ? std::to_string(active->stamp().version) : "none");
}
