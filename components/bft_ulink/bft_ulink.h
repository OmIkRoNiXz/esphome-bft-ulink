#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/components/uart/uart.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

namespace esphome {
namespace bft_ulink {

// BFT U-Link command IDs as used by the stock BebaEvo firmware
// Wire header byte is (0x80 | cmd)
static constexpr uint8_t ULINK_CMD_EEPROM_READ = 0x01;
static constexpr uint8_t ULINK_CMD_EEPROM_WRITE = 0x02;
static constexpr uint8_t ULINK_CMD_GATE_ACTION = 0x03;
static constexpr uint8_t ULINK_CMD_READ_MOTOR_B = 0x04;
static constexpr uint8_t ULINK_CMD_READ_MOTOR_A = 0x05;
static constexpr uint8_t ULINK_CMD_READ_DIAG_1 = 0x06;
static constexpr uint8_t ULINK_CMD_READ_DIAG_2 = 0x07;
static constexpr uint8_t ULINK_CMD_READ_STATUS = 0x08;
static constexpr uint8_t ULINK_CMD_READ_BOARD_ID = 0x10;
static constexpr uint8_t ULINK_CMD_BOOTLOADER = 0x14;

// Gate action codes for ULINK_CMD_GATE_ACTION (0x03)
enum class GateAction : uint8_t {
  STOP = 0x01,        // (83000184)
  START = 0x02,       // (83000285)
  PEDESTRIAN = 0x04,  // (83000487)
  OPEN = 0x05,        // (83000588)
  CLOSE = 0x06,       // (83000689)
  RADIO_2CH = 0x07,   // (8300078A)
};

// Known BFT Control Board EEPROM addresses (as used by the stock BebaEvo firmware)
static constexpr uint16_t EEPROM_ADDR_FIRMWARE_HOST = 0x0348;  // 16 bytes, '^'-terminated
static constexpr uint16_t EEPROM_ADDR_LAST_ALARM_IDX = 0x0387; // 1 byte index (0..29)
static constexpr uint16_t EEPROM_ADDR_ALARM_HISTORY = 0x0388;  // 30 entries x 4 bytes
static constexpr uint16_t EEPROM_ADDR_MOTOR_COUNT = 0x0760;    // 1 or 0xFF = single motor, 2 = dual motor
static constexpr uint8_t ALARM_HISTORY_COUNT = 30;

// Bits of the ULINK_CMD_READ_DIAG_1 (0x06) reply, read as a big-endian uint32 (observed on a Merak 600 v3.14)
static constexpr uint32_t DIAG_1_PHOTOCELL = 0x10000000;  // 1 = beam interrupted

// FaseGate code while the gate stands still and the automatic-close (TCA) timer runs (observed on a Merak 600 v3.14)
static constexpr uint8_t GATE_STATE_AUTO_CLOSE_PENDING = 6;

// A position change larger than POSITION_JUMP_LIMIT is published only after the new value has held for
// POSITION_JUMP_CONFIRM_MS (see filter_position_())
static constexpr uint8_t POSITION_JUMP_LIMIT = 20;
static constexpr uint32_t POSITION_JUMP_CONFIRM_MS = 3000;

struct PositionFilter {
  bool pending{false};
  uint32_t since_ms{0};
};

// Meaning of a BFT error code (hexadecimal, shown as ERxx on the control board display)
const char *error_description(uint8_t code);

// Direction of travel, as far as the status tells it
enum class Motion : uint8_t {
  STOPPED,  // motor A (and B) idle and the gate state code is not a movement code
  OPENING,
  CLOSING,
  MOVING,   // a motor runs but the gate state code does not tell the direction
};

struct GateStatus {
  uint8_t gate_phase{0};         // FaseGate (resp[2] of cmd 0x08)
  uint8_t error_code{0};         // CodErr   (resp[3] of cmd 0x08)
  uint8_t motor_a_phase{0};      // FaseMotA (resp[1] & 0x7F)
  uint8_t motor_a_dir{0};        // DirMotA  (resp[1] >> 7)
  uint8_t motor_b_phase{0};      // FaseMotB (resp[0] & 0x7F)
  uint8_t motor_b_dir{0};        // DirMotB  (resp[0] >> 7)
  uint8_t motor_a_pos{0xFF};     // PosMotA  (resp[0] of cmd 0x05)
  uint8_t motor_b_pos{0xFF};     // PosMotB  (resp[0] of cmd 0x04)
  bool single_motor{true};       // Auto-detected via EEPROM 0x0760
  bool valid{false};
  bool use_gate_state{true};     // Derive the direction from FaseGate codes (see docs/PROTOCOL.md)

  bool motors_idle() const {
    if (single_motor) {
      return motor_a_phase == 0;
    }
    return motor_a_phase == 0 && motor_b_phase == 0;
  }

  // FaseGate codes observed on a Merak 600 (v3.14):
  //   1 = command received / reversing to open, 2 = pre-flash before opening, 5 = opening
  //   8 = close command received, 9 = pre-flash before closing, 12 = closing
  // They switch at once, while DirMotA only updates once the motor actually turns.
  Motion motion() const {
    if (use_gate_state) {
      switch (gate_phase) {
        case 1:
        case 2:
        case 5:
          return Motion::OPENING;
        case 8:
        case 9:
        case 12:
          return Motion::CLOSING;
        default:
          break;
      }
    }
    return motors_idle() ? Motion::STOPPED : Motion::MOVING;
  }

  bool is_stopped() const { return motion() == Motion::STOPPED; }
};

struct AlarmEntry {
  uint8_t index{0};
  uint8_t error_code{0};
  uint32_t action_nr{0};
};

using StatusCallback = std::function<void(const GateStatus &)>;
using ResponseCallback = std::function<void(bool ok, const uint8_t resp[4])>;

struct UlinkTransaction {
  uint8_t cmd{0};
  uint8_t addr{0};
  uint8_t data[4]{0, 0, 0, 0};
  uint8_t data_len{0};
  uint8_t retries_left{3};
  ResponseCallback callback;
};

class BftUlinkComponent : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Configuration setters
  void set_board_address(uint8_t addr) { this->board_addr_ = addr; }
  void set_poll_interval(uint32_t ms) { this->poll_interval_ms_ = ms; }
  void set_diag_poll_interval(uint32_t ms) { this->diag_poll_interval_ms_ = ms; }
  void set_alarm_poll_interval(uint32_t ms) { this->alarm_poll_interval_ms_ = ms; }
  void set_response_timeout(uint32_t ms) { this->response_timeout_ms_ = ms; }
  void set_direction_from_gate_state(bool use) { this->status_.use_gate_state = use; }
  void set_force_dual_motor(bool dual) {
    this->force_dual_motor_ = dual;
    if (dual) {
      this->status_.single_motor = false;
    }
  }

  // Register status listeners (e.g., cover entity)
  void add_on_status_callback(StatusCallback &&cb) { this->status_callbacks_.push_back(std::move(cb)); }

  // Public API for gate control & diagnostics
  void send_gate_action(GateAction action);
  void request_board_info();
  void request_alarm_history();
  void read_eeprom_4bytes(uint16_t eeprom_addr, ResponseCallback cb = nullptr);
  void write_eeprom_byte(uint16_t eeprom_addr, uint8_t value, ResponseCallback cb = nullptr);
  void send_raw_command(uint8_t cmd, uint8_t addr, const std::vector<uint8_t> &payload, ResponseCallback cb = nullptr);

  const GateStatus &get_status() const { return this->status_; }
  bool is_ulink_connected() const { return this->ulink_connected_; }
  // Number of gate actions sent so far; lets the cover notice commands it did not send itself
  uint32_t get_action_count() const { return this->action_count_; }

  // Optional sensor pointers
#ifdef USE_SENSOR
  void set_gate_state_sensor(sensor::Sensor *s) { this->gate_state_sensor_ = s; }
  void set_error_code_sensor(sensor::Sensor *s) { this->error_code_sensor_ = s; }
  void set_motor_a_phase_sensor(sensor::Sensor *s) { this->motor_a_phase_sensor_ = s; }
  void set_motor_a_dir_sensor(sensor::Sensor *s) { this->motor_a_dir_sensor_ = s; }
  void set_motor_a_pos_sensor(sensor::Sensor *s) { this->motor_a_pos_sensor_ = s; }
  void set_motor_b_phase_sensor(sensor::Sensor *s) { this->motor_b_phase_sensor_ = s; }
  void set_motor_b_dir_sensor(sensor::Sensor *s) { this->motor_b_dir_sensor_ = s; }
  void set_motor_b_pos_sensor(sensor::Sensor *s) { this->motor_b_pos_sensor_ = s; }
  void set_last_alarm_index_sensor(sensor::Sensor *s) { this->last_alarm_index_sensor_ = s; }
  void set_last_alarm_code_sensor(sensor::Sensor *s) { this->last_alarm_code_sensor_ = s; }
  void set_last_alarm_manoeuvres_sensor(sensor::Sensor *s) { this->last_alarm_manoeuvres_sensor_ = s; }
  void set_board_id_sensor(sensor::Sensor *s) { this->board_id_sensor_ = s; }
  void set_diag_1_sensor(sensor::Sensor *s) { this->diag_1_sensor_ = s; }
  void set_diag_2_sensor(sensor::Sensor *s) { this->diag_2_sensor_ = s; }
#endif

#ifdef USE_BINARY_SENSOR
  void set_ulink_connected_binary_sensor(binary_sensor::BinarySensor *s) { this->ulink_connected_sensor_ = s; }
  void set_moving_binary_sensor(binary_sensor::BinarySensor *s) { this->moving_sensor_ = s; }
  void set_error_active_binary_sensor(binary_sensor::BinarySensor *s) { this->error_active_sensor_ = s; }
  void set_photocell_binary_sensor(binary_sensor::BinarySensor *s) { this->photocell_sensor_ = s; }
  void set_auto_close_pending_binary_sensor(binary_sensor::BinarySensor *s) { this->auto_close_pending_sensor_ = s; }
#endif

#ifdef USE_TEXT_SENSOR
  void set_board_firmware_text_sensor(text_sensor::TextSensor *s) { this->board_firmware_sensor_ = s; }
  void set_gate_state_text_sensor(text_sensor::TextSensor *s) { this->gate_state_text_sensor_ = s; }
  void set_alarm_history_text_sensor(text_sensor::TextSensor *s) { this->alarm_history_sensor_ = s; }
  void set_last_alarm_text_sensor(text_sensor::TextSensor *s) { this->last_alarm_text_sensor_ = s; }
#endif

 protected:
  void enqueue_tx_(const UlinkTransaction &tx, bool high_priority = false);
  void start_next_tx_();
  void transmit_frame_(const UlinkTransaction &tx);
  void process_rx_();
  void handle_rx_frame_(const std::string &frame);
  void finish_active_tx_(bool ok, const uint8_t resp[4]);

  void schedule_status_poll_();
  void schedule_diag_poll_();
  void schedule_alarm_poll_();
  void handle_diag_1_(uint32_t value);
  void read_firmware_chunk_(uint8_t chunk_idx);
  void read_alarm_history_entry_(uint8_t entry_idx);
  void read_single_alarm_(uint8_t entry_idx);
  void publish_status_();
  void update_connection_state_(bool success);
  std::string format_gate_state_text_() const;

  static uint8_t filter_position_(uint8_t previous, uint8_t reading, PositionFilter &filter);
  static bool decode_ascii_hex_frame_(const std::string &frame, std::vector<uint8_t> &out);

  uint8_t board_addr_{0x00};
  uint32_t poll_interval_ms_{500};
  uint32_t diag_poll_interval_ms_{15000};
  uint32_t alarm_poll_interval_ms_{15000};
  uint32_t response_timeout_ms_{200};
  bool force_dual_motor_{false};

  std::deque<UlinkTransaction> tx_queue_;
  bool tx_active_{false};
  UlinkTransaction current_tx_{};
  uint32_t tx_sent_ms_{0};
  uint8_t busy_retries_{0};

  // RX framing state
  bool rx_in_frame_{false};
  std::string rx_buffer_;

  // Timers & state
  uint32_t last_poll_ms_{0};
  uint32_t last_diag_poll_ms_{0};
  uint32_t last_alarm_poll_ms_{0};
  uint32_t action_count_{0};
  bool boot_info_requested_{false};
  uint8_t consecutive_failures_{0};
  bool ulink_connected_{false};
  bool ulink_state_initialized_{false};

  GateStatus status_{};
  PositionFilter motor_a_pos_filter_{};
  PositionFilter motor_b_pos_filter_{};
  bool has_last_alarm_idx_{false};
  uint8_t last_alarm_idx_{0xFF};

  // Buffers for multi-read operations
  char fw_buf_[17]{0};
  std::vector<AlarmEntry> alarm_history_buf_;
  bool reading_alarm_history_{false};

  std::vector<StatusCallback> status_callbacks_;

#ifdef USE_SENSOR
  sensor::Sensor *gate_state_sensor_{nullptr};
  sensor::Sensor *error_code_sensor_{nullptr};
  sensor::Sensor *motor_a_phase_sensor_{nullptr};
  sensor::Sensor *motor_a_dir_sensor_{nullptr};
  sensor::Sensor *motor_a_pos_sensor_{nullptr};
  sensor::Sensor *motor_b_phase_sensor_{nullptr};
  sensor::Sensor *motor_b_dir_sensor_{nullptr};
  sensor::Sensor *motor_b_pos_sensor_{nullptr};
  sensor::Sensor *last_alarm_index_sensor_{nullptr};
  sensor::Sensor *last_alarm_code_sensor_{nullptr};
  sensor::Sensor *last_alarm_manoeuvres_sensor_{nullptr};
  sensor::Sensor *board_id_sensor_{nullptr};
  sensor::Sensor *diag_1_sensor_{nullptr};
  sensor::Sensor *diag_2_sensor_{nullptr};
#endif

#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *ulink_connected_sensor_{nullptr};
  binary_sensor::BinarySensor *moving_sensor_{nullptr};
  binary_sensor::BinarySensor *error_active_sensor_{nullptr};
  binary_sensor::BinarySensor *photocell_sensor_{nullptr};
  binary_sensor::BinarySensor *auto_close_pending_sensor_{nullptr};
#endif

#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *board_firmware_sensor_{nullptr};
  text_sensor::TextSensor *gate_state_text_sensor_{nullptr};
  text_sensor::TextSensor *alarm_history_sensor_{nullptr};
  text_sensor::TextSensor *last_alarm_text_sensor_{nullptr};
#endif
};

}  // namespace bft_ulink
}  // namespace esphome
