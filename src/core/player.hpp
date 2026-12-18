#pragma once

#include "audio/mpv_backend.hpp"
#include "core/types.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Player state: queue is "the album currently playing", with shuffle/repeat
// and navigation. All methods are thread-safe.
class Player {
 public:
  enum class Repeat { Off, All, One };

  void attach(MpvBackend* mpv);

  void play(AlbumPtr album, int trackIndex);
  void togglePause();
  void next();
  void prev();
  void advance();  // called when the current track ends naturally (EOF)
  bool takeEof();  // consumes the pending EOF flag

  void seekTo(double s);
  void seekBy(double d);
  void setVolume(int v);
  int volume() const;

  void toggleShuffle();
  void cycleRepeat();

  struct Snapshot {
    AlbumPtr album;
    int index = -1;  // index within album tracks
    std::string trackTitle;
    std::string trackPath;
    double pos = 0;
    double dur = 0;
    bool paused = true;
    bool stopped = true;
    bool shuffle = false;
    Repeat repeat = Repeat::Off;
    int volume = 70;
  };
  Snapshot snapshot() const;

 private:
  void startCurrent(bool autoplay);  // must be called without the mutex held

  mutable std::mutex mu_;
  MpvBackend* mpv_ = nullptr;
  AlbumPtr album_;
  std::vector<int> order_;
  int order_pos_ = -1;
  Repeat repeat_ = Repeat::Off;
  bool shuffle_ = false;
  int volume_ = 70;
  bool stopped_ = true;
  bool eof_pending_ = false;
  int error_streak_ = 0;
};
