#include "mhi_zgs.h"

#include <cmath>
#include <cstring>

#include "esphome/core/log.h"

namespace esphome {
namespace mhi_zgs {

static const char *const TAG = "mhi_zgs.climate";

namespace {

struct CodeStr {
  uint8_t code;
  const char *str;
};

static constexpr CodeStr kModeMap[] = {
    {MHIZGSClimate::kModeCool, "cool"},
    {MHIZGSClimate::kModeHeat, "heat"},
    {MHIZGSClimate::kModeDry, "dry"},
    {MHIZGSClimate::kModeFan, "fan_only"},
    {MHIZGSClimate::kModeAuto, "auto"},
};

static constexpr CodeStr kFanMap[] = {
    {MHIZGSClimate::kFanAuto, "auto"},
    {MHIZGSClimate::kFanLow, "low"},
    {MHIZGSClimate::kFanMedium, "medium"},
    {MHIZGSClimate::kFanHigh, "high"},
    {MHIZGSClimate::kFanHiPower, "turbo"},
    {MHIZGSClimate::kFanEconomy, "eco"},
};

static constexpr CodeStr kVertMap[] = {
    {MHIZGSClimate::kVertOff, "OFF"},
    {MHIZGSClimate::kVertSwing, "SWING"},
    {MHIZGSClimate::kVertPos1, "HORIZ"},
    {MHIZGSClimate::kVertPos2, "75"},
    {MHIZGSClimate::kVertPos3, "50"},
    {MHIZGSClimate::kVertPos4, "25"},
    {MHIZGSClimate::kVertPos5, "VERT"},
};

static constexpr CodeStr kHorMap[] = {
    {MHIZGSClimate::kHorOff, "OFF"},
    {MHIZGSClimate::kHorSwing, "SWING"},
    {MHIZGSClimate::kHorBothLeft, "BOTH_LEFT"},
    {MHIZGSClimate::kHorLeftCenter, "LEFT_CENTER"},
    {MHIZGSClimate::kHorBothCenter, "BOTH_CENTER"},
    {MHIZGSClimate::kHorCenterRight, "CENTER_RIGHT"},
    {MHIZGSClimate::kHorBothRight, "BOTH_RIGHT"},
    {MHIZGSClimate::kHorOutwards, "OUTWARDS"},
    {MHIZGSClimate::kHorInwards, "INWARDS"},
    {MHIZGSClimate::kHor3dAuto, "3D_AUTO"},
};

static constexpr CodeStr kTimerMap[] = {
    {MHIZGSClimate::kTimerNone, "NONE"},
    {MHIZGSClimate::kTimerSleep, "SLEEP"},
    {MHIZGSClimate::kTimerOn, "ON"},
    {MHIZGSClimate::kTimerOnSleep, "ON_SLEEP"},
    {MHIZGSClimate::kTimerOnOff, "ON_OFF"},
    {MHIZGSClimate::kTimerOff, "OFF"},
};

template <size_t N>
const char *lookup_str(const CodeStr (&map)[N], uint8_t code, const char *fallback) {
  for (size_t i = 0; i < N; ++i) {
    if (map[i].code == code)
      return map[i].str;
  }
  return fallback;
}

template <size_t N>
bool lookup_code(const CodeStr (&map)[N], const char *s, uint8_t &out) {
  if (s == nullptr)
    return false;
  for (size_t i = 0; i < N; ++i) {
    if (strcmp(map[i].str, s) == 0) {
      out = map[i].code;
      return true;
    }
  }
  return false;
}

template <size_t N>
bool has_code(const CodeStr (&map)[N], uint8_t code) {
  for (size_t i = 0; i < N; ++i) {
    if (map[i].code == code)
      return true;
  }
  return false;
}

}  // namespace

// ---------------- Component ----------------

void MHIZGSClimate::setup() {
  this->mode = climate::CLIMATE_MODE_OFF;
  this->target_temperature = static_cast<float>(kMinTemperatureC);
  this->fan_mode = climate::CLIMATE_FAN_AUTO;
  this->preset = climate::CLIMATE_PRESET_NONE;
  this->swing_mode = climate::CLIMATE_SWING_OFF;
  this->publish_state();
}

void MHIZGSClimate::dump_config() {
  ESP_LOGCONFIG(TAG, "Mitsubishi Heavy MHI-88 universal driver");
  ESP_LOGCONFIG(TAG, "  Transmitter: %s", this->transmitter_ == nullptr ? "NOT CONFIGURED" : "CONFIGURED");
  ESP_LOGCONFIG(TAG, "  Receiver:    %s", this->receiver_ == nullptr ? "NOT CONFIGURED" : "CONFIGURED");
}

climate::ClimateTraits MHIZGSClimate::traits() {
  climate::ClimateTraits traits;
  traits.set_visual_min_temperature(static_cast<float>(kMinTemperatureC));
  traits.set_visual_max_temperature(static_cast<float>(kMaxTemperatureC));
  traits.set_visual_target_temperature_step(1.0f);
  traits.set_visual_current_temperature_step(0.1f);
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE);
  traits.add_supported_mode(climate::CLIMATE_MODE_OFF);
  traits.add_supported_mode(climate::CLIMATE_MODE_COOL);
  traits.add_supported_mode(climate::CLIMATE_MODE_HEAT);
  traits.add_supported_mode(climate::CLIMATE_MODE_DRY);
  traits.add_supported_mode(climate::CLIMATE_MODE_FAN_ONLY);
  traits.add_supported_mode(climate::CLIMATE_MODE_AUTO);
  traits.add_supported_fan_mode(climate::CLIMATE_FAN_AUTO);
  traits.add_supported_fan_mode(climate::CLIMATE_FAN_LOW);
  traits.add_supported_fan_mode(climate::CLIMATE_FAN_MEDIUM);
  traits.add_supported_fan_mode(climate::CLIMATE_FAN_HIGH);
  traits.add_supported_preset(climate::CLIMATE_PRESET_NONE);
  traits.add_supported_preset(climate::CLIMATE_PRESET_ECO);
  traits.add_supported_preset(climate::CLIMATE_PRESET_BOOST);
  traits.add_supported_swing_mode(climate::CLIMATE_SWING_OFF);
  traits.add_supported_swing_mode(climate::CLIMATE_SWING_VERTICAL);
  traits.add_supported_swing_mode(climate::CLIMATE_SWING_HORIZONTAL);
  traits.add_supported_swing_mode(climate::CLIMATE_SWING_BOTH);
  return traits;
}

// ---------------- Валидаторы и конвертеры ----------------

bool MHIZGSClimate::is_valid_mode_(uint8_t c) { return has_code(kModeMap, c); }
bool MHIZGSClimate::is_valid_fan_(uint8_t c) { return has_code(kFanMap, c); }
bool MHIZGSClimate::is_valid_vert_(uint8_t c) { return has_code(kVertMap, c); }
bool MHIZGSClimate::is_valid_hor_(uint8_t c) { return has_code(kHorMap, c); }
bool MHIZGSClimate::is_normal_fan_(uint8_t c) {
  return c == kFanAuto || c == kFanLow || c == kFanMedium || c == kFanHigh;
}
uint8_t MHIZGSClimate::clamp_temp_(uint8_t t) {
  return t < kMinTemperatureC ? kMinTemperatureC : (t > kMaxTemperatureC ? kMaxTemperatureC : t);
}

uint8_t MHIZGSClimate::climate_mode_to_code_(climate::ClimateMode mode) {
  switch (mode) {
    case climate::CLIMATE_MODE_COOL: return kModeCool;
    case climate::CLIMATE_MODE_HEAT: return kModeHeat;
    case climate::CLIMATE_MODE_DRY: return kModeDry;
    case climate::CLIMATE_MODE_FAN_ONLY: return kModeFan;
    case climate::CLIMATE_MODE_AUTO: return kModeAuto;
    default: return kModeCool;
  }
}
uint8_t MHIZGSClimate::climate_fan_to_code_(climate::ClimateFanMode fan) {
  switch (fan) {
    case climate::CLIMATE_FAN_LOW: return kFanLow;
    case climate::CLIMATE_FAN_MEDIUM: return kFanMedium;
    case climate::CLIMATE_FAN_HIGH: return kFanHigh;
    default: return kFanAuto;
  }
}

const char *MHIZGSClimate::mode_code_to_str(uint8_t code) { return lookup_str(kModeMap, code, "off"); }
const char *MHIZGSClimate::fan_code_to_str(uint8_t code) { return lookup_str(kFanMap, code, "auto"); }
const char *MHIZGSClimate::vert_code_to_str(uint8_t code) { return lookup_str(kVertMap, code, "SWING"); }
const char *MHIZGSClimate::hor_code_to_str(uint8_t code) { return lookup_str(kHorMap, code, "SWING"); }
const char *MHIZGSClimate::timer_mode_to_str(uint8_t mode) { return lookup_str(kTimerMap, mode, "UNKNOWN"); }

bool MHIZGSClimate::mode_from_string(const char *s, uint8_t &code) { return lookup_code(kModeMap, s, code); }
bool MHIZGSClimate::fan_from_string(const char *s, uint8_t &code) {
  if (s != nullptr) {
    if (strcmp(s, "med") == 0) { code = kFanMedium; return true; }
    if (strcmp(s, "hi") == 0) { code = kFanHigh; return true; }
  }
  return lookup_code(kFanMap, s, code);
}
bool MHIZGSClimate::vert_from_string(const char *s, uint8_t &code) { return lookup_code(kVertMap, s, code); }
bool MHIZGSClimate::hor_from_string(const char *s, uint8_t &code) { return lookup_code(kHorMap, s, code); }
bool MHIZGSClimate::timer_mode_from_string(const char *s, uint8_t &mode) { return lookup_code(kTimerMap, s, mode); }
// ---------------- Дедупликация (кольцо из 2 кадров) ----------------

bool MHIZGSClimate::is_duplicate_frame_(const uint8_t *bytes, uint32_t now) const {
  for (size_t i = 0; i < kRecentHistorySize; ++i) {
    if (this->recent_frames_[i].valid && (now - this->recent_frames_[i].ms) < kDuplicateWindowMs &&
        std::memcmp(this->recent_frames_[i].bytes, bytes, kFrameSize) == 0) {
      return true;
    }
  }
  return false;
}

void MHIZGSClimate::record_recent_frame_(const uint8_t *bytes, uint32_t now) {
  std::memcpy(this->recent_frames_[this->recent_idx_].bytes, bytes, kFrameSize);
  this->recent_frames_[this->recent_idx_].ms = now;
  this->recent_frames_[this->recent_idx_].valid = true;
  this->recent_idx_ = static_cast<uint8_t>((this->recent_idx_ + 1U) % kRecentHistorySize);
}

// ---------------- Приём ИК ----------------

bool MHIZGSClimate::on_receive(remote_base::RemoteReceiveData data) {
  const int32_t n = data.size();
  const int32_t needed = static_cast<int32_t>(kFrameSize * 16U);
  if (n < needed + 2)
    return false;

  for (int32_t i = 0; i + 2 + needed <= n; ++i) {
    const int32_t mark = data[i];
    const int32_t space = -data[i + 1];  // ожидаем mark > 0 и space < 0
    if (mark < kHeaderMarkMinUs || mark > kHeaderMarkMaxUs || space < kHeaderSpaceMinUs ||
        space > kHeaderSpaceMaxUs) {
      continue;
    }

    uint8_t bytes[kFrameSize];
    int32_t cursor = i + 2;
    bool frame_ok = true;
    for (size_t b = 0; b < kFrameSize && frame_ok; ++b) {
      uint8_t value = 0;
      for (uint8_t bit = 0; bit < 8; ++bit) {
        const int32_t b_mark = data[cursor];
        const int32_t b_space = -data[cursor + 1];
        cursor += 2;
        if (b_mark < kBitMarkMinUs || b_mark > kBitMarkMaxUs || b_space < kBitSpaceMinUs ||
            b_space > kBitSpaceMaxUs) {
          frame_ok = false;
          break;
        }
        value >>= 1U;
        if ((b_mark + b_space) > kBitOneThresholdUs)
          value |= 0x80U;
      }
      bytes[b] = value;
    }

    if (!frame_ok)
      continue;
    if (bytes[0] != kPrefix0 || bytes[1] != kPrefix1 || bytes[2] != kPrefix2 || bytes[3] != kPrefix3)
      continue;
    if (!is_complement_(bytes[3], bytes[4]) || !is_complement_(bytes[5], bytes[6]) ||
        !is_complement_(bytes[7], bytes[8]) || !is_complement_(bytes[9], bytes[10])) {
      continue;
    }

    const uint32_t now = millis();
    if (this->is_duplicate_frame_(bytes, now))
      return false;

    Command cmd;
    if (!this->decode_fields_(bytes, cmd)) {
      ESP_LOGW(TAG, "Ignoring frame with invalid MHI state fields");
      continue;
    }

    this->record_recent_frame_(bytes, now);
    std::memcpy(this->last_frame_, bytes, kFrameSize);
    this->last_frame_valid_ = true;

    this->apply_state_(cmd, true);
    return true;
  }
  return false;
}

uint8_t MHIZGSClimate::get_current_target_temp_u8_() const {
  float t = this->target_temperature;
  if (!std::isfinite(t))
    t = 24.0f;
  return clamp_temp_(static_cast<uint8_t>(std::lround(t)));
}

bool MHIZGSClimate::decode_fields_(const uint8_t *bytes, Command &out) {
  const uint8_t air = bytes[6];
  const uint8_t fan_reg = bytes[8];
  const uint8_t b9 = bytes[9];

  out.power_on = (b9 & kPowerOffMask) == 0U;
  out.clean = (air & kCleanMask) != 0U;
  out.allergen = (air & kAirAllergenMask) != 0U;
  out.timer_mode = static_cast<uint8_t>(fan_reg & kTimerModeMask);

  // Симметрия с TX: отклоняем невозможные режимы таймера (6, 7), чтобы не заблокировать последующий TX.
  if (out.timer_mode > kTimerOff)
    return false;

  if (!out.power_on) {
    out.mode_code = this->mode_code_;
    out.fan_code = this->fan_code_;
    out.vert_code = this->vert_code_;
    out.hor_code = this->hor_code_;
    out.auto_offset = this->auto_offset_;
    out.temperature_c = this->get_current_target_temp_u8_();
    return true;
  }

  out.mode_code = static_cast<uint8_t>(b9 & 0x07U);
  out.fan_code = static_cast<uint8_t>((fan_reg & kFanFieldMask) >> 5U);
  out.vert_code = static_cast<uint8_t>(((air & kAirVertLowMask) << 1U) | ((fan_reg & kVertHighMask) >> 3U));
  out.hor_code = static_cast<uint8_t>((air & kAirHorLowMask) | ((air & kAirHorHighMask) >> 6U));

  if (!is_valid_mode_(out.mode_code) || !is_valid_fan_(out.fan_code) || !is_valid_vert_(out.vert_code) ||
      !is_valid_hor_(out.hor_code)) {
    return false;
  }

  // Симметрия с TX: HiPower несовместим с DRY, активным таймером и 3D AUTO.
  if (out.fan_code == kFanHiPower &&
      (out.mode_code == kModeDry || out.timer_mode != kTimerNone || out.hor_code == kHor3dAuto)) {
    return false;
  }

  const uint8_t nibble = static_cast<uint8_t>(b9 >> 4U);
  if (out.mode_code == kModeAuto) {
    const int offset = 8 - static_cast<int>(nibble);
    if (offset < kMinAutoOffset || offset > kMaxAutoOffset)
      return false;
    out.auto_offset = static_cast<int8_t>(offset);
    out.temperature_c = this->get_current_target_temp_u8_();
  } else if (out.mode_code == kModeFan) {
    out.auto_offset = this->auto_offset_;
    out.temperature_c = this->get_current_target_temp_u8_();
  } else {
    const int temp = 32 - static_cast<int>(nibble);
    if (temp < kMinTemperatureC || temp > kMaxTemperatureC)
      return false;
    out.temperature_c = static_cast<uint8_t>(temp);
    out.auto_offset = this->auto_offset_;
  }
  return true;
}
// ---------------- Передача ИК ----------------

void MHIZGSClimate::encode_frame_(const Command &cmd, uint8_t *out) {
  out[0] = kPrefix0;
  out[1] = kPrefix1;
  out[2] = kPrefix2;
  out[3] = kPrefix3;
  out[4] = kPrefix3Complement;

  uint8_t b9 = kPowerOffMask;
  uint8_t fan_reg = 0;
  uint8_t air_reg = 0;

  if (cmd.power_on) {
    b9 = static_cast<uint8_t>(cmd.mode_code & 0x07U);
    if (cmd.mode_code == kModeAuto) {
      const uint8_t auto_nibble = static_cast<uint8_t>(8 - cmd.auto_offset);
      b9 |= static_cast<uint8_t>(auto_nibble << 4U);
    } else if (cmd.mode_code != kModeFan) {
      const uint8_t temp_nibble = static_cast<uint8_t>(32U - clamp_temp_(cmd.temperature_c));
      b9 |= static_cast<uint8_t>(temp_nibble << 4U);
    }
    fan_reg = static_cast<uint8_t>(((cmd.fan_code & 0x07U) << 5U) | ((cmd.vert_code & 0x03U) << 3U));
    air_reg = static_cast<uint8_t>((cmd.hor_code & 0x0CU) | ((cmd.hor_code & 0x03U) << 6U));
    if ((cmd.vert_code & 0x04U) != 0U)
      air_reg |= kAirVertLowMask;
  }

  if (cmd.allergen)
    air_reg |= kAirAllergenMask;
  if (cmd.clean)
    air_reg |= kCleanMask;

  fan_reg |= static_cast<uint8_t>(cmd.timer_mode & kTimerModeMask);

  out[9] = b9;
  out[10] = static_cast<uint8_t>(~b9);
  out[8] = fan_reg;
  out[7] = static_cast<uint8_t>(~fan_reg);
  out[6] = air_reg;
  out[5] = static_cast<uint8_t>(~air_reg);
}

bool MHIZGSClimate::transmit_frame_(const uint8_t *frame) {
  if (this->transmitter_ == nullptr) {
    ESP_LOGE(TAG, "IR transmitter is not configured");
    return false;
  }
  auto call = this->transmitter_->transmit();
  auto *data = call.get_data();
  data->set_carrier_frequency(kCarrierFrequencyHz);
  data->reserve(static_cast<uint32_t>(kRawItemsPerFrame + 3U));
  data->mark(kHeaderMarkUs);
  data->space(kHeaderSpaceUs);
  for (size_t b = 0; b < kFrameSize; ++b) {
    uint8_t value = frame[b];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      data->mark(kBitMarkUs);
      data->space((value & 0x01U) != 0U ? kBitOneSpaceUs : kBitZeroSpaceUs);
      value >>= 1U;
    }
  }
  data->mark(kBitMarkUs);
  call.perform();
  return true;
}

// ---------------- Состояние ----------------

MHIZGSClimate::Command MHIZGSClimate::get_command() const {
  Command cmd;
  cmd.power_on = this->power_on_;
  cmd.mode_code = this->mode_code_;
  cmd.fan_code = this->fan_code_;
  cmd.vert_code = this->vert_code_;
  cmd.hor_code = this->hor_code_;
  cmd.auto_offset = this->auto_offset_;
  cmd.clean = this->clean_;
  cmd.allergen = this->allergen_;
  cmd.timer_mode = this->timer_mode_;
  cmd.temperature_c = this->get_current_target_temp_u8_();
  return cmd;
}

bool MHIZGSClimate::send_command(const Command &cmd) {
  Command c = cmd;
  c.temperature_c = clamp_temp_(c.temperature_c);
  if (c.power_on) {
    if (!is_valid_mode_(c.mode_code) || !is_valid_fan_(c.fan_code) || !is_valid_vert_(c.vert_code) ||
        !is_valid_hor_(c.hor_code)) {
      ESP_LOGW(TAG, "send_command: invalid frame parameters, TX cancelled");
      return false;
    }
    if (c.mode_code == kModeAuto && (c.auto_offset < kMinAutoOffset || c.auto_offset > kMaxAutoOffset)) {
      ESP_LOGW(TAG, "send_command: invalid AUTO offset, TX cancelled");
      return false;
    }
  }
  if (c.timer_mode > kTimerOff) {
    ESP_LOGW(TAG, "send_command: unknown timer mode %u, TX cancelled", static_cast<unsigned>(c.timer_mode));
    return false;
  }

  if (c.power_on && c.fan_code == kFanHiPower) {
    if (c.mode_code == kModeDry) {
      ESP_LOGW(TAG, "send_command: HI POWER not allowed in DRY, TX cancelled");
      return false;
    }
    if (c.hor_code == kHor3dAuto) {
      ESP_LOGW(TAG, "send_command: HI POWER not allowed in 3D AUTO, TX cancelled");
      return false;
    }
    // Поведение штатного пульта: включение HI POWER автоматически снимает SLEEP.
    if (c.timer_mode == kTimerSleep) {
      c.timer_mode = kTimerNone;
    } else if (c.timer_mode != kTimerNone) {
      ESP_LOGW(TAG, "send_command: HI POWER not allowed with timer active, TX cancelled");
      return false;
    }
  }

  uint8_t frame[kFrameSize];
  this->encode_frame_(c, frame);
  if (!this->transmit_frame_(frame))
    return false;

  std::memcpy(this->last_frame_, frame, kFrameSize);
  this->last_frame_valid_ = true;
  // Записываем в кольцо из 2 кадров для защиты от эхо-гонки RMT.
  this->record_recent_frame_(frame, millis());

  this->apply_state_(c, false);
  return true;
}

void MHIZGSClimate::apply_state_(const Command &cmd, bool from_remote) {
  this->power_on_ = cmd.power_on;
  this->clean_ = cmd.clean;
  this->allergen_ = cmd.allergen;
  this->timer_mode_ = cmd.timer_mode;
  if (cmd.power_on) {
    this->mode_code_ = cmd.mode_code;
    this->fan_code_ = cmd.fan_code;
    this->vert_code_ = cmd.vert_code;
    this->hor_code_ = cmd.hor_code;
    this->auto_offset_ = cmd.auto_offset;
    if (is_normal_fan_(cmd.fan_code))
      this->last_normal_fan_code_ = cmd.fan_code;
    if (cmd.vert_code != kVertSwing)
      this->last_fixed_vert_code_ = cmd.vert_code;
    if (cmd.hor_code != kHorSwing && cmd.hor_code != kHor3dAuto)
      this->last_fixed_hor_code_ = cmd.hor_code;
  }
  this->state_known_ = true;
  this->sync_climate_fields_(cmd);
  this->publish_state();
  if (from_remote)
    this->remote_state_callback_.call();
}

void MHIZGSClimate::sync_climate_fields_(const Command &cmd) {
  if (!cmd.power_on) {
    this->mode = climate::CLIMATE_MODE_OFF;
    this->preset = climate::CLIMATE_PRESET_NONE;
    this->swing_mode = climate::CLIMATE_SWING_OFF;
    return;
  }

  switch (cmd.mode_code) {
    case kModeCool: this->mode = climate::CLIMATE_MODE_COOL; break;
    case kModeHeat: this->mode = climate::CLIMATE_MODE_HEAT; break;
    case kModeDry: this->mode = climate::CLIMATE_MODE_DRY; break;
    case kModeFan: this->mode = climate::CLIMATE_MODE_FAN_ONLY; break;
    case kModeAuto: this->mode = climate::CLIMATE_MODE_AUTO; break;
    default: this->mode = climate::CLIMATE_MODE_OFF; break;
  }
  this->target_temperature = static_cast<float>(clamp_temp_(cmd.temperature_c));

  switch (cmd.fan_code) {
    case kFanLow:
    case kFanEconomy:
      this->fan_mode = climate::CLIMATE_FAN_LOW;
      break;
    case kFanMedium:
      this->fan_mode = climate::CLIMATE_FAN_MEDIUM;
      break;
    case kFanHigh:
    case kFanHiPower:
      this->fan_mode = climate::CLIMATE_FAN_HIGH;
      break;
    default:
      this->fan_mode = climate::CLIMATE_FAN_AUTO;
      break;
  }

  if (cmd.fan_code == kFanHiPower) {
    this->preset = climate::CLIMATE_PRESET_BOOST;
  } else if (cmd.fan_code == kFanEconomy) {
    this->preset = climate::CLIMATE_PRESET_ECO;
  } else {
    this->preset = climate::CLIMATE_PRESET_NONE;
  }

  const bool v_swing = cmd.vert_code == kVertSwing;
  const bool h_swing = cmd.hor_code == kHorSwing || cmd.hor_code == kHor3dAuto;
  if (v_swing && h_swing) {
    this->swing_mode = climate::CLIMATE_SWING_BOTH;
  } else if (v_swing) {
    this->swing_mode = climate::CLIMATE_SWING_VERTICAL;
  } else if (h_swing) {
    this->swing_mode = climate::CLIMATE_SWING_HORIZONTAL;
  } else {
    this->swing_mode = climate::CLIMATE_SWING_OFF;
  }
}

bool MHIZGSClimate::set_current_temperature(float celsius) {
  if (!std::isfinite(celsius) || celsius < -40.0f || celsius > 60.0f)
    return false;
  // Избегаем лишних публикаций в MQTT и перерисовок при неизменном значении.
  if (std::isfinite(this->current_temperature) && std::fabs(celsius - this->current_temperature) < 0.05f)
    return true;
  this->current_temperature = celsius;
  this->publish_state();
  return true;
}

void MHIZGSClimate::control(const climate::ClimateCall &call) {
  const Command orig = this->get_command();
  Command c = orig;

  if (call.get_mode().has_value()) {
    const auto m = *call.get_mode();
    if (m == climate::CLIMATE_MODE_OFF) {
      c.power_on = false;
    } else {
      c.power_on = true;
      c.mode_code = climate_mode_to_code_(m);
    }
  }
  // В режиме AUTO уставка не кодируется (используется auto_offset), поэтому не вводим UI в заблуждение.
  if (call.get_target_temperature().has_value() && c.mode_code != kModeAuto) {
    const float v = *call.get_target_temperature();
    if (std::isfinite(v))
      c.temperature_c = clamp_temp_(static_cast<uint8_t>(std::lround(v)));
  }
  if (call.get_preset().has_value()) {
    switch (*call.get_preset()) {
      case climate::CLIMATE_PRESET_BOOST:
        c.fan_code = kFanHiPower;
        break;
      case climate::CLIMATE_PRESET_ECO:
        c.fan_code = kFanEconomy;
        break;
      default:
        c.fan_code = this->last_normal_fan_code_;
        break;
    }
  }
  if (call.get_fan_mode().has_value())
    c.fan_code = climate_fan_to_code_(*call.get_fan_mode());

  if (call.get_swing_mode().has_value()) {
    switch (*call.get_swing_mode()) {
      case climate::CLIMATE_SWING_BOTH:
        c.vert_code = kVertSwing;
        c.hor_code = kHorSwing;
        break;
      case climate::CLIMATE_SWING_VERTICAL:
        c.vert_code = kVertSwing;
        if (c.hor_code == kHorSwing || c.hor_code == kHor3dAuto)
          c.hor_code = this->last_fixed_hor_code_;
        break;
      case climate::CLIMATE_SWING_HORIZONTAL:
        c.hor_code = kHorSwing;
        if (c.vert_code == kVertSwing)
          c.vert_code = this->last_fixed_vert_code_;
        break;
      default:
        c.vert_code = this->last_fixed_vert_code_;
        c.hor_code = this->last_fixed_hor_code_;
        break;
    }
  }
  // Если команда не изменилась (например, двигали температуру в режиме AUTO),
  // не забиваем ИК-эфир лишним кадром, а просто синхронизируем UI.
  if (this->state_known_ && c.power_on == orig.power_on && c.mode_code == orig.mode_code &&
      c.temperature_c == orig.temperature_c && c.fan_code == orig.fan_code &&
      c.vert_code == orig.vert_code && c.hor_code == orig.hor_code &&
      c.auto_offset == orig.auto_offset && c.clean == orig.clean &&
      c.allergen == orig.allergen && c.timer_mode == orig.timer_mode) {
    this->publish_state();
    return;
  }

  if (!this->send_command(c)) {
    ESP_LOGW(TAG, "control: command rejected, reverting frontend state");
    this->publish_state();
  }
}

}  // namespace mhi_zgs
}  // namespace esphome
