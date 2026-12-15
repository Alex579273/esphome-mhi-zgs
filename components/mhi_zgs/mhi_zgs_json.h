#pragma once

#include "esphome/core/defines.h"
#include "mhi_zgs.h"

#ifdef USE_JSON
#include "esphome/components/json/json_util.h"

namespace esphome {
namespace mhi_zgs {

/// Применяет входящую JSON-команду к драйверу.
bool apply_json_command(MHIZGSClimate *ac, JsonObjectConst root);

/// Заполняет JsonObject актуальным состоянием кондиционера для публикации в MQTT.
void fill_json_state(const MHIZGSClimate *ac, JsonObject root);

}  // namespace mhi_zgs
}  // namespace esphome
#else
#error "mhi_zgs_json.h requires the 'json' component (enable 'mqtt:' or 'json:' in your YAML)"
#endif  // USE_JSON
