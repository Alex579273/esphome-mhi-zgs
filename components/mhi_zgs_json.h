#pragma once

#include "esphome/core/defines.h"
#include "mhi_zgs.h"

#ifdef USE_JSON
#include "esphome/components/json/json_util.h"

namespace esphome {
namespace mhi_zgs {

/// Применяет входящую JSON-команду (например, из MQTT топика .../set) к драйверу.
/// Возвращает true, если команда валидна и передана по ИК (или вызван сервисный коллбэк).
bool apply_json_command(MHIZGSClimate *ac, JsonObjectConst root);

/// Заполняет JsonObject актуальным состоянием кондиционера для публикации в MQTT.
void fill_json_state(const MHIZGSClimate *ac, JsonObject root);

}  // namespace mhi_zgs
}  // namespace esphome
#endif  // USE_JSON
