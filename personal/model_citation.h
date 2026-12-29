// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_CITATION_H_
#define PERSONAL_MODEL_CITATION_H_

#include <optional>
#include <string>

class GURL;

namespace personal {
// Only for an explicit citation request. Never use the result for navigation,
// authorization, or as proof that a resource is publicly accessible.
std::optional<std::string> CitationAddress(const GURL& url);
}  // namespace personal
#endif  // PERSONAL_MODEL_CITATION_H_
