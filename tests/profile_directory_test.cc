// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/profile_directory.h"

using personal::IsProfileDirectoryComponent;
static_assert(IsProfileDirectoryComponent("Default"));
static_assert(IsProfileDirectoryComponent("Profile 12"));
static_assert(IsProfileDirectoryComponent("테스트"));
static_assert(!IsProfileDirectoryComponent(""));
static_assert(!IsProfileDirectoryComponent("."));
static_assert(!IsProfileDirectoryComponent(".."));
static_assert(!IsProfileDirectoryComponent("/Default"));
static_assert(!IsProfileDirectoryComponent("Profile 1/"));
static_assert(!IsProfileDirectoryComponent("Profile 1/../Default"));
static_assert(!IsProfileDirectoryComponent(std::string_view("Default\0x", 9)));
#if defined(_WIN32)
static_assert(!IsProfileDirectoryComponent(R"(C:\Default)"));
static_assert(!IsProfileDirectoryComponent(R"(C:Default)"));
static_assert(!IsProfileDirectoryComponent(R"(\\host\profile)"));
static_assert(!IsProfileDirectoryComponent(R"(..\Default)"));
static_assert(!IsProfileDirectoryComponent("Default:stream"));
static_assert(!IsProfileDirectoryComponent("Default."));
static_assert(!IsProfileDirectoryComponent("Default "));
#endif

int main() {}
