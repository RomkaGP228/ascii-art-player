#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

// ASCII spectrum analyzer source. Decodes the currently playing file in
// parallel with a piped `ffmpeg` subprocess (stdout only, no files on disk),
// keeps a small ring of PCM samples in RAM and turns the window around the
// playback position into smoothed frequency bands.
class Spectrum {
 public:
 public:
  static constexpr int kRate = 24000;  // decode sample rate (mono f32)
  static constexpr int kFft = 1024;
  static constexpr int kInternalBands = 64;

  Spectrum() = default;
  ~Spectrum();

  Spectrum(const Spectrum&) = delete;
  Spectrum& operator=(const Spectrum&) = delete;

  // Start decoding `path` starting at `atSec` (playback position).
  void start(const std::string& path, double atSec);
  void stop();
  bool active() const { return running_; }

  // Called from the UI tick with the current mpv playback time.
  void setPlayTime(double t);

  // Smoothed levels and peak-hold markers, each in 0..1, sized `count`.
  std::pair<std::vector<float>, std::vector<float>> levels(int count);

 private:
  void reader();

  std::thread thread_;
  std::atomic<bool> running_{false};
  int pid_ = -1;
  int fd_ = -1;

  std::mutex mu_;
  std::deque<float> buf_;      // samples; time of buf_[i] = start_ + (dropped_ + i)/kRate
  double start_ = 0;           // playback time of the first decoded sample
  size_t dropped_ = 0;         // samples trimmed from the front so far
  double play_time_ = 0;

  std::vector<float> smooth_;
  std::vector<float> peaks_;
  std::chrono::steady_clock::time_point last_levels_call_;
  bool last_levels_valid_ = false;
};
