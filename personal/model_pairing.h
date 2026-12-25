// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_PAIRING_H_
#define PERSONAL_MODEL_PAIRING_H_
#include <string>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/values.h"
class BrowserWindowInterface;
namespace personal {
// Called when a regular window starts. Only persisted, unexpired grants listen.
void RestoreModelPairings(BrowserWindowInterface* browser);
bool HasModelPairing(BrowserWindowInterface* browser, const std::string& host);
base::TimeDelta ModelPairingRetryDelayForTesting(
    BrowserWindowInterface* browser,
    const std::string& host);
base::DictValue ModelPairingSettings(BrowserWindowInterface* browser);
// Change an existing grant in its owning Space without renewing its expiry.
std::string UpdateModelPairing(BrowserWindowInterface* browser,
                               const std::string& host,
                               const std::string& origin);
std::string UpdateModelManagement(BrowserWindowInterface* browser,
                                  const std::string& host,
                                  const std::string& level);
void InstallModelPairing(BrowserWindowInterface* browser,
                         std::string host,
                         std::string action_origin,
                         base::OnceCallback<void(std::string)> done);
void RevokeModelPairing(BrowserWindowInterface* browser,
                        const std::string& host);
// Establish the browser half after the host's MCP registration succeeds.
void AuthorizeModelPairing(BrowserWindowInterface* browser,
                           std::string host,
                           std::string action_origin);
}  // namespace personal
#endif
