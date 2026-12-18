// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_BROWSER_IMPORT_H_
#define PERSONAL_BROWSER_IMPORT_H_

#include <cstddef>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/values.h"
#include "components/history/core/browser/url_row.h"
#include "personal/organization_model.h"
#include "url/gurl.h"

class BrowserWindowInterface;
namespace personal::migration {

enum class Source { kArc, kChrome };
struct Candidate {
  Source source;
  base::FilePath root;  // Arc or Google/Chrome, never a source-provided path.
  std::string directory;
  std::string name;
  std::string space_names;  // For choosing between local Arc profiles.
};

struct ImportedSpace {
  std::string name;
  std::string theme;
  OrganizationModel model;
};

struct Bookmark {
  std::string title;
  GURL url;  // Empty for a folder.
  std::vector<Bookmark> children;
};

// The review sheet and commit consume the same snapshot. No passwords,
// cookies, executable extension code or raw browser preferences cross over.
struct Plan {
  std::string name;
  std::vector<ImportedSpace> spaces;
  std::vector<Bookmark> bookmarks;
  history::URLRows history;
  base::DictValue settings;
  std::vector<std::string> warnings;
  size_t bookmark_count = 0;
  size_t extension_count = 0;
  size_t skipped = 0;
  std::string error;
};

// Blocking, read-only operations. The picker runs both on a worker.
std::vector<Candidate> Discover(Source source, const base::FilePath& root);
Plan Prepare(const Candidate& candidate, bool include_history);

// UI thread. Returns the first published Space ID, or empty on failure.
void Commit(Plan plan, base::OnceCallback<void(std::string)> done);
void ShowImport(BrowserWindowInterface* browser);
// A first-launch choice already identifies the source. Keep the same review.
void ShowProfilePicker(BrowserWindowInterface* browser, Source source);
}  // namespace personal::migration
#endif
