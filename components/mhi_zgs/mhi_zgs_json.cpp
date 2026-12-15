#include "esphome/core/defines.h"

#ifdef USE_JSON
#include "mhi_zgs_json.h"

#include <cmath>
#include <cstring>

#include "esphome/core/log.h"

namespace esphome {
namespace mhi_zgs {

static const char *const TAG_JSON = "mhi_zgs.json";

namespace {

bool parse_bool_or_on_off(JsonVariantConst val, bool &out) {
  if (val.is<bool>()) {
    out = val.as<bool>();
    return true;
  }
  if (val.is<const char *>()) {
    const char *s = val.as<const char *>();
    if (strcmp(s, "ON") == 0 || strcmp(s, "on") == 0 || strcmp(s, "true") == 0) {
      out = true;
      return true;
    }
    if (strcmp(s, "OFF") == 0 || strcmp(s, "off") == 0 || strcmp(s, "false") == 0) {
      out = false;
      return true;
    }
  }
  return false;
}

}  // namespace

bool apply_json_command(MHIZGSClimate *ac, JsonObjectConst root) {
  if (ac == nullptr)
    return false;

  MHIZGSClimate::Command cmd = ac->get_command();

  // Питание: "ON"/"OFF" или bool
  bool power_val = false;
  if (parse_bool_or_on_off(root["power"], power_val)) {
    cmd.power_on = power_val;
  }

  // Режим работы
  if (root["mode"].is<const char *>()) {
    const char *m = root["mode"].as<const char *>();
    if (strcmp(m, "off") == 0) {
      cmd.power_on = false;
    } else {
      uint8_t code = 0;
      if (!MHIZGSClimate::mode_from_string(m, code)) {
        ESP_LOGW(TAG_JSON, "Unknown mode: %s", m);
        return false;
      }
      cmd.power_on = true;
      cmd.mode_code = code;
    }
  }

  // Целевая температура (игнорируется в режиме AUTO, где работает auto_offset)
  if (cmd.mode_code != MHIZGSClimate::kModeAuto &&
      (root["target_temp"].is<float>() || root["target_temp"].is<int>())) {
    const float v = root["target_temp"].as<float>();
    if (!std::isfinite(v)) {
      ESP_LOGW(TAG_JSON, "target_temp is not finite");
      return false;
    }
    int iv = static_cast<int>(lroundf(v));
    if (iv < MHIZGSClimate::kMinTemperatureC)
      iv = MHIZGSClimate::kMinTemperatureC;
    if (iv > MHIZGSClimate::kMaxTemperatureC)
      iv = MHIZGSClimate::kMaxTemperatureC;
    cmd.temperature_c = static_cast<uint8_t>(iv);
  }

  // Сдвиг температуры для режима AUTO (-6..+6)
  if (root["auto_offset"].is<int>() || root["auto_offset"].is<float>()) {
    const float v = root["auto_offset"].as<float>();
    if (!std::isfinite(v)) {
      ESP_LOGW(TAG_JSON, "auto_offset is not finite");
      return false;
    }
    int offset = static_cast<int>(lroundf(v));
    if (offset < MHIZGSClimate::kMinAutoOffset)
      offset = MHIZGSClimate::kMinAutoOffset;
    if (offset > MHIZGSClimate::kMaxAutoOffset)
      offset = MHIZGSClimate::kMaxAutoOffset;
    cmd.auto_offset = static_cast<int8_t>(offset);
  }

  // Явная скорость вентилятора (поддерживает auto/low/medium/high/turbo/eco)
  if (root["fan"].is<const char *>()) {
    uint8_t code = 0;
    if (!MHIZGSClimate::fan_from_string(root["fan"].as<const char *>(), code)) {
      ESP_LOGW(TAG_JSON, "Unknown fan: %s", root["fan"].as<const char *>());
      return false;
    }
    cmd.fan_code = code;
  }

  // Обратная совместимость с отдельными ключами turbo / eco
  bool turbo_val = false;
  if (parse_bool_or_on_off(root["turbo"], turbo_val)) {
    if (turbo_val) {
      cmd.fan_code = MHIZGSClimate::kFanHiPower;
    } else if (cmd.fan_code == MHIZGSClimate::kFanHiPower) {
      cmd.fan_code = ac->get_last_normal_fan_code();
    }
  }

  bool eco_val = false;
  if (parse_bool_or_on_off(root["eco"], eco_val)) {
    if (eco_val && !turbo_val) {
      cmd.fan_code = MHIZGSClimate::kFanEconomy;
    } else if (!eco_val && cmd.fan_code == MHIZGSClimate::kFanEconomy) {
      cmd.fan_code = ac->get_last_normal_fan_code();
    }
  }
  // Жалюзи (вертикальные и горизонтальные)
  if (root["swing_v"].is<const char *>()) {
    uint8_t code = 0;
    if (!MHIZGSClimate::vert_from_string(root["swing_v"].as<const char *>(), code)) {
      ESP_LOGW(TAG_JSON, "Unknown swing_v: %s", root["swing_v"].as<const char *>());
      return false;
    }
    cmd.vert_code = code;
  }
  if (root["swing_h"].is<const char *>()) {
    uint8_t code = 0;
    if (!MHIZGSClimate::hor_from_string(root["swing_h"].as<const char *>(), code)) {
      ESP_LOGW(TAG_JSON, "Unknown swing_h: %s", root["swing_h"].as<const char *>());
      return false;
    }
    cmd.hor_code = code;
  }

  // Сервисные режимы
  bool bool_tmp = false;
  if (parse_bool_or_on_off(root["clean"], bool_tmp)) {
    cmd.clean = bool_tmp;
  }
  if (parse_bool_or_on_off(root["allergen"], bool_tmp)) {
    cmd.allergen = bool_tmp;
  }

  // Таймер/сон: со шлюза разрешены только NONE и SLEEP (длительность ON/OFF живёт в пульте).
  if (root["timer"].is<const char *>()) {
    uint8_t tm = 0;
    if (!MHIZGSClimate::timer_mode_from_string(root["timer"].as<const char *>(), tm)) {
      ESP_LOGW(TAG_JSON, "Unknown timer mode: %s", root["timer"].as<const char *>());
      return false;
    }
    if (tm != MHIZGSClimate::kTimerNone && tm != MHIZGSClimate::kTimerSleep) {
      ESP_LOGW(TAG_JSON, "Timer mode '%s' cannot be armed from gateway (duration lives in IR remote)",
               root["timer"].as<const char *>());
      return false;
    }
    cmd.timer_mode = tm;
  }

  return ac->send_command(cmd);
}

void fill_json_state(const MHIZGSClimate *ac, JsonObject root) {
  if (ac == nullptr)
    return;

  const bool on = ac->get_power_on();
  const uint8_t f = ac->get_fan_code();

  root["known"] = ac->get_state_known();
  root["power"] = on ? "ON" : "OFF";
  root["mode"] = on ? MHIZGSClimate::mode_code_to_str(ac->get_mode_code()) : "off";
  root["target_temp"] = static_cast<int>(lroundf(ac->target_temperature));

  if (std::isfinite(ac->current_temperature)) {
    root["current_temp"] = roundf(ac->current_temperature * 10.0f) / 10.0f;
  } else {
    root["current_temp"] = nullptr;
  }

  const char *fan_str = "auto";
  if (f == MHIZGSClimate::kFanLow || f == MHIZGSClimate::kFanEconomy) {
    fan_str = "low";
  } else if (f == MHIZGSClimate::kFanMedium) {
    fan_str = "medium";
  } else if (f == MHIZGSClimate::kFanHigh || f == MHIZGSClimate::kFanHiPower) {
    fan_str = "high";
  }
  root["fan"] = fan_str;

  root["swing_v"] = MHIZGSClimate::vert_code_to_str(ac->get_vert_code());
  root["swing_h"] = MHIZGSClimate::hor_code_to_str(ac->get_hor_code());
  root["turbo"] = (on && f == MHIZGSClimate::kFanHiPower) ? "ON" : "OFF";
  root["eco"] = (on && f == MHIZGSClimate::kFanEconomy) ? "ON" : "OFF";
  root["clean"] = ac->get_clean() ? "ON" : "OFF";
  root["allergen"] = ac->get_allergen() ? "ON" : "OFF";
  root["auto_offset"] = static_cast<int>(ac->get_auto_offset());
  root["timer"] = MHIZGSClimate::timer_mode_to_str(ac->get_timer_mode());
}

}  // namespace mhi_zgs
}  // namespace esphome
#endif  // USE_JSON
