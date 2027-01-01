// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_PAGE_TOOLS_H_
#define PERSONAL_MODEL_PAGE_TOOLS_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/values.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/origin.h"

namespace content {
class ScopedAccessibilityMode;
}
namespace ui {
struct AXTreeUpdate;
}
namespace personal {
// Owned by one grant. Handles name nodes only in this live primary document.
class ModelPageTools final : public content::WebContentsObserver {
 public:
  ModelPageTools(content::WebContents* contents,
                 bool interact,
                 bool allow_fill = false);
  ~ModelPageTools() override;
  static bool Supports(std::string_view method);
  uint64_t navigation_generation() const { return navigation_generation_; }
  bool CanInspect(content::WebContents* active) const;
  std::optional<base::DictValue> Run(content::WebContents* active,
                                     std::string_view method,
                                     const base::DictValue& args,
                                     const ui::AXTreeUpdate& snapshot,
                                     std::string& error);

 private:
  void PrimaryPageChanged(content::Page& page) override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void WebContentsDestroyed() override;
  void Reset();
  struct Target {
    int node;
    int scope_node;
    int region_node;
    std::string role, name, region, destination, context;
    bool operator==(const Target&) const = default;
  };
  const url::Origin origin_;
  const bool interact_;
  const bool allow_fill_;
  bool expired_ = false;
  uint64_t navigation_generation_ = 0;
  std::unique_ptr<content::ScopedAccessibilityMode> mode_;
  std::map<std::string, Target> sections_, controls_;
};
}  // namespace personal
#endif
