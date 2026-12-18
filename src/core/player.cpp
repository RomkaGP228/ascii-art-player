#include "core/player.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace {
std::string path_at(const AlbumPtr& album, const std::vector<int>& order,
                    int pos) {
  if (!album || pos < 0 || pos >= (int)order.size()) return "";
  const int idx = order[pos];
  if (idx < 0 || idx >= (int)album->tracks.size()) return "";
  return album->tracks[idx].path.string();
}
}  // namespace

void Player::attach(MpvBackend* mpv) {
  std::lock_guard<std::mutex> lock(mu_);
  mpv_ = mpv;
  if (mpv_) mpv_->setEnd([this] {
    std::lock_guard<std::mutex> l(mu_);
    eof_pending_ = true;
  });
}

// Loads the track at the current order position. Must be called WITHOUT the
// mutex held: it talks to mpv on this (UI) thread.
void Player::startCurrent(bool autoplay) {
  std::string path;
  {
    std::lock_guard<std::mutex> lock(mu_);
    path = path_at(album_, order_, order_pos_);
  }
  if (path.empty() || !mpv_) return;
  mpv_->load(path, autoplay);
  std::lock_guard<std::mutex> lock(mu_);
  stopped_ = false;
  error_streak_ = 0;
}

void Player::play(AlbumPtr album, int trackIndex) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    album_ = std::move(album);
    const int n = album_ ? (int)album_->tracks.size() : 0;
    if (n <= 0 || trackIndex < 0 || trackIndex >= n) {
      order_.clear();
      order_pos_ = -1;
      return;
    }
    order_.resize(n);
    for (int i = 0; i < n; ++i) order_[i] = i;
    if (shuffle_) {
      std::mt19937 rng{std::random_device{}()};
      std::shuffle(order_.begin(), order_.end(), rng);
      order_pos_ = 0;
      for (int i = 0; i < n; ++i)
        if (order_[i] == trackIndex) {
          std::swap(order_[0], order_[i]);
          break;
        }
    } else {
      order_pos_ = trackIndex;
    }
  }
  startCurrent(true);
}

void Player::togglePause() {
  if (!mpv_) return;
  bool startIt = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    startIt = stopped_;
  }
  if (startIt) {
    startCurrent(true);
    return;
  }
  mpv_->setPaused(!mpv_->paused());
}

void Player::next() {
  bool stopIt = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (order_.empty()) return;
    if (order_pos_ + 1 < (int)order_.size()) {
      ++order_pos_;
    } else if (repeat_ == Repeat::All) {
      order_pos_ = 0;
    } else {
      stopped_ = true;
      stopIt = true;
    }
  }
  if (stopIt)
    mpv_->stop();
  else
    startCurrent(true);
}

void Player::prev() {
  if (!mpv_) return;
  const double pos = mpv_->position();
  bool restart = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (order_.empty()) return;
    if (pos > 3.0) {
      restart = false;
    } else if (order_pos_ > 0) {
      --order_pos_;
    } else if (repeat_ == Repeat::All) {
      order_pos_ = (int)order_.size() - 1;
    } else {
      order_pos_ = 0;
    }
    restart = restart || pos <= 3.0;
  }
  if (restart)
    mpv_->seekTo(0);
  else
    startCurrent(true);
}

void Player::advance() {
  bool stopIt = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (order_.empty()) return;
    if (repeat_ == Repeat::One) {
      // restart same track, fall through
    } else if (order_pos_ + 1 < (int)order_.size()) {
      ++order_pos_;
    } else if (repeat_ == Repeat::All) {
      order_pos_ = 0;
    } else {
      stopped_ = true;
      stopIt = true;
    }
  }
  if (stopIt) {
    if (mpv_) mpv_->stop();
    return;
  }
  startCurrent(true);
}

bool Player::takeEof() {
  std::lock_guard<std::mutex> lock(mu_);
  return std::exchange(eof_pending_, false);
}

void Player::seekTo(double s) {
  if (mpv_) mpv_->seekTo(s);
}

void Player::seekBy(double d) {
  if (!mpv_) return;
  mpv_->seekTo(std::max(0.0, mpv_->position() + d));
}

void Player::setVolume(int v) {
  v = std::clamp(v, 0, 100);
  {
    std::lock_guard<std::mutex> lock(mu_);
    volume_ = v;
  }
  if (mpv_) mpv_->setVolume(v);
}

int Player::volume() const {
  std::lock_guard<std::mutex> lock(mu_);
  return volume_;
}

void Player::toggleShuffle() {
  std::lock_guard<std::mutex> lock(mu_);
  shuffle_ = !shuffle_;
}

void Player::cycleRepeat() {
  std::lock_guard<std::mutex> lock(mu_);
  switch (repeat_) {
    case Repeat::Off: repeat_ = Repeat::All; break;
    case Repeat::All: repeat_ = Repeat::One; break;
    case Repeat::One: repeat_ = Repeat::Off; break;
  }
}

Player::Snapshot Player::snapshot() const {
  std::lock_guard<std::mutex> lock(mu_);
  Snapshot s;
  s.album = album_;
  s.stopped = stopped_;
  s.shuffle = shuffle_;
  s.repeat = repeat_;
  s.volume = volume_;
  if (mpv_) {
    s.pos = mpv_->position();
    s.dur = mpv_->duration();
    s.paused = mpv_->paused();
  }
  if (album_ && order_pos_ >= 0 && order_pos_ < (int)order_.size()) {
    const int idx = order_[order_pos_];
    if (idx < (int)album_->tracks.size()) {
      s.index = idx;
      s.trackTitle = album_->tracks[idx].title;
      s.trackPath = album_->tracks[idx].path.string();
    }
  }
  return s;
}
