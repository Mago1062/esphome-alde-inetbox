#include "alde_inetbox.h"

#ifdef USE_ESP32

#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include <esp_timer.h>
#include <esp_idf_version.h>
#include <algorithm>
#include <cstring>
#include <string>

namespace esphome {
namespace alde_inetbox {

static const char *const TAG = "alde_inetbox";

static const uint8_t ID_INETBOX_STATUS = 0x18;  // published by the iNet box: FE (idle) / FF (command ready)
static const uint8_t PID_3C = 0x3C;
static const uint8_t PID_3D = 0x7D;
static const uint8_t NAD_INETBOX = 0x03;
static const uint8_t NAD_BROADCAST = 0x7F;

static std::string hex_str(const uint8_t *d, size_t n) {
  std::string s;
  char t[4];
  for (size_t i = 0; i < n; i++) {
    snprintf(t, sizeof(t), i ? " %02X" : "%02X", d[i]);
    s += t;
  }
  return s;
}

// ------------------------------------------------------------------ helper

uint8_t AldeInetbox::make_pid_(uint8_t id) {
  id &= 0x3F;
  uint8_t p0 = ((id >> 0) ^ (id >> 1) ^ (id >> 2) ^ (id >> 4)) & 1;
  uint8_t p1 = (~((id >> 1) ^ (id >> 3) ^ (id >> 4) ^ (id >> 5))) & 1;
  return (uint8_t) (id | (p0 << 6) | (p1 << 7));
}

bool AldeInetbox::pid_ok_(uint8_t pid) { return make_pid_(pid & 0x3F) == pid; }

uint8_t AldeInetbox::lin_checksum_(const uint8_t *d, int n, uint16_t start) {
  uint16_t s = start;
  for (int k = 0; k < n; k++) {
    s += d[k];
    if (s > 0xFF)
      s -= 0xFF;
  }
  return (uint8_t) (~s & 0xFF);
}

// End-around-carry sum: for "54 01 ..." messages (from type to end) it must equal 0xAA
uint8_t AldeInetbox::ones_sum_(const uint8_t *d, size_t n) {
  uint16_t s = 0;
  for (size_t k = 0; k < n; k++) {
    s += d[k];
    if (s > 0xFF)
      s -= 0xFF;
  }
  return (uint8_t) s;
}

// ------------------------------------------------------------------ setup

void AldeInetbox::setup() {
  uart_config_t cfg = {};
  cfg.baud_rate = 9600;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
#if ESP_IDF_VERSION_MAJOR >= 5
  cfg.source_clk = UART_SCLK_DEFAULT;
#else
  cfg.source_clk = UART_SCLK_APB;
#endif

  esp_err_t err = uart_driver_install(this->uart_num_, 2048, 0, 64, &this->uart_queue_, 0);
  if (err == ESP_OK)
    err = uart_param_config(this->uart_num_, &cfg);
  if (err == ESP_OK)
    err = uart_set_pin(this->uart_num_, this->tx_pin_, this->rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "UART initialisation failed: %d", err);
    this->mark_failed();
    return;
  }
  // one interrupt per received byte: needed to answer headers in time
  uart_set_rx_full_threshold(this->uart_num_, 1);
  uart_set_rx_timeout(this->uart_num_, 1);

  xTaskCreatePinnedToCore(AldeInetbox::task_entry_, "alde_lin", 6144, this, 18, &this->task_, 1);
}

void AldeInetbox::dump_config() {
  ESP_LOGCONFIG(TAG, "Alde iNet box:");
  ESP_LOGCONFIG(TAG, "  UART%d  TX GPIO%d  RX GPIO%d  9600 baud", (int) this->uart_num_, this->tx_pin_,
                this->rx_pin_);
  ESP_LOGCONFIG(TAG, "  Mode: %s", this->emulate_ ? "iNet box EMULATION (disconnect the original iNet box!)"
                                                     : "listen only");
}

// ------------------------------------------------------------------ getters / commands

BusState AldeInetbox::get_state() {
  BusState s;
  taskENTER_CRITICAL(&this->lock_);
  s = this->state_;
  taskEXIT_CRITICAL(&this->lock_);
  return s;
}

bool AldeInetbox::is_bus_active() {
  uint32_t t = this->get_state().last_frame_ms;
  return t != 0 && (millis() - t) < 5000;
}

bool AldeInetbox::is_panel_connected() {
  uint32_t t = this->get_state().last_panel_contact_ms;
  return t != 0 && (millis() - t) < 30000;
}

bool AldeInetbox::is_command_pending() {
  taskENTER_CRITICAL(&this->lock_);
  bool p = this->pending_;
  taskEXIT_CRITICAL(&this->lock_);
  return p;
}

Desired AldeInetbox::current_as_desired_locked_() {
  Desired d;
  const BusState &s = this->state_;
  d.on = s.has_status ? s.status_on : 1;
  d.target = std::isnan(s.target_temp) ? 20.0f : s.target_temp;
  if (std::isnan(s.boiler_setpoint) || s.boiler_setpoint < 1.0f)
    d.water = 0x00;
  else if (s.boiler_setpoint < 57.0f)
    d.water = 0x64;
  else
    d.water = 0xC8;
  d.el = std::isnan(s.electric_w) ? 0 : (uint8_t) std::lround(s.electric_w / 100.0f);
  d.gas = (s.mode == 0x01 || s.mode == 0x04) ? 0x37 : 0x00;
  d.priority = s.has_status ? s.status_b9 : 0x00;
  return d;
}

void AldeInetbox::modify_desired_(int what, float fval, int ival) {
  if (!this->emulate_) {
    ESP_LOGW(TAG, "Command ignored: emulate_inetbox is false (listen-only mode)");
    return;
  }
  taskENTER_CRITICAL(&this->lock_);
  if (!this->pending_)
    this->desired_ = this->current_as_desired_locked_();
  switch (what) {
    case 0:
      this->desired_.target = fval;
      break;
    case 1:
      this->desired_.water = ival == 0 ? 0x00 : (ival == 1 ? 0x64 : 0xC8);
      break;
    case 2:
      this->desired_.gas = ival & 0x100 ? 0x37 : 0x00;
      this->desired_.el = (uint8_t) ((ival & 0xFF) * 10);
      break;
    case 3:
      this->desired_.on = ival ? 1 : 0;
      break;
    case 4:
      this->desired_.priority = ival ? 0x01 : 0x00;
      break;
  }
  this->pending_ = true;
  this->desired_seq_++;
  Desired d = this->desired_;
  taskEXIT_CRITICAL(&this->lock_);
  ESP_LOGI(TAG, "New command queued: on=%d temp=%.1f water=0x%02X electric=%d00W gas=0x%02X prio=%d", d.on,
           d.target, d.water, d.el, d.gas, d.priority);
}

void AldeInetbox::set_target_temp(float t) {
  t = std::max(5.0f, std::min(30.0f, t));
  t = std::round(t * 2.0f) / 2.0f;
  this->modify_desired_(0, t, 0);
}
void AldeInetbox::set_water_mode(int m) { this->modify_desired_(1, 0, std::max(0, std::min(2, m))); }
void AldeInetbox::set_energy(bool gas, int kw) {
  kw = std::max(0, std::min(3, kw));
  this->modify_desired_(2, 0, (gas ? 0x100 : 0) | kw);
}
void AldeInetbox::set_on(bool on) { this->modify_desired_(3, 0, on ? 1 : 0); }
void AldeInetbox::set_priority(bool gas) { this->modify_desired_(4, 0, gas ? 1 : 0); }

// ------------------------------------------------------------------ LIN task

void AldeInetbox::task_entry_(void *arg) { static_cast<AldeInetbox *>(arg)->task_loop_(); }

void AldeInetbox::task_loop_() {
  uart_event_t ev;
  uint8_t buf[128];
  for (;;) {
    if (xQueueReceive(this->uart_queue_, &ev, portMAX_DELAY) != pdTRUE)
      continue;
    int64_t now = esp_timer_get_time();
    switch (ev.type) {
      case UART_DATA: {
        size_t avail = 0;
        uart_get_buffered_data_len(this->uart_num_, &avail);
        while (avail > 0) {
          int n = uart_read_bytes(this->uart_num_, buf, std::min(avail, sizeof(buf)), 0);
          if (n <= 0)
            break;
          for (int i = 0; i < n; i++)
            this->process_byte_(buf[i], now);
          avail -= (size_t) n;
        }
        break;
      }
      case UART_BREAK:
        this->break_flag_ = true;
        if (this->rx_state_ == RxState::DATA)
          this->rx_state_ = RxState::IDLE;
        break;
      case UART_FIFO_OVF:
      case UART_BUFFER_FULL:
        ESP_LOGW(TAG, "Overflow UART");
        uart_flush_input(this->uart_num_);
        xQueueReset(this->uart_queue_);
        this->rx_state_ = RxState::IDLE;
        this->echo_skip_ = 0;
        break;
      default:
        break;
    }
  }
}

void AldeInetbox::process_byte_(uint8_t b, int64_t now_us) {
  // bytes we transmit are echoed back by the transceiver: skip them
  if (this->echo_skip_ > 0) {
    this->echo_skip_--;
    this->prev_byte_ = b;
    this->last_byte_us_ = now_us;
    return;
  }
  // long gap: a header without response has ended
  if (this->rx_state_ == RxState::DATA && (now_us - this->last_byte_us_) > 6000)
    this->rx_state_ = RxState::IDLE;
  this->last_byte_us_ = now_us;

  // sync 0x55 after a break = start of a header
  if (b == 0x55 && (this->break_flag_ || (this->prev_byte_ == 0x00 && this->rx_state_ == RxState::IDLE))) {
    this->break_flag_ = false;
    this->rx_state_ = RxState::PID;
    this->prev_byte_ = b;
    return;
  }

  switch (this->rx_state_) {
    case RxState::PID:
      if (pid_ok_(b)) {
        this->headers_seen_++;
        this->cur_pid_ = b;
        this->data_len_ = 0;
        this->rx_state_ = RxState::DATA;
        this->on_header_(b);  // may respond immediately and set the state back to IDLE
      } else {
        this->rx_state_ = RxState::IDLE;
      }
      break;
    case RxState::DATA:
      this->data_[this->data_len_++] = b;
      if (this->data_len_ == 9) {
        uint8_t id = this->cur_pid_ & 0x3F;
        uint8_t c = this->data_[8];
        bool ok = (c == lin_checksum_(this->data_, 8, 0)) ||
                  (id < 0x3C && c == lin_checksum_(this->data_, 8, this->cur_pid_));
        this->rx_state_ = RxState::IDLE;
        if (ok) {
          this->frames_ok_++;
          this->on_frame_(this->cur_pid_, this->data_);
        }
      }
      break;
    default:
      break;
  }
  this->prev_byte_ = b;
}

void AldeInetbox::send_response_(const uint8_t *data8, uint8_t pid, bool enhanced) {
  uint8_t out[9];
  memcpy(out, data8, 8);
  out[8] = lin_checksum_(data8, 8, enhanced ? pid : 0);
  this->echo_skip_ = 9;
  uart_write_bytes(this->uart_num_, (const char *) out, 9);
  this->rx_state_ = RxState::IDLE;
}

void AldeInetbox::on_header_(uint8_t pid) {
  if (!this->emulate_)
    return;

  if (pid == make_pid_(ID_INETBOX_STATUS)) {
    taskENTER_CRITICAL(&this->lock_);
    bool p = this->pending_;
    taskEXIT_CRITICAL(&this->lock_);
    uint8_t d[8] = {(uint8_t) (p ? 0xFF : 0xFE), 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    this->send_response_(d, pid, true);
    return;
  }

  if (pid == PID_3D && !this->tx_queue_.empty()) {
    std::array<uint8_t, 8> fr = this->tx_queue_.front();
    this->tx_queue_.pop_front();
    this->send_response_(fr.data(), pid, false);
    if (this->tx_queue_.empty() && this->cmd_in_flight_) {
      this->cmd_in_flight_ = false;
      taskENTER_CRITICAL(&this->lock_);
      if (this->cmd_seq_built_ == this->desired_seq_)
        this->pending_ = false;
      taskEXIT_CRITICAL(&this->lock_);
      ESP_LOGI(TAG, "Command sent to the panel (counter 0x%02X)", this->cmd_counter_built_);
    }
  }
}

// ------------------------------------------------------------------ complete frames

void AldeInetbox::on_frame_(uint8_t pid, const uint8_t *d) {
  uint8_t id = pid & 0x3F;
  uint32_t now = millis();

  if (id == 0x3C) {
    this->on_master_request_(d);
  } else if (id == 0x3D) {
    this->on_slave_response_3d_(d);
  }

  taskENTER_CRITICAL(&this->lock_);
  BusState &s = this->state_;
  s.last_frame_ms = now;
  switch (id) {
    case 0x03:
      s.target_temp = k2c_(d[0], d[1]);
      break;
    case 0x04:
      s.boiler_setpoint = k2c_(d[0], d[1]);
      break;
    case 0x05:
      s.mode = d[0];
      s.battery_v = d[2] / 10.0f;
      break;
    case 0x06:
      s.electric_w = (float) ((uint16_t) d[0] | ((uint16_t) d[1] << 8));
      break;
    case 0x07:
      s.room_temp = k2c_(d[0], d[1]);
      break;
    case 0x13:
      s.pcb_temp = k2c_(d[0], d[1]);
      break;
    case 0x15:
      s.mains_v = (float) ((uint16_t) d[4] | ((uint16_t) d[5] << 8)) / 10.0f;
      break;
    case 0x16:
      s.water_temp = k2c_(d[4], d[5]);
      break;
    case 0x1B:
      s.heater_temp = k2c_(d[0], d[1]);
      s.fan_rpm = d[6] * 32.0f;
      break;
    default:
      break;
  }
  taskEXIT_CRITICAL(&this->lock_);
}

// Panel (master) requests on frame 3C: LIN transport layer
void AldeInetbox::on_master_request_(const uint8_t *d) {
  uint8_t nad = d[0];
  uint8_t pci = d[1];
  uint8_t type = pci >> 4;

  if (type == 0x0 || type == 0x1) {
    // new request: discard any pending responses
    this->tx_queue_.clear();
    this->cmd_in_flight_ = false;
    this->rx3c_active_ = false;
  }
  if (nad != NAD_INETBOX && nad != NAD_BROADCAST)
    return;

  if (type == 0x0) {
    uint8_t len = pci & 0x0F;
    if (len == 0 || len > 6)
      return;
    std::vector<uint8_t> msg(d + 2, d + 2 + len);
    this->handle_request_(nad, msg);
  } else if (type == 0x1) {
    this->rx3c_len_ = ((size_t) (pci & 0x0F) << 8) | d[2];
    this->rx3c_.assign(d + 3, d + 8);
    this->rx3c_sn_ = 1;
    this->rx3c_nad_ = nad;
    this->rx3c_active_ = true;
  } else if (type == 0x2 && this->rx3c_active_ && nad == this->rx3c_nad_) {
    if ((pci & 0x0F) != (this->rx3c_sn_ & 0x0F)) {
      this->rx3c_active_ = false;
      return;
    }
    this->rx3c_sn_++;
    this->rx3c_.insert(this->rx3c_.end(), d + 2, d + 8);
    if (this->rx3c_.size() >= this->rx3c_len_) {
      this->rx3c_.resize(this->rx3c_len_);
      this->rx3c_active_ = false;
      this->handle_request_(nad, this->rx3c_);
    }
  }
}

// Responses of other slaves on 3D: in listen mode this shows the commands of the original iNet box
void AldeInetbox::on_slave_response_3d_(const uint8_t *d) {
  if (d[0] != NAD_INETBOX)
    return;
  uint8_t pci = d[1];
  uint8_t type = pci >> 4;
  if (type == 0x1) {
    this->rx3d_len_ = ((size_t) (pci & 0x0F) << 8) | d[2];
    this->rx3d_.assign(d + 3, d + 8);
    this->rx3d_sn_ = 1;
    this->rx3d_active_ = true;
  } else if (type == 0x2 && this->rx3d_active_) {
    if ((pci & 0x0F) != (this->rx3d_sn_ & 0x0F)) {
      this->rx3d_active_ = false;
      return;
    }
    this->rx3d_sn_++;
    this->rx3d_.insert(this->rx3d_.end(), d + 2, d + 8);
    if (this->rx3d_.size() >= this->rx3d_len_) {
      this->rx3d_.resize(this->rx3d_len_);
      this->rx3d_active_ = false;
      if (!this->rx3d_.empty() && this->rx3d_[0] == 0xFA)
        this->handle_status_(this->rx3d_, false);
    }
  }
}

void AldeInetbox::handle_request_(uint8_t nad, const std::vector<uint8_t> &msg) {
  if (msg.empty())
    return;
  uint8_t sid = msg[0];

  // Identification: the panel looks for supplier 0x4617 (Truma), function 0x1F00 (iNet box)
  if (sid == 0xB2) {
    if (msg.size() >= 6 && msg[2] == 0x17 && msg[3] == 0x46 && msg[4] == 0x00 && msg[5] == 0x1F) {
      taskENTER_CRITICAL(&this->lock_);
      this->state_.last_panel_contact_ms = millis();
      taskEXIT_CRITICAL(&this->lock_);
      if (!this->emulate_)
        return;
      if (msg[1] == 0x00) {
        // identifier 0x00: product identification
        this->queue_tp_({0xF2, 0x17, 0x46, 0x00, 0x1F, 0x00});
      } else if (msg[1] == 0x20 && nad == NAD_INETBOX) {
        // identifier 0x20: software version, shown in the panel Service menu (3.1.5 = original iNet box)
        this->queue_tp_({0xF2, 0x03, 0x01, 0x05});
      }
    }
    return;
  }
  if (nad != NAD_INETBOX)
    return;

  taskENTER_CRITICAL(&this->lock_);
  this->state_.last_panel_contact_ms = millis();
  taskEXIT_CRITICAL(&this->lock_);

  switch (sid) {
    case 0xB9:  // periodic request
      if (this->emulate_)
        this->queue_tp_({0xF9, 0x00});
      break;
    case 0xBB:  // status sent by the panel to the iNet box
      this->handle_status_(msg, true);
      if (this->emulate_)
        this->queue_tp_({0xFB});
      break;
    case 0xBA:  // the panel requests the command (after ID 0x18 = FF)
      if (this->emulate_) {
        std::vector<uint8_t> cmd = this->build_command_();
        this->queue_tp_(cmd);
        this->cmd_in_flight_ = true;
      }
      break;
    default:
      ESP_LOGW(TAG, "Unknown request for the iNet box: %s", hex_str(msg.data(), msg.size()).c_str());
      break;
  }
}

// Messages "... 22 FF FF FF 54 01 <type> <type> <counter> <checksum> <data>"
void AldeInetbox::handle_status_(const std::vector<uint8_t> &msg, bool from_panel) {
  if (msg.size() < 17 || msg[11] != 0x54 || msg[12] != 0x01)
    return;
  const uint8_t *body = msg.data() + 13;
  size_t blen = msg.size() - 13;
  uint8_t t0 = body[0], t1 = body[1], cnt = body[2];
  if (ones_sum_(body, blen) != 0xAA)
    ESP_LOGW(TAG, "Bad checksum in message %02X %02X", t0, t1);

  if (!from_panel) {
    // command from the original iNet box (listen mode)
    ESP_LOGI(TAG, "Original iNet box command: %s", hex_str(body, blen).c_str());
    taskENTER_CRITICAL(&this->lock_);
    this->state_.has_counter = true;
    this->state_.last_counter = cnt;
    taskEXIT_CRITICAL(&this->lock_);
    return;
  }

  if (t0 == 0x1C && t1 == 0x51 && blen >= 4 + 18) {
    const uint8_t *p = body + 4;
    taskENTER_CRITICAL(&this->lock_);
    this->state_.has_status = true;
    this->state_.status_on = p[0];
    this->state_.status_b9 = p[9];
    this->state_.status_b10 = p[10];
    this->state_.status_b11 = p[11];
    this->state_.status_version = p[15];
    taskEXIT_CRITICAL(&this->lock_);
    ESP_LOGD(TAG, "Panel status 1C51: %s", hex_str(p, blen - 4).c_str());
  } else if (t0 == 0x24 && t1 == 0x53 && blen >= 4 + 29) {
    const uint8_t *p = body + 4;
    taskENTER_CRITICAL(&this->lock_);
    this->state_.has_sensor_info = true;
    this->state_.sensor_in_use = p[15] ? 1 : 2;
    this->state_.day_zone = p[26] != 0;
    this->state_.sensors_mask = p[28];
    taskEXIT_CRITICAL(&this->lock_);
  } else if (t0 == 0x02 && t1 == 0x0D) {
    // panel acknowledgement: echoes the counter of the last received command
    taskENTER_CRITICAL(&this->lock_);
    this->state_.has_counter = true;
    this->state_.last_counter = cnt;
    this->state_.last_ack_ms = millis();
    taskEXIT_CRITICAL(&this->lock_);
    ESP_LOGI(TAG, "Panel acknowledged command 0x%02X", cnt);
  } else {
    ESP_LOGD(TAG, "Panel message %02X %02X: %s", t0, t1, hex_str(body, blen).c_str());
  }
}

std::vector<uint8_t> AldeInetbox::build_command_() {
  Desired d;
  uint8_t ver, b10, b11, cnt;
  taskENTER_CRITICAL(&this->lock_);
  d = this->pending_ ? this->desired_ : this->current_as_desired_locked_();
  ver = this->state_.status_version;
  b10 = this->state_.status_b10;
  b11 = this->state_.status_b11;
  cnt = (uint8_t) ((this->state_.has_counter ? this->state_.last_counter : 0x00) + 2);
  this->state_.has_counter = true;
  this->state_.last_counter = cnt;
  this->cmd_seq_built_ = this->desired_seq_;
  taskEXIT_CRITICAL(&this->lock_);
  this->cmd_counter_built_ = cnt;

  uint16_t k = (uint16_t) std::lround((d.target + 273.0f) * 10.0f);
  std::vector<uint8_t> body = {0x10, 0x50, cnt, 0x00, d.on, 0x00, (uint8_t) (k & 0xFF), (uint8_t) (k >> 8),
                               0xFF, 0xFF, d.water, d.el, d.gas, d.priority, b10, b11,
                               0xFF, 0xFF, 0xFF, ver, 0x00, 0x00, 0x00, 0x00};
  for (int c = 0; c < 256; c++) {
    body[3] = (uint8_t) c;
    if (ones_sum_(body.data(), body.size()) == 0xAA)
      break;
  }
  std::vector<uint8_t> msg = {0xFA, 0x00, 0x1F, 0x00, (uint8_t) (body.size() + 2), 0x00, 0x00,
                              0x22, 0xFF, 0xFF, 0xFF, 0x54, 0x01};
  msg.insert(msg.end(), body.begin(), body.end());
  ESP_LOGI(TAG, "Sending command: %s", hex_str(body.data(), body.size()).c_str());
  return msg;
}

// Split a message into 3D frames (single frame or first + consecutive frames)
void AldeInetbox::queue_tp_(const std::vector<uint8_t> &payload) {
  std::array<uint8_t, 8> fr;
  if (payload.size() <= 6) {
    fr.fill(0xFF);
    fr[0] = NAD_INETBOX;
    fr[1] = (uint8_t) payload.size();
    for (size_t i = 0; i < payload.size(); i++)
      fr[2 + i] = payload[i];
    this->tx_queue_.push_back(fr);
    return;
  }
  size_t len = payload.size();
  fr[0] = NAD_INETBOX;
  fr[1] = (uint8_t) (0x10 | ((len >> 8) & 0x0F));
  fr[2] = (uint8_t) (len & 0xFF);
  for (int i = 0; i < 5; i++)
    fr[3 + i] = payload[i];
  this->tx_queue_.push_back(fr);
  size_t pos = 5;
  uint8_t sn = 1;
  while (pos < len) {
    fr.fill(0xFF);
    fr[0] = NAD_INETBOX;
    fr[1] = (uint8_t) (0x20 | (sn & 0x0F));
    for (int i = 0; i < 6 && pos < len; i++)
      fr[2 + i] = payload[pos++];
    this->tx_queue_.push_back(fr);
    sn++;
  }
}

}  // namespace alde_inetbox
}  // namespace esphome

#endif  // USE_ESP32
