#pragma once

#include "esphome/core/component.h"
#include "esphome/components/button/button.h"
#include "../bft_ulink.h"

namespace esphome {
namespace bft_ulink {

enum class ButtonAction : uint8_t {
  STOP = 0,
  START = 1,
  PEDESTRIAN = 2,
  OPEN = 3,
  CLOSE = 4,
  RADIO_2CH = 5,
  REFRESH_INFO = 6,
  REFRESH_ALARMS = 7,
};

class BftUlinkButton : public button::Button, public Component {
 public:
  void dump_config() override;
  void set_parent(BftUlinkComponent *parent) { this->parent_ = parent; }
  void set_action(ButtonAction action) { this->action_ = action; }

 protected:
  void press_action() override;

  BftUlinkComponent *parent_{nullptr};
  ButtonAction action_{ButtonAction::START};
};

}  // namespace bft_ulink
}  // namespace esphome
