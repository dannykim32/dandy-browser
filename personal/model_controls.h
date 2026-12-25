// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_CONTROLS_H_
#define PERSONAL_MODEL_CONTROLS_H_
#include <optional>
#include <string>

#include "base/values.h"
class BrowserWindowInterface;
namespace personal {
inline constexpr char kModelClientsPref[] = "personal.model_clients";
// Installed, authenticated clients only. Returns nullopt for page tools.
std::optional<base::DictValue> HandleModelControl(
    BrowserWindowInterface* browser,
    const std::string& host,
    const std::string& method,
    const base::DictValue& args);
// The Settings page can undo even after the user turns off assistant edits.
std::string UndoModelChangeFromSettings(BrowserWindowInterface* browser,
                                        const std::string& host,
                                        const std::string& id);
}  // namespace personal
#endif
