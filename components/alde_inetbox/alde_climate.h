#pragma once

#include "esphome/core/component.h"
#include "esphome/components/climate/climate.h"
#include "alde_inetbox.h"

#ifdef USE_ESP32

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace esphome {
namespace alde_inetbox {

// Names shown in Home Assistant
// Presets   = heat source (gas / electric / both)
// Fan modes = hot water (HA climate has no "hot water" field, so the fan mode slot is used)
static const char *const ALDE_PRESETS[] = {"Gas",        "Electric 1 kW", "Electric 2 kW", "Electric 3 kW",
                                           "Gas + 1 kW", "Gas + 2 kW",    "Gas + 3 kW"};
static const int ALDE_PRESET_COUNT = 7;
static const char *const ALDE_WATER_MODES[] = {"Hot water off", "Hot water normal", "Hot water boost"};
static const int ALDE_WATER_COUNT = 3;

// Thermostat for Home Assistant:
//  - HEAT = heating active (gas and/or electric), OFF = no heat source
//  - target temperature 5-30 °C in 0.5 steps
//  - preset   = heat source: Gas, Electric 1-3 kW, Gas + 1-3 kW
//  - fan mode = hot water: off / normal (50 °C) / boost (65 °C)
// All of these can be added to a dashboard card with the HA UI editor
// (card features "Climate HVAC modes", "Climate preset modes", "Climate fan modes").
class AldeClimate : public climate::Climate, public PollingComponent {
 public:
  void set_parent(AldeInetbox *parent) { this->parent_ = parent; }

  void setup() override {
    this->mode = climate::CLIMATE_MODE_OFF;
    this->target_temperature = NAN;
    this->current_temperature = NAN;
    this->set_supported_custom_presets({ALDE_PRESETS[0], ALDE_PRESETS[1], ALDE_PRESETS[2], ALDE_PRESETS[3],
                                        ALDE_PRESETS[4], ALDE_PRESETS[5], ALDE_PRESETS[6]});
    this->set_supported_custom_fan_modes({ALDE_WATER_MODES[0], ALDE_WATER_MODES[1], ALDE_WATER_MODES[2]});
  }

  void update() override {
    BusState s = this->parent_->get_state();
    bool changed = false;

    if (s.mode != 0xFF) {
      climate::ClimateMode m = (s.mode == 0x00) ? climate::CLIMATE_MODE_OFF : climate::CLIMATE_MODE_HEAT;
      if (m != this->mode) {
        this->mode = m;
        changed = true;
      }

      int kw = std::isnan(s.electric_w) ? 0 : (int) std::lround(s.electric_w / 1000.0f);
      kw = std::max(0, std::min(3, kw));
      // remember the last heat source used, to restore it when switched on from HA
      if (s.mode != 0x00) {
        this->last_gas_ = (s.mode == 0x01 || s.mode == 0x04);
        this->last_kw_ = kw;
      }

      // preset = heat source
      int p = -1;
      if (s.mode == 0x01)
        p = 0;
      else if (s.mode == 0x02 && kw >= 1)
        p = kw;  // 1..3
      else if (s.mode == 0x04 && kw >= 1)
        p = 3 + kw;  // 4..6
      if (p != this->preset_idx_) {
        this->preset_idx_ = p;
        if (p >= 0)
          this->set_custom_preset_(ALDE_PRESETS[p]);
        else
          this->clear_custom_preset_();
        changed = true;
      }

      climate::ClimateAction a;
      if (s.mode == 0x00)
        a = climate::CLIMATE_ACTION_OFF;
      else if ((!std::isnan(s.fan_rpm) && s.fan_rpm > 0) || (!std::isnan(s.electric_w) && s.electric_w > 0))
        a = climate::CLIMATE_ACTION_HEATING;
      else
        a = climate::CLIMATE_ACTION_IDLE;
      if (a != this->action) {
        this->action = a;
        changed = true;
      }
    }

    // fan mode = hot water
    if (!std::isnan(s.boiler_setpoint)) {
      int w = (s.boiler_setpoint < 1.0f) ? 0 : (s.boiler_setpoint < 57.0f ? 1 : 2);
      if (w != this->water_idx_) {
        this->water_idx_ = w;
        this->set_custom_fan_mode_(ALDE_WATER_MODES[w]);
        changed = true;
      }
    }

    if (!std::isnan(s.target_temp) && s.target_temp != this->target_temperature) {
      this->target_temperature = s.target_temp;
      changed = true;
    }
    if (!std::isnan(s.room_temp) && s.room_temp != this->current_temperature) {
      this->current_temperature = s.room_temp;
      changed = true;
    }
    if (changed)
      this->publish_state();
  }

  climate::ClimateTraits traits() override {
    auto traits = climate::ClimateTraits();
    traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE | climate::CLIMATE_SUPPORTS_ACTION);
    traits.add_supported_mode(climate::CLIMATE_MODE_OFF);
    traits.add_supported_mode(climate::CLIMATE_MODE_HEAT);
    traits.set_visual_min_temperature(5.0f);
    traits.set_visual_max_temperature(30.0f);
    traits.set_visual_target_temperature_step(0.5f);
    traits.set_visual_current_temperature_step(0.1f);
    return traits;
  }

 protected:
  static int find_(const StringRef &v, const char *const *names, int count) {
    std::string s(v.c_str(), v.size());
    for (int i = 0; i < count; i++) {
      if (strcmp(s.c_str(), names[i]) == 0)
        return i;
    }
    return -1;
  }

  void control(const climate::ClimateCall &call) override {
    if (call.get_target_temperature().has_value())
      this->parent_->set_target_temp(*call.get_target_temperature());

    bool energy_set = false;
    if (call.has_custom_preset()) {
      int p = find_(call.get_custom_preset(), ALDE_PRESETS, ALDE_PRESET_COUNT);
      if (p == 0) {
        this->parent_->set_energy(true, 0);
      } else if (p >= 1 && p <= 3) {
        this->parent_->set_energy(false, p);
      } else if (p >= 4 && p <= 6) {
        this->parent_->set_energy(true, p - 3);
      }
      energy_set = (p >= 0);
    }

    if (call.get_mode().has_value() && !energy_set) {
      climate::ClimateMode m = *call.get_mode();
      if (m == climate::CLIMATE_MODE_OFF) {
        this->parent_->set_energy(false, 0);
      } else if (m == climate::CLIMATE_MODE_HEAT && this->mode == climate::CLIMATE_MODE_OFF) {
        bool gas = this->last_gas_;
        int kw = this->last_kw_;
        if (!gas && kw <= 0)
          gas = true;  // no source remembered: use gas
        this->parent_->set_energy(gas, kw);
      }
    }

    if (call.has_custom_fan_mode()) {
      int w = find_(call.get_custom_fan_mode(), ALDE_WATER_MODES, ALDE_WATER_COUNT);
      if (w >= 0)
        this->parent_->set_water_mode(w);
    }
    // the real state comes from the bus on the next update()
  }

  AldeInetbox *parent_{nullptr};
  bool last_gas_{true};
  int last_kw_{0};
  int preset_idx_{-2};  // -2 = not published yet
  int water_idx_{-1};
};

}  // namespace alde_inetbox
}  // namespace esphome

#endif  // USE_ESP32
