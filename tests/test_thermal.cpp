// Host test for the airflow curve interpolation and the thermal power formula.
//
// The math lives in components/tcl_ac/tcl_ac_thermal.h so it can be tested
// without ESPHome.
//
// Build and run:
//   c++ -std=c++11 -Wall -Wextra -o thermal_test tests/test_thermal.cpp && ./thermal_test

#include <cmath>
#include <cstdio>
#include <vector>

#include "../components/tcl_ac/tcl_ac_thermal.h"

using esphome::tcl_ac::AirflowPoint;
using esphome::tcl_ac::interpolate_airflow;
using esphome::tcl_ac::prepare_airflow_curve;
using esphome::tcl_ac::thermal_power;

namespace {

bool near(float a, float b, float eps = 0.01f) {
  float d = a - b;
  if (d < 0)
    d = -d;
  return d <= eps;
}

int failures = 0;

void check(bool condition, const char *what) {
  if (!condition) {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

// The user will write the curve in whatever order they measured it, so the
// component sorts it rather than trusting it.
void test_curve_is_sorted() {
  std::vector<AirflowPoint> curve = {{100, 560}, {60, 380}, {80, 470}};
  std::vector<AirflowPoint> sorted = prepare_airflow_curve(curve);
  check(sorted.size() == 3, "the curve keeps all its points");
  check(sorted[0].speed == 60 && sorted[1].speed == 80 && sorted[2].speed == 100,
        "the curve is sorted by speed ascending");
}

void test_interpolation_between_points() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(interpolate_airflow(curve, 80), 470), "the midpoint interpolates linearly");
  check(near(interpolate_airflow(curve, 70), 425), "a quarter of the way interpolates");
}

void test_interpolation_on_a_point() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(interpolate_airflow(curve, 60), 380), "the first point is exact");
  check(near(interpolate_airflow(curve, 100), 560), "the last point is exact");
}

void test_interpolation_clamps_below() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(interpolate_airflow(curve, 10), 380), "below the curve clamps to the first point");
}

void test_interpolation_clamps_above() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(interpolate_airflow(curve, 200), 560), "above the curve clamps to the last point");
}

void test_interpolation_empty_curve() {
  std::vector<AirflowPoint> curve;
  check(near(interpolate_airflow(curve, 80), 0), "an empty curve gives no flow");
}

void test_interpolation_single_point() {
  std::vector<AirflowPoint> curve = {{60, 380}};
  check(near(interpolate_airflow(curve, 10), 380), "below a single point clamps to it");
  check(near(interpolate_airflow(curve, 200), 380), "above a single point clamps to it");
}

void test_thermal_power_is_signed() {
  check(thermal_power(500, 38, 21) > 0, "warmer supply air means heat delivered");
  check(thermal_power(500, 15, 21) < 0, "colder supply air means heat removed");
}

void test_thermal_power_magnitude() {
  // 0.335 * 500 m3/h * 10 K = 1675 W
  check(near(thermal_power(500, 31, 21), 1675, 0.1f), "the magnitude follows the formula");
}

void test_thermal_power_zero_flow() {
  check(near(thermal_power(0, 40, 20), 0), "no flow means no heat flow");
}

void test_airflow_at_unknown_without_a_curve() {
  // No curve means no calibration, which is "unknown", not "no airflow".
  std::vector<AirflowPoint> curve;
  check(std::isnan(esphome::tcl_ac::airflow_at(curve, 80)), "an empty curve gives an unknown flow");
}

void test_airflow_at_with_a_curve() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(esphome::tcl_ac::airflow_at(curve, 80), 470), "the curve is interpolated");
}

// The AC reports 0 when the fan is stopped, which happens in 28% of the
// captured frames - defrost pauses and anti-cold-draft pauses while the
// compressor runs, plus every frame with the unit off. A stopped fan moves
// no air; it must not fall through to the curve's lowest point.
void test_airflow_at_stopped_fan_is_no_flow() {
  std::vector<AirflowPoint> curve = {{60, 380}, {100, 560}};
  check(near(esphome::tcl_ac::airflow_at(curve, 0), 0), "a stopped fan means no flow, not the curve minimum");
}

// Two points with the same speed would divide by zero when interpolating.
void test_duplicate_speeds_do_not_divide_by_zero() {
  std::vector<AirflowPoint> curve = {{60, 380}, {60, 400}};
  std::vector<AirflowPoint> sorted = prepare_airflow_curve(curve);
  check(!std::isnan(esphome::tcl_ac::airflow_at(sorted, 60)), "duplicate speeds do not produce NaN");
}

struct Test {
  const char *name;
  void (*fn)();
};

}  // namespace

int main() {
  const Test tests[] = {
      {"curve_is_sorted", test_curve_is_sorted},
      {"interpolation_between_points", test_interpolation_between_points},
      {"interpolation_on_a_point", test_interpolation_on_a_point},
      {"interpolation_clamps_below", test_interpolation_clamps_below},
      {"interpolation_clamps_above", test_interpolation_clamps_above},
      {"interpolation_empty_curve", test_interpolation_empty_curve},
      {"interpolation_single_point", test_interpolation_single_point},
      {"thermal_power_is_signed", test_thermal_power_is_signed},
      {"thermal_power_magnitude", test_thermal_power_magnitude},
      {"thermal_power_zero_flow", test_thermal_power_zero_flow},
      {"airflow_at_unknown_without_a_curve", test_airflow_at_unknown_without_a_curve},
      {"airflow_at_with_a_curve", test_airflow_at_with_a_curve},
      {"airflow_at_stopped_fan_is_no_flow", test_airflow_at_stopped_fan_is_no_flow},
      {"duplicate_speeds_do_not_divide_by_zero", test_duplicate_speeds_do_not_divide_by_zero},
  };
  for (const Test &t : tests) {
    int before = failures;
    t.fn();
    if (failures == before)
      std::printf("ok %s\n", t.name);
  }
  if (failures != 0) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all tests passed\n");
  return 0;
}
