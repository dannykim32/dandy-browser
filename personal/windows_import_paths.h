// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_WINDOWS_IMPORT_PATHS_H_
#define PERSONAL_WINDOWS_IMPORT_PATHS_H_

#include <windows.h>

#include <initializer_list>
#include <string>
#include <vector>

namespace personal::migration::win {

// Never follow junctions, cloud placeholders or symbolic links into another
// profile. Check every component below the OS-supplied LocalAppData root.
inline bool PlainPath(const std::wstring& path, bool directory) {
  const DWORD attributes = ::GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES &&
         !(attributes &
           (FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT)) &&
         static_cast<bool>(attributes & FILE_ATTRIBUTE_DIRECTORY) == directory;
}

inline std::vector<std::wstring> ImportRoots(const std::wstring& local,
                                             bool arc) {
  std::vector<std::wstring> roots;
  if (local.size() < 3 || local[1] != L':' || local[2] != L'\\') {
    return roots;
  }
  auto add = [&](std::initializer_list<const wchar_t*> relative) {
    auto path = local;
    for (const auto& component : relative) {
      path += L'\\';
      path += component;
      if (!PlainPath(path, true)) {
        return;
      }
    }
    roots.push_back(path);
  };
  if (arc) {
    add({L"Arc"});
    add({L"Packages", L"TheBrowserCompany.Arc_ttt1ap7aakyb4", L"LocalCache",
         L"Local", L"Arc"});
  } else {
    add({L"Google", L"Chrome", L"User Data"});
  }
  return roots;
}
}  // namespace personal::migration::win
#endif  // PERSONAL_WINDOWS_IMPORT_PATHS_H_
