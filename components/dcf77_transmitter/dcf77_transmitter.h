#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include <esp_timer.h>
#include <ctime>

namespace esphome {
namespace dcf77_transmitter {

class Dcf77Transmitter : public Component {
 public:
  void set_carrier(output::FloatOutput *carrier) { carrier_ = carrier; }
  void set_mark_level(float level) { mark_level_ = level; }
  void set_display_offset(int hours) { display_offset_h_ = hours; }
  void set_display_label(const char *label) { display_label_ = label; }
  void set_tx_active_sensor(binary_sensor::BinarySensor *s) { tx_active_ = s; }
  void set_tx_time_sensor(text_sensor::TextSensor *s) { tx_time_ = s; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  void set_enabled(bool e) { enabled_ = e; }
  bool is_enabled() const { return enabled_; }

 protected:
  static void timer_cb(void *arg);
  void tick_();
  void apply_level_(float level);
  uint64_t build_frame_(time_t next_minute_utc);
  static int zone_offset_(time_t utc);

  output::FloatOutput *carrier_{nullptr};
  float mark_level_{0.0479f};
  int display_offset_h_{3};
  const char *display_label_{"MSK"};
  binary_sensor::BinarySensor *tx_active_{nullptr};
  text_sensor::TextSensor *tx_time_{nullptr};
  esp_timer_handle_t timer_{nullptr};

  volatile bool enabled_{true};
  volatile bool active_now_{false};
  volatile bool text_pending_{false};
  char text_buf_[48];

  float last_level_{-1.0f};
  uint64_t frame_{0};
  time_t frame_key_{0};
  bool last_pub_active_{false};
};

}  // namespace dcf77_transmitter
}  // namespace esphome
