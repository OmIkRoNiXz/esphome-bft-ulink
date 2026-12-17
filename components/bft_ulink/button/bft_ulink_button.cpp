#include "bft_ulink_button.h"
#include "esphome/core/log.h"

namespace esphome {
namespace bft_ulink {

static const char *const TAG = "bft_ulink.button";

void BftUlinkButton::dump_config() { LOG_BUTTON("", "BFT U-Link Button", this); }

void BftUlinkButton::press_action() {
  if (this->parent_ == nullptr) return;
  switch (this->action_) {
    case ButtonAction::STOP:
      this->parent_->send_gate_action(GateAction::STOP);
      break;
    case ButtonAction::START:
      this->parent_->send_gate_action(GateAction::START);
      break;
    case ButtonAction::PEDESTRIAN:
      this->parent_->send_gate_action(GateAction::PEDESTRIAN);
      break;
    case ButtonAction::OPEN:
      this->parent_->send_gate_action(GateAction::OPEN);
      break;
    case ButtonAction::CLOSE:
      this->parent_->send_gate_action(GateAction::CLOSE);
      break;
    case ButtonAction::RADIO_2CH:
      this->parent_->send_gate_action(GateAction::RADIO_2CH);
      break;
    case ButtonAction::REFRESH_INFO:
      this->parent_->request_board_info();
      break;
    case ButtonAction::REFRESH_ALARMS:
      this->parent_->request_alarm_history();
      break;
  }
}

}  // namespace bft_ulink
}  // namespace esphome
