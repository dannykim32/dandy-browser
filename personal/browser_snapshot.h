// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_BROWSER_SNAPSHOT_H_
#define PERSONAL_BROWSER_SNAPSHOT_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;

namespace personal {

// A value-only view of one regular browser's selected space. Includes live tabs
// and dormant saved pages. No page body, credentials, extension state, or
// private-window data belongs in this model.
struct SnapshotTab {
  std::string id;
  std::string title;
  std::string url;
  std::string folder_id;
  bool favorite = false;
  bool saved = false;
  bool active = false;
  // False for a retained saved page with no live tab in this space.
  bool open = true;
};

struct SnapshotFolder {
  std::string id;
  std::string parent_id;
  std::string name;
  bool collapsed = false;
};

struct BrowserSpaceSnapshot {
  std::string space_id;
  std::string space_name;
  std::string account_name;
  std::vector<SnapshotTab> tabs;
  std::vector<SnapshotFolder> folders;
};

struct SnapshotBookmark {
  std::string id;
  std::string title;
  std::string url;
};

struct SnapshotPageText {
  std::string tab_id;
  std::string title;
  std::string url;
  std::string text;
  bool truncated = false;
};

struct PageTextResult {
  std::optional<SnapshotPageText> page;
  std::string error;
};
using PageTextCallback = base::OnceCallback<void(PageTextResult)>;

// Captures only the passed browser; the eventual client connection must
// authorize that exact space before invoking this query. Returns false rather
// than adopting missing tab IDs or repairing malformed saved organization.
bool CaptureBrowserSpaceSnapshot(BrowserWindowInterface* browser,
                                 BrowserSpaceSnapshot* result,
                                 std::string* error);

// Uses Chromium's bookmark index in this browser's owning profile. A blank or
// oversized query fails; results are capped at 50 regardless of requested size.
bool SearchBrowserBookmarks(BrowserWindowInterface* browser,
                            std::u16string_view query,
                            size_t max_count,
                            std::vector<SnapshotBookmark>* result,
                            std::string* error);

// Reads only static text from the page that is active when called. It rejects
// non-web and private pages, detects navigation during the asynchronous read,
// and caps the returned UTF-8 text at 16 KiB. The caller must authorize the
// space and active page before invoking this query.
void CaptureActivePageText(BrowserWindowInterface* browser,
                           PageTextCallback callback);

}  // namespace personal
#endif  // PERSONAL_BROWSER_SNAPSHOT_H_
