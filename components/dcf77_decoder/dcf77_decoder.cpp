#include "dcf77_decoder.h"
#include "esphome/core/log.h"
#include "esphome/components/dcf77_common/dcf77_util.h"

#include <driver/gpio.h>

#include <cstdio>
#include <ctime>

namespace esphome {
namespace dcf77_decoder {

static const char *const TAG = "dcf77_decoder";
static const uint8_t BCD_WEIGHTS[8] = {1, 2, 4, 8, 10, 20, 40, 80};

void Dcf77Decoder::setup() {
  if (this->pin_ == nullptr) {
    ESP_LOGE(TAG, "Pin not configured");
    this->mark_failed();
    return;
  }
  if (!this->pin_->is_internal()) {
    ESP_LOGE(TAG, "Pin must be an internal GPIO (expander pins have no ISR support)");
    this->mark_failed();
    return;
  }
  // кэш для ISR: виртуальные методы GPIOPin из прерывания не зовём
  auto *internal_pin = static_cast<InternalGPIOPin *>(this->pin_);
  this->pin_num_ = internal_pin->get_pin();
  this->inverted_ = internal_pin->is_inverted();
  this->pin_->setup();

  const gpio_num_t gpio = static_cast<gpio_num_t>(this->pin_num_);
  gpio_config_t cfg = {};
  cfg.pin_bit_mask = 1ULL << this->pin_num_;
  cfg.mode = GPIO_MODE_INPUT;
  // выход приёмника push-pull, подтяжки не нужны
  cfg.pull_up_en = GPIO_PULLUP_DISABLE;
  cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
  cfg.intr_type = GPIO_INTR_ANYEDGE;
  gpio_config(&cfg);

  // Если ISR-сервис уже поднят другим компонентом без IRAM-флага,
  // получим ESP_ERR_INVALID_STATE и обработчик будет исполняться из flash.
  esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    ESP_LOGE(TAG, "gpio_install_isr_service failed: %d", (int) err);
  }
  err = gpio_isr_handler_add(gpio, &Dcf77Decoder::gpio_isr, this);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "gpio_isr_handler_add failed: %d", (int) err);
  }

  this->last_edge_us_ = micros();
  if (this->frame_valid_ != nullptr)
    this->frame_valid_->publish_state(false);
}

void IRAM_ATTR Dcf77Decoder::gpio_isr(void *arg) {
  static_cast<Dcf77Decoder *>(arg)->handle_edge_();
}

void IRAM_ATTR Dcf77Decoder::handle_edge_() {
  const uint32_t now = micros();
  const uint32_t dur = now - this->last_edge_us_;
  this->last_edge_us_ = now;
  const bool raw = gpio_get_level(static_cast<gpio_num_t>(this->pin_num_)) != 0;
  const bool level = raw ^ this->inverted_;

  if (level) {
    // фронт вверх: закончилась пауза
    if (dur > 1400000) {
      // метка минуты (пауза ~1.8-1.9 с, на 59-й секунде провала нет)
      if (this->bit_count_ == 59 && !this->frame_bad_) {
        this->ready_bits_ = this->bits_;
        this->ready_mark_us_ = now;  // точный момент границы минуты
        this->frame_ready_ = true;
      } else if (this->bit_count_ > 0) {
        this->pending_invalid_++;
      }
      this->bits_ = 0;
      this->bit_count_ = 0;
      this->frame_bad_ = false;
    } else if (dur < 600000 || dur > 1200000) {
      this->frame_bad_ = true;
    }
  } else {
    // фронт вниз: закончился импульс = значение бита
    if (dur >= 60000 && dur <= 140000) {
      // бит 0
    } else if (dur >= 160000 && dur <= 240000) {
      if (this->bit_count_ < 59)
        this->bits_ |= (1ULL << this->bit_count_);
    } else {
      this->frame_bad_ = true;
    }
    if (this->bit_count_ < 59)
      this->bit_count_++;
    else
      this->frame_bad_ = true;
  }
}

bool Dcf77Decoder::validate_frame_(uint64_t bits, int &year, int &month, int &day,
                                   int &hour, int &minute, int &zone_offset) {
  auto bit = [&](int i) -> bool { return (bits >> i) & 1ULL; };
  if (bit(0)) return false;
  if (!bit(20)) return false;
  const bool cest = bit(17), cet = bit(18);
  if (cest == cet) return false;
  zone_offset = cest ? 7200 : 3600;

  auto bcd = [&](int start, int n) -> int {
    int v = 0;
    for (int i = 0; i < n; i++)
      if (bit(start + i)) v += BCD_WEIGHTS[i];
    return v;
  };
  auto parity = [&](int start, int n, int p) -> bool {
    bool s = false;
    for (int i = 0; i < n; i++) s ^= bit(start + i);
    return s == bit(p);
  };

  minute = bcd(21, 7);
  if (minute > 59 || !parity(21, 7, 28)) return false;
  hour = bcd(29, 6);
  if (hour > 23 || !parity(29, 6, 35)) return false;
  day = bcd(36, 6);
  const int wday = bcd(42, 3);
  month = bcd(45, 5);
  const int yr = bcd(50, 8);
  if (day < 1 || day > 31 || wday < 1 || wday > 7 || month < 1 || month > 12)
    return false;
  if (!parity(36, 22, 58)) return false;
  year = 2000 + yr;
  return true;
}

void Dcf77Decoder::loop() {
  uint64_t bits = 0;
  uint32_t mark_us = 0;
  bool have_frame = false;
  uint32_t invalid_pending = 0;
  {
    InterruptLock lock;
    if (this->frame_ready_) {
      bits = this->ready_bits_;
      mark_us = this->ready_mark_us_;
      have_frame = true;
      this->frame_ready_ = false;
    }
    invalid_pending = this->pending_invalid_;
    this->pending_invalid_ = 0;
    // тишина > 3 с: сброс незавершённого кадра
    if (this->bit_count_ > 0 && (micros() - this->last_edge_us_) > 3000000) {
      this->bits_ = 0;
      this->bit_count_ = 0;
      this->frame_bad_ = false;
    }
  }

  this->invalid_count_ += invalid_pending;

  if (have_frame) {
    int y, mo, d, h, mi, off;
    if (this->validate_frame_(bits, y, mo, d, h, mi, off)) {
      const int64_t days = dcf77_common::days_from_civil(y, mo, d);
      const time_t local = days * 86400 + h * 3600 + mi * 60;
      this->utc_epoch_ = local - off;
      // ВАЖНО: метка должна быть готова до публикации счётчика,
      // потому что on_value читает её синхронно
      this->frame_mark_us_ = mark_us;
      this->has_fix_ = true;
      this->valid_count_++;
      this->last_valid_ms_ = millis();
      if (this->frame_valid_ != nullptr)
        this->frame_valid_->publish_state(true);
      if (this->time_text_ != nullptr) {
        const time_t disp = this->utc_epoch_ + this->display_offset_h_ * 3600;
        struct tm t;
        gmtime_r(&disp, &t);
        char buf[40];
        snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d %s", t.tm_mday,
                 t.tm_mon + 1, t.tm_year + 1900, t.tm_hour, t.tm_min,
                 this->display_label_);
        this->time_text_->publish_state(buf);
      }
      const uint32_t age_us = (uint32_t) (micros() - mark_us);
      ESP_LOGD(TAG, "Valid frame: %04d-%02d-%02d %02d:%02d (offset %d s, age %.1f ms)",
               y, mo, d, h, mi, off, (float) age_us / 1000.0f);
    } else {
      this->invalid_count_++;
      ESP_LOGW(TAG, "Frame failed validation");
    }
  }

  // нет валидных кадров > 3 минут: гасим locked
  if (this->frame_valid_ != nullptr && this->has_fix_ &&
      (millis() - this->last_valid_ms_) > 180000UL) {
    this->frame_valid_->publish_state(false);
  }

  if (this->valid_frames_ != nullptr && this->valid_count_ != this->last_pub_valid_) {
    this->valid_frames_->publish_state(this->valid_count_);
    this->last_pub_valid_ = this->valid_count_;
  }
  if (this->invalid_frames_ != nullptr &&
      this->invalid_count_ != this->last_pub_invalid_) {
    this->invalid_frames_->publish_state(this->invalid_count_);
    this->last_pub_invalid_ = this->invalid_count_;
  }
}

void Dcf77Decoder::dump_config() {
  ESP_LOGCONFIG(TAG, "DCF77 Decoder:");
  LOG_PIN("  Pin: ", this->pin_);
  ESP_LOGCONFIG(TAG, "  Display: UTC%+d (%s)", this->display_offset_h_,
                this->display_label_);
}

}  // namespace dcf77_decoder
}  // namespace esphome
