#include "dcf77_clock.h"
#include "esphome/core/log.h"
#include "esphome/components/dcf77_common/dcf77_util.h"

#include <driver/gpio.h>
#include <sys/time.h>
#include <cmath>
#include <cstdio>

namespace esphome {
namespace dcf77_clock {

static const char *const TAG = "dcf77_clock";
// чтение регистра должно быть почти одновременным с фронтом,
// иначе значение регистра и метка фронта относятся к разным секундам
static const uint32_t MAX_LATENCY_US = 60000;
// окно записи в RTC: сброс делителя фиксирует фазу, писать надо в начале секунды
static const long WRITE_WINDOW_US = 15000;

void Dcf77Clock::set_source_(const char *src) {
  if (this->source_ == src)
    return;
  this->source_ = src;
  if (this->time_source_ != nullptr)
    this->time_source_->publish_state(src);
}

bool Dcf77Clock::local_time_us_(int64_t &out_us) {
  if (!this->anchor_valid_ || this->write_pending_)
    return false;
  const uint32_t elapsed = (uint32_t) (micros() - this->anchor_us_);
  if (elapsed > 3000000UL)
    return false;
  out_us = (int64_t) this->anchor_epoch_ * 1000000LL + (int64_t) elapsed;
  return true;
}

void Dcf77Clock::restore_from_anchor_() {
  int64_t us;
  if (!this->local_time_us_(us)) {
    this->pending_restore_ = true;
    return;
  }
  struct timeval nt;
  nt.tv_sec = (time_t) (us / 1000000LL);
  nt.tv_usec = (long) (us % 1000000LL);
  settimeofday(&nt, nullptr);
  this->pending_restore_ = false;
}

void Dcf77Clock::accumulate_offset_(double residual) {
  if (!this->offset_ema_valid_) {
    this->offset_ema_ = residual;
    this->offset_ema_valid_ = true;
  } else {
    this->offset_ema_ = 0.9 * this->offset_ema_ + 0.1 * residual;
  }
  if (this->dcf_offset_avg_ != nullptr)
    this->dcf_offset_avg_->publish_state(this->offset_ema_);
}

void Dcf77Clock::measure_vs_ntp_(const struct timeval &ntp_tv) {
  int64_t local_us;
  if (!this->local_time_us_(local_us)) {
    ESP_LOGD(TAG, "NTP measurement skipped: RTC anchor not ready");
    if (this->dcf_offset_ != nullptr)
      this->dcf_offset_->publish_state(NAN);
    return;
  }
  const double ntp = (double) ntp_tv.tv_sec + (double) ntp_tv.tv_usec / 1e6;
  const double local = (double) local_us / 1e6;
  const double residual = local - ntp;

  if (this->dcf_offset_ != nullptr)
    this->dcf_offset_->publish_state(residual);

  if (std::fabs(residual) > 0.5) {
    ESP_LOGE(TAG,
             "GROSS offset %.3f s: RTC/DCF time is wrong. Not a calibration "
             "sample. Use one-shot NTP write to fix RTC.",
             residual);
    return;
  }

  if (!this->have_dcf_ || this->last_disc_from_ntp_) {
    ESP_LOGD(TAG, "Offset %.4f s recorded, time not DCF-disciplined: no calibration",
             residual);
    return;
  }

  this->accumulate_offset_(residual);
  ESP_LOGI(TAG,
           "Calibration sample: residual %.4f s, avg %.4f s, suggested correction %.0f ms",
           residual, this->offset_ema_,
           (double) this->offset_ms_ - this->offset_ema_ * 1000.0);
}

void Dcf77Clock::request_rtc_write_() {
  this->write_pending_ = true;
  this->write_warned_ = false;
  this->write_pending_ms_ = millis();
}

void Dcf77Clock::reset_calibration() {
  this->offset_ema_valid_ = false;
  this->offset_ema_ = 0.0;
  if (this->dcf_offset_avg_ != nullptr)
    this->dcf_offset_avg_->publish_state(NAN);
  ESP_LOGI(TAG, "Calibration average reset");
}

void Dcf77Clock::arm_ntp_once() {
  this->force_ntp_once_ = true;
  ESP_LOGW(TAG, "One-shot NTP -> RTC armed, will write on next NTP sync");
}

bool Dcf77Clock::read_rtc_(int &y, int &mo, int &d, int &h, int &mi, int &sec) {
  uint8_t b[7];
  if (this->read_register(0x00, b, 7) != i2c::ERROR_OK)
    return false;
  sec = bcd_(b[0] & 0x7F);
  mi = bcd_(b[1] & 0x7F);
  if (b[2] & 0x40) {
    const int t = bcd_(b[2] & 0x1F);
    if (b[2] & 0x20) {
      h = (t == 12) ? 12 : t + 12;
    } else {
      h = (t == 12) ? 0 : t;
    }
  } else {
    h = bcd_(b[2] & 0x3F);
  }
  d = bcd_(b[4] & 0x3F);
  mo = bcd_(b[5] & 0x1F);
  y = 2000 + bcd_(b[6]);
  if (sec > 59 || mi > 59 || h > 23 || d < 1 || d > 31 || mo < 1 || mo > 12 ||
      y < 2024 || y > 2099)
    return false;
  return true;
}

bool Dcf77Clock::write_rtc_(time_t utc) {
  struct tm t;
  gmtime_r(&utc, &t);
  uint8_t b[7];
  b[0] = bin2bcd_(t.tm_sec);
  b[1] = bin2bcd_(t.tm_min);
  b[2] = bin2bcd_(t.tm_hour);
  b[3] = bin2bcd_(t.tm_wday == 0 ? 7 : t.tm_wday);
  b[4] = bin2bcd_(t.tm_mday);
  b[5] = bin2bcd_(t.tm_mon + 1);
  b[6] = bin2bcd_(t.tm_year % 100);
  return this->write_register(0x00, b, 7) == i2c::ERROR_OK;
}

void IRAM_ATTR Dcf77Clock::gpio_isr(void *arg) {
  auto *self = static_cast<Dcf77Clock *>(arg);
  self->edge_us_ = micros();
  self->edge_pending_ = true;
}

void Dcf77Clock::setup() {
  uint8_t ctrl = 0x00;  // EOSC=0, INTCN=0, RS=00 -> SQW 1 Hz
  this->rtc_ok_ = (this->write_register(0x0E, &ctrl, 1) == i2c::ERROR_OK);
  if (!this->rtc_ok_)
    ESP_LOGW(TAG, "DS3231 not responding on I2C");

  if (this->sqw_pin_ != nullptr) {
    if (!this->sqw_pin_->is_internal()) {
      ESP_LOGE(TAG, "SQW pin must be an internal GPIO (no ISR support on expanders)");
      this->sqw_pin_ = nullptr;
    } else {
      auto *internal_pin = static_cast<InternalGPIOPin *>(this->sqw_pin_);
      this->sqw_pin_num_ = internal_pin->get_pin();
      this->sqw_pin_->setup();
      gpio_config_t cfg = {};
      cfg.pin_bit_mask = 1ULL << this->sqw_pin_num_;
      cfg.mode = GPIO_MODE_INPUT;
      cfg.pull_up_en = GPIO_PULLUP_ENABLE;  // SQW is open drain
      cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
      cfg.intr_type = GPIO_INTR_ANYEDGE;  // граница определяется по смене регистра
      gpio_config(&cfg);
      // если ISR-сервис уже поднят без IRAM-флага — обработчик пойдёт из flash
      esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
      if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        ESP_LOGE(TAG, "gpio_install_isr_service: %d", (int) err);
      err = gpio_isr_handler_add(static_cast<gpio_num_t>(this->sqw_pin_num_),
                                 &Dcf77Clock::gpio_isr, this);
      if (err != ESP_OK)
        ESP_LOGE(TAG, "gpio_isr_handler_add: %d", (int) err);
    }
  }

  int y, mo, d, h, mi, sec;
  if (this->rtc_ok_ && this->read_rtc_(y, mo, d, h, mi, sec)) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    if (tv.tv_sec < 1600000000) {
      struct timeval nt;
      nt.tv_sec = dcf77_common::epoch_from_civil(y, mo, d, h, mi, sec);
      nt.tv_usec = 0;
      settimeofday(&nt, nullptr);
      this->set_source_("RTC");
      ESP_LOGI(TAG, "System time restored from DS3231");
    }
  }

  ESP_LOGCONFIG(TAG, "DCF77 clock: sync every %u s", (unsigned) this->sync_interval_);
}

void Dcf77Clock::apply_dcf_epoch(time_t epoch, uint32_t mark_us) {
  const uint32_t now_ms = millis();

  uint32_t elapsed_us = 0;
  if (mark_us != 0) {
    elapsed_us = (uint32_t) (micros() - mark_us);
    if (elapsed_us > 500000UL) {
      ESP_LOGW(TAG, "Stale frame mark (%u us), compensation skipped",
               (unsigned) elapsed_us);
      elapsed_us = 0;
    }
  }
  if (this->dcf_delay_ != nullptr)
    this->dcf_delay_->publish_state((float) elapsed_us / 1000.0f);

  const int64_t total_us = (int64_t) epoch * 1000000LL + (int64_t) elapsed_us +
                           (int64_t) this->offset_ms_ * 1000LL;
  struct timeval nt;
  nt.tv_sec = (time_t) (total_us / 1000000LL);
  nt.tv_usec = (long) (total_us % 1000000LL);
  settimeofday(&nt, nullptr);

  this->request_rtc_write_();

  this->last_disc_ms_ = now_ms;
  this->last_dcf_ms_ = now_ms;
  this->have_dcf_ = true;
  this->last_disc_from_ntp_ = false;
  this->set_source_("DCF77");
}

void Dcf77Clock::on_ntp_sync() {
  const uint32_t now_ms = millis();

  struct timeval tv;
  gettimeofday(&tv, nullptr);

  const bool priority_block =
      this->dcf_priority_ms_ > 0 && this->have_dcf_ &&
      (now_ms - this->last_dcf_ms_) < this->dcf_priority_ms_;
  const bool forced = this->force_ntp_once_;
  const bool blocked = (!this->ntp_allowed_ || priority_block) && !forced;

  if (tv.tv_sec >= 1600000000)
    this->measure_vs_ntp_(tv);

  this->last_ntp_ms_ = now_ms;
  this->have_ntp_ = true;

  if (blocked) {
    this->ntp_blocked_++;
    if (this->ntp_blocked_sensor_ != nullptr)
      this->ntp_blocked_sensor_->publish_state((float) this->ntp_blocked_);
    // ОГРАНИЧЕНИЕ ПЛАТФОРМЫ: компонент sntp уже успел выставить NTP-время
    // через settimeofday до вызова on_time_sync. Здесь мы только откатываем
    // его на DCF-время по RTC-якорю; если якорь не готов — отложенный
    // restore сработает на следующем фронте SQW (до ~1 с на NTP-времени).
    this->restore_from_anchor_();
    ESP_LOGW(TAG, "NTP used as reference only (%s), RTC keeps DCF time",
             !this->ntp_allowed_ ? "switch OFF" : "DCF priority");
    return;
  }

  if (forced) {
    this->force_ntp_once_ = false;
    ESP_LOGW(TAG, "One-shot NTP -> RTC write executed");
  }

  this->request_rtc_write_();
  this->last_disc_ms_ = now_ms;
  this->last_disc_from_ntp_ = true;
  this->set_source_(forced ? "NTP once" : "NTP");
}

void Dcf77Clock::service_rtc_write_(uint32_t now_ms) {
  if (!this->write_pending_ || !this->rtc_ok_)
    return;
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < 1600000000)
    return;
  // никакого таймаута: ждать окно безопасно, писать в случайной фазе - нет
  if (tv.tv_usec >= WRITE_WINDOW_US) {
    if (!this->write_warned_ && (now_ms - this->write_pending_ms_) > 10000UL) {
      this->write_warned_ = true;
      ESP_LOGW(TAG, "RTC write waiting for second boundary (loop busy?)");
    }
    return;
  }
  if (this->write_rtc_(tv.tv_sec)) {
    this->write_phase_ms_ = (float) tv.tv_usec / 1000.0f;
    this->write_phase_valid_ = true;
    this->anchor_valid_ = false;
    this->drift_valid_ = false;
    this->last_sec_ = -1;
    ESP_LOGI(TAG, "RTC written, phase error %.1f ms", this->write_phase_ms_);
  }
  this->write_pending_ = false;
}

void Dcf77Clock::process_edge_(uint32_t edge_us) {
  const uint32_t latency_us = (uint32_t) (micros() - edge_us);

  int y, mo, d, h, mi, sec;
  if (!this->read_rtc_(y, mo, d, h, mi, sec))
    return;

  const bool boundary = (sec != this->last_sec_);
  this->last_sec_ = sec;
  // SQW 1 Гц имеет два фронта в секунду; фронт в середине секунды —
  // не граница, задержу и фазу по нему не измеряем
  if (!boundary)
    return;

  this->last_latency_us_ = latency_us;
  this->latency_valid_ = true;

  // заодно это ограничивает tv_usec ниже settimeofday: latency_us <= MAX_LATENCY_US
  if (latency_us > MAX_LATENCY_US) {
    this->skipped_++;
    this->drift_valid_ = false;
    ESP_LOGW(TAG, "SQW edge skipped: read latency %.1f ms", (float) latency_us / 1000.0f);
    return;
  }

  const time_t rtc_epoch = dcf77_common::epoch_from_civil(y, mo, d, h, mi, sec);

  if (this->anchor_valid_) {
    const int64_t predicted =
        (int64_t) this->anchor_epoch_ +
        (int64_t) ((uint32_t) (edge_us - this->anchor_us_) / 1000000UL);
    const int64_t diff = (int64_t) rtc_epoch - predicted;
    if (diff > 1 || diff < -1)
      ESP_LOGW(TAG, "RTC jumped by %lld s (power loss or write?)", (long long) diff);
  }

  this->anchor_epoch_ = rtc_epoch;
  this->anchor_us_ = edge_us;
  this->anchor_valid_ = true;
  this->last_good_edge_ms_ = millis();

  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const bool sys_valid = tv.tv_sec >= 1600000000;

  if (!sys_valid) {
    struct timeval nt;
    nt.tv_sec = rtc_epoch;
    nt.tv_usec = latency_us;
    settimeofday(&nt, nullptr);
    this->drift_valid_ = false;
    this->set_source_("RTC");
    return;
  }

  const double sys_at_edge =
      (double) tv.tv_sec + (double) tv.tv_usec / 1e6 - (double) latency_us / 1e6;
  this->last_drift_ = sys_at_edge - (double) rtc_epoch;
  this->drift_valid_ = true;

  if (this->pending_restore_ && !this->write_pending_) {
    this->restore_from_anchor_();
    return;
  }

  const double ad = std::fabs(this->last_drift_);
  const bool sys_trusted =
      this->ntp_allowed_ && this->last_disc_from_ntp_ &&
      this->last_disc_ms_ != 0 && (millis() - this->last_disc_ms_) < 7200000UL;

  if (sys_trusted && ad > 1.0) {
    this->request_rtc_write_();
    ESP_LOGW(TAG, "RTC healed from NTP system time, drift %.3f s", this->last_drift_);
    this->set_source_("RTC set");
    return;
  }

  this->boundary_count_++;
  const bool periodic = (this->boundary_count_ % this->sync_interval_) == 0;
  if (periodic || ad > 0.2) {
    struct timeval nt;
    nt.tv_sec = rtc_epoch;
    nt.tv_usec = latency_us;
    settimeofday(&nt, nullptr);
    if (this->last_disc_ms_ == 0)
      this->set_source_("RTC");
  }
}

void Dcf77Clock::publish_(uint32_t now_ms) {
  if (now_ms - this->last_pub_ms_ < 5000)
    return;
  this->last_pub_ms_ = now_ms;

  const bool anchor_fresh =
      this->anchor_valid_ && (now_ms - this->last_good_edge_ms_) < 5000UL;

  if (this->rtc_time_ != nullptr) {
    int64_t us;
    if (anchor_fresh && this->local_time_us_(us)) {
      const time_t disp = (time_t) (us / 1000000LL) + this->display_offset_h_ * 3600;
      struct tm t;
      gmtime_r(&disp, &t);
      char buf[40];
      snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d %s", t.tm_mday,
               t.tm_mon + 1, t.tm_year + 1900, t.tm_hour, t.tm_min, t.tm_sec,
               this->display_label_);
      this->rtc_time_->publish_state(buf);
    }
  }
  if (this->rtc_drift_ != nullptr) {
    if (this->drift_valid_ && anchor_fresh)
      this->rtc_drift_->publish_state(this->last_drift_);
    else
      this->rtc_drift_->publish_state(NAN);
  }
  if (this->sqw_latency_ != nullptr && this->latency_valid_ &&
      this->last_latency_us_ != this->last_pub_latency_us_) {
    this->last_pub_latency_us_ = this->last_latency_us_;
    this->sqw_latency_->publish_state((float) this->last_latency_us_ / 1000.0f);
  }
  if (this->sqw_skipped_ != nullptr && this->skipped_ != this->last_pub_skipped_) {
    this->last_pub_skipped_ = this->skipped_;
    this->sqw_skipped_->publish_state(this->skipped_);
  }
  if (this->rtc_write_phase_ != nullptr && this->write_phase_valid_ &&
      this->write_phase_ms_ != this->last_pub_write_phase_) {
    this->last_pub_write_phase_ = this->write_phase_ms_;
    this->rtc_write_phase_->publish_state(this->write_phase_ms_);
  }

  const bool dcf_active = this->have_dcf_ && (now_ms - this->last_dcf_ms_) < 300000UL;
  const bool ntp_active =
      this->ntp_allowed_ && this->last_disc_from_ntp_ && this->last_disc_ms_ != 0 &&
      (now_ms - this->last_disc_ms_) < 1800000UL;
  const char *auth = dcf_active ? "DCF77" : (ntp_active ? "NTP" : "RTC");
  if (this->time_authority_ != nullptr && this->authority_ != auth) {
    this->authority_ = auth;
    this->time_authority_->publish_state(auth);
  }
  if (this->dcf_age_ != nullptr && this->have_dcf_) {
    const uint32_t age_min = (now_ms - this->last_dcf_ms_) / 60000UL;
    if (age_min != this->last_pub_dcf_age_) {
      this->last_pub_dcf_age_ = age_min;
      this->dcf_age_->publish_state((float) age_min);
    }
  }
  if (this->ntp_age_ != nullptr && this->have_ntp_) {
    const uint32_t age_min = (now_ms - this->last_ntp_ms_) / 60000UL;
    if (age_min != this->last_pub_ntp_age_) {
      this->last_pub_ntp_age_ = age_min;
      this->ntp_age_->publish_state((float) age_min);
    }
  }

  if (this->temperature_ != nullptr && this->rtc_ok_ &&
      now_ms - this->last_temp_ms_ >= 60000) {
    this->last_temp_ms_ = now_ms;
    uint8_t tb[2];
    if (this->read_register(0x11, tb, 2) == i2c::ERROR_OK) {
      const int8_t msb = (int8_t) tb[0];
      this->temperature_->publish_state((float) msb + ((tb[1] >> 6) * 0.25f));
    }
  }
}

void Dcf77Clock::loop() {
  const uint32_t now_ms = millis();

  this->service_rtc_write_(now_ms);

  if (!this->rtc_ok_) {
    if (now_ms - this->last_retry_ms_ >= 5000) {
      this->last_retry_ms_ = now_ms;
      uint8_t ctrl = 0x00;
      this->rtc_ok_ = (this->write_register(0x0E, &ctrl, 1) == i2c::ERROR_OK);
    }
    return;
  }

  // ОДИН слот под фронт: если loop() заблокирован дольше 0.5 с, из двух
  // фронтов SQW за секунду теряется первый. Граница минуты при этом всё
  // равно будет обнаружена по смене регистра, а её ложная задержка
  // (> MAX_LATENCY_US) отбрасывается в process_edge_ как skipped.
  if (this->edge_pending_) {
    uint32_t edge;
    {
      InterruptLock lock;
      edge = this->edge_us_;
      this->edge_pending_ = false;
    }
    this->process_edge_(edge);
  }

  this->publish_(now_ms);
}

void Dcf77Clock::dump_config() {
  ESP_LOGCONFIG(TAG, "DCF77 Clock:");
  if (this->sqw_pin_ != nullptr)
    LOG_PIN("  SQW pin: ", this->sqw_pin_);
  ESP_LOGCONFIG(TAG, "  Sync interval: %u s", (unsigned) this->sync_interval_);
  ESP_LOGCONFIG(TAG, "  DCF priority: %u min",
                (unsigned) (this->dcf_priority_ms_ / 60000UL));
  ESP_LOGCONFIG(TAG, "  Path offset: %d ms", this->offset_ms_);
  ESP_LOGCONFIG(TAG, "  NTP to RTC: %s", YESNO(this->ntp_allowed_));
  ESP_LOGCONFIG(TAG, "  Display: UTC%+d (%s)", this->display_offset_h_,
                this->display_label_);
}

}  // namespace dcf77_clock
}  // namespace esphome
