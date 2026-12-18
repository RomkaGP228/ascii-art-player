#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

struct mpv_handle;

// Playback engine: libmpv linked in-process. All mpv API calls happen on the
// calling (UI) thread; a background thread only drains mpv events and updates
// atomics / fires callbacks.
class MpvBackend {
 public:
  MpvBackend() = default;
  ~MpvBackend();

  MpvBackend(const MpvBackend&) = delete;
  MpvBackend& operator=(const MpvBackend&) = delete;

  bool init();
  void shutdown();

  void load(const std::string& path, bool autoplay);
  void stop();
  void setPaused(bool p);
  void setVolume(double v);  // 0..100
  void seekTo(double s);     // absolute seconds

  double position() const { return pos_.load(std::memory_order_relaxed); }
  double duration() const { return dur_.load(std::memory_order_relaxed); }
  bool paused() const { return paused_.load(std::memory_order_relaxed); }

  // tick: called (throttled) from the mpv event thread on property changes.
  // end:  called from the mpv event thread when a track finishes naturally.
  void setTick(std::function<void()> cb) { tick_cb_ = std::move(cb); }
  void setEnd(std::function<void()> cb) { end_cb_ = std::move(cb); }

 private:
  void eventLoop();
  void fireTick();

  mpv_handle* h_ = nullptr;
  std::thread thread_;
  std::atomic<bool> quit_{false};
  std::atomic<double> pos_{0};
  std::atomic<double> dur_{0};
  std::atomic<bool> paused_{true};
  std::function<void()> tick_cb_;
  std::function<void()> end_cb_;
  std::chrono::steady_clock::time_point last_tick_;
};
