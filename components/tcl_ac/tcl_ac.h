#pragma once

#include "esphome/core/defines.h"
#include "esphome/core/component.h"
#include "esphome/components/climate/climate.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/uart/uart.h"
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif
#include "tcl_ac_energy.h"
#include "tcl_ac_thermal.h"
#include <string>
#include <vector>

namespace esphome {
namespace tcl_ac {

// Byte layouts are documented in PROTOCOL.md. Offsets named "packet[n]" count from
// the 0xBB header, offsets named "payload[n]" count from the first data byte (packet[5]).

// ─── Framing ────────────────────────────────────────────────────────────────
static const uint8_t HEADER_BYTE = 0xBB;
static const uint8_t DIR_MCU_TO_AC_1 = 0x00;
static const uint8_t DIR_MCU_TO_AC_2 = 0x01;
static const uint8_t DIR_AC_TO_MCU_1 = 0x01;
static const uint8_t DIR_AC_TO_MCU_2 = 0x00;

static const uint8_t CMD_SET = 0x03;   // MCU→AC set (38 bytes) / AC→MCU status (61 bytes)
static const uint8_t CMD_POLL = 0x04;  // MCU→AC poll (31 bytes) / AC→MCU status (61 bytes)
static const uint8_t CMD_ENERGY = 0x0A;  // MCU→AC diagnostics query (9 bytes) / AC→MCU energy (51 bytes)

static const size_t SET_PACKET_SIZE = 38;
static const size_t POLL_PACKET_SIZE = 31;
static const size_t STATUS_PAYLOAD_SIZE = 55;
static const size_t ENERGY_PAYLOAD_SIZE = 45;

static const size_t RX_BUFFER_MAX = 128;       // largest AC response is 61 bytes
static const uint32_t PACKET_TIMEOUT = 500;    // ms, discard a stale incomplete packet
static const uint32_t POLL_INTERVAL = 5000;    // ms
static const uint32_t SET_HOLD_TIME = 3000;    // ms, ignore reported settings after a SET
static const uint32_t RESPONSE_TIMEOUT = 1000; // ms, the AC normally answers within 350 ms
static const uint32_t TX_GAP = 100;            // ms of silence after an answer before the next request
static const uint32_t ENERGY_POLL_INTERVAL = 60000;  // ms, the energy counter latches every 120 s
static const uint8_t SET_RETRIES = 2;

// ─── SET packet[7] ──────────────────────────────────────────────────────────
static const uint8_t SET_ECO = 0x80;
static const uint8_t SET_DISPLAY = 0x40;
static const uint8_t SET_BEEPER = 0x20;
static const uint8_t SET_POWER = 0x04;

// ─── SET packet[8]: mode (bits 0-3) + flags ─────────────────────────────────
static const uint8_t SET_QUIET = 0x80;
static const uint8_t SET_TURBO = 0x40;
static const uint8_t SET_HEALTH = 0x20;
static const uint8_t SET_COMFORT = 0x10;
static const uint8_t MODE_HEAT = 0x01;
static const uint8_t MODE_DRY = 0x02;
static const uint8_t MODE_COOL = 0x03;
static const uint8_t MODE_FAN_ONLY = 0x07;
static const uint8_t MODE_AUTO = 0x08;

// ─── SET packet[10] / packet[11] ────────────────────────────────────────────
// Five real speeds, slowest to fastest: LOW, MIDDLE, MEDIUM, HIGH, FOCUS. 2 and 4 act like LOW.
static const uint8_t FAN_AUTO = 0x00;
static const uint8_t FAN_LOW = 0x01;
static const uint8_t FAN_MED = 0x03;
static const uint8_t FAN_FOCUS = 0x05;
static const uint8_t FAN_MIDDLE = 0x06;
static const uint8_t FAN_HIGH = 0x07;
static const uint8_t VERT_SWING_ENABLE = 0x38;
static const uint8_t HORIZ_SWING_ENABLE = 0x08;

// ─── STATUS payload[2] ──────────────────────────────────────────────────────
static const uint8_t STA_TURBO = 0x80;
static const uint8_t STA_ECO = 0x40;
static const uint8_t STA_DISPLAY = 0x20;
static const uint8_t STA_POWER = 0x10;
static const uint8_t STA_MODE_MASK = 0x0F;
static const uint8_t STA_MODE_COOL = 0x01;
static const uint8_t STA_MODE_FAN_ONLY = 0x02;
static const uint8_t STA_MODE_DRY = 0x03;
static const uint8_t STA_MODE_HEAT = 0x04;
static const uint8_t STA_MODE_AUTO = 0x05;

// ─── STATUS payload[3]: fan step (bits 4-6) + target temperature (bits 0-3) ─
static const uint8_t STA_FAN_AUTO = 0;
static const uint8_t STA_FAN_LOW = 1;
static const uint8_t STA_FAN_MED = 2;
static const uint8_t STA_FAN_FOCUS = 3;
static const uint8_t STA_FAN_MIDDLE = 4;
static const uint8_t STA_FAN_HIGH = 5;

// ─── STATUS flags ───────────────────────────────────────────────────────────
static const uint8_t STA_COMFORT = 0x04;      // payload[4]
static const uint8_t STA_HEALTH = 0x08;       // payload[4]
static const uint8_t STA_SWING_HORIZ = 0x20;  // payload[5]
static const uint8_t STA_SWING_VERT = 0x40;   // payload[5]
static const uint8_t STA_SLEEP = 0x01;        // payload[14]
static const uint8_t STA_QUIET = 0x80;        // payload[28]

enum class AirflowVerticalDirection : uint8_t {
  LAST = 0, MAX_UP = 1, UP = 2, CENTER = 3, DOWN = 4, MAX_DOWN = 5,
};
enum class AirflowHorizontalDirection : uint8_t {
  LAST = 0, MAX_LEFT = 1, LEFT = 2, CENTER = 3, RIGHT = 4, MAX_RIGHT = 5,
};
enum class VerticalSwingDirection : uint8_t {
  OFF = 0, UP_DOWN = 1, UPSIDE = 2, DOWNSIDE = 3,
};
enum class HorizontalSwingDirection : uint8_t {
  OFF = 0, LEFT_RIGHT = 1, LEFTSIDE = 2, CENTER = 3, RIGHTSIDE = 4,
};

class TclAcClimate : public climate::Climate, public uart::UARTDevice, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  // YAML configuration
  void set_beeper_enabled(bool enabled) { beeper_state_ = enabled; }
  void set_display_enabled(bool enabled) { display_state_ = enabled; }
  void set_vertical_direction(uint8_t dir) { vertical_direction_ = dir; }
  void set_horizontal_direction(uint8_t dir) { horizontal_direction_ = dir; }
  void set_auto_louver(bool enabled) { auto_louver_ = enabled; }
  void set_auto_louver_heat(uint8_t dir) { auto_louver_heat_ = static_cast<AirflowVerticalDirection>(dir); }
  void set_auto_louver_cool(uint8_t dir) { auto_louver_cool_ = static_cast<AirflowVerticalDirection>(dir); }
  void set_sensor(sensor::Sensor *sensor) { sensor_ = sensor; }
  void set_indoor_temperature_sensor(sensor::Sensor *s) { indoor_temperature_sensor_ = s; }
  void set_indoor_coil_temperature_sensor(sensor::Sensor *s) { indoor_coil_temperature_sensor_ = s; }
  void set_outdoor_temperature_sensor(sensor::Sensor *s) { outdoor_temperature_sensor_ = s; }
  void set_outdoor_coil_temperature_sensor(sensor::Sensor *s) { outdoor_coil_temperature_sensor_ = s; }
  void set_discharge_temperature_sensor(sensor::Sensor *s) { discharge_temperature_sensor_ = s; }
  void set_compressor_frequency_sensor(sensor::Sensor *s) { compressor_frequency_sensor_ = s; }
  void set_fan_speed_sensor(sensor::Sensor *s) { fan_speed_sensor_ = s; }
  void set_current_sensor(sensor::Sensor *s) { current_sensor_ = s; }
  void set_voltage_sensor(sensor::Sensor *s) { voltage_sensor_ = s; }
  void set_energy_sensor(sensor::Sensor *s) { energy_sensor_ = s; }
  void set_active_power_sensor(sensor::Sensor *s) { active_power_sensor_ = s; }
  void set_supply_temperature_sensor(sensor::Sensor *s) { supply_temperature_sensor_ = s; }
  void set_airflow_sensor(sensor::Sensor *s) { airflow_sensor_ = s; }
  void set_thermal_power_sensor(sensor::Sensor *s) { thermal_power_sensor_ = s; }
  // The calibration curve: reported fan speed -> volumetric flow, m³/h.
  void set_airflow_curve(const std::vector<AirflowPoint> &curve) {
    this->airflow_curve_ = prepare_airflow_curve(curve);
  }

  // Runtime control (callable from lambdas); each call sends a SET packet
  void set_vertical_airflow(AirflowVerticalDirection dir);
  void set_horizontal_airflow(AirflowHorizontalDirection dir);
  void set_vertical_swing(VerticalSwingDirection dir);
  void set_horizontal_swing(HorizontalSwingDirection dir);
  void set_display_state(bool state);
  void set_beeper_state(bool state);
  void set_health_mode(bool enabled);

  // Sends an arbitrary packet given as hex string; the last byte is replaced by the
  // correct checksum. For protocol analysis only.
  void send_raw_hex(const std::string &hex);

  bool get_beeper_state() const { return beeper_state_; }
  bool get_display_state() const { return display_state_; }
  bool get_health_mode() const { return health_mode_; }
  AirflowVerticalDirection get_vertical_airflow() const { return vertical_airflow_; }
  AirflowHorizontalDirection get_horizontal_airflow() const { return horizontal_airflow_; }
  VerticalSwingDirection get_vertical_swing() const { return vertical_swing_; }
  HorizontalSwingDirection get_horizontal_swing() const { return horizontal_swing_; }

  climate::ClimateTraits traits() override;

#ifdef USE_SELECT
  // Louver selects. The hub keeps the pointers and publishes the state the AC
  // reports back, so a change with the IR remote shows up in the entity.
  SUB_SELECT(vertical_position)
  SUB_SELECT(horizontal_position)
  SUB_SELECT(vertical_swing)
  SUB_SELECT(horizontal_swing)
#endif

 protected:
  void control(const climate::ClimateCall &call) override;

  void create_set_packet_(uint8_t *packet);
  void send_set_();
  void send_packet_(const uint8_t *data, size_t len);
  uint8_t xor_checksum_(const uint8_t *data, size_t len);

  void handle_rx_byte_(uint8_t b);
  void parse_status_(const uint8_t *payload);
  void parse_energy_(const uint8_t *payload);
  void publish_measurements_(const uint8_t *payload);
  void adopt_reported_settings_(const uint8_t *payload);
  void update_current_temperature_();

  // Points the vertical louver max down when heating and max up when cooling.
  // Returns false when the rule does not apply to the given mode.
  bool apply_auto_louver_(climate::ClimateMode mode);

#ifdef USE_SELECT
  void publish_louver_selects_();
#endif

  uint8_t vertical_direction_{5};
  uint8_t horizontal_direction_{5};

  // Auto louver rule, off unless it is configured
  bool auto_louver_{false};
  AirflowVerticalDirection auto_louver_heat_{AirflowVerticalDirection::MAX_DOWN};
  AirflowVerticalDirection auto_louver_cool_{AirflowVerticalDirection::MAX_UP};

  // Settings. Mirrors what the AC reports, except the beeper, which is write-only.
  bool beeper_state_{true};
  bool display_state_{false};
  bool eco_mode_{false};
  bool turbo_mode_{false};
  bool comfort_mode_{false};
  bool sleep_mode_{false};
  bool health_mode_{false};
  AirflowVerticalDirection vertical_airflow_{AirflowVerticalDirection::LAST};
  AirflowHorizontalDirection horizontal_airflow_{AirflowHorizontalDirection::LAST};
  VerticalSwingDirection vertical_swing_{VerticalSwingDirection::OFF};
  HorizontalSwingDirection horizontal_swing_{HorizontalSwingDirection::OFF};

  float indoor_temperature_{NAN};

  uint32_t last_poll_{0};
  uint32_t last_energy_poll_{0};
  uint32_t last_rx_time_{0};
  uint32_t last_tx_{0};
  uint32_t last_set_{0};
  bool awaiting_response_{false};
  bool status_received_{false};
  bool set_requested_{false};
  bool set_in_flight_{false};
  uint8_t set_retries_{0};
  std::vector<uint8_t> raw_packet_;

  sensor::Sensor *sensor_{nullptr};  // external room sensor, preferred over the AC's own
  sensor::Sensor *indoor_temperature_sensor_{nullptr};
  sensor::Sensor *indoor_coil_temperature_sensor_{nullptr};
  sensor::Sensor *outdoor_temperature_sensor_{nullptr};
  sensor::Sensor *outdoor_coil_temperature_sensor_{nullptr};
  sensor::Sensor *discharge_temperature_sensor_{nullptr};
  sensor::Sensor *compressor_frequency_sensor_{nullptr};
  sensor::Sensor *fan_speed_sensor_{nullptr};
  sensor::Sensor *current_sensor_{nullptr};
  sensor::Sensor *voltage_sensor_{nullptr};
  sensor::Sensor *energy_sensor_{nullptr};
  sensor::Sensor *active_power_sensor_{nullptr};
  sensor::Sensor *supply_temperature_sensor_{nullptr};
  sensor::Sensor *airflow_sensor_{nullptr};
  sensor::Sensor *thermal_power_sensor_{nullptr};

  // Airflow calibration.
  std::vector<AirflowPoint> airflow_curve_;

  // Last accepted 0x0A reading and the rules that guard what may be published.
  EnergyState energy_state_{};

  std::vector<uint8_t> rx_buffer_;
};

}  // namespace tcl_ac
}  // namespace esphome
