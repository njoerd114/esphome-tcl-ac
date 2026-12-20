#pragma once

// Airflow calibration and the sensible heat flow of the indoor unit.
//
// The AC reports the actual fan speed but not the air temperature at the
// outlet and not the volumetric flow, so both have to come from the outside:
// the user supplies a supply-air temperature sensor and an airflow curve.
//
// This header deliberately has no ESPHome dependencies so the math can be
// unit tested on the host (tests/test_thermal.cpp).
//
// Q[W] = rho * V[m3/h] / 3600 * cp * dT[K]
//      = 0.335 * V[m3/h] * dT[K]
// with rho = 1.2 kg/m3 and cp = 1005 J/(kg K).

#include <algorithm>
#include <cmath>
#include <vector>

namespace esphome {
namespace tcl_ac {

// rho * cp / 3600 with rho = 1.2 kg/m3 and cp = 1005 J/(kg K).
static const float AIR_HEAT_FACTOR = 0.335f;

// One point of the airflow calibration curve.
struct AirflowPoint {
  float speed;  // the fan speed the AC reports, as the `fan_speed` sensor shows it
  float flow;   // the volumetric flow it produces, m³/h
};

// Sort the curve by speed so it can be interpolated. The user writes the
// points in whatever order they measured them.
inline std::vector<AirflowPoint> prepare_airflow_curve(std::vector<AirflowPoint> curve) {
  std::sort(curve.begin(), curve.end(),
            [](const AirflowPoint &a, const AirflowPoint &b) { return a.speed < b.speed; });
  return curve;
}

// The volumetric flow at a reported fan speed, in m³/h.
//
// Linear between the bracketing points, clamped to the ends of the curve: a fan
// curve extrapolated past its measured range is where large flow errors come
// from. An empty curve gives no flow.
inline float interpolate_airflow(const std::vector<AirflowPoint> &curve, float speed) {
  if (curve.empty())
    return 0.0f;
  if (curve.size() == 1)
    return curve[0].flow;
  if (speed <= curve.front().speed)
    return curve.front().flow;
  if (speed >= curve.back().speed)
    return curve.back().flow;

  for (size_t i = 1; i < curve.size(); i++) {
    if (speed <= curve[i].speed) {
      const AirflowPoint &a = curve[i - 1];
      const AirflowPoint &b = curve[i];
      const float span = b.speed - a.speed;
      if (span <= 0.0f)
        return b.flow;
      return a.flow + (b.flow - a.flow) * (speed - a.speed) / span;
    }
  }
  return curve.back().flow;
}

// The volumetric flow at a reported fan speed, in m³/h.
//
// NaN when there is no curve: without a calibration the flow is unknown, which
// is not the same as no air moving.
//
// A reported speed of 0 means the fan is stopped. That is a known flow of zero,
// not a speed below the curve's range: the AC reports 0 during defrost and
// anti-cold-draft pauses while the compressor runs, and whenever the unit is
// off, so clamping it to the curve's lowest point would invent a large airflow
// in a state that is common, not exceptional.
inline float airflow_at(const std::vector<AirflowPoint> &curve, float speed) {
  if (curve.empty())
    return NAN;
  if (speed <= 0.0f)
    return 0.0f;
  return interpolate_airflow(curve, speed);
}

// The sensible heat flow of the indoor unit, in W.
//
// Signed: positive is heat delivered to the room (heating), negative is heat
// removed from it (cooling). Only the sensible part is measured, so in dry
// mode the latent load is missing and the value must not be used.
inline float thermal_power(float flow_m3h, float t_supply, float t_room) {
  return AIR_HEAT_FACTOR * flow_m3h * (t_supply - t_room);
}

}  // namespace tcl_ac
}  // namespace esphome
