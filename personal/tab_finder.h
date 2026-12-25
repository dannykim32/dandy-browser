// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_TAB_FINDER_H_
#define PERSONAL_TAB_FINDER_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/models/image_model.h"

class BrowserWindowInterface;
namespace content {
class WebContents;
}

namespace personal {

// One palette lifetime. Search metadata never leaves the owning Space or
// becomes input to the assistant snapshot or Chromium's search provider.
struct FinderPage {
  std::string id;
  std::u16string title;
  std::u16string address;
  std::u16string host;
  std::u16string location;
  bool open;
  ui::ImageModel icon;
  base::WeakPtr<content::WebContents> contents;
  std::u16string search_title;
  std::u16string search_address;
  std::u16string search_location;
};

// Called synchronously while the bar opens. The sidebar owns smart names.
using FinderLabel =
    base::RepeatingCallback<std::u16string(content::WebContents*)>;
std::vector<FinderPage> CollectFinderPages(
    BrowserWindowInterface* browser,
    const std::vector<std::string>& recent_ids,
    const FinderLabel& label);

// Returns indices in match quality order, preserving recency within a tier.
std::vector<size_t> FindPages(const std::vector<FinderPage>& pages,
                              std::u16string_view query,
                              bool recent_only,
                              size_t limit);
}  // namespace personal
#endif
