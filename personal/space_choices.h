// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SPACE_CHOICES_H_
#define PERSONAL_SPACE_CHOICES_H_

#include <array>
#include <string_view>

namespace personal {
// Local State, shared by all Spaces on this installation.
inline constexpr char kShowTipsPref[] = "personal.show_occasional_tips";

inline constexpr std::array<std::string_view, 6> kThemeKeys = {
    "", "lavender", "mint", "sky", "rose", "sand"};
inline constexpr std::array<std::u16string_view, 6> kThemeNames = {
    u"Original", u"Lavender", u"Mint", u"Sky", u"Rose", u"Sand"};
inline constexpr std::array<std::string_view, 6> kIconKeys = {
    "", "work", "globe", "book", "home", "code"};
inline constexpr std::array<std::u16string_view, 6> kIconNames = {
    u"Automatic", u"Briefcase", u"Globe", u"Book", u"Home", u"Code"};
}  // namespace personal
#endif  // PERSONAL_SPACE_CHOICES_H_
