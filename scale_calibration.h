#pragma once
#include <cmath>

// =================================================================
// SCALE CALIBRATION - least-squares line through up to 3 points
//
// Point 0: (raw0, 0 kg)          - empty scale
// Point 1: (raw1, kg1)           - first known weight
// Point 2: (raw2, kg2)           - second known weight
//
// A point is used if its raw value is set (not NaN). Points 1 and 2 also
// need a weight > 0 kg; set the weight to 0 to disable a point.
// Same method as ESPHome's calibrate_linear (least_squares).
// =================================================================

namespace scale_cal {

struct Fit {
  bool ok = false;   // true if at least 2 usable points with different raw values
  int points = 0;    // number of usable points
  double k = NAN;    // kg per raw count
  double b = NAN;    // kg at raw = 0
};

inline Fit fit(float raw0, float raw1, float kg1, float raw2, float kg2) {
  double xs[3], ys[3];
  int n = 0;
  if (!std::isnan(raw0)) { xs[n] = raw0; ys[n] = 0.0; n++; }
  if (!std::isnan(raw1) && !std::isnan(kg1) && kg1 > 0) { xs[n] = raw1; ys[n] = kg1; n++; }
  if (!std::isnan(raw2) && !std::isnan(kg2) && kg2 > 0) { xs[n] = raw2; ys[n] = kg2; n++; }

  Fit f;
  f.points = n;
  if (n < 2) return f;

  // Centre the values first: raw counts are large (~1e6), so this keeps
  // the sums numerically accurate.
  double mx = 0, my = 0;
  for (int i = 0; i < n; i++) { mx += xs[i]; my += ys[i]; }
  mx /= n;
  my /= n;
  double sxx = 0, sxy = 0;
  for (int i = 0; i < n; i++) {
    sxx += (xs[i] - mx) * (xs[i] - mx);
    sxy += (xs[i] - mx) * (ys[i] - my);
  }
  if (sxx == 0) return f;  // all raw values identical - no slope possible

  f.k = sxy / sxx;
  f.b = my - f.k * mx;
  f.ok = true;
  return f;
}

}  // namespace scale_cal
