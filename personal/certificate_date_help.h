// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_CERTIFICATE_DATE_HELP_H_
#define PERSONAL_CERTIFICATE_DATE_HELP_H_

#include <string>
#include <string_view>

#include "base/i18n/icubridge/date_time_formatter.h"
#include "base/i18n/icubridge/icu_bridge.h"
#include "base/strings/escape.h"
#include "base/time/time.h"
#include "net/base/net_errors.h"
#include "net/cert/cert_status_flags.h"

namespace personal::certificate_date {

// Avoid mixing GRIT's English fallback into translated security warnings.
inline bool HasGuidance(std::string_view locale) {
  return locale == "en" || locale.starts_with("en-");
}

// Only suggest checking the clock when there are no other certificate errors.
inline bool DateErrorOnly(net::Error error, net::CertStatus status) {
  return error == net::ERR_CERT_DATE_INVALID &&
         (status & net::CERT_STATUS_ALL_ERRORS) ==
             net::CERT_STATUS_DATE_INVALID;
}

// Keep the full year and use the zone in effect at the time of the warning.
// The interstitial renders the surrounding translated paragraph as raw HTML.
inline std::u16string ClockForHtml(base::Time time) {
  using ZoneStyle = base::i18n::DateTimeFormatterOptions::TimeZoneStyle;
  return base::EscapeForHTML(
      base::i18n::IcuBridge::GetInstance().date_time_formatter().Format(
          time,
          base::i18n::datetime_options::YMDET::Long().with_time_zone_style(
              ZoneStyle::kLongSpecific)));
}

}  // namespace personal::certificate_date

#endif  // PERSONAL_CERTIFICATE_DATE_HELP_H_
