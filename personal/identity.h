// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_IDENTITY_H_
#define PERSONAL_IDENTITY_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;
class Profile;
class SessionID;
namespace sessions {
struct SessionWindow;
}  // namespace sessions

namespace personal {
inline constexpr char kTabIdKey[] = "personal.tab_id.v1";
inline constexpr char kSpaceIdKey[] = "personal.space_id.v1";

// A duplicate gets a new ID. A discarded renderer replacement retains its ID.
class TabIdentity : public content::WebContentsUserData<TabIdentity>,
                    public content::WebContentsObserver {
 public:
  ~TabIdentity() override;
  const std::string& id() const {
    return shared_id_.empty() ? id_ : shared_id_;
  }
  // Two visible views can temporarily represent one sidebar row. Each still
  // reserves a unique native identity in case their destinations diverge.
  static void Share(content::WebContents* original, content::WebContents* copy);
  static void Unshare(content::WebContents* original,
                      content::WebContents* copy,
                      bool keep_copy);
  static std::string GetId(content::WebContents* contents);
  // Read-only callers must not assign an identity merely by inspecting a tab.
  static std::string ExistingId(content::WebContents* contents);
  static void Restore(content::WebContents* contents,
                      const std::map<std::string, std::string>& extra_data);
  void AboutToBeDiscarded(content::WebContents* replacement) override;

 private:
  explicit TabIdentity(content::WebContents* contents);
  void SetRestoredId(const std::string& id);
  std::string id_;
  std::string shared_id_;
  friend class content::WebContentsUserData<TabIdentity>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

// Reunite only explicitly marked regular windows from one local profile.
void MergeMirroredSessionWindows(
    std::vector<std::unique_ptr<sessions::SessionWindow>>& windows,
    SessionID& active);

class SpaceIdentity {
 public:
  DECLARE_USER_DATA(SpaceIdentity);
  SpaceIdentity(BrowserWindowInterface* browser, const std::string& restored);
  ~SpaceIdentity();
  const std::string& id() const { return id_; }
  // A standalone window has no Space ID. Only Chromium session transport
  // needs its role marker, never the dock, organization or model grants.
  static std::string GetId(BrowserWindowInterface* browser);
  static std::string MirrorToken(BrowserWindowInterface* source);
  static std::string ForNewWindow(Profile* profile);
  static std::string SessionValue(BrowserWindowInterface* browser);
  static bool IsStandalone(BrowserWindowInterface* browser);
  static void Restore(BrowserWindowInterface* browser,
                      const std::map<std::string, std::string>& extra_data);

 private:
  void SetRestoredId(const std::string& id);
  std::string id_;
  bool mirror_ = false;
  ui::ScopedUnownedUserData<SpaceIdentity> scoped_data_;
};
}  // namespace personal
#endif
