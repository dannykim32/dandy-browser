// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_import.h"

#include <iterator>

#include "base/base_paths_win.h"
#include "base/path_service.h"
#include "personal/windows_import_paths.h"

namespace personal::migration {
std::vector<Candidate> DiscoverLocalProfiles(Source source) {
  base::FilePath local;
  std::vector<Candidate> candidates;
  if (!base::PathService::Get(base::DIR_LOCAL_APP_DATA, &local)) {
    return candidates;
  }
  for (const auto& root :
       win::ImportRoots(local.value(), source == Source::kArc)) {
    auto found = Discover(source, base::FilePath(root));
    candidates.insert(candidates.end(), std::make_move_iterator(found.begin()),
                      std::make_move_iterator(found.end()));
  }
  return candidates;
}
}  // namespace personal::migration
