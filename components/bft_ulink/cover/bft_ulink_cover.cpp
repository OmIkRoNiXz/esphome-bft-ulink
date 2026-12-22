#include "bft_ulink_cover.h"

#include <cmath>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace bft_ulink {

static const char *const TAG = "bft_ulink.cover";

// Forget a target position if the gate has not started towards it within this time
static constexpr uint32_t TARGET_START_TIMEOUT_MS = 10000;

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
      this->start_target_(target);
    }
  }
}

void BftUlinkCover::start_target_(float target) {
  this->target_position_ = target;
  this->target_opening_ = target > this->position;
  this->parent_->send_gate_action(this->target_opening_ ? GateAction::OPEN : GateAction::CLOSE);
  this->has_target_position_ = true;
  this->target_movement_seen_ = false;
  this->target_started_ms_ = millis();
  this->target_action_count_ = this->parent_->get_action_count();
}

void BftUlinkCover::cancel_target_(const char *reason) {
  this->has_target_position_ = false;
  ESP_LOGI(TAG, "Target position %.0f%% dropped: %s", this->target_position_ * 100.0f, reason);
}

// A target only lives as long as the movement started for it. Otherwise a later, unrelated movement (remote, wired
// input, automatic close) would be stopped at the old target, and STOP also cancels the automatic close.
void BftUlinkCover::check_target_(float pos, bool pos_valid, cover::CoverOperation op) {
  if (!this->has_target_position_) return;

  if (this->parent_->get_action_count() != this->target_action_count_) {
    this->cancel_target_("another command was sent");
    return;
  }

  const auto wanted = this->target_opening_ ? cover::COVER_OPERATION_OPENING : cover::COVER_OPERATION_CLOSING;
  if (op != wanted) {
    if (this->target_movement_seen_) {
      this->cancel_target_("the gate stopped or reversed");
    } else if (millis() - this->target_started_ms_ >= TARGET_START_TIMEOUT_MS) {
      this->cancel_target_("the gate did not start");
    }
    return;
  }

  this->target_movement_seen_ = true;
  if (pos_valid && (this->target_opening_ ? pos >= this->target_position_ : pos <= this->target_position_)) {
    this->has_target_position_ = false;
    ESP_LOGI(TAG, "Target position %.0f%% reached (actual %.0f%%), sending STOP", this->target_position_ * 100.0f,
             pos * 100.0f);
    this->parent_->send_gate_action(GateAction::STOP);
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

  this->check_target_(new_pos, s.motor_a_pos != 0xFF, new_op);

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
