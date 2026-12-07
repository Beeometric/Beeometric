#pragma once
#include "esphome.h"
#include "arduinoFFT.h"
#include <driver/i2s_std.h>

// =================================================================
// BEEP FFT & I2S MICROPHONE - CONTINUOUS PEAK HOLD (Logarithmic dB)
//
// Everything lives in the namespace beep_fft. Called from YAML as
// beep_fft::init_i2s(), beep_fft::run_fft_analysis(...) and
// beep_fft::reset_fft_peaks().
// =================================================================

namespace beep_fft {

static const char *const TAG = "beep_fft";

// --- I2S CONFIGURATION ---
static constexpr int SAMPLES = 1024;
static constexpr float SAMPLING_FREQUENCY = 8000.0f;  // Resolution up to 4000Hz. Perfect for our max of 583Hz.
static constexpr uint32_t READ_TIMEOUT_MS = 500;      // One buffer takes 128 ms at 8 kHz

// Buffers are static (fixed RAM), not on the main task's stack
static int32_t i2s_raw_sample[SAMPLES];
static float vReal[SAMPLES];
static float vImag[SAMPLES];

static ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, SAMPLES, SAMPLING_FREQUENCY);

// --- PEAK HOLD MEMORY ---
// These variables act as a "high score" list between BEEP uploads
static float peak_volume_db = -999.0f;  // Starts extremely low to capture the first dB value
static float peak_bins[10] = {0.0f};

// ESP-IDF v5: Handle for the I2S receive channel
static i2s_chan_handle_t rx_handle = nullptr;
static bool i2s_ready = false;
static uint32_t read_failures = 0;

void init_i2s() {
  // 1. Create a channel for I2S receive (Master RX)
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  esp_err_t err = i2s_new_channel(&chan_cfg, nullptr, &rx_handle);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Could not create I2S channel: %s - sound analysis disabled", esp_err_to_name(err));
    rx_handle = nullptr;
    return;
  }

  // 2. Configure I2S for standard format
  i2s_std_config_t std_cfg = {
      .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t) SAMPLING_FREQUENCY),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {
          .mclk = I2S_GPIO_UNUSED,
          .bclk = (gpio_num_t)32,   // SCK
          .ws   = (gpio_num_t)25,   // WS
          .dout = I2S_GPIO_UNUSED,
          .din  = (gpio_num_t)33,   // SD
          .invert_flags = {
              .mclk_inv = false,
              .bclk_inv = false,
              .ws_inv   = false,
          },
      },
  };

  // Force the channel to read the left channel only
  std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

  // 3. Initialize and start the channel
  err = i2s_channel_init_std_mode(rx_handle, &std_cfg);
  if (err == ESP_OK) {
    err = i2s_channel_enable(rx_handle);
  }
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Could not start I2S channel: %s - sound analysis disabled", esp_err_to_name(err));
    i2s_del_channel(rx_handle);
    rx_handle = nullptr;
    return;
  }

  i2s_ready = true;
  ESP_LOGI(TAG, "I2S microphone started");
}

void reset_fft_peaks() {
  // Resets all memory. Called from YAML right after a successful upload.
  peak_volume_db = -999.0f;
  for (int i = 0; i < 10; i++) {
    peak_bins[i] = 0.0f;
  }
  ESP_LOGD(TAG, "Peak memory reset for the next measurement period.");
}

void run_fft_analysis(float mic_gain, float db_offset) {
  if (!i2s_ready) {
    return;  // init_i2s() failed and has already logged why
  }

  // 1. Read an audio buffer from the microphone via the modern ESP-IDF function
  size_t bytes_read = 0;
  esp_err_t err = i2s_channel_read(rx_handle, i2s_raw_sample, sizeof(i2s_raw_sample), &bytes_read,
                                   pdMS_TO_TICKS(READ_TIMEOUT_MS));
  if (err != ESP_OK || bytes_read != sizeof(i2s_raw_sample)) {
    // Log the first failure and then every 60th (about every 10 minutes)
    if (read_failures++ % 60 == 0) {
      ESP_LOGW(TAG, "Microphone read failed (%s, %u of %u bytes) - skipping analysis", esp_err_to_name(err),
               (unsigned) bytes_read, (unsigned) sizeof(i2s_raw_sample));
    }
    return;
  }
  read_failures = 0;

  // 2. Remove the microphone's DC offset (the buffer's mean), so it doesn't
  //    inflate the RMS. Then apply the gain and fill the FFT vector.
  int64_t sum_raw = 0;
  for (int i = 0; i < SAMPLES; i++) {
    sum_raw += i2s_raw_sample[i] >> 14;
  }
  float dc_offset = (float) sum_raw / SAMPLES;

  double sum_squares = 0;
  for (int i = 0; i < SAMPLES; i++) {
    float sample = ((float) (i2s_raw_sample[i] >> 14) - dc_offset) * mic_gain;
    vReal[i] = sample;
    vImag[i] = 0.0f;
    sum_squares += (double) sample * sample;
  }

  // Calculate the linear RMS value for the snapshot
  float current_rms = sqrt(sum_squares / SAMPLES);

  // 3. LOGARITHMIC CONVERSION TO TRUE DECIBELS (dB SPL approximation)
  float current_db = 0.0f;
  if (current_rms > 0.1f) {
    // 20 * log10(RMS) gives us the acoustic scale. We add an offset for calibration.
    current_db = 20.0f * log10f(current_rms) + db_offset;
  } else {
    current_db = 0.0f;  // Protection against log10(0)
  }

  // 4. Run the FFT algorithm
  FFT.windowing(FFTWindow::Hamming, FFTDirection::Forward);
  FFT.compute(FFTDirection::Forward);
  FFT.complexToMagnitude();

  // Temporary variables for the snapshot
  float current_bins[10] = {0.0f};
  float hz_per_bin = SAMPLING_FREQUENCY / (float) SAMPLES;

  // 5. Sort the amplitudes into the frequency bands
  for (int i = 2; i < (SAMPLES / 2); i++) {
    float freq = i * hz_per_bin;
    float amplitude = vReal[i];

    if (freq >= 71 && freq < 122) current_bins[0] += amplitude;
    else if (freq >= 122 && freq < 173) current_bins[1] += amplitude;
    else if (freq >= 173 && freq < 224) current_bins[2] += amplitude;
    else if (freq >= 224 && freq < 276) current_bins[3] += amplitude;
    else if (freq >= 276 && freq < 327) current_bins[4] += amplitude;
    else if (freq >= 327 && freq < 378) current_bins[5] += amplitude;
    else if (freq >= 378 && freq < 429) current_bins[6] += amplitude;
    else if (freq >= 429 && freq < 480) current_bins[7] += amplitude;
    else if (freq >= 480 && freq < 532) current_bins[8] += amplitude;
    else if (freq >= 532 && freq <= 583) current_bins[9] += amplitude;
  }

  // =================================================================
  // 6. PEAK HOLD LOGIC (Compare and keep the highest peak)
  // =================================================================
  if (current_db > peak_volume_db) {
    peak_volume_db = current_db;
  }

  for (int i = 0; i < 10; i++) {
    current_bins[i] = current_bins[i] / 10000.0f;  // Downscaling for the portal
    if (current_bins[i] > peak_bins[i]) {
      peak_bins[i] = current_bins[i];
    }
  }

  // 7. Publish the high score values to Home Assistant
  id(volume_rms).publish_state(peak_volume_db);
  id(bin_1).publish_state(peak_bins[0]);
  id(bin_2).publish_state(peak_bins[1]);
  id(bin_3).publish_state(peak_bins[2]);
  id(bin_4).publish_state(peak_bins[3]);
  id(bin_5).publish_state(peak_bins[4]);
  id(bin_6).publish_state(peak_bins[5]);
  id(bin_7).publish_state(peak_bins[6]);
  id(bin_8).publish_state(peak_bins[7]);
  id(bin_9).publish_state(peak_bins[8]);
  id(bin_10).publish_state(peak_bins[9]);
}

}  // namespace beep_fft
