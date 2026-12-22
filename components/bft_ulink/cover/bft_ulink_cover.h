#pragma once

#include "esphome/core/component.h"
#include "esphome/components/cover/cover.h"
#include "../bft_ulink.h"

namespace esphome {
namespace bft_ulink {

class BftUlinkCover : public cover::Cover, public Component {
 public:
  void setup() override;
  void dump_config() override;
  cover::CoverTraits get_traits() override;

  void set_parent(BftUlinkComponent *parent) { this->parent_ = parent; }
  void set_invert_position(bool invert) { this->invert_position_ = invert; }
  void set_invert_direction(bool invert) { this->invert_direction_ = invert; }
  void set_position_max(uint8_t max_val) { this->position_max_ = (max_val == 0) ? 100 : max_val; }
  void set_open_dir_bit(uint8_t bit) { this->open_dir_bit_ = bit ? 1 : 0; }

 protected:
  void control(const cover::CoverCall &call) override;
  void on_status_update_(const GateStatus &status);
  void start_target_(float target);
  void check_target_(float pos, bool pos_valid, cover::CoverOperation op);
  void cancel_target_(const char *reason);

  BftUlinkComponent *parent_{nullptr};
  bool invert_position_{false};
  bool invert_direction_{false};
  uint8_t position_max_{100};
  uint8_t open_dir_bit_{0};

  // Intermediate target position: move towards it and send STOP on arrival
  bool has_target_position_{false};
  bool target_movement_seen_{false};
  uint32_t target_started_ms_{0};
  uint32_t target_action_count_{0};
  float target_position_{0.0f};
  bool target_opening_{true};
  bool has_published_{false};
};

}  // namespace bft_ulink
}  // namespace esphome
