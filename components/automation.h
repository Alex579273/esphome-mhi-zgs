#pragma once

#include "esphome/core/automation.h"
#include "mhi_zgs.h"

namespace esphome {
namespace mhi_zgs {

/// Триггер, срабатывающий после приёма и валидации кадра с физического ИК-пульта.
class RemoteStateTrigger : public Trigger<> {
 public:
  explicit RemoteStateTrigger(MHIZGSClimate *parent) {
    parent->add_on_remote_state_callback([this]() { this->trigger(); });
  }
};

}  // namespace mhi_zgs
}  // namespace esphome