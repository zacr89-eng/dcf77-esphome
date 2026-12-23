#pragma once

#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/core/hal.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include <ctime>

namespace esphome {
namespace dcf77_decoder {

class Dcf77Decoder : public Component {
 public:
  void set_pin(GPIOPin *pin) { pin_ = pin; }
  void set_display_offset(int hours) { display_offset_h_ = hours; }
  void set_display_label(const char *label) { display_label_ = label; }
  void set_frame_valid_sensor(binary_sensor::BinarySensor *s) { frame_valid_ = s; }
  void set_valid_frames_sensor(sensor::Sensor *s) { valid_frames_ = s; }
  void set_invalid_frames_sensor(sensor::Sensor *s) { invalid_frames_ = s; }
  void set_time_text_sensor(text_sensor::TextSensor *s) { time_text_ = s; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  bool has_fix() const { return has_fix_; }
  time_t utc_epoch() const { return utc_epoch_; }
  // метка времени (micros) метки минуты последнего валидного кадра
  uint32_t frame_mark_us() const { return frame_mark_us_; }

 protected:
  static void gpio_isr(void *arg);
  void handle_edge_();
  bool validate_frame_(uint64_t bits, int &year, int &month, int &day, int &hour,
                       int &minute, int &zone_offset);

  GPIOPin *pin_{nullptr};
  // кэш номера пина/инверсии: в ISR не трогаем виртуальные методы GPIOPin
  int pin_num_{-1};
  bool inverted_{false};
  int display_offset_h_{3};
  const char *display_label_{"MSK"};
  binary_sensor::BinarySensor *frame_valid_{nullptr};
  sensor::Sensor *valid_frames_{nullptr};
  sensor::Sensor *invalid_frames_{nullptr};
  text_sensor::TextSensor *time_text_{nullptr};

  // состояние, трогаемое только из прерывания
  volatile uint32_t last_edge_us_{0};
  volatile uint8_t bit_count_{0};
  volatile uint64_t bits_{0};
  volatile bool frame_bad_{false};
  volatile bool frame_ready_{false};
  volatile uint64_t ready_bits_{0};
  volatile uint32_t ready_mark_us_{0};
  volatile uint32_t pending_invalid_{0};

  // состояние loop()
  bool has_fix_{false};
  time_t utc_epoch_{0};
  uint32_t frame_mark_us_{0};
  uint32_t valid_count_{0};
  uint32_t invalid_count_{0};
  uint32_t last_pub_valid_{0};
  uint32_t last_pub_invalid_{0};
  uint32_t last_valid_ms_{0};
};

}  // namespace dcf77_decoder
}  // namespace esphome
