#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "esphome/components/climate/climate.h"
#include "esphome/components/remote_base/remote_base.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"

namespace esphome {
namespace mhi_zgs {

/// Универсальный ИК-драйвер Mitsubishi Heavy ZG-S (88-битный кадр, 11 байт).
/// Не зависит от MQTT, JSON, globals, дисплея или конкретных топиков.
class MHIZGSClimate final : public climate::Climate,
                            public Component,
                            public remote_base::RemoteReceiverListener {
 public:
  // ---- Протокол (публичные константы доступны из board-лямбд) ----
  static constexpr size_t kFrameSize = 11;
  static constexpr uint8_t kPrefix0 = 0x52U;
  static constexpr uint8_t kPrefix1 = 0xAEU;
  static constexpr uint8_t kPrefix2 = 0xC3U;
  static constexpr uint8_t kPrefix3 = 0x26U;
  static constexpr uint8_t kPrefix3Complement = 0xD9U;

  static constexpr uint8_t kModeHeat = 0x03U;
  static constexpr uint8_t kModeFan = 0x04U;
  static constexpr uint8_t kModeDry = 0x05U;
  static constexpr uint8_t kModeCool = 0x06U;
  static constexpr uint8_t kModeAuto = 0x07U;
  static constexpr uint8_t kPowerOffMask = 0x08U;

  static constexpr uint8_t kFanAuto = 0x00U;
  static constexpr uint8_t kFanLow = 0x02U;
  static constexpr uint8_t kFanMedium = 0x03U;
  static constexpr uint8_t kFanHigh = 0x04U;
  static constexpr uint8_t kFanHiPower = 0x06U;
  static constexpr uint8_t kFanEconomy = 0x07U;

  static constexpr uint8_t kVertOff = 0x00U;
  static constexpr uint8_t kVertSwing = 0x02U;
  static constexpr uint8_t kVertPos1 = 0x03U;
  static constexpr uint8_t kVertPos2 = 0x04U;
  static constexpr uint8_t kVertPos3 = 0x05U;
  static constexpr uint8_t kVertPos4 = 0x06U;
  static constexpr uint8_t kVertPos5 = 0x07U;

  static constexpr uint8_t kHorOff = 0x00U;
  static constexpr uint8_t kHorSwing = 0x02U;
  static constexpr uint8_t kHorBothLeft = 0x04U;
  static constexpr uint8_t kHorLeftCenter = 0x05U;
  static constexpr uint8_t kHorBothCenter = 0x06U;
  static constexpr uint8_t kHorCenterRight = 0x07U;
  static constexpr uint8_t kHorBothRight = 0x08U;
  static constexpr uint8_t kHorOutwards = 0x09U;
  static constexpr uint8_t kHorInwards = 0x0AU;
  static constexpr uint8_t kHor3dAuto = 0x0BU;

  static constexpr uint8_t kAirAllergenMask = 0x10U;
  static constexpr uint8_t kCleanMask = 0x20U;
  static constexpr uint8_t kAirVertLowMask = 0x02U;
  static constexpr uint8_t kAirHorLowMask = 0x0CU;
  static constexpr uint8_t kAirHorHighMask = 0xC0U;
  static constexpr uint8_t kFanFieldMask = 0xE0U;
  static constexpr uint8_t kVertHighMask = 0x18U;

  // Байт 8 (fan_reg), биты 0..2 — ПЕРЕЧИСЛЕНИЕ режима таймера/сна, не набор флагов.
  // Подтверждено на SRK20ZG-S / SRC20ZG-S, пульт RKX502A001C.
  // Запрещённые комбинации {SLEEP,OFF} и {ON,OFF,SLEEP} в enum невыразимы.
  // Длительность таймера в кадр не входит — отсчёт ведёт пульт.
  static constexpr uint8_t kTimerModeMask = 0x07U;
  static constexpr uint8_t kTimerNone = 0x00U;     // нет таймера
  static constexpr uint8_t kTimerSleep = 0x01U;    // SLEEP
  static constexpr uint8_t kTimerOn = 0x02U;       // ON
  static constexpr uint8_t kTimerOnSleep = 0x03U;  // ON + SLEEP
  static constexpr uint8_t kTimerOnOff = 0x04U;    // ON + OFF
  static constexpr uint8_t kTimerOff = 0x05U;      // OFF
  // 6 и 7 пультом не порождаются: на приёме сохраняются как есть
  // (timer_mode_to_str вернёт "UNKNOWN"), на передаче отклоняются.

  static constexpr uint8_t kMinTemperatureC = 18U;
  static constexpr uint8_t kMaxTemperatureC = 30U;
  static constexpr int8_t kMinAutoOffset = -6;
  static constexpr int8_t kMaxAutoOffset = 6;

  // ---- Тайминги ИК (мкс) ----
  static constexpr uint32_t kCarrierFrequencyHz = 38000U;
  static constexpr uint32_t kHeaderMarkUs = 3200U;
  static constexpr uint32_t kHeaderSpaceUs = 1600U;
  static constexpr uint32_t kBitMarkUs = 400U;
  static constexpr uint32_t kBitZeroSpaceUs = 400U;
  static constexpr uint32_t kBitOneSpaceUs = 1200U;
  static constexpr int32_t kHeaderMarkMinUs = 2400;
  static constexpr int32_t kHeaderMarkMaxUs = 4000;
  static constexpr int32_t kHeaderSpaceMinUs = 1100;
  static constexpr int32_t kHeaderSpaceMaxUs = 2100;
  static constexpr int32_t kBitMarkMinUs = 150;
  static constexpr int32_t kBitMarkMaxUs = 900;
  static constexpr int32_t kBitSpaceMinUs = 200;
  static constexpr int32_t kBitSpaceMaxUs = 1800;
  static constexpr int32_t kBitOneThresholdUs = 1100;
  static constexpr size_t kRawPairsPerFrame = 88U;
  static constexpr size_t kRawItemsPerFrame = kRawPairsPerFrame * 2U;
  static constexpr uint32_t kDuplicateWindowMs = 400U;

  /// Атомарная команда состояния. Передаётся/принимается целиком, без промежуточных кадров.
  struct Command {
    bool power_on;
    uint8_t mode_code;
    uint8_t temperature_c;
    uint8_t fan_code;
    uint8_t vert_code;
    uint8_t hor_code;
    int8_t auto_offset;
    bool clean;
    bool allergen;
    uint8_t timer_mode;
  };

  // ---- Регистрация внешних связей (только remote_base) ----
  void set_transmitter(remote_base::RemoteTransmitterBase *tx) { this->transmitter_ = tx; }
  void set_receiver(remote_base::RemoteReceiverBase *rx) { this->receiver_ = rx; }

  // ---- Component ----
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // ---- RemoteReceiverListener (вызывается в контексте loop, не ISR) ----
  bool on_receive(remote_base::RemoteReceiveData data) override;

  // ---- climate ----
  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;

  // ---- Публичный API для внешней (board) логики ----
  Command get_command() const;
  bool send_command(const Command &cmd);
  bool set_current_temperature(float celsius);

  bool get_power_on() const { return this->power_on_; }
  bool get_state_known() const { return this->state_known_; }
  uint8_t get_mode_code() const { return this->mode_code_; }
  uint8_t get_fan_code() const { return this->fan_code_; }
  uint8_t get_vert_code() const { return this->vert_code_; }
  uint8_t get_hor_code() const { return this->hor_code_; }
  int8_t get_auto_offset() const { return this->auto_offset_; }
  bool get_clean() const { return this->clean_; }
  bool get_allergen() const { return this->allergen_; }
  uint8_t get_timer_mode() const { return this->timer_mode_; }
  const uint8_t *get_last_frame() const { return this->last_frame_; }
  bool get_last_frame_valid() const { return this->last_frame_valid_; }

  // ---- Строковые помощники (zero-alloc, const char*) ----
  static const char *mode_code_to_str(uint8_t code);
  static const char *fan_code_to_str(uint8_t code);
  static const char *vert_code_to_str(uint8_t code);
  static const char *hor_code_to_str(uint8_t code);
  static const char *timer_mode_to_str(uint8_t mode);
  static bool mode_from_string(const char *s, uint8_t &code);
  static bool fan_from_string(const char *s, uint8_t &code);
  static bool vert_from_string(const char *s, uint8_t &code);
  static bool hor_from_string(const char *s, uint8_t &code);
  static bool timer_mode_from_string(const char *s, uint8_t &mode);

  // ---- Триггер "принята команда с пульта" ----
  void add_on_remote_state_callback(std::function<void()> &&callback) {
    this->remote_state_callback_.add(std::move(callback));
  }

 private:
  static bool is_valid_mode_(uint8_t c);
  static bool is_valid_fan_(uint8_t c);
  static bool is_valid_vert_(uint8_t c);
  static bool is_valid_hor_(uint8_t c);
  static bool is_normal_fan_(uint8_t c);
  static uint8_t clamp_temp_(uint8_t t);
  static bool is_complement_(uint8_t a, uint8_t b) { return (a ^ b) == 0xFFU; }
  static uint8_t climate_mode_to_code_(climate::ClimateMode mode);
  static uint8_t climate_fan_to_code_(climate::ClimateFanMode fan);

  bool decode_fields_(const uint8_t *bytes, Command &out);
  void encode_frame_(const Command &cmd, uint8_t *out);
  bool transmit_frame_(const uint8_t *frame);
  void apply_state_(const Command &cmd, bool from_remote);
  void sync_climate_fields_(const Command &cmd);

  remote_base::RemoteTransmitterBase *transmitter_{nullptr};
  remote_base::RemoteReceiverBase *receiver_{nullptr};

  bool power_on_{false};
  bool state_known_{false};
  uint8_t mode_code_{kModeCool};
  uint8_t fan_code_{kFanAuto};
  uint8_t last_normal_fan_code_{kFanAuto};
  uint8_t vert_code_{kVertSwing};
  uint8_t hor_code_{kHorSwing};
  int8_t auto_offset_{0};
  bool clean_{false};
  bool allergen_{false};
  uint8_t timer_mode_{kTimerNone};

  uint8_t last_frame_[kFrameSize]{};
  bool last_frame_valid_{false};
  uint8_t prev_rx_frame_[kFrameSize]{};
  uint32_t prev_rx_ms_{0};
  bool prev_rx_valid_{false};

  CallbackManager<void()> remote_state_callback_;
};

}  // namespace mhi_zgs
}  // namespace esphome