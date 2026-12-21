// TCL AC UART protocol — ESPHome climate component. Byte layouts: see PROTOCOL.md.

#include "tcl_ac.h"
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include <cmath>

namespace esphome {
namespace tcl_ac {

static const char *const TAG = "tcl_ac";

// 31-byte poll, identical in all captures of the original WiFi module
static const uint8_t POLL_PACKET[POLL_PACKET_SIZE] = {
    0xBB, 0x00, 0x01, 0x04, 0x19, 0x00, 0x00, 0x00, 0x08, 0x0F, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0xA6,
};

static void publish_if_changed(sensor::Sensor *s, float value) {
  if (s == nullptr)
    return;
  if (!s->has_state()) {
    s->publish_state(value);
    return;
  }
  const float previous = s->get_raw_state();
  // NaN means "unknown". NaN != NaN, so without this a sensor that cannot be
  // computed would be republished on every frame.
  if (std::isnan(previous) && std::isnan(value))
    return;
  if (previous != value)
    s->publish_state(value);
}

static const char *vertical_airflow_name(AirflowVerticalDirection dir) {
  switch (dir) {
    case AirflowVerticalDirection::LAST: return "last";
    case AirflowVerticalDirection::MAX_UP: return "max up";
    case AirflowVerticalDirection::UP: return "up";
    case AirflowVerticalDirection::CENTER: return "center";
    case AirflowVerticalDirection::DOWN: return "down";
    case AirflowVerticalDirection::MAX_DOWN: return "max down";
  }
  return "unknown";
}

#ifdef USE_SELECT
// Number of options in the louver selects. The option order matches the enums,
// so the index of an option is the enum value (see select.py).
static const uint8_t VERTICAL_POSITION_OPTIONS = 6;
static const uint8_t HORIZONTAL_POSITION_OPTIONS = 6;
static const uint8_t VERTICAL_SWING_OPTIONS = 4;
static const uint8_t HORIZONTAL_SWING_OPTIONS = 5;
#endif

// ─── Lifecycle ──────────────────────────────────────────────────────────────

void TclAcClimate::setup() {
  if (this->vertical_direction_ == 255) {
    this->vertical_swing_ = VerticalSwingDirection::UP_DOWN;
  } else {
    this->vertical_airflow_ = static_cast<AirflowVerticalDirection>(this->vertical_direction_);
  }
  if (this->horizontal_direction_ == 255) {
    this->horizontal_swing_ = HorizontalSwingDirection::LEFT_RIGHT;
  } else {
    this->horizontal_airflow_ = static_cast<AirflowHorizontalDirection>(this->horizontal_direction_);
  }

  this->mode = climate::CLIMATE_MODE_OFF;
  this->target_temperature = 25.0f;
  this->current_temperature = NAN;
  this->fan_mode = climate::CLIMATE_FAN_AUTO;
  this->preset = climate::CLIMATE_PRESET_NONE;
  this->swing_mode = climate::CLIMATE_SWING_OFF;

  this->rx_buffer_.reserve(RX_BUFFER_MAX);
  this->last_poll_ = millis() - POLL_INTERVAL;  // poll right away
  this->last_energy_poll_ = millis() - ENERGY_POLL_INTERVAL;

  if (this->sensor_ != nullptr) {
    this->sensor_->add_on_state_callback([this](float state) {
      float before = this->current_temperature;
      this->update_current_temperature_();
      if (before != this->current_temperature && !(std::isnan(before) && std::isnan(this->current_temperature)))
        this->publish_state();
    });
  }
}

void TclAcClimate::loop() {
  while (this->available()) {
    uint8_t b;
    this->read_byte(&b);
    this->handle_rx_byte_(b);
  }

  uint32_t now = millis();
  if (!this->rx_buffer_.empty() && now - this->last_rx_time_ > PACKET_TIMEOUT)
    this->rx_buffer_.clear();

  // The AC answers one request at a time (about 300 ms later) and silently drops
  // anything sent before that answer, so requests are strictly sequenced.
  if (this->awaiting_response_) {
    if (now - this->last_tx_ < RESPONSE_TIMEOUT) return;
    this->awaiting_response_ = false;
    if (this->set_in_flight_) {
      this->set_in_flight_ = false;
      if (this->set_retries_ > 0) {
        this->set_retries_--;
        this->set_requested_ = true;
        ESP_LOGW(TAG, "No answer to SET, retrying");
      } else {
        ESP_LOGW(TAG, "No answer to SET, giving up");
      }
    }
  }
  if (now - this->last_rx_time_ < TX_GAP) return;

  if (this->set_requested_) {
    this->set_requested_ = false;
    this->set_in_flight_ = true;
    uint8_t packet[SET_PACKET_SIZE];
    this->create_set_packet_(packet);
    this->send_packet_(packet, SET_PACKET_SIZE);
    this->last_set_ = now;
    char hex[format_hex_pretty_size(SET_PACKET_SIZE)];
    ESP_LOGD(TAG, "SET %s", format_hex_pretty_to(hex, packet, SET_PACKET_SIZE));
  } else if (!this->raw_packet_.empty()) {
    this->send_packet_(this->raw_packet_.data(), this->raw_packet_.size());
    char hex[format_hex_pretty_size(RX_BUFFER_MAX)];
    ESP_LOGI(TAG, "RAW %s", format_hex_pretty_to(hex, this->raw_packet_.data(), this->raw_packet_.size()));
    this->raw_packet_.clear();
  } else if (now - this->last_poll_ >= POLL_INTERVAL) {
    this->send_packet_(POLL_PACKET, POLL_PACKET_SIZE);
    this->last_poll_ = now;
  } else if ((this->energy_sensor_ != nullptr || this->active_power_sensor_ != nullptr) &&
             now - this->last_energy_poll_ >= ENERGY_POLL_INTERVAL) {
    // Diagnostics query. The reply carries the energy counter; it is only
    // asked for when one of the energy sensors is configured.
    uint8_t req[9] = {0xBB, 0x00, 0x01, CMD_ENERGY, 0x03, 0x02, 0x00, 0x05, 0x00};
    req[8] = this->xor_checksum_(req, 8);
    this->send_packet_(req, sizeof(req));
    this->last_energy_poll_ = now;
  }
}

void TclAcClimate::dump_config() {
  ESP_LOGCONFIG(TAG, "TCL AC Climate:");
  ESP_LOGCONFIG(TAG, "  Beeper: %s", ONOFF(this->beeper_state_));
  ESP_LOGCONFIG(TAG, "  External room sensor: %s", YESNO(this->sensor_ != nullptr));
  ESP_LOGCONFIG(TAG, "  Auto louver: %s", ONOFF(this->auto_louver_));
  if (this->auto_louver_) {
    ESP_LOGCONFIG(TAG, "    Heating: %s", vertical_airflow_name(this->auto_louver_heat_));
    ESP_LOGCONFIG(TAG, "    Cooling: %s", vertical_airflow_name(this->auto_louver_cool_));
  }
}

// ─── Climate interface ──────────────────────────────────────────────────────

climate::ClimateTraits TclAcClimate::traits() {
  auto traits = climate::ClimateTraits();
  traits.set_supported_modes({
      climate::CLIMATE_MODE_OFF,
      climate::CLIMATE_MODE_COOL,
      climate::CLIMATE_MODE_HEAT,
      climate::CLIMATE_MODE_DRY,
      climate::CLIMATE_MODE_FAN_ONLY,
      climate::CLIMATE_MODE_AUTO,
  });
  traits.set_supported_fan_modes({
      climate::CLIMATE_FAN_AUTO,
      climate::CLIMATE_FAN_QUIET,
      climate::CLIMATE_FAN_LOW,
      climate::CLIMATE_FAN_MIDDLE,
      climate::CLIMATE_FAN_MEDIUM,
      climate::CLIMATE_FAN_HIGH,
      climate::CLIMATE_FAN_FOCUS,
  });
  traits.set_supported_presets({
      climate::CLIMATE_PRESET_NONE,
      climate::CLIMATE_PRESET_ECO,
      climate::CLIMATE_PRESET_BOOST,  // turbo
      climate::CLIMATE_PRESET_SLEEP,
      climate::CLIMATE_PRESET_COMFORT,
  });
  traits.set_supported_swing_modes({
      climate::CLIMATE_SWING_OFF,
      climate::CLIMATE_SWING_VERTICAL,
      climate::CLIMATE_SWING_HORIZONTAL,
      climate::CLIMATE_SWING_BOTH,
  });
  traits.set_visual_min_temperature(16.0f);
  traits.set_visual_max_temperature(31.0f);
  traits.set_visual_temperature_step(1.0f);
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE);
  return traits;
}

void TclAcClimate::control(const climate::ClimateCall &call) {
  // A SET carries every setting; before the first status they are only defaults
  if (!this->status_received_) {
    ESP_LOGW(TAG, "No status from the AC yet, command ignored");
    return;
  }
  if (call.get_mode().has_value()) {
    climate::ClimateMode new_mode = *call.get_mode();
    bool mode_changed = new_mode != this->mode;
    this->mode = new_mode;
    // The louver rule runs on a mode change only, so a position picked by hand
    // stays until the mode changes again. A swing mode in the same command is
    // applied below and wins over the rule.
    if (mode_changed)
      this->apply_auto_louver_(new_mode);
  }
  if (call.get_target_temperature().has_value())
    this->target_temperature = *call.get_target_temperature();
  if (call.get_fan_mode().has_value())
    this->fan_mode = *call.get_fan_mode();
  if (call.get_swing_mode().has_value())
    this->swing_mode = *call.get_swing_mode();
  if (call.get_preset().has_value()) {
    this->preset = *call.get_preset();
    this->eco_mode_ = this->preset == climate::CLIMATE_PRESET_ECO;
    this->turbo_mode_ = this->preset == climate::CLIMATE_PRESET_BOOST;
    this->sleep_mode_ = this->preset == climate::CLIMATE_PRESET_SLEEP;
    this->comfort_mode_ = this->preset == climate::CLIMATE_PRESET_COMFORT;
  }
  this->publish_state();
  this->send_set_();
}

// ─── SET packet (38 bytes) ──────────────────────────────────────────────────

void TclAcClimate::create_set_packet_(uint8_t *packet) {
  memset(packet, 0, SET_PACKET_SIZE);
  packet[0] = HEADER_BYTE;
  packet[1] = DIR_MCU_TO_AC_1;
  packet[2] = DIR_MCU_TO_AC_2;
  packet[3] = CMD_SET;
  packet[4] = 0x20;
  packet[5] = 0x03;
  packet[6] = 0x01;
  packet[13] = 0x01;  // the AC ignores the packet without this
  packet[29] = 0x20;

  if (this->eco_mode_) packet[7] |= SET_ECO;
  if (this->display_state_) packet[7] |= SET_DISPLAY;
  if (this->beeper_state_) packet[7] |= SET_BEEPER;

  switch (this->mode) {
    case climate::CLIMATE_MODE_OFF: break;
    case climate::CLIMATE_MODE_HEAT: packet[8] = MODE_HEAT; break;
    case climate::CLIMATE_MODE_DRY: packet[8] = MODE_DRY; break;
    case climate::CLIMATE_MODE_FAN_ONLY: packet[8] = MODE_FAN_ONLY; break;
    case climate::CLIMATE_MODE_AUTO: packet[8] = MODE_AUTO; break;
    default: packet[8] = MODE_COOL; break;
  }
  if (this->mode != climate::CLIMATE_MODE_OFF) packet[7] |= SET_POWER;

  if (this->turbo_mode_) packet[8] |= SET_TURBO;
  if (this->health_mode_) packet[8] |= SET_HEALTH;
  if (this->comfort_mode_) packet[8] |= SET_COMFORT;

  int celsius = (int) lroundf(this->target_temperature);
  if (celsius < 16) celsius = 16;
  if (celsius > 31) celsius = 31;
  packet[9] = (uint8_t) (111 - celsius);

  switch (this->fan_mode.value_or(climate::CLIMATE_FAN_AUTO)) {
    case climate::CLIMATE_FAN_QUIET: packet[8] |= SET_QUIET; break;
    case climate::CLIMATE_FAN_LOW: packet[10] = FAN_LOW; break;
    case climate::CLIMATE_FAN_MIDDLE: packet[10] = FAN_MIDDLE; break;
    case climate::CLIMATE_FAN_MEDIUM: packet[10] = FAN_MED; break;
    case climate::CLIMATE_FAN_FOCUS: packet[10] = FAN_FOCUS; break;
    case climate::CLIMATE_FAN_HIGH: packet[10] = FAN_HIGH; break;
    default: break;
  }

  if (this->swing_mode == climate::CLIMATE_SWING_VERTICAL || this->swing_mode == climate::CLIMATE_SWING_BOTH)
    packet[10] |= VERT_SWING_ENABLE;
  if (this->swing_mode == climate::CLIMATE_SWING_HORIZONTAL || this->swing_mode == climate::CLIMATE_SWING_BOTH)
    packet[11] |= HORIZ_SWING_ENABLE;

  if (this->sleep_mode_) packet[19] = 0x01;

  packet[32] = (static_cast<uint8_t>(this->vertical_swing_) << 3) | static_cast<uint8_t>(this->vertical_airflow_);
  packet[33] = (static_cast<uint8_t>(this->horizontal_swing_) << 3) | static_cast<uint8_t>(this->horizontal_airflow_);

  packet[SET_PACKET_SIZE - 1] = this->xor_checksum_(packet, SET_PACKET_SIZE - 1);
}

// The packet is built from the settings at the moment it goes out (see loop), so
// several changes in quick succession end up in one SET.
void TclAcClimate::send_set_() {
  if (!this->status_received_) return;
  this->set_requested_ = true;
  this->set_retries_ = SET_RETRIES;
}

void TclAcClimate::send_packet_(const uint8_t *data, size_t len) {
  this->write_array(data, len);
  this->flush();
  this->last_tx_ = millis();
  this->awaiting_response_ = true;
}

void TclAcClimate::send_raw_hex(const std::string &hex) {
  std::vector<uint8_t> data;
  int high = -1;
  for (char c : hex) {
    int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
    if (v < 0) continue;
    if (high < 0) {
      high = v;
    } else {
      data.push_back((uint8_t) (high << 4 | v));
      high = -1;
    }
  }
  if (data.size() < 6 || data.size() > RX_BUFFER_MAX) {
    ESP_LOGW(TAG, "Raw packet length invalid");
    return;
  }
  data.back() = this->xor_checksum_(data.data(), data.size() - 1);
  this->raw_packet_ = data;
}

uint8_t TclAcClimate::xor_checksum_(const uint8_t *data, size_t len) {
  uint8_t cs = 0;
  for (size_t i = 0; i < len; i++) cs ^= data[i];
  return cs;
}

// ─── RX framing ─────────────────────────────────────────────────────────────

void TclAcClimate::handle_rx_byte_(uint8_t b) {
  this->last_rx_time_ = millis();
  if (this->rx_buffer_.size() >= RX_BUFFER_MAX) this->rx_buffer_.clear();
  this->rx_buffer_.push_back(b);
  if (this->rx_buffer_.size() < 5) return;

  if (this->rx_buffer_[0] != HEADER_BYTE || this->rx_buffer_[1] != DIR_AC_TO_MCU_1 ||
      this->rx_buffer_[2] != DIR_AC_TO_MCU_2) {
    this->rx_buffer_.erase(this->rx_buffer_.begin());
    return;
  }

  size_t expected = 5 + (size_t) this->rx_buffer_[4] + 1;
  if (expected > RX_BUFFER_MAX) {
    this->rx_buffer_.clear();
    return;
  }
  if (this->rx_buffer_.size() < expected) return;

  const uint8_t *pkt = this->rx_buffer_.data();
  if (this->xor_checksum_(pkt, expected - 1) != pkt[expected - 1]) {
    ESP_LOGW(TAG, "Checksum mismatch, cmd=0x%02X", pkt[3]);
    this->rx_buffer_.clear();
    return;  // keep waiting; a lost SET is retried after the timeout
  }
  this->awaiting_response_ = false;
  if (pkt[3] == CMD_SET) this->set_in_flight_ = false;
  if (pkt[3] == CMD_ENERGY && pkt[4] == ENERGY_PAYLOAD_SIZE) {
    this->parse_energy_(pkt + 5);
  } else if ((pkt[3] == CMD_SET || pkt[3] == CMD_POLL) && pkt[4] == STATUS_PAYLOAD_SIZE) {
    this->parse_status_(pkt + 5);
  } else {
    char hex[format_hex_pretty_size(RX_BUFFER_MAX)];
    ESP_LOGD(TAG, "RX cmd=0x%02X %s", pkt[3], format_hex_pretty_to(hex, pkt, expected));
  }
  this->rx_buffer_.clear();
}

// ─── STATUS (55 payload bytes) ──────────────────────────────────────────────

void TclAcClimate::parse_status_(const uint8_t *p) {
  auto prev_mode = this->mode;
  auto prev_target = this->target_temperature;
  auto prev_fan = this->fan_mode;
  auto prev_swing = this->swing_mode;
  auto prev_preset = this->preset;
  auto prev_current = this->current_temperature;

  this->publish_measurements_(p);
  // Right after a SET the AC still reports some of the old settings
  bool settling = this->set_requested_ || this->set_in_flight_ ||
                  (this->status_received_ && millis() - this->last_set_ < SET_HOLD_TIME);
  if (!settling) this->adopt_reported_settings_(p);
  this->status_received_ = true;

  // The mode can also change at the AC (IR remote); the louver rule follows
  if (!settling && prev_mode != this->mode && this->apply_auto_louver_(this->mode))
    this->send_set_();

  bool current_changed = std::isnan(prev_current) != std::isnan(this->current_temperature) ||
                         (!std::isnan(prev_current) && fabsf(prev_current - this->current_temperature) >= 0.05f);
  if (current_changed || prev_mode != this->mode || prev_target != this->target_temperature ||
      prev_fan != this->fan_mode || prev_swing != this->swing_mode || prev_preset != this->preset)
    this->publish_state();
}

void TclAcClimate::publish_measurements_(const uint8_t *p) {
  // Room temperature: 0.2 °C steps, offset -20 °C. The AC only ever reports whole degrees.
  this->indoor_temperature_ = (float) ((p[12] << 1) | ((p[13] >> 3) & 0x01)) / 5.0f - 20.0f;
  this->update_current_temperature_();

  publish_if_changed(this->indoor_temperature_sensor_, this->indoor_temperature_);
  publish_if_changed(this->indoor_coil_temperature_sensor_, (float) p[25] * 0.4f - 20.0f);
  publish_if_changed(this->outdoor_temperature_sensor_, (float) p[30] - 20.0f);
  publish_if_changed(this->outdoor_coil_temperature_sensor_, (float) p[31] - 20.0f);
  publish_if_changed(this->discharge_temperature_sensor_, (float) p[32] - 20.0f);
  publish_if_changed(this->compressor_frequency_sensor_, (float) p[34]);
  publish_if_changed(this->fan_speed_sensor_, (float) p[29] * 10.0f);
  publish_if_changed(this->current_sensor_, (float) p[41]);
  publish_if_changed(this->voltage_sensor_, (float) p[40]);

  // Airflow and sensible heat flow, if the user configured them.
  // A stopped fan moves no air, and a unit that reports itself off is not
  // moving air either. The AC reports a fan speed of 0 during defrost and
  // anti-cold-draft pauses while the compressor runs.
  const bool fan_running = (p[2] & STA_POWER) != 0 && p[29] > 0;
  const float airflow = airflow_at(this->airflow_curve_, fan_running ? (float) p[29] * 10.0f : 0.0f);
  publish_if_changed(this->airflow_sensor_, airflow);

  if (this->thermal_power_sensor_ != nullptr) {
    // The AC does not report the outlet air temperature, so it comes from an
    // external sensor. Without a reading, or in dry mode where the latent
    // load dominates and air temperature cannot express it, the value is
    // unknown rather than zero.
    float value = NAN;
    const bool have_supply = this->supply_temperature_sensor_ != nullptr &&
                             this->supply_temperature_sensor_->has_state() &&
                             !std::isnan(this->supply_temperature_sensor_->state);
    const bool dry = (p[2] & STA_POWER) != 0 && (p[2] & STA_MODE_MASK) == STA_MODE_DRY;
    if (have_supply && !dry && !std::isnan(this->current_temperature))
      value = thermal_power(airflow, this->supply_temperature_sensor_->state, this->current_temperature);
    publish_if_changed(this->thermal_power_sensor_, value);
  }
}

// The 0x0A reply carries a cumulative energy counter for the outdoor unit and
// a tick counter that advances once every 120 s. The byte layout is in
// tcl_ac_energy.h and PROTOCOL.md.
//
// What may be published is decided by the tracker in tcl_ac_energy.h: the
// total never decreases and an implausible jump latches it as untrustworthy.
void TclAcClimate::parse_energy_(const uint8_t *p) {
  EnergyReading reading{};
  if (!decode_energy(p, &reading)) {
    ESP_LOGW(TAG, "Invalid energy payload");
    return;
  }

  const EnergyUpdate update = energy_update(&this->energy_state_, reading);
  switch (update.action) {
    case ENERGY_ACTION_NONE:
      return;  // same tick, nothing accumulated since the last reading
    case ENERGY_ACTION_REBASELINE:
      ESP_LOGW(TAG, "Energy counter went backwards, ignoring");
      return;
    case ENERGY_ACTION_SUSPECT:
      // The whole-kWh bytes are unverified locally, so a jump of this size is
      // most likely the 1 kWh rollover with the wrong byte order. Stop
      // publishing the total rather than publish a wrong one.
      ESP_LOGE(TAG, "Implausible energy delta, the counter total is not trustworthy");
      return;
    case ENERGY_ACTION_UPDATE:
      break;
  }

  if (update.publish_energy)
    publish_if_changed(this->energy_sensor_, (float) reading.counter * 1e-6f);
  publish_if_changed(this->active_power_sensor_, update.power_w);
}

void TclAcClimate::update_current_temperature_() {
  if (this->sensor_ != nullptr && !std::isnan(this->sensor_->state)) {
    this->current_temperature = this->sensor_->state;
  } else {
    this->current_temperature = this->indoor_temperature_;
  }
}

void TclAcClimate::adopt_reported_settings_(const uint8_t *p) {
  // Reported in every state
  this->target_temperature = (float) ((p[3] & 0x0F) + 16);
  this->vertical_airflow_ = static_cast<AirflowVerticalDirection>(p[46] & 0x07);
  this->vertical_swing_ = static_cast<VerticalSwingDirection>((p[46] >> 3) & 0x03);
  this->horizontal_airflow_ = static_cast<AirflowHorizontalDirection>(p[47] & 0x07);
  this->horizontal_swing_ = static_cast<HorizontalSwingDirection>((p[47] >> 3) & 0x07);
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif

  if (!(p[2] & STA_POWER)) {
    // While off the AC clears or freezes the remaining flags; keep ours for the next start
    this->mode = climate::CLIMATE_MODE_OFF;
    return;
  }

  switch (p[2] & STA_MODE_MASK) {
    case STA_MODE_COOL: this->mode = climate::CLIMATE_MODE_COOL; break;
    case STA_MODE_FAN_ONLY: this->mode = climate::CLIMATE_MODE_FAN_ONLY; break;
    case STA_MODE_DRY: this->mode = climate::CLIMATE_MODE_DRY; break;
    case STA_MODE_HEAT: this->mode = climate::CLIMATE_MODE_HEAT; break;
    case STA_MODE_AUTO: this->mode = climate::CLIMATE_MODE_AUTO; break;
    default: ESP_LOGW(TAG, "Unknown mode in status byte 0x%02X", p[2]); break;
  }

  if (p[28] & STA_QUIET) {
    this->fan_mode = climate::CLIMATE_FAN_QUIET;
  } else {
    switch ((p[3] >> 4) & 0x07) {
      case STA_FAN_AUTO: this->fan_mode = climate::CLIMATE_FAN_AUTO; break;
      case STA_FAN_LOW: this->fan_mode = climate::CLIMATE_FAN_LOW; break;
      case STA_FAN_MED: this->fan_mode = climate::CLIMATE_FAN_MEDIUM; break;
      case STA_FAN_FOCUS: this->fan_mode = climate::CLIMATE_FAN_FOCUS; break;
      case STA_FAN_MIDDLE: this->fan_mode = climate::CLIMATE_FAN_MIDDLE; break;
      case STA_FAN_HIGH: this->fan_mode = climate::CLIMATE_FAN_HIGH; break;
      default: break;
    }
  }

  bool vert = p[5] & STA_SWING_VERT;
  bool horiz = p[5] & STA_SWING_HORIZ;
  this->swing_mode = vert && horiz ? climate::CLIMATE_SWING_BOTH
                     : vert        ? climate::CLIMATE_SWING_VERTICAL
                     : horiz       ? climate::CLIMATE_SWING_HORIZONTAL
                                   : climate::CLIMATE_SWING_OFF;

  this->display_state_ = p[2] & STA_DISPLAY;
  this->health_mode_ = p[4] & STA_HEALTH;
  this->turbo_mode_ = p[2] & STA_TURBO;
  this->eco_mode_ = p[2] & STA_ECO;
  this->sleep_mode_ = p[14] & STA_SLEEP;
  this->comfort_mode_ = p[4] & STA_COMFORT;
  this->preset = this->turbo_mode_     ? climate::CLIMATE_PRESET_BOOST
                 : this->eco_mode_     ? climate::CLIMATE_PRESET_ECO
                 : this->sleep_mode_   ? climate::CLIMATE_PRESET_SLEEP
                 : this->comfort_mode_ ? climate::CLIMATE_PRESET_COMFORT
                                       : climate::CLIMATE_PRESET_NONE;
}

// ─── Runtime control ────────────────────────────────────────────────────────

void TclAcClimate::set_vertical_airflow(AirflowVerticalDirection dir) {
  this->vertical_airflow_ = dir;
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif
  this->send_set_();
}

void TclAcClimate::set_horizontal_airflow(AirflowHorizontalDirection dir) {
  this->horizontal_airflow_ = dir;
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif
  this->send_set_();
}

void TclAcClimate::set_vertical_swing(VerticalSwingDirection dir) {
  this->vertical_swing_ = dir;
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif
  this->send_set_();
}

void TclAcClimate::set_horizontal_swing(HorizontalSwingDirection dir) {
  this->horizontal_swing_ = dir;
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif
  this->send_set_();
}

void TclAcClimate::set_display_state(bool state) {
  this->display_state_ = state;
  this->send_set_();
}

void TclAcClimate::set_beeper_state(bool state) {
  this->beeper_state_ = state;
  this->send_set_();
}

void TclAcClimate::set_health_mode(bool enabled) {
  this->health_mode_ = enabled;
  this->send_set_();
}

// ─── Louver rule and selects ───────────────────────────────────────────────

// Points the vertical louver max down when heating and max up when cooling. It
// runs on every mode change, so a position picked by hand survives until the
// mode changes again.
bool TclAcClimate::apply_auto_louver_(climate::ClimateMode mode) {
  if (!this->auto_louver_)
    return false;

  AirflowVerticalDirection target;
  switch (mode) {
    case climate::CLIMATE_MODE_HEAT: target = this->auto_louver_heat_; break;
    case climate::CLIMATE_MODE_COOL: target = this->auto_louver_cool_; break;
    default: return false;
  }

  this->vertical_airflow_ = target;
  // Park the louver: a swing range would move it away from the position again
  this->vertical_swing_ = VerticalSwingDirection::OFF;
  if (this->swing_mode == climate::CLIMATE_SWING_VERTICAL) {
    this->swing_mode = climate::CLIMATE_SWING_OFF;
  } else if (this->swing_mode == climate::CLIMATE_SWING_BOTH) {
    this->swing_mode = climate::CLIMATE_SWING_HORIZONTAL;
  }
#ifdef USE_SELECT
  this->publish_louver_selects_();
#endif
  ESP_LOGI(TAG, "Auto louver: %s", vertical_airflow_name(target));
  return true;
}

#ifdef USE_SELECT
void TclAcClimate::publish_louver_selects_() {
  auto publish = [](select::Select *sel, uint8_t value, uint8_t count) {
    // The AC can report a position that is not in the option list
    if (sel == nullptr || value >= count)
      return;
    if (sel->has_state() && sel->active_index().value_or(0) == value)
      return;
    sel->publish_state(static_cast<size_t>(value));
  };
  publish(this->vertical_position_select_, static_cast<uint8_t>(this->vertical_airflow_), VERTICAL_POSITION_OPTIONS);
  publish(this->horizontal_position_select_, static_cast<uint8_t>(this->horizontal_airflow_), HORIZONTAL_POSITION_OPTIONS);
  publish(this->vertical_swing_select_, static_cast<uint8_t>(this->vertical_swing_), VERTICAL_SWING_OPTIONS);
  publish(this->horizontal_swing_select_, static_cast<uint8_t>(this->horizontal_swing_), HORIZONTAL_SWING_OPTIONS);
}
#endif

}  // namespace tcl_ac
}  // namespace esphome
