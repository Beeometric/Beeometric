#pragma once
#include <cmath>
#include <cstdio>
#include <string>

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

// =================================================================
// AUTO TEMP CAL - temperature drift with a constant load
//
// Fits weight = a + m * temp to 10-min averages. The rig adds
// (temp - tare_temp) * temp_comp_factor, so the factor that cancels
// the drift is -m.
//
// A jump over SPIKE_KG is ignored as a bump. If it lasts for
// CONFIRM_SAMPLES samples the load has changed and the fit restarts.
// =================================================================

class TempDrift {
 public:
  static constexpr int    MIN_SAMPLES       = 36;     // 6 h
  static constexpr double MIN_SPAN_C        = 5.0;    // temperature swing
  static constexpr double MAX_FACTOR        = 0.20;   // Temp Compensation limits
  static constexpr double SPIKE_KG          = 0.15;   // bump threshold
  static constexpr int    CONFIRM_SAMPLES   = 3;      // bump this long = new load
  static constexpr double MIN_R2            = 0.80;   // clear drift needs this R²
  static constexpr double MAX_RMSE_KG       = 0.05;   // and at most this scatter
  static constexpr double NEGLIGIBLE_KG     = 0.03;   // smaller total drift ...
  static constexpr double NEGLIGIBLE_RMSE   = 0.03;   // ... and scatter -> factor 0

  enum class Sample { ACCEPTED, INVALID, SPIKE, RESTARTED };
  enum class State { IDLE, COLLECTING, READY, UNCLEAR, OUT_OF_RANGE };

  struct Result {
    State state = State::IDLE;
    int n = 0;
    double span = 0;          // °C
    double factor = NAN;      // suggestion, kg/°C
    double slope = NAN;       // m, kg/°C
    double r2 = NAN;
    double rmse = NAN;        // scatter, kg
  };

  // Clears all data and counters
  void reset() {
    clear_fit_();
    has_last_ = false;
    pending_n_ = 0;
    spikes_ = 0;
    restarts_ = 0;
    acc_n_ = 0;
    acc_t_ = acc_w_ = 0;
  }

  // Adds one reading (every ~15 s). Averaging removes HX711 noise.
  void add_reading(double temp, double weight) {
    if (std::isnan(temp) || std::isnan(weight)) return;
    acc_n_++;
    acc_t_ += temp;
    acc_w_ += weight;
  }

  // Averages the readings since the last call into one sample
  Sample take_sample() {
    if (acc_n_ == 0) return Sample::INVALID;
    double t = acc_t_ / acc_n_, w = acc_w_ / acc_n_;
    acc_n_ = 0;
    acc_t_ = acc_w_ = 0;
    return add_sample(t, w);
  }

  Sample add_sample(double temp, double weight) {
    if (std::isnan(temp) || std::isnan(weight)) return Sample::INVALID;

    if (has_last_ && std::fabs(weight - last_w_) > SPIKE_KG) {
      if (pending_n_ > 0 && std::fabs(weight - pending_w_) <= SPIKE_KG) {
        if (++pending_n_ >= CONFIRM_SAMPLES) {
          // Load changed: start over
          clear_fit_();
          restarts_++;
          add_point_(temp, weight);
          return Sample::RESTARTED;
        }
        return Sample::SPIKE;
      }
      pending_n_ = 1;
      pending_w_ = weight;
      spikes_++;
      return Sample::SPIKE;
    }

    add_point_(temp, weight);
    return Sample::ACCEPTED;
  }

  Result result() const {
    Result r;
    r.n = n_;
    if (n_ == 0) return r;
    r.span = max_t_ - min_t_;
    r.state = State::COLLECTING;
    if (n_ < 3 || sxx_ <= 0) return r;

    r.slope = sxy_ / sxx_;
    double ss_res = syy_ - sxy_ * sxy_ / sxx_;
    if (ss_res < 0) ss_res = 0;
    r.rmse = std::sqrt(ss_res / (n_ - 2));
    // Flat weight = perfect fit
    r.r2 = syy_ > 0 ? 1.0 - ss_res / syy_ : 1.0;
    r.factor = -r.slope;

    if (n_ < MIN_SAMPLES || r.span < MIN_SPAN_C) return r;

    if (std::fabs(r.slope) * r.span < NEGLIGIBLE_KG && r.rmse <= NEGLIGIBLE_RMSE) {
      // Drift too small to matter
      r.factor = 0.0;
      r.state = State::READY;
    } else if (r.r2 >= MIN_R2 && r.rmse <= MAX_RMSE_KG) {
      r.state = std::fabs(r.factor) <= MAX_FACTOR ? State::READY : State::OUT_OF_RANGE;
    } else {
      r.state = State::UNCLEAR;
    }
    return r;
  }

  int spikes() const { return spikes_; }
  int restarts() const { return restarts_; }

 private:
  void clear_fit_() {
    n_ = 0;
    mean_t_ = mean_w_ = sxx_ = syy_ = sxy_ = 0;
    min_t_ = max_t_ = NAN;
  }

  void add_point_(double t, double w) {
    n_++;
    double dt = t - mean_t_;
    double dw = w - mean_w_;
    mean_t_ += dt / n_;
    mean_w_ += dw / n_;
    // Welford update
    sxx_ += dt * (t - mean_t_);
    syy_ += dw * (w - mean_w_);
    sxy_ += dt * (w - mean_w_);
    if (n_ == 1 || t < min_t_) min_t_ = t;
    if (n_ == 1 || t > max_t_) max_t_ = t;
    last_w_ = w;
    has_last_ = true;
    pending_n_ = 0;
  }

  int n_ = 0;
  double mean_t_ = 0, mean_w_ = 0;
  double sxx_ = 0, syy_ = 0, sxy_ = 0;
  double min_t_ = NAN, max_t_ = NAN;
  double last_w_ = 0, pending_w_ = 0;
  bool has_last_ = false;
  int pending_n_ = 0;
  int spikes_ = 0, restarts_ = 0;
  int acc_n_ = 0;
  double acc_t_ = 0, acc_w_ = 0;
};

// One tracker per rig
inline TempDrift &temp_drift() {
  static TempDrift d;
  return d;
}

// Text for "Auto Temp Cal Status"
inline std::string temp_drift_status(bool running) {
  const TempDrift &d = temp_drift();
  TempDrift::Result r = d.result();
  char buf[128];
  char extra[48] = "";
  if (d.spikes() || d.restarts())
    snprintf(extra, sizeof(extra), "; bumps %d, restarts %d", d.spikes(), d.restarts());

  switch (r.state) {
    case TempDrift::State::IDLE:
      snprintf(buf, sizeof(buf), running ? "Collecting: waiting for first sample" : "Idle");
      break;
    case TempDrift::State::COLLECTING:
      snprintf(buf, sizeof(buf), "Collecting: %d/%d pts, span %.1f/%.1f °C%s", r.n,
               TempDrift::MIN_SAMPLES, r.span, TempDrift::MIN_SPAN_C, extra);
      break;
    case TempDrift::State::READY:
      snprintf(buf, sizeof(buf), "Ready: %+.3f kg/°C (R² %.0f%%, RMSE %.3f kg, span %.1f °C, %d pts%s)",
               r.factor, r.r2 * 100, r.rmse, r.span, r.n, extra);
      break;
    case TempDrift::State::UNCLEAR:
      snprintf(buf, sizeof(buf), "Unclear fit: %+.3f kg/°C (R² %.0f%%, RMSE %.3f kg, %d pts%s)",
               r.factor, r.r2 * 100, r.rmse, r.n, extra);
      break;
    case TempDrift::State::OUT_OF_RANGE:
      snprintf(buf, sizeof(buf), "Out of range: %+.3f kg/°C (limit ±%.2f%s)", r.factor,
               TempDrift::MAX_FACTOR, extra);
      break;
  }
  std::string s(buf);
  if (!running && r.state != TempDrift::State::IDLE) s += " [stopped]";
  return s;
}

}  // namespace scale_cal
