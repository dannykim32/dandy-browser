// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_BRIDGE_TRANSPORT_H_
#define PERSONAL_MODEL_BRIDGE_TRANSPORT_H_

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/values.h"

namespace personal {
// One user-enabled local connection. No browser/query/consent authority lives
// here. All callbacks run on the creating sequence. The first accepted client
// consumes the endpoint. The owner checks consent on each new transport.
class ModelBridgeTransport {
 public:
  using Reply = base::OnceCallback<void(base::DictValue)>;
  using Request = base::RepeatingCallback<void(base::DictValue, Reply)>;
  using Closed = base::OnceCallback<void(std::string)>;
  using Ready = base::OnceCallback<void(base::FilePath, std::string)>;

  static constexpr int kMaxNavigationWaitMs = 300000;

  // A single paired lookup may include multiple bounded observation polls.
  enum class Budget { kStandard = 128, kAssistantTabs = 1024 };

  ModelBridgeTransport(Request request,
                       Closed closed,
                       Ready ready,
                       base::TimeDelta invitation_lifetime = base::Minutes(5),
                       Budget budget = Budget::kStandard);
  ModelBridgeTransport(const ModelBridgeTransport&) = delete;
  ModelBridgeTransport& operator=(const ModelBridgeTransport&) = delete;
  ~ModelBridgeTransport();

 private:
  class State;
  std::unique_ptr<State> state_;
};
}  // namespace personal
#endif  // PERSONAL_MODEL_BRIDGE_TRANSPORT_H_
