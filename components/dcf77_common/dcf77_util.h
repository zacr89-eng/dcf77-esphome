#pragma once

#include <cstdint>
#include <ctime>

namespace esphome {
namespace dcf77_common {

/// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
inline int64_t days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097LL + static_cast<int64_t>(doe) - 719468;
}

/// UTC epoch seconds for a civil date/time.
inline time_t epoch_from_civil(int y, int mo, int d, int h, int mi, int sec) {
  return static_cast<time_t>(days_from_civil(y, mo, d) * 86400LL + h * 3600 +
                             mi * 60 + sec);
}

}  // namespace dcf77_common
}  // namespace esphome
