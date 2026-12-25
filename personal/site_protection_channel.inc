// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
//
// Where released builds get signed phishing lists, and who may sign them.
// BOTH EMPTY MEANS OFF: no request, and no setting shown.
// scripts/site_protection_feed.py reads this file too. Only fill it in after the
// owner approves the host and holds the keys. See docs/PUBLISHING_LISTS.md.

// https, a plain host name and a path. No port, query or redirect.
constexpr std::string_view kChannelUrl = "";

// One public key per line: "<id> <64 hex digits>".
constexpr std::string_view kChannelKeys = R"()";
