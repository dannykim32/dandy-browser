// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_ACCESS_SETTINGS_H_
#define PERSONAL_MODEL_ACCESS_SETTINGS_H_

#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_ui_message_handler.h"

class BrowserWindowInterface;

namespace personal {
class ModelAccessSettings final : public content::WebUIMessageHandler {
 public:
  ModelAccessSettings();
  ~ModelAccessSettings() override;

 private:
  void RegisterMessages() override;
  void OnJavascriptDisallowed() override;
  BrowserWindowInterface* Owner();
  void GetState(const base::ListValue& args);
  void Change(const base::ListValue& args);
  base::WeakPtrFactory<ModelAccessSettings> weak_{this};
};
}  // namespace personal
#endif  // PERSONAL_MODEL_ACCESS_SETTINGS_H_
