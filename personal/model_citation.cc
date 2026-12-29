// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_citation.h"

#include "base/no_destructor.h"
#include "third_party/re2/src/re2/re2.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace personal {
std::optional<std::string> CitationAddress(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme) ||
      url.has_username() || url.has_password() || url.has_port() ||
      url.path().size() > 512 || url.path().contains('%')) {
    return std::nullopt;
  }
  // A query-free URL can still be a capability (invite, reset or file link).
  // Match entire host/path pairs. Never fall back to the raw URL or origin.
  // Only the parsed host and path are candidates, even for signed queries.
  const std::string address = std::string(url.host()) + std::string(url.path());
  static const base::NoDestructor<RE2> routes(
      R"((?:(?:www\.)?(?:x\.com|twitter\.com)/(?:[A-Za-z0-9_]{1,15}|i/web)/status/[1-9][0-9]{0,19}/?)"
      R"(|github\.com/[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9_.-]{1,100}/(?:issues|pull|discussions)/[1-9][0-9]{0,11}/?)"
      R"(|(?:www\.|old\.)?reddit\.com/r/[a-zA-Z0-9_]{1,21}/comments/[a-z0-9]{1,12}(?:/[a-zA-Z0-9_-]+(?:/[a-z0-9]{1,12})?)?/?)"
      R"(|(?:www\.)?linkedin\.com/(?:feed/update/urn:li:activity:[0-9]{15,20}|posts/[a-zA-Z0-9_-]+-(?:activity|ugcPost)-[0-9]{15,20}(?:-[a-zA-Z0-9_-]{1,8})?)/?)"
      R"(|[a-z]{2,3}\.wikipedia\.org/wiki/[a-zA-Z0-9_().,-]+)"
      R"(|developer\.mozilla\.org/[a-zA-Z-]+/docs/[a-zA-Z0-9_./-]+)"
      R"(|docs\.python\.org/3(?:\.[0-9]{1,2})?/(?:[a-zA-Z0-9_./-]+)?)"
      R"(|stackoverflow\.com/questions/[1-9][0-9]{0,11}(?:/[a-z0-9-]+)?/?)"
      R"(|www\.bbc\.com/news/articles/[a-z0-9]{8,16}))");
  if (!RE2::FullMatch(address, *routes))
    return std::nullopt;

  // Decline opaque path material even under a recognized route.
  static const base::NoDestructor<RE2> opaque(
      R"((?i)[a-z0-9]{28}|[a-f0-9]{8}-(?:[a-f0-9]{4}-){3}[a-f0-9]{12})"
      R"(|(?:^|[/_.-])(?:token|secret|invite|reset|auth|password|key|session|)"
      R"(signature|bearer|oauth|sk_live|sk_test|ghp|github_pat)(?:[/_.-]|$))");
  if (RE2::PartialMatch(url.path(), *opaque))
    return std::nullopt;
  return "https://" + address;
}
}  // namespace personal
