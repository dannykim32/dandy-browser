// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#define NOMINMAX
#include "personal/windows_import_paths.h"
#include "personal/windows_window.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using personal::migration::win::ImportRoots;
using personal::migration::win::PlainPath;

int main() {
  const auto temp =
      fs::temp_directory_path() /
      (L"Dandy-\uD14C\uC2A4\uD2B8-" + std::to_wstring(GetCurrentProcessId()));
  if (!fs::create_directory(temp)) {
    return 1;
  }
  const auto chrome = temp / L"Google/Chrome/User Data";
  const auto arc = temp / L"Arc";
  const auto package =
      temp /
      L"Packages/TheBrowserCompany.Arc_ttt1ap7aakyb4/LocalCache/Local/Arc";
  assert(ImportRoots(L"..", false).empty());
  assert(ImportRoots(temp.native(), true).empty());
  fs::create_directories(chrome);
  fs::create_directories(arc);
  fs::create_directories(package);
  const auto arc_roots = ImportRoots(temp.native(), true);
  assert(arc_roots.size() == 2 && arc == arc_roots[0] &&
         package == arc_roots[1]);
  const auto chrome_roots = ImportRoots(temp.native(), false);
  assert(chrome_roots.size() == 1 && chrome == chrome_roots[0]);
  const auto file = chrome / L"Local State";
  std::ofstream(file) << "{}";
  assert(PlainPath(file.native(), false) && !PlainPath(file.native(), true));
  assert(!PlainPath(chrome.native(), false));
  fs::remove(arc);
  std::ofstream(arc) << "{}";
  assert(ImportRoots(temp.native(), true).size() == 1);
  fs::remove_all(temp);

  // The hosted runner supplies an additional, real junction fixture.
  if (const auto* fixture = _wgetenv(L"DANDY_JUNCTION_FIXTURE")) {
    assert(fs::exists(fs::path(fixture) / L"Google/Chrome/User Data"));
    assert(ImportRoots(fixture, false).empty());
  }

  using personal::win::Busy;
  assert(Busy(nullptr));
  HWND window = CreateWindowExW(0, L"STATIC", L"Hidden test",
                                WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
  assert(window && !IsWindowVisible(window) && !Busy(window));
  EnableWindow(window, FALSE);
  assert(Busy(window));
  EnableWindow(window, TRUE);
  assert(!Busy(window));
  DestroyWindow(window);
  assert(Busy(window));
  std::cout << "Windows import paths and hidden window passed\n";
}
