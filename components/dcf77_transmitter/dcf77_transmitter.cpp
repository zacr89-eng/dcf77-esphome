#include "dcf77_transmitter.h"
#include "esphome/core/log.h"

#include <sys/time.h>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace esphome {
namespace dcf77_transmitter {

static const char *const TAG = "dcf77_transmitter";
static const float FULL_LEVEL = 0.5f;  // 50% duty = полная несущая

void Dcf77Transmitter::setup() {
  esp_timer_create_args_t a = {};
  a.callback = &Dcf77Transmitter::timer_cb;
  a.arg = this;
  a.dispatch_method = ESP_TIMER_TASK;
  a.name = "dcf_tx";
  esp_timer_create(&a, &this->timer_);
  esp_timer_start_periodic(this->timer_, 1000);

  if (this->tx_active_ != nullptr)
    this->tx_active_->publish_state(false);

  ESP_LOGCONFIG(TAG, "DCF77 transmitter started, mark level %.4f",
                this->mark_level_);
}

void Dcf77Transmitter::timer_cb(void *arg) {
  static_cast<Dcf77Transmitter *>(arg)->tick_();
}

void Dcf77Transmitter::apply_level_(float level) {
  if (level == this->last_level_)
    return;
  this->last_level_ = level;
  if (this->carrier_ != nullptr)
    this->carrier_->set_level(level);
}

void Dcf77Transmitter::tick_() {
  if (!this->enabled_) {
    this->apply_level_(0.0f);
    this->active_now_ = false;
    return;
  }

  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < 1600000000) {
    this->apply_level_(0.0f);
    this->active_now_ = false;
    return;
  }

  const time_t sec = tv.tv_sec;
  const int s = (int) (sec % 60);
  const long ms = tv.tv_usec / 1000;
  const time_t minute_start = sec - s;

  if (this->frame_key_ != minute_start) {
    this->frame_key_ = minute_start;
    const time_t next = minute_start + 60;
    this->frame_ = this->build_frame_(next);
    const int off = zone_offset_(next);
    struct tm de, ru;
    const time_t de_t = next + off;
    const time_t ru_t = next + 3 * 3600;
    gmtime_r(&de_t, &de);
    gmtime_r(&ru_t, &ru);
    char tmp[48];
    snprintf(tmp, sizeof(tmp), "DE %02d:%02d | MSK %02d:%02d", de.tm_hour,
             de.tm_min, ru.tm_hour, ru.tm_min);
    InterruptLock lock;
    memcpy(this->text_buf_, tmp, sizeof(this->text_buf_));
    this->text_pending_ = true;
  }

  float level;
  if (s == 59) {
    level = FULL_LEVEL;  // метка минуты: провала нет
  } else {
    const int bit = (int) ((this->frame_ >> s) & 1ULL);
    const long mark_ms = bit ? 200 : 100;
    level = (ms < mark_ms) ? this->mark_level_ : FULL_LEVEL;
  }
  this->apply_level_(level);
  this->active_now_ = true;
}

int64_t Dcf77Transmitter::days_from_civil_(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097LL + static_cast<int64_t>(doe) - 719468;
}

int Dcf77Transmitter::zone_offset_(time_t utc) {
  struct tm t;
  gmtime_r(&utc, &t);
  const int y = t.tm_year + 1900;
  auto last_sunday = [&](int month) -> time_t {
    const int64_t d31 = days_from_civil_(y, month, 31);
    const int wd = (int) ((d31 + 4) % 7);
    return (d31 - wd) * 86400 + 3600;
  };
  const time_t mar = last_sunday(3);
  const time_t oct = last_sunday(10);
  return (utc >= mar && utc < oct) ? 7200 : 3600;
}

uint64_t Dcf77Transmitter::build_frame_(time_t next_minute_utc) {
  const int off = zone_offset_(next_minute_utc);
  const time_t local = next_minute_utc + off;
  struct tm t;
  gmtime_r(&local, &t);

  uint64_t bits = 0;
  auto set_bit = [&](int i, bool v) {
    if (v)
      bits |= (1ULL << i);
  };
  // BCD: единицы -> биты 1,2,4,8; десятки -> биты 10,20,40,80
  auto bcd = [&](int start, int value, int n) {
    const int units = value % 10;
    const int tens = value / 10;
    for (int i = 0; i < 4 && i < n; i++)
      set_bit(start + i, (units >> i) & 1);
    for (int i = 0; i < 4 && (4 + i) < n; i++)
      set_bit(start + 4 + i, (tens >> i) & 1);
  };
  auto parity = [&](int start, int n, int p) {
    bool s = false;
    for (int i = 0; i < n; i++)
      s ^= (bool) ((bits >> (start + i)) & 1ULL);
    set_bit(p, s);
  };

  set_bit(20, true);
  set_bit(17, off == 7200);
  set_bit(18, off == 3600);
  bcd(21, t.tm_min, 7);
  parity(21, 7, 28);
  bcd(29, t.tm_hour, 6);
  parity(29, 6, 35);
  bcd(36, t.tm_mday, 6);
  bcd(42, t.tm_wday == 0 ? 7 : t.tm_wday, 3);
  bcd(45, t.tm_mon + 1, 5);
  bcd(50, t.tm_year % 100, 8);
  parity(36, 22, 58);

  ESP_LOGD(TAG, "Frame for DE %04d-%02d-%02d %02d:%02d (wd %d, off %d)",
           t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min,
           t.tm_wday == 0 ? 7 : t.tm_wday, off);
  return bits;
}

void Dcf77Transmitter::loop() {
  bool pending = false;
  char buf[48];
  bool active = false;
  {
    InterruptLock lock;
    pending = this->text_pending_;
    if (pending) {
      memcpy(buf, this->text_buf_, sizeof(buf));
      this->text_pending_ = false;
    }
    active = this->active_now_;
  }
  if (pending && this->tx_time_ != nullptr)
    this->tx_time_->publish_state(buf);
  if (active != this->last_pub_active_ && this->tx_active_ != nullptr) {
    this->tx_active_->publish_state(active);
    this->last_pub_active_ = active;
  }
}

}  // namespace dcf77_transmitter
}  // namespace esphome