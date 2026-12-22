#include "bft_ulink.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace esphome {
namespace bft_ulink {

static const char *const TAG = "bft_ulink";

static inline char nibble_to_hex(uint8_t n) {
  n &= 0x0F;
  return (n < 10) ? static_cast<char>('0' + n) : static_cast<char>('A' + (n - 10));
}

static inline int hex_to_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// Codes from the BFT Deimos Ultra BT A 400 / A 600 manual (D811980)
const char *error_description(uint8_t code) {
  switch (code) {
    case 0x00: return "no error";
    case 0x01: return "photocell test failed";
    case 0x02: return "safety edge test failed";
    case 0x03: return "opening photocell test failed";
    case 0x04: return "closing photocell test failed";
    case 0x05: return "safety edge test failed on slave motor";
    case 0x06: return "8k2 safety edge test failed";
    default: break;
  }
  switch (code >> 4) {
    case 0x1: return "board hardware test error";
    case 0x3: return "obstacle, movement reversed";
    case 0x4: return "thermal cutout";
    case 0x5: return "communication error with remote devices";
    case 0x7: return "internal supervision error";
    case 0xF: return "limit switch error";
    default: return "unknown error";
  }
}

void BftUlinkComponent::setup() {
  ESP_LOGI(TAG, "Initializing BFT U-Link master (board_addr=0x%02X, poll=%ums)", this->board_addr_,
           this->poll_interval_ms_);
  this->rx_buffer_.reserve(96);
  this->last_poll_ms_ = millis();
  this->last_diag_poll_ms_ = millis();
  this->last_alarm_poll_ms_ = millis();
}

void BftUlinkComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "BFT U-Link:");
  ESP_LOGCONFIG(TAG, "  Board Address: 0x%02X", this->board_addr_);
  ESP_LOGCONFIG(TAG, "  Poll Interval: %u ms", this->poll_interval_ms_);
  ESP_LOGCONFIG(TAG, "  Diag Poll Interval: %u ms", this->diag_poll_interval_ms_);
  ESP_LOGCONFIG(TAG, "  Alarm Poll Interval: %u ms", this->alarm_poll_interval_ms_);
  ESP_LOGCONFIG(TAG, "  Response Timeout: %u ms", this->response_timeout_ms_);
  ESP_LOGCONFIG(TAG, "  Force Dual Motor: %s", YESNO(this->force_dual_motor_));
  this->check_uart_settings(38400, 1, uart::UART_CONFIG_PARITY_NONE, 8);
}

void BftUlinkComponent::loop() {
  this->process_rx_();

  const uint32_t now = millis();

  // Check response timeout on active transaction
  if (this->tx_active_) {
    if (now - this->tx_sent_ms_ >= this->response_timeout_ms_) {
      if (this->current_tx_.retries_left > 0) {
        this->current_tx_.retries_left--;
        ESP_LOGV(TAG, "Timeout on cmd 0x%02X, retrying (%u left)", this->current_tx_.cmd,
                 this->current_tx_.retries_left);
        this->transmit_frame_(this->current_tx_);
      } else {
        ESP_LOGW(TAG, "Timeout waiting for U-Link response (cmd=0x%02X)", this->current_tx_.cmd);
        uint8_t zero[4] = {0, 0, 0, 0};
        this->finish_active_tx_(false, zero);
      }
    }
    return;
  }

  // Start next queued transaction if available
  if (!this->tx_queue_.empty()) {
    this->start_next_tx_();
    return;
  }

  // Initial board discovery once at boot
  if (!this->boot_info_requested_) {
    this->boot_info_requested_ = true;
    this->request_board_info();
    return;
  }

  // Regular fast poll: gate status + motor position(s)
  if (now - this->last_poll_ms_ >= this->poll_interval_ms_) {
    this->last_poll_ms_ = now;
    this->schedule_status_poll_();
    return;
  }

  // Diagnostic poll: inputs
  if (now - this->last_diag_poll_ms_ >= this->diag_poll_interval_ms_) {
    this->last_diag_poll_ms_ = now;
    this->schedule_diag_poll_();
    return;
  }

  // Slow poll: check for a new alarm
  if (now - this->last_alarm_poll_ms_ >= this->alarm_poll_interval_ms_) {
    this->last_alarm_poll_ms_ = now;
    this->schedule_alarm_poll_();
    return;
  }
}

void BftUlinkComponent::enqueue_tx_(const UlinkTransaction &tx, bool high_priority) {
  if (this->tx_queue_.size() >= 48) {
    ESP_LOGW(TAG, "U-Link TX queue full, dropping low-priority packet (cmd=0x%02X)", tx.cmd);
    if (!high_priority) {
      return;
    }
    this->tx_queue_.pop_back();
  }
  if (high_priority) {
    this->tx_queue_.push_front(tx);
  } else {
    this->tx_queue_.push_back(tx);
  }
}

void BftUlinkComponent::start_next_tx_() {
  if (this->tx_queue_.empty() || this->tx_active_) return;
  this->current_tx_ = std::move(this->tx_queue_.front());
  this->tx_queue_.pop_front();
  this->tx_active_ = true;
  this->busy_retries_ = 0;
  this->transmit_frame_(this->current_tx_);
}

void BftUlinkComponent::transmit_frame_(const UlinkTransaction &tx) {
  // Drain stale RX bytes before sending a new master request
  while (this->available()) {
    uint8_t dummy;
    this->read_byte(&dummy);
  }
  this->rx_in_frame_ = false;
  this->rx_buffer_.clear();

  // Build binary U-Link frame: [0x80 | cmd, addr, data[0..len-1], checksum]
  uint8_t bin[8];
  const uint8_t data_len = (tx.data_len > 4) ? 4 : tx.data_len;
  bin[0] = static_cast<uint8_t>((tx.cmd + 0x80) & 0xFF);
  bin[1] = tx.addr;
  for (uint8_t i = 0; i < data_len; i++) {
    bin[2 + i] = tx.data[i];
  }
  uint8_t sum = 0;
  for (uint8_t i = 0; i < data_len + 2; i++) {
    sum = static_cast<uint8_t>(sum + bin[i]);
  }
  bin[2 + data_len] = sum;

  // Encode as '(' + UPPERCASE HEX + ')'
  char wire[32];
  size_t pos = 0;
  wire[pos++] = '(';
  for (uint8_t i = 0; i < data_len + 3; i++) {
    wire[pos++] = nibble_to_hex(bin[i] >> 4);
    wire[pos++] = nibble_to_hex(bin[i] & 0x0F);
  }
  wire[pos++] = ')';
  wire[pos] = '\0';

  ESP_LOGV(TAG, "TX -> %s", wire);
  this->write_array(reinterpret_cast<const uint8_t *>(wire), pos);
  this->flush();
  this->tx_sent_ms_ = millis();
}

void BftUlinkComponent::process_rx_() {
  while (this->available()) {
    uint8_t c = 0;
    if (!this->read_byte(&c)) break;

    if (c == '(') {
      this->rx_in_frame_ = true;
      this->rx_buffer_.clear();
      this->rx_buffer_.push_back('(');
      continue;
    }

    if (!this->rx_in_frame_) {
      continue;
    }

    this->rx_buffer_.push_back(static_cast<char>(c));

    if (c == ')') {
      this->rx_in_frame_ = false;
      std::string frame = this->rx_buffer_;
      this->rx_buffer_.clear();
      this->handle_rx_frame_(frame);
    } else if (this->rx_buffer_.size() >= 96) {
      // Max frame size from BebaEvo ulink_decode_ascii_hex is 96 bytes
      ESP_LOGW(TAG, "RX frame overflow, discarding");
      this->rx_in_frame_ = false;
      this->rx_buffer_.clear();
    }
  }
}

bool BftUlinkComponent::decode_ascii_hex_frame_(const std::string &frame, std::vector<uint8_t> &out) {
  out.clear();
  if (frame.size() < 8 || frame.front() != '(' || frame.back() != ')') {
    return false;
  }
  const size_t hex_len = frame.size() - 2;
  if ((hex_len % 2) != 0) {
    return false;
  }
  const size_t byte_count = hex_len / 2;
  if (byte_count < 3) {
    return false;
  }

  out.reserve(byte_count);
  uint8_t calc_sum = 0;
  for (size_t i = 0; i < byte_count; i++) {
    int hi = hex_to_nibble(frame[1 + i * 2]);
    int lo = hex_to_nibble(frame[2 + i * 2]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    uint8_t val = static_cast<uint8_t>((hi << 4) | lo);
    out.push_back(val);
    if (i < byte_count - 1) {
      calc_sum = static_cast<uint8_t>(calc_sum + val);
    }
  }

  if (calc_sum != out.back()) {
    ESP_LOGW(TAG, "Checksum mismatch on %s (calc=0x%02X, got=0x%02X)", frame.c_str(), calc_sum, out.back());
    return false;
  }
  return true;
}

void BftUlinkComponent::handle_rx_frame_(const std::string &frame) {
  ESP_LOGV(TAG, "RX <- %s", frame.c_str());

  if (!this->tx_active_) {
    ESP_LOGV(TAG, "Ignoring unsolicited RX frame: %s", frame.c_str());
    return;
  }

  std::vector<uint8_t> decoded;
  if (!decode_ascii_hex_frame_(frame, decoded)) {
    return;
  }

  // Verify matching address (rx[1] == tx.addr)
  if (decoded[1] != this->current_tx_.addr) {
    ESP_LOGW(TAG, "Address mismatch: expected 0x%02X, got 0x%02X", this->current_tx_.addr, decoded[1]);
    return;
  }

  // BebaEvo clears bit 6: status_byte = rx[0] & 0xBF
  // If status_byte == 0xA0, the BFT control board is busy -> retry up to 3 times
  const uint8_t status_byte = decoded[0] & 0xBF;
  if (status_byte == 0xA0) {
    if (this->busy_retries_ < 3) {
      this->busy_retries_++;
      ESP_LOGD(TAG, "Board busy (0xA0) on cmd 0x%02X, retry %u/3", this->current_tx_.cmd, this->busy_retries_);
      this->transmit_frame_(this->current_tx_);
      return;
    }
    ESP_LOGW(TAG, "Board stayed busy after 3 retries (cmd=0x%02X)", this->current_tx_.cmd);
    uint8_t zero[4] = {0, 0, 0, 0};
    this->finish_active_tx_(false, zero);
    return;
  }

  uint8_t payload[4] = {0, 0, 0, 0};
  const size_t payload_bytes = (decoded.size() > 3) ? (decoded.size() - 3) : 0;
  for (size_t i = 0; i < payload_bytes && i < 4; i++) {
    payload[i] = decoded[2 + i];
  }

  this->finish_active_tx_(true, payload);
}

void BftUlinkComponent::finish_active_tx_(bool ok, const uint8_t resp[4]) {
  auto cb = std::move(this->current_tx_.callback);
  this->tx_active_ = false;
  this->update_connection_state_(ok);
  if (cb) {
    cb(ok, resp);
  }
}

void BftUlinkComponent::update_connection_state_(bool success) {
  if (success) {
    this->consecutive_failures_ = 0;
    if (!this->ulink_connected_ || !this->ulink_state_initialized_) {
      this->ulink_connected_ = true;
      this->ulink_state_initialized_ = true;
      ESP_LOGI(TAG, "U-Link communication online");
#ifdef USE_BINARY_SENSOR
      if (this->ulink_connected_sensor_ != nullptr) {
        this->ulink_connected_sensor_->publish_state(true);
      }
#endif
    }
  } else {
    if (this->consecutive_failures_ < 255) {
      this->consecutive_failures_++;
    }
    // Same threshold as BebaEvo (0x400e5fe8: 5 consecutive errors)
    if (this->consecutive_failures_ >= 5 && (this->ulink_connected_ || !this->ulink_state_initialized_)) {
      this->ulink_connected_ = false;
      this->ulink_state_initialized_ = true;
      ESP_LOGW(TAG, "U-Link communication lost (5 consecutive failures)");
#ifdef USE_BINARY_SENSOR
      if (this->ulink_connected_sensor_ != nullptr) {
        this->ulink_connected_sensor_->publish_state(false);
      }
#endif
    }
  }
}

void BftUlinkComponent::send_gate_action(GateAction action) {
  const char *name = "UNKNOWN";
  switch (action) {
    case GateAction::STOP: name = "STOP"; break;
    case GateAction::START: name = "START"; break;
    case GateAction::PEDESTRIAN: name = "PEDESTRIAN"; break;
    case GateAction::OPEN: name = "OPEN"; break;
    case GateAction::CLOSE: name = "CLOSE"; break;
    case GateAction::RADIO_2CH: name = "2CH_RADIO"; break;
  }
  ESP_LOGI(TAG, "Sending gate action: %s (0x%02X)", name, static_cast<uint8_t>(action));
  this->action_count_++;

  // Repeating Stop, Open or Close does no harm. The others may work step-by-step: if only the reply was lost,
  // a second frame would stop or reverse the gate, so they are sent once.
  const bool safe_to_repeat =
      action == GateAction::STOP || action == GateAction::OPEN || action == GateAction::CLOSE;

  UlinkTransaction tx;
  tx.cmd = ULINK_CMD_GATE_ACTION;
  tx.addr = this->board_addr_;
  tx.data[0] = static_cast<uint8_t>(action);
  tx.data_len = 1;
  tx.retries_left = safe_to_repeat ? 3 : 0;
  tx.callback = [this, name](bool ok, const uint8_t resp[4]) {
    if (ok) {
      ESP_LOGI(TAG, "Action %s ACK: [%02X %02X %02X %02X]", name, resp[0], resp[1], resp[2], resp[3]);
      this->schedule_status_poll_();
    } else {
      ESP_LOGW(TAG, "Action %s failed", name);
    }
  };
  this->enqueue_tx_(tx, true);
}

void BftUlinkComponent::read_eeprom_4bytes(uint16_t eeprom_addr, ResponseCallback cb) {
  UlinkTransaction tx;
  tx.cmd = ULINK_CMD_EEPROM_READ;
  tx.addr = this->board_addr_;
  tx.data[0] = 0x00;
  tx.data[1] = static_cast<uint8_t>((eeprom_addr >> 8) & 0xFF);
  tx.data[2] = static_cast<uint8_t>(eeprom_addr & 0xFF);
  tx.data[3] = 0x04;
  tx.data_len = 4;
  tx.retries_left = 3;
  tx.callback = [eeprom_addr, cb](bool ok, const uint8_t resp[4]) {
    if (ok) {
      ESP_LOGD(TAG, "EEPROM[0x%04X] = %02X %02X %02X %02X", eeprom_addr, resp[0], resp[1], resp[2], resp[3]);
    } else {
      ESP_LOGW(TAG, "EEPROM read failed at 0x%04X", eeprom_addr);
    }
    if (cb) cb(ok, resp);
  };
  this->enqueue_tx_(tx, cb == nullptr);
}

void BftUlinkComponent::write_eeprom_byte(uint16_t eeprom_addr, uint8_t value, ResponseCallback cb) {
  ESP_LOGI(TAG, "Writing EEPROM[0x%04X] = 0x%02X (%u)", eeprom_addr, value, value);
  UlinkTransaction tx;
  tx.cmd = ULINK_CMD_EEPROM_WRITE;
  tx.addr = this->board_addr_;
  tx.data[0] = 0x00;
  tx.data[1] = static_cast<uint8_t>((eeprom_addr >> 8) & 0xFF);
  tx.data[2] = static_cast<uint8_t>(eeprom_addr & 0xFF);
  tx.data[3] = value;
  tx.data_len = 4;
  tx.retries_left = 3;
  tx.callback = [eeprom_addr, value, cb](bool ok, const uint8_t resp[4]) {
    if (ok) {
      ESP_LOGI(TAG, "EEPROM write [0x%04X]=0x%02X OK (resp: %02X %02X %02X %02X)", eeprom_addr, value, resp[0],
               resp[1], resp[2], resp[3]);
    } else {
      ESP_LOGW(TAG, "EEPROM write [0x%04X]=0x%02X FAILED", eeprom_addr, value);
    }
    if (cb) cb(ok, resp);
  };
  this->enqueue_tx_(tx, true);
}

void BftUlinkComponent::send_raw_command(uint8_t cmd, uint8_t addr, const std::vector<uint8_t> &payload,
                                         ResponseCallback cb) {
  UlinkTransaction tx;
  tx.cmd = cmd;
  tx.addr = addr;
  tx.data_len = static_cast<uint8_t>(payload.size() > 4 ? 4 : payload.size());
  for (uint8_t i = 0; i < tx.data_len; i++) {
    tx.data[i] = payload[i];
  }
  tx.retries_left = 3;
  tx.callback = [cmd, addr, cb](bool ok, const uint8_t resp[4]) {
    if (ok) {
      ESP_LOGI(TAG, "Raw cmd 0x%02X (addr 0x%02X) -> [%02X %02X %02X %02X]", cmd, addr, resp[0], resp[1], resp[2],
               resp[3]);
    } else {
      ESP_LOGW(TAG, "Raw cmd 0x%02X (addr 0x%02X) failed", cmd, addr);
    }
    if (cb) cb(ok, resp);
  };
  this->enqueue_tx_(tx, true);
}

void BftUlinkComponent::request_board_info() {
  ESP_LOGI(TAG, "Querying BFT board identification & firmware...");

  // 1. Board ID (cmd 0x10)
  UlinkTransaction id_tx;
  id_tx.cmd = ULINK_CMD_READ_BOARD_ID;
  id_tx.addr = this->board_addr_;
  id_tx.data_len = 0;
  id_tx.retries_left = 3;
  id_tx.callback = [this](bool ok, const uint8_t resp[4]) {
    if (!ok) return;
    uint32_t bid = (static_cast<uint32_t>(resp[0]) << 24) | (static_cast<uint32_t>(resp[1]) << 16) |
                   (static_cast<uint32_t>(resp[2]) << 8) | resp[3];
    ESP_LOGI(TAG, "Board ID (cmd 0x10): %02X %02X %02X %02X", resp[0], resp[1], resp[2], resp[3]);
#ifdef USE_SENSOR
    if (this->board_id_sensor_ != nullptr) {
      this->board_id_sensor_->publish_state(static_cast<float>(bid));
    }
#endif
  };
  this->enqueue_tx_(id_tx, false);

  // 2. Auto-detect single vs dual motor from EEPROM 0x0760 (unless forced dual)
  if (!this->force_dual_motor_) {
    this->read_eeprom_4bytes(EEPROM_ADDR_MOTOR_COUNT, [this](bool ok, const uint8_t resp[4]) {
      if (!ok) return;
      bool single = (resp[0] == 1 || resp[0] == 0xFF);
      this->status_.single_motor = single;
      ESP_LOGI(TAG, "Detected motor configuration (EEPROM 0x0760=0x%02X): %s", resp[0],
               single ? "Single motor" : "Dual motor");
    });
  }

  // 3. Firmware string at EEPROM 0x0348 (16 bytes, '^'-terminated)
  std::memset(this->fw_buf_, 0, sizeof(this->fw_buf_));
  this->read_firmware_chunk_(0);

  // 4. Read initial status and alarm index
  this->schedule_status_poll_();
  this->schedule_diag_poll_();
  this->schedule_alarm_poll_();
}

void BftUlinkComponent::read_firmware_chunk_(uint8_t chunk_idx) {
  if (chunk_idx >= 4) {
    // Trim at '^' (0x5E) just like BebaEvo (0x400e694a)
    for (size_t i = 0; i < 16; i++) {
      if (this->fw_buf_[i] == '^' || this->fw_buf_[i] == '\0') {
        this->fw_buf_[i] = '\0';
        break;
      }
    }
    this->fw_buf_[16] = '\0';
    ESP_LOGI(TAG, "BFT Control Board Firmware: '%s'", this->fw_buf_);
#ifdef USE_TEXT_SENSOR
    if (this->board_firmware_sensor_ != nullptr && this->fw_buf_[0] != '\0') {
      this->board_firmware_sensor_->publish_state(std::string(this->fw_buf_));
    }
#endif
    return;
  }

  uint16_t addr = static_cast<uint16_t>(EEPROM_ADDR_FIRMWARE_HOST + chunk_idx * 4);
  this->read_eeprom_4bytes(addr, [this, chunk_idx](bool ok, const uint8_t resp[4]) {
    if (!ok) return;
    std::memcpy(&this->fw_buf_[chunk_idx * 4], resp, 4);
    this->read_firmware_chunk_(chunk_idx + 1);
  });
}

// At the end of a full close the board reports 98 or 99 for one to two seconds after 0. The gate moves at most a
// few percent per poll, so a larger jump is held back until the new value has lasted POSITION_JUMP_CONFIRM_MS.
uint8_t BftUlinkComponent::filter_position_(uint8_t previous, uint8_t reading, PositionFilter &filter) {
  const int diff = static_cast<int>(reading) - static_cast<int>(previous);
  const bool jump = previous != 0xFF && (diff > POSITION_JUMP_LIMIT || diff < -static_cast<int>(POSITION_JUMP_LIMIT));
  if (!jump) {
    filter.pending = false;
    return reading;
  }
  const uint32_t now = millis();
  if (!filter.pending) {
    filter.pending = true;
    filter.since_ms = now;
  }
  if (now - filter.since_ms < POSITION_JUMP_CONFIRM_MS) {
    return previous;
  }
  ESP_LOGD(TAG, "Position jump %u -> %u confirmed", previous, reading);
  filter.pending = false;
  return reading;
}

void BftUlinkComponent::schedule_status_poll_() {
  // 1. Read gate status (cmd 0x08)
  UlinkTransaction st;
  st.cmd = ULINK_CMD_READ_STATUS;
  st.addr = this->board_addr_;
  st.data_len = 0;
  st.retries_left = 2;
  st.callback = [this](bool ok, const uint8_t resp[4]) {
    if (!ok) return;
    // Exact bitfield layout from BebaEvo 0x400e674c..0x400e6779:
    this->status_.motor_b_dir = (resp[0] >> 7) & 0x01;
    this->status_.motor_b_phase = resp[0] & 0x7F;
    this->status_.motor_a_dir = (resp[1] >> 7) & 0x01;
    this->status_.motor_a_phase = resp[1] & 0x7F;
    this->status_.gate_phase = resp[2];
    this->status_.error_code = resp[3];
    this->status_.valid = true;

    // 2. Read Motor A position (cmd 0x05)
    UlinkTransaction ma;
    ma.cmd = ULINK_CMD_READ_MOTOR_A;
    ma.addr = this->board_addr_;
    ma.data_len = 0;
    ma.retries_left = 2;
    ma.callback = [this](bool ok_a, const uint8_t resp_a[4]) {
      if (ok_a) {
        this->status_.motor_a_pos = filter_position_(this->status_.motor_a_pos, resp_a[0], this->motor_a_pos_filter_);
      }
      if (!this->status_.single_motor) {
        // 3. Read Motor B position (cmd 0x04) for dual-motor boards
        UlinkTransaction mb;
        mb.cmd = ULINK_CMD_READ_MOTOR_B;
        mb.addr = this->board_addr_;
        mb.data_len = 0;
        mb.retries_left = 2;
        mb.callback = [this](bool ok_b, const uint8_t resp_b[4]) {
          if (ok_b) {
            this->status_.motor_b_pos =
                filter_position_(this->status_.motor_b_pos, resp_b[0], this->motor_b_pos_filter_);
          }
          this->publish_status_();
        };
        this->enqueue_tx_(mb, false);
      } else {
        this->publish_status_();
      }
    };
    this->enqueue_tx_(ma, false);
  };
  this->enqueue_tx_(st, false);
}

void BftUlinkComponent::schedule_diag_poll_() {
  // Poll inputs/diagnostics (cmd 0x06 and cmd 0x07) if sensors are attached
  bool need_diag_1 = false;
#ifdef USE_SENSOR
  need_diag_1 |= this->diag_1_sensor_ != nullptr;
#endif
#ifdef USE_BINARY_SENSOR
  need_diag_1 |= this->photocell_sensor_ != nullptr;
#endif
  if (need_diag_1) {
    UlinkTransaction d1;
    d1.cmd = ULINK_CMD_READ_DIAG_1;
    d1.addr = this->board_addr_;
    d1.data_len = 0;
    d1.retries_left = 2;
    d1.callback = [this](bool ok, const uint8_t resp[4]) {
      if (!ok) return;
      this->handle_diag_1_((static_cast<uint32_t>(resp[0]) << 24) | (static_cast<uint32_t>(resp[1]) << 16) |
                           (static_cast<uint32_t>(resp[2]) << 8) | resp[3]);
    };
    this->enqueue_tx_(d1, false);
  }
#ifdef USE_SENSOR
  if (this->diag_2_sensor_ != nullptr) {
    UlinkTransaction d2;
    d2.cmd = ULINK_CMD_READ_DIAG_2;
    d2.addr = this->board_addr_;
    d2.data_len = 0;
    d2.retries_left = 2;
    d2.callback = [this](bool ok, const uint8_t resp[4]) {
      if (!ok) return;
      uint32_t v = (static_cast<uint32_t>(resp[0]) << 24) | (static_cast<uint32_t>(resp[1]) << 16) |
                   (static_cast<uint32_t>(resp[2]) << 8) | resp[3];
      if (!this->diag_2_sensor_->has_state() || this->diag_2_sensor_->state != static_cast<float>(v)) {
        this->diag_2_sensor_->publish_state(static_cast<float>(v));
      }
    };
    this->enqueue_tx_(d2, false);
  }
#endif
}

void BftUlinkComponent::schedule_alarm_poll_() {
  // Check LastAlarm index (EEPROM 0x0387)
  this->read_eeprom_4bytes(EEPROM_ADDR_LAST_ALARM_IDX, [this](bool ok, const uint8_t resp[4]) {
    if (!ok) return;
    uint8_t idx = resp[0];
    if (!this->has_last_alarm_idx_ || idx != this->last_alarm_idx_) {
      this->has_last_alarm_idx_ = true;
      this->last_alarm_idx_ = idx;
#ifdef USE_SENSOR
      if (this->last_alarm_index_sensor_ != nullptr) {
        this->last_alarm_index_sensor_->publish_state(static_cast<float>(idx));
      }
#endif
      if (idx < ALARM_HISTORY_COUNT) {
        this->read_single_alarm_(idx);
      }
    }
  });
}

void BftUlinkComponent::handle_diag_1_(uint32_t value) {
#ifdef USE_SENSOR
  if (this->diag_1_sensor_ != nullptr &&
      (!this->diag_1_sensor_->has_state() || this->diag_1_sensor_->state != static_cast<float>(value))) {
    this->diag_1_sensor_->publish_state(static_cast<float>(value));
  }
#endif
#ifdef USE_BINARY_SENSOR
  const bool interrupted = (value & DIAG_1_PHOTOCELL) != 0;
  if (this->photocell_sensor_ != nullptr &&
      (!this->photocell_sensor_->has_state() || this->photocell_sensor_->state != interrupted)) {
    this->photocell_sensor_->publish_state(interrupted);
  }
#endif
}

void BftUlinkComponent::read_single_alarm_(uint8_t entry_idx) {
  uint16_t addr = static_cast<uint16_t>(EEPROM_ADDR_ALARM_HISTORY + entry_idx * 4);
  this->read_eeprom_4bytes(addr, [this, entry_idx](bool ok, const uint8_t resp[4]) {
    if (!ok) return;
    uint8_t err_code = resp[0];
    uint32_t action_nr = (static_cast<uint32_t>(resp[1]) << 16) | (static_cast<uint32_t>(resp[2]) << 8) | resp[3];
    ESP_LOGI(TAG, "Last Alarm [%u]: ER%02X (%s), ActionNr=%" PRIu32, entry_idx, err_code, error_description(err_code),
             action_nr);
#ifdef USE_SENSOR
    if (this->last_alarm_code_sensor_ != nullptr) {
      this->last_alarm_code_sensor_->publish_state(static_cast<float>(err_code));
    }
    if (this->last_alarm_manoeuvres_sensor_ != nullptr) {
      this->last_alarm_manoeuvres_sensor_->publish_state(static_cast<float>(action_nr));
    }
#endif
#ifdef USE_TEXT_SENSOR
    if (this->last_alarm_text_sensor_ != nullptr) {
      char buf[80];
      std::snprintf(buf, sizeof(buf), "ER%02X: %s (manoeuvre %" PRIu32 ")", err_code, error_description(err_code),
                    action_nr);
      this->last_alarm_text_sensor_->publish_state(std::string(buf));
    }
#endif
  });
}

void BftUlinkComponent::request_alarm_history() {
  if (this->reading_alarm_history_) return;
  ESP_LOGI(TAG, "Reading full alarm history (30 entries from EEPROM 0x0388)...");
  this->reading_alarm_history_ = true;
  this->alarm_history_buf_.clear();
  this->alarm_history_buf_.reserve(ALARM_HISTORY_COUNT);
  this->read_alarm_history_entry_(0);
}

void BftUlinkComponent::read_alarm_history_entry_(uint8_t entry_idx) {
  if (entry_idx >= ALARM_HISTORY_COUNT) {
    this->reading_alarm_history_ = false;
    std::string summary;
    for (const auto &e : this->alarm_history_buf_) {
      if (e.error_code == 0 && e.action_nr == 0) continue;
      char item[32];
      std::snprintf(item, sizeof(item), "#%u:ER%02X@%" PRIu32 " ", e.index, e.error_code, e.action_nr);
      if (summary.size() + std::strlen(item) < 240) {
        summary += item;
      }
      ESP_LOGI(TAG, "  Alarm[%02u]: ER%02X (%s), manoeuvres=%" PRIu32, e.index, e.error_code,
               error_description(e.error_code), e.action_nr);
    }
    if (summary.empty()) {
      summary = "No alarms";
    }
#ifdef USE_TEXT_SENSOR
    if (this->alarm_history_sensor_ != nullptr) {
      this->alarm_history_sensor_->publish_state(summary);
    }
#endif
    return;
  }

  uint16_t addr = static_cast<uint16_t>(EEPROM_ADDR_ALARM_HISTORY + entry_idx * 4);
  this->read_eeprom_4bytes(addr, [this, entry_idx](bool ok, const uint8_t resp[4]) {
    if (ok) {
      AlarmEntry e;
      e.index = entry_idx;
      e.error_code = resp[0];
      e.action_nr = (static_cast<uint32_t>(resp[1]) << 16) | (static_cast<uint32_t>(resp[2]) << 8) | resp[3];
      this->alarm_history_buf_.push_back(e);
    }
    this->read_alarm_history_entry_(entry_idx + 1);
  });
}

std::string BftUlinkComponent::format_gate_state_text_() const {
  if (!this->status_.valid) {
    return "Unknown";
  }
  char buf[80];
  if (this->status_.error_code != 0) {
    std::snprintf(buf, sizeof(buf), "Error ER%02X: %s (Gate=%u)", this->status_.error_code,
                  error_description(this->status_.error_code), this->status_.gate_phase);
    return std::string(buf);
  }
  if (!this->status_.is_stopped()) {
    std::snprintf(buf, sizeof(buf), "Moving (Dir=%u, Phase=%u, Gate=%u)", this->status_.motor_a_dir,
                  this->status_.motor_a_phase, this->status_.gate_phase);
    return std::string(buf);
  }
  if (this->status_.motor_a_pos == 0) {
    return "Closed";
  }
  if (this->status_.motor_a_pos >= 100 && this->status_.motor_a_pos != 0xFF) {
    return "Open";
  }
  std::snprintf(buf, sizeof(buf), "Idle (Gate=%u, Pos=%u)", this->status_.gate_phase, this->status_.motor_a_pos);
  return std::string(buf);
}

void BftUlinkComponent::publish_status_() {
  const auto &s = this->status_;

#ifdef USE_SENSOR
  auto pub_num = [](sensor::Sensor *sens, float val) {
    if (sens != nullptr && (!sens->has_state() || sens->state != val)) {
      sens->publish_state(val);
    }
  };
  pub_num(this->gate_state_sensor_, static_cast<float>(s.gate_phase));
  pub_num(this->error_code_sensor_, static_cast<float>(s.error_code));
  pub_num(this->motor_a_phase_sensor_, static_cast<float>(s.motor_a_phase));
  pub_num(this->motor_a_dir_sensor_, static_cast<float>(s.motor_a_dir));
  if (s.motor_a_pos != 0xFF) {
    pub_num(this->motor_a_pos_sensor_, static_cast<float>(s.motor_a_pos));
  }
  if (!s.single_motor) {
    pub_num(this->motor_b_phase_sensor_, static_cast<float>(s.motor_b_phase));
    pub_num(this->motor_b_dir_sensor_, static_cast<float>(s.motor_b_dir));
    if (s.motor_b_pos != 0xFF) {
      pub_num(this->motor_b_pos_sensor_, static_cast<float>(s.motor_b_pos));
    }
  }
#endif

#ifdef USE_BINARY_SENSOR
  bool moving = !s.is_stopped();
  if (this->moving_sensor_ != nullptr && (!this->moving_sensor_->has_state() || this->moving_sensor_->state != moving)) {
    this->moving_sensor_->publish_state(moving);
  }
  bool err = (s.error_code != 0);
  if (this->error_active_sensor_ != nullptr &&
      (!this->error_active_sensor_->has_state() || this->error_active_sensor_->state != err)) {
    this->error_active_sensor_->publish_state(err);
  }
  const bool auto_close = s.gate_phase == GATE_STATE_AUTO_CLOSE_PENDING;
  if (this->auto_close_pending_sensor_ != nullptr &&
      (!this->auto_close_pending_sensor_->has_state() || this->auto_close_pending_sensor_->state != auto_close)) {
    this->auto_close_pending_sensor_->publish_state(auto_close);
  }
#endif

#ifdef USE_TEXT_SENSOR
  if (this->gate_state_text_sensor_ != nullptr) {
    std::string txt = this->format_gate_state_text_();
    if (!this->gate_state_text_sensor_->has_state() || this->gate_state_text_sensor_->state != txt) {
      this->gate_state_text_sensor_->publish_state(txt);
    }
  }
#endif

  for (auto &cb : this->status_callbacks_) {
    cb(s);
  }
}

}  // namespace bft_ulink
}  // namespace esphome
