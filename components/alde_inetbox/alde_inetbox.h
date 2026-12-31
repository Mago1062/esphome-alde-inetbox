#pragma once

// Alde Compact 3020 HE + iNet-ready control panel: Truma iNet box emulation on the LIN bus (9600 baud).
// Protocol reverse-engineered from bus logs with an original iNet box (v3.1.5), panel s737R300A416, heater R027.

#include "esphome/core/component.h"

#ifdef USE_ESP32

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <driver/uart.h>

#include <array>
#include <cmath>
#include <deque>
#include <vector>

namespace esphome {
namespace alde_inetbox {

// State read from the bus (written by the LIN task, read by the ESPHome loop)
struct BusState {
  uint32_t last_frame_ms{0};
  float target_temp{NAN};      // ID 03
  float boiler_setpoint{NAN};  // ID 04 (0 = off, 50 = normal, 65 = boost)
  uint8_t mode{0xFF};          // ID 05 byte 0: 00 off, 01 gas, 02 electric, 04 gas+electric
  float battery_v{NAN};        // ID 05 byte 2 / 10
  float electric_w{NAN};       // ID 06
  float room_temp{NAN};        // ID 07
  float pcb_temp{NAN};         // ID 13
  float mains_v{NAN};          // ID 15 byte 4-5 / 10 (to be confirmed)
  float water_temp{NAN};       // ID 16 byte 4-5
  float heater_temp{NAN};      // ID 1B byte 0-1
  float fan_rpm{NAN};          // ID 1B byte 6 * 32
  // Status sent by the panel to the iNet box (message 1C 51)
  bool has_status{false};
  uint8_t status_on{1};
  uint8_t status_version{0};
  uint8_t status_b9{0x00}, status_b10{0x00}, status_b11{0x64};
  // Room sensors (message 24 53): byte 15 sensor in use (1 = sensor 1), byte 26 day zone, byte 28 sensors bitmask
  bool has_sensor_info{false};
  uint8_t sensor_in_use{0};   // 1 or 2
  bool day_zone{true};
  uint8_t sensors_mask{0};    // bit0 = sensor 1, bit1 = sensor 2
  // Command message counter
  bool has_counter{false};
  uint8_t last_counter{0};
  uint32_t last_ack_ms{0};
  // The panel talks to us (identification / B9 / BB)
  uint32_t last_panel_contact_ms{0};
};

struct Desired {
  uint8_t on{1};
  float target{20.0f};
  uint8_t water{0x00};  // 0x00 off, 0x64 normal, 0xC8 boost
  uint8_t el{0x00};     // electric power in units of 100 W (0x0A = 1 kW)
  uint8_t gas{0x00};    // 0x00 off, 0x37 on
  uint8_t priority{0x00};  // byte 9: 0x00 electric first, 0x01 gas first
};

class AldeInetbox : public Component {
 public:
  void set_pins(int tx, int rx) {
    this->tx_pin_ = tx;
    this->rx_pin_ = rx;
  }
  void set_uart_num(int n) { this->uart_num_ = (uart_port_t) n; }
  void set_emulate(bool e) { this->emulate_ = e; }

  void setup() override;
  void loop() override {}
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // ---- getters (thread-safe) ----
  BusState get_state();
  bool is_bus_active();
  bool is_panel_connected();
  bool is_command_pending();
  bool is_emulating() const { return this->emulate_; }
  float get_target_temp() { return this->get_state().target_temp; }
  float get_room_temp() { return this->get_state().room_temp; }
  float get_boiler_setpoint() { return this->get_state().boiler_setpoint; }
  int get_mode() { return this->get_state().mode; }
  float get_electric_power() { return this->get_state().electric_w; }
  float get_battery_voltage() { return this->get_state().battery_v; }
  float get_heater_temp() { return this->get_state().heater_temp; }
  float get_water_temp() { return this->get_state().water_temp; }
  float get_pcb_temp() { return this->get_state().pcb_temp; }
  float get_fan_rpm() { return this->get_state().fan_rpm; }
  float get_mains_voltage() { return this->get_state().mains_v; }
  bool get_on() { return this->get_state().status_on != 0; }
  // heat source priority from status 1C 51 byte 9: 0 = electric, 1 = gas, -1 = unknown
  // 1 or 2 = room sensor used for regulation, -1 = unknown
  int get_sensor_in_use() {
    BusState st = this->get_state();
    return st.has_sensor_info ? (int) st.sensor_in_use : -1;
  }
  // 1 = day zone, 0 = night zone, -1 = unknown
  int get_day_zone() {
    BusState st = this->get_state();
    return st.has_sensor_info ? (st.day_zone ? 1 : 0) : -1;
  }
  // bitmask of connected room sensors (bit0 = sensor 1, bit1 = sensor 2), -1 = unknown
  int get_sensors_mask() {
    BusState st = this->get_state();
    return st.has_sensor_info ? (int) st.sensors_mask : -1;
  }
  int get_priority() {
    BusState st = this->get_state();
    return st.has_status ? (int) st.status_b9 : -1;
  }

  // ---- commands (only work with emulate_inetbox: true) ----
  void set_target_temp(float t);
  void set_water_mode(int m);  // 0 off, 1 normal, 2 boost
  void set_energy(bool gas, int kw);
  void set_on(bool on);
  void set_priority(bool gas);  // true = gas first, false = electric first

 protected:
  static void task_entry_(void *arg);
  void task_loop_();
  void process_byte_(uint8_t b, int64_t now_us);
  void on_header_(uint8_t pid);
  void on_frame_(uint8_t pid, const uint8_t *d);
  void on_master_request_(const uint8_t *d);
  void on_slave_response_3d_(const uint8_t *d);
  void handle_request_(uint8_t nad, const std::vector<uint8_t> &msg);
  void handle_status_(const std::vector<uint8_t> &msg, bool from_panel);
  void queue_tp_(const std::vector<uint8_t> &payload);
  void send_response_(const uint8_t *data8, uint8_t pid, bool enhanced);
  std::vector<uint8_t> build_command_();
  Desired current_as_desired_locked_();
  void modify_desired_(int what, float fval, int ival);

  static bool pid_ok_(uint8_t pid);
  static uint8_t make_pid_(uint8_t id);
  static uint8_t lin_checksum_(const uint8_t *d, int n, uint16_t start);
  static uint8_t ones_sum_(const uint8_t *d, size_t n);
  static float k2c_(uint8_t lo, uint8_t hi) {
    return (float) ((uint16_t) lo | ((uint16_t) hi << 8)) / 10.0f - 273.0f;
  }

  int tx_pin_{17};
  int rx_pin_{16};
  uart_port_t uart_num_{UART_NUM_2};
  bool emulate_{false};
  QueueHandle_t uart_queue_{nullptr};
  TaskHandle_t task_{nullptr};
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;

  // ---- LIN parser (LIN task only) ----
  enum class RxState { IDLE, PID, DATA };
  RxState rx_state_{RxState::IDLE};
  bool break_flag_{false};
  uint8_t prev_byte_{0xFF};
  int64_t last_byte_us_{0};
  uint8_t cur_pid_{0};
  uint8_t data_[9];
  int data_len_{0};
  int echo_skip_{0};
  uint32_t headers_seen_{0};
  uint32_t frames_ok_{0};

  // ---- transport layer (LIN task only) ----
  std::vector<uint8_t> rx3c_;
  size_t rx3c_len_{0};
  uint8_t rx3c_sn_{0};
  uint8_t rx3c_nad_{0};
  bool rx3c_active_{false};
  std::vector<uint8_t> rx3d_;
  size_t rx3d_len_{0};
  uint8_t rx3d_sn_{0};
  bool rx3d_active_{false};
  std::deque<std::array<uint8_t, 8>> tx_queue_;
  bool cmd_in_flight_{false};
  uint32_t cmd_seq_built_{0};
  uint8_t cmd_counter_built_{0};

  // ---- shared state (protected by lock_) ----
  BusState state_;
  bool pending_{false};
  uint32_t desired_seq_{0};
  Desired desired_{};
};

}  // namespace alde_inetbox
}  // namespace esphome

#endif  // USE_ESP32
