#include "bft_ulink_cover.h"

#include <cmath>
#include "esphome/core/log.h"

namespace esphome {
namespace bft_ulink {

static const char *const TAG = "bft_ulink.cover";

void BftUlinkCover::setup() {
  if (this->parent_ != nullptr) {
    this->parent_->add_on_status_callback([this](const GateStatus &s) { this->on_status_update_(s); });
  }
}

void BftUlinkCover::dump_config() {
  LOG_COVER("", "BFT U-Link Cover", this);
  ESP_LOGCONFIG(TAG, "  Position Max: %u", this->position_max_);
  ESP_LOGCONFIG(TAG, "  Invert Position: %s", YESNO(this->invert_position_));
  ESP_LOGCONFIG(TAG, "  Invert Direction: %s", YESNO(this->invert_direction_));
}

cover::CoverTraits BftUlinkCover::get_traits() {
  auto traits = cover::CoverTraits();
  traits.set_supports_stop(true);
  traits.set_supports_position(true);
  traits.set_supports_tilt(false);
  traits.set_is_assumed_state(false);
  return traits;
}

void BftUlinkCover::control(const cover::CoverCall &call) {
  if (this->parent_ == nullptr) return;

  if (call.get_stop()) {
    this->has_target_position_ = false;
    this->parent_->send_gate_action(GateAction::STOP);
    return;
  }

  if (call.get_position().has_value()) {
    float target = *call.get_position();
    if (target >= 0.99f) {
      this->has_target_position_ = false;
      this->parent_->send_gate_action(GateAction::OPEN);
    } else if (target <= 0.01f) {
      this->has_target_position_ = false;
      this->parent_->send_gate_action(GateAction::CLOSE);
    } else {
      // Intermediate position: start moving toward target and stop on arrival
      this->has_target_position_ = true;
      this->target_position_ = target;
      if (target > this->position) {
        this->target_opening_ = true;
        this->parent_->send_gate_action(GateAction::OPEN);
      } else {
        this->target_opening_ = false;
        this->parent_->send_gate_action(GateAction::CLOSE);
      }
    }
  }
}

void BftUlinkCover::on_status_update_(const GateStatus &s) {
  if (!s.valid) return;

  float new_pos = this->position;
  if (s.motor_a_pos != 0xFF) {
    float raw = static_cast<float>(s.motor_a_pos) / static_cast<float>(this->position_max_);
    if (raw < 0.0f) raw = 0.0f;
    if (raw > 1.0f) raw = 1.0f;
    new_pos = this->invert_position_ ? (1.0f - raw) : raw;
  }

  cover::CoverOperation new_op = cover::COVER_OPERATION_IDLE;
  switch (s.motion()) {
    case Motion::OPENING:
      new_op = cover::COVER_OPERATION_OPENING;
      break;
    case Motion::CLOSING:
      new_op = cover::COVER_OPERATION_CLOSING;
      break;
    case Motion::MOVING: {
      // Gate state code unknown (or disabled): fall back to the motor direction bit
      bool is_opening = (s.motor_a_dir == this->open_dir_bit_);
      if (this->invert_direction_) {
        is_opening = !is_opening;
      }
      new_op = is_opening ? cover::COVER_OPERATION_OPENING : cover::COVER_OPERATION_CLOSING;
      break;
    }
    case Motion::STOPPED:
    default:
      break;
  }

  // Check intermediate target stop condition
  if (this->has_target_position_ && s.motor_a_pos != 0xFF) {
    if ((this->target_opening_ && new_pos >= this->target_position_) ||
        (!this->target_opening_ && new_pos <= this->target_position_)) {
      this->has_target_position_ = false;
      ESP_LOGI(TAG, "Target position %.0f%% reached (actual %.0f%%), sending STOP", this->target_position_ * 100.0f,
               new_pos * 100.0f);
      this->parent_->send_gate_action(GateAction::STOP);
    }
  }

  const bool changed = !this->has_published_ || (std::fabs(new_pos - this->position) >= 0.01f) ||
                       (new_op != this->current_operation);
  if (changed) {
    this->position = new_pos;
    this->current_operation = new_op;
    this->has_published_ = true;
    this->publish_state(false);
  }
}

}  // namespace bft_ulink
}  // namespace esphome
