#pragma once

#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/core/hal.h"
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>

namespace esphome {
namespace dcf77_clock {

class Dcf77Clock : public Component, public i2c::I2CDevice {
 public:
  void set_sqw_pin(GPIOPin *pin) { sqw_pin_ = pin; }
  void set_sync_interval(uint32_t s) { sync_interval_ = s; }
  void set_dcf_priority(uint32_t minutes) { dcf_priority_ms_ = minutes * 60000UL; }
  void set_ntp_allowed(bool allowed) { ntp_allowed_ = allowed; }
  void set_offset_ms(int ms) {
    if (ms < 0) ms = 0;
    if (ms > 200) ms = 200;
    offset_ms_ = ms;
  }
  void set_display_offset(int hours) { display_offset_h_ = hours; }
  void set_display_label(const char *label) { display_label_ = label; }
  void set_rtc_time_sensor(text_sensor::TextSensor *s) { rtc_time_ = s; }
  void set_rtc_drift_sensor(sensor::Sensor *s) { rtc_drift_ = s; }
  void set_time_source_sensor(text_sensor::TextSensor *s) { time_source_ = s; }
  void set_time_authority_sensor(text_sensor::TextSensor *s) { time_authority_ = s; }
  void set_dcf_age_sensor(sensor::Sensor *s) { dcf_age_ = s; }
  void set_ntp_age_sensor(sensor::Sensor *s) { ntp_age_ = s; }
  void set_ntp_blocked_sensor(sensor::Sensor *s) { ntp_blocked_sensor_ = s; }
  void set_dcf_offset_sensor(sensor::Sensor *s) { dcf_offset_ = s; }
  void set_dcf_offset_avg_sensor(sensor::Sensor *s) { dcf_offset_avg_ = s; }
  void set_dcf_delay_sensor(sensor::Sensor *s) { dcf_delay_ = s; }
  void set_sqw_latency_sensor(sensor::Sensor *s) { sqw_latency_ = s; }
  void set_sqw_skipped_sensor(sensor::Sensor *s) { sqw_skipped_ = s; }
  void set_rtc_write_phase_sensor(sensor::Sensor *s) { rtc_write_phase_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { temperature_ = s; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void apply_dcf_epoch(time_t epoch, uint32_t mark_us);
  void on_ntp_sync();
  void reset_calibration();
  void arm_ntp_once();

 protected:
  static void gpio_isr(void *arg);
  bool read_rtc_(int &y, int &mo, int &d, int &h, int &mi, int &sec);
  bool write_rtc_(time_t utc);
  void request_rtc_write_();
  void service_rtc_write_(uint32_t now_ms);
  void process_edge_(uint32_t edge_us);
  void publish_(uint32_t now_ms);
  void set_source_(const char *src);
  bool local_time_us_(int64_t &out_us);
  void restore_from_anchor_();
  void measure_vs_ntp_(const struct timeval &ntp_tv);
  void accumulate_offset_(double residual);
  static int bcd_(uint8_t v) { return ((v >> 4) & 0x0F) * 10 + (v & 0x0F); }
  static uint8_t bin2bcd_(int v) { return (uint8_t) (((v / 10) << 4) | (v % 10)); }

  GPIOPin *sqw_pin_{nullptr};
  // кэш номера пина для setup()/ISR
  int sqw_pin_num_{-1};
  uint32_t sync_interval_{60};
  uint32_t dcf_priority_ms_{0};
  int offset_ms_{0};
  bool ntp_allowed_{false};
  bool force_ntp_once_{false};
  int display_offset_h_{3};
  const char *display_label_{"MSK"};

  text_sensor::TextSensor *rtc_time_{nullptr};
  sensor::Sensor *rtc_drift_{nullptr};
  text_sensor::TextSensor *time_source_{nullptr};
  text_sensor::TextSensor *time_authority_{nullptr};
  sensor::Sensor *dcf_age_{nullptr};
  sensor::Sensor *ntp_age_{nullptr};
  sensor::Sensor *ntp_blocked_sensor_{nullptr};
  sensor::Sensor *dcf_offset_{nullptr};
  sensor::Sensor *dcf_offset_avg_{nullptr};
  sensor::Sensor *dcf_delay_{nullptr};
  sensor::Sensor *sqw_latency_{nullptr};
  sensor::Sensor *sqw_skipped_{nullptr};
  sensor::Sensor *rtc_write_phase_{nullptr};
  sensor::Sensor *temperature_{nullptr};

  volatile uint32_t edge_us_{0};
  volatile bool edge_pending_{false};

  bool rtc_ok_{false};
  int last_sec_{-1};
  uint32_t boundary_count_{0};
  uint32_t skipped_{0};
  uint32_t last_latency_us_{0};
  bool latency_valid_{false};
  float write_phase_ms_{0.0f};
  bool write_phase_valid_{false};

  bool anchor_valid_{false};
  time_t anchor_epoch_{0};
  uint32_t anchor_us_{0};
  bool drift_valid_{false};
  double last_drift_{0.0};
  uint32_t last_good_edge_ms_{0};

  uint32_t last_pub_ms_{0};
  uint32_t last_temp_ms_{0};
  uint32_t last_retry_ms_{0};
  uint32_t last_disc_ms_{0};
  uint32_t last_dcf_ms_{0};
  uint32_t last_ntp_ms_{0};
  uint32_t ntp_blocked_{0};
  bool have_dcf_{false};
  bool have_ntp_{false};
  bool last_disc_from_ntp_{false};
  bool write_pending_{false};
  bool write_warned_{false};
  bool pending_restore_{false};
  uint32_t write_pending_ms_{0};
  bool offset_ema_valid_{false};
  double offset_ema_{0.0};
  std::string source_{};
  std::string authority_{};

  // последние опубликованные значения (не дублируем в HA без изменения)
  uint32_t last_pub_latency_us_{UINT32_MAX};
  uint32_t last_pub_skipped_{UINT32_MAX};
  uint32_t last_pub_dcf_age_{UINT32_MAX};
  uint32_t last_pub_ntp_age_{UINT32_MAX};
  float last_pub_write_phase_{NAN};
};

}  // namespace dcf77_clock
}  // namespace esphome
