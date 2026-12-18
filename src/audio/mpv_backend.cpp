#include "audio/mpv_backend.hpp"

#include <mpv/client.h>

#include <cmath>
#include <cstring>
#include <algorithm>

MpvBackend::~MpvBackend() {
  shutdown();
}

bool MpvBackend::init() {
  if (h_) return true;
  h_ = mpv_create();
  if (!h_) return false;

  mpv_set_option_string(h_, "terminal", "no");
  mpv_set_option_string(h_, "msg-level", "all=no");
  mpv_set_option_string(h_, "config", "no");        // never read user's mpv.conf
  mpv_set_option_string(h_, "load-scripts", "no");  // no lua scripts
  mpv_set_option_string(h_, "ytdl", "no");
  mpv_set_option_string(h_, "video", "no");            // audio only
  mpv_set_option_string(h_, "audio-display", "no");    // ignore embedded art
  mpv_set_option_string(h_, "input-default-bindings", "no");
  mpv_set_option_string(h_, "input-vo-keyboard", "no");
  mpv_set_option_string(h_, "osc", "no");
  mpv_set_option_string(h_, "gapless-audio", "weak");
  mpv_set_option_string(h_, "keep-open", "no");

  if (mpv_initialize(h_) < 0) {
    mpv_terminate_destroy(h_);
    h_ = nullptr;
    return false;
  }

  int flag_true = 1;
  mpv_set_property(h_, "pause", MPV_FORMAT_FLAG, &flag_true);
  double vol = 70;
  mpv_set_property(h_, "volume", MPV_FORMAT_DOUBLE, &vol);

  mpv_observe_property(h_, 0, "playback-time", MPV_FORMAT_DOUBLE);
  mpv_observe_property(h_, 1, "duration", MPV_FORMAT_DOUBLE);
  mpv_observe_property(h_, 2, "pause", MPV_FORMAT_FLAG);

  quit_ = false;
  thread_ = std::thread([this] { eventLoop(); });
  return true;
}

void MpvBackend::shutdown() {
  if (!h_) return;
  quit_ = true;
  if (thread_.joinable()) thread_.join();
  mpv_terminate_destroy(h_);
  h_ = nullptr;
}

// All playback commands are issued through the *_async mpv APIs: they only
// queue the request and return immediately, so the UI thread can never block
// on the mpv core (a blocking mpv_command here was freezing the whole UI).
void MpvBackend::load(const std::string& path, bool autoplay) {
  if (!h_) return;
  if (!autoplay) setPaused(true);
  const char* cmd[] = {"loadfile", path.c_str(), "replace", nullptr};
  mpv_command_async(h_, 0, cmd);
  if (autoplay) setPaused(false);
}

void MpvBackend::stop() {
  if (!h_) return;
  const char* cmd[] = {"stop", nullptr};
  mpv_command_async(h_, 0, cmd);
  pos_ = 0;
  dur_ = 0;
}

void MpvBackend::setPaused(bool p) {
  if (!h_) return;
  int flag = p ? 1 : 0;
  mpv_set_property_async(h_, 0, "pause", MPV_FORMAT_FLAG, &flag);
  paused_ = p;
}

void MpvBackend::setVolume(double v) {
  if (!h_) return;
  v = std::clamp(v, 0.0, 100.0);
  mpv_set_property_async(h_, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void MpvBackend::seekTo(double s) {
  if (!h_) return;
  if (s < 0) s = 0;
  std::string target = std::to_string(s);
  const char* cmd[] = {"seek", target.c_str(), "absolute", nullptr};
  mpv_command_async(h_, 0, cmd);
}

void MpvBackend::fireTick() {
  auto now = std::chrono::steady_clock::now();
  if (now - last_tick_ < std::chrono::milliseconds(80)) return;
  last_tick_ = now;
  if (tick_cb_) tick_cb_();
}

void MpvBackend::eventLoop() {
  while (!quit_) {
    mpv_event* ev = mpv_wait_event(h_, 0.15);
    if (!ev) continue;
    switch (ev->event_id) {
      case MPV_EVENT_PROPERTY_CHANGE: {
        auto* prop = static_cast<mpv_event_property*>(ev->data);
        if (prop && prop->name) {
          if (std::strcmp(prop->name, "playback-time") == 0 &&
              prop->format == MPV_FORMAT_DOUBLE && prop->data)
            pos_ = *static_cast<double*>(prop->data);
          else if (std::strcmp(prop->name, "duration") == 0 &&
                   prop->format == MPV_FORMAT_DOUBLE && prop->data)
            dur_ = *static_cast<double*>(prop->data);
          else if (std::strcmp(prop->name, "pause") == 0 &&
                   prop->format == MPV_FORMAT_FLAG && prop->data)
            paused_ = *static_cast<int*>(prop->data) != 0;
          fireTick();
        }
        break;
      }
      case MPV_EVENT_END_FILE: {
        auto* ef = static_cast<mpv_event_end_file*>(ev->data);
        if (ef && ef->reason == MPV_END_FILE_REASON_EOF && end_cb_) end_cb_();
        break;
      }
      case MPV_EVENT_SHUTDOWN:
        quit_ = true;
        return;
      default:
        break;
    }
  }
}
