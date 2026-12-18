#include "ui/app.hpp"

#include "core/metadata.hpp"

#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace {
bool termSize(int& w, int& h) {
  struct winsize ws {};
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 &&
      ws.ws_row > 0) {
    w = ws.ws_col;
    h = ws.ws_row;
    return true;
  }
  return false;
}
}  // namespace

TuiApp::TuiApp(Settings& st, std::shared_ptr<Library> library)
    : st_(st), library_(std::move(library)) {
  music_root_ = st.music_dir;
  covers_.setNotify([this] { notify(); });
  library_->setNotify([this] {
    filter();
    notify();
  });
  player_.attach(&backend_);
  player_.setVolume(st_.volume);
  filter();

  {
    const char* home = getenv("HOME");
    browsePath_ = (home && *home) ? home : "/";
  }
  loadBrowseDir();

  root_ = ftxui::Renderer([this] { return render(); });
  root_ = ftxui::CatchEvent(root_, [this](ftxui::Event e) {
    return handleEvent(e);
  });
}

TuiApp::~TuiApp() {
  running_ = false;
  library_->setNotify([] {});  // scan thread may still run; make its notify a no-op
  if (ticker_.joinable()) ticker_.join();
  spectrum_.stop();
  backend_.shutdown();
}

void TuiApp::run() {
  backend_.init();
  backend_.setTick([this] { notify(); });
  player_.setVolume(st_.volume);

  if (!music_root_.empty() && library_->albums().empty() && !library_->scanning())
    library_->scanAsync(music_root_);

  ftxui::App app = ftxui::App::Fullscreen();
  ftx_ = &app;
  running_ = true;
  ticker_ = std::thread([this] {
    while (running_.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (running_.load() && ftx_)
        ftx_->PostEvent(ftxui::Event::Special("asciamp-tick"));
    }
  });

  app.Loop(root_);

  running_ = false;
  if (ticker_.joinable()) ticker_.join();
  st_.volume = player_.volume();
  spectrum_.stop();
  backend_.shutdown();
  ftx_ = nullptr;
  save_settings(st_);
}

std::string TuiApp::renderStatic(int w, int h, bool syncCovers) {
  staticW_ = w;
  staticH_ = h;
  if (syncCovers) {
    Layout L = computeLayout(w, h);
    if (tab_ == 0) {
      const int total =
          std::min<int>((int)filtered_.size(),
                        (gridScrollRow_ + L.gridRows) * L.cols + L.cols);
      for (int idx = gridScrollRow_ * L.cols;
           idx < std::max(gridScrollRow_ * L.cols, total); ++idx) {
        if (idx >= 0 && idx < (int)filtered_.size() &&
            !library_->albums().empty())
          covers_.buildNow(*library_->albums()[filtered_[idx]], L.coverW,
                           L.coverH, st_.color);
      }
    }
  }
  ftxui::Element doc = root_->Render();
  ftxui::Screen screen(w, h);
  ftxui::Render(screen, doc);
  staticW_ = 0;
  staticH_ = 0;
  return screen.ToString();
}

// ---------------------------------------------------------------- events --

void TuiApp::notify() {
  if (running_.load() && ftx_)
    ftx_->PostEvent(ftxui::Event::Special("asciamp-notify"));
}

void TuiApp::quit() {
  st_.volume = player_.volume();
  save_settings(st_);
  running_ = false;
  if (ftx_) ftx_->Exit();
}

bool TuiApp::handleEvent(ftxui::Event e) {
  if (e == ftxui::Event::Special("asciamp-tick") ||
      e == ftxui::Event::Special("asciamp-notify")) {
    if (player_.takeEof()) player_.advance();
    syncSpectrum();
    return true;
  }
  if (e.is_mouse()) return handleMouse(e.mouse());
  return handleKey(e);
}

void TuiApp::syncSpectrum() {
  auto snap = player_.snapshot();
  if (snap.stopped || snap.trackPath.empty()) {
    if (spectrum_.active()) spectrum_.stop();
    specPath_.clear();
    specPos_ = -1e9;
    return;
  }
  if (snap.trackPath != specPath_ || std::fabs(snap.pos - specPos_) > 0.8) {
    specPath_ = snap.trackPath;
    spectrum_.start(snap.trackPath, snap.pos);
  }
  specPos_ = snap.pos;
  spectrum_.setPlayTime(snap.pos);
}

bool TuiApp::handleKey(ftxui::Event e) {
  if (focus_ == Focus::Search) {
    if (e == ftxui::Event::Escape) {
      search_.clear();
      focus_ = Focus::Albums;
      filter();
      return true;
    }
    if (e == ftxui::Event::Return) {
      focus_ = Focus::Tracks;
      ensureTrackVisible(layout());
      return true;
    }
    if (e == ftxui::Event::Backspace) {
      if (!search_.empty()) {
        while (!search_.empty() && (search_.back() & 0xC0) == 0x80)
          search_.pop_back();
        if (!search_.empty()) search_.pop_back();
        filter();
      }
      return true;
    }
    if (e.is_character()) {
      search_ += e.character();
      filter();
      return true;
    }
    return false;
  }

  const std::string c = e.is_character() ? e.character() : std::string();
  if (c == "q") { quit(); return true; }
  if (c == "/") { focus_ = Focus::Search; return true; }
  if (e == ftxui::Event::Tab) {
    focus_ = focus_ == Focus::Albums   ? Focus::Tracks
             : focus_ == Focus::Tracks ? Focus::Search
                                       : Focus::Albums;
    return true;
  }
  if (c == "1") { tab_ = 0; return true; }
  if (c == "2") { tab_ = 1; return true; }
  if (c == "3") { tab_ = 2; return true; }
  if (c == " ") { player_.togglePause(); return true; }
  if (c == "n") { player_.next(); return true; }
  if (c == "p") { player_.prev(); return true; }
  if (c == "s") { player_.toggleShuffle(); return true; }
  if (c == "r") { player_.cycleRepeat(); return true; }
  if (c == "v") { spectrumOn_ = !spectrumOn_; return true; }
  if (c == "c") {
    st_.color = !st_.color;
    covers_.clear();
    return true;
  }
  if (c == "+" || c == "=") {
    player_.setVolume(player_.volume() + 5);
    return true;
  }
  if (c == "-" || c == "_") {
    player_.setVolume(player_.volume() - 5);
    return true;
  }
  if (e == ftxui::Event::F5 && !music_root_.empty()) {
    library_->scanAsync(music_root_);
    return true;
  }
  if (e == ftxui::Event::Return) {
    if (tab_ == 2) {
      browseActivate();
      return true;
    }
    if (tab_ == 0) {
      if (focus_ == Focus::Albums)
        playAlbumAt(selAlbum_);
      else
        playSelectedTrack();
    } else {
      player_.togglePause();
    }
    return true;
  }

  const Layout L = layout();
  if (e == ftxui::Event::Backspace && tab_ == 2) {
    browseUp();
    return true;
  }
  if (e == ftxui::Event::ArrowUp || e == ftxui::Event::ArrowDown ||
      e == ftxui::Event::ArrowLeft || e == ftxui::Event::ArrowRight) {
    const bool up = e == ftxui::Event::ArrowUp;
    const bool down = e == ftxui::Event::ArrowDown;
    const bool left = e == ftxui::Event::ArrowLeft;
    const bool right = e == ftxui::Event::ArrowRight;
    if (tab_ == 2) {
      if (up) browseMove(-1);
      if (down) browseMove(1);
      if (left) browseUp();
      if (right) browseActivate();
      return true;
    }
    if (tab_ == 0 && focus_ == Focus::Albums) {
      const int n = (int)filtered_.size();
      if (n > 0) {
        if (right) selAlbum_ = std::min(n - 1, selAlbum_ + 1);
        if (left) selAlbum_ = std::max(0, selAlbum_ - 1);
        if (up) selAlbum_ = std::max(0, selAlbum_ - L.cols);
        if (down) selAlbum_ = std::min(n - 1, selAlbum_ + L.cols);
        ensureGridVisible(L);
        selTrack_ = 0;
        ensureTrackVisible(L);
      }
      return true;
    }
    // tracks panel (tab 1 always, tab 0 when focus is on tracks)
    if (tab_ == 1 || focus_ == Focus::Tracks) {
      if (up || down) {
        const int cnt = trackCount();
        if (cnt > 0) {
          selTrack_ = std::clamp(selTrack_ + (down ? 1 : -1), 0, cnt - 1);
          ensureTrackVisible(L);
        }
        return true;
      }
      if (left) { player_.seekBy(-5); return true; }
      if (right) { player_.seekBy(5); return true; }
    }
    if (tab_ == 0 && focus_ == Focus::Albums && right) {
      focus_ = Focus::Tracks;
      return true;
    }
  }
  return false;
}

bool TuiApp::handleMouse(ftxui::Mouse m) {
  const Layout L = layout();

  if (m.button == ftxui::Mouse::WheelUp ||
      m.button == ftxui::Mouse::WheelDown) {
    const int dir = m.button == ftxui::Mouse::WheelDown ? 1 : -1;
    if (tab_ == 2 && m.y >= L.mainY && m.y < L.mainY + L.innerH + 2) {
      browseScroll_ = std::clamp(browseScroll_ + dir, 0,
                                 std::max(0, (int)browse_.size() - L.browRows));
      return true;
    }
    if (m.x >= L.gridX && m.x < L.gridX + L.gridW && tab_ == 0) {
      scrollGrid(dir);
      return true;
    }
    if (m.x >= L.trackX && m.x < L.trackX + L.trackW) {
      scrollTracks(dir);
      return true;
    }
    if (L.specVisible && m.x >= L.specX) return true;
    return false;
  }

  if (m.motion == ftxui::Mouse::Released) {
    drag_ = Drag::None;
    return true;
  }
  if (m.motion == ftxui::Mouse::Moved) {
    if (drag_ == Drag::Vol) { setVolumeFromX(L, m.x); return true; }
    if (drag_ == Drag::Seek) { seekFromX(L, m.x); return true; }
    return false;
  }
  if (m.button != ftxui::Mouse::Left || m.motion != ftxui::Mouse::Pressed)
    return false;

  // Top bar.
  if (L.tab1.contains(m.x, m.y)) { tab_ = 0; return true; }
  if (L.tab2.contains(m.x, m.y)) {
    tab_ = 1;
    if (focus_ == Focus::Albums) focus_ = Focus::Tracks;
    return true;
  }
  if (L.tab3.contains(m.x, m.y)) { tab_ = 2; return true; }
  if (L.search.contains(m.x, m.y)) { focus_ = Focus::Search; return true; }

  // Bottom bar.
  if (L.prevB.contains(m.x, m.y)) { player_.prev(); return true; }
  if (L.playB.contains(m.x, m.y)) { player_.togglePause(); return true; }
  if (L.nextB.contains(m.x, m.y)) { player_.next(); return true; }
  if (L.prog.contains(m.x, m.y)) {
    drag_ = Drag::Seek;
    seekFromX(L, m.x);
    return true;
  }
  if (L.vol.contains(m.x, m.y)) {
    drag_ = Drag::Vol;
    setVolumeFromX(L, m.x);
    return true;
  }
  if (L.shuf.contains(m.x, m.y)) { player_.toggleShuffle(); return true; }
  if (L.rep.contains(m.x, m.y)) { player_.cycleRepeat(); return true; }

  // Main zone.
  if (tab_ == 2 && m.y >= L.mainY && m.y < L.mainY + L.innerH) {    if (m.y >= L.browListY && m.y < L.browListY + L.browRows) {
      const int idx = browseScroll_ + (m.y - L.browListY);
      if (idx >= 0 && idx < (int)browse_.size()) {
        auto now = std::chrono::steady_clock::now();
        const bool doubleClick =
            idx == browseClickIdx_ &&
            now - browseClickTime_ < std::chrono::milliseconds(450);
        browseSel_ = idx;
        browseEnsureVisible(L);
        if (doubleClick && browse_[idx].dir) {
          browseClickIdx_ = -1;
          browseActivate();
        } else {
          browseClickIdx_ = idx;
          browseClickTime_ = now;
        }
      }
    } else if (L.scanBtn.contains(m.x, m.y)) {
      startScan(browsePath_);
    }
    return true;
  }
  if (tab_ == 0 && m.x >= L.gridX && m.x < L.gridX + L.gridW &&
      m.y >= L.mainY && m.y < L.mainY + L.innerH) {
    const int relY = m.y - L.mainY;
    if (relY < L.gridRows * L.cellH) {
      const int col = (m.x - L.gridX) / L.cellW;
      const int row = relY / L.cellH;
      if (col >= 0 && col < L.cols && row >= 0 && row < L.gridRows) {
        const int idx = (gridScrollRow_ + row) * L.cols + col;
        if (idx < (int)filtered_.size()) {
          focus_ = Focus::Albums;
          auto now = std::chrono::steady_clock::now();
          const bool doubleClick = idx == lastClickIdx_ &&
                                   now - lastClickTime_ <
                                       std::chrono::milliseconds(450);
          selAlbum_ = idx;
          selTrack_ = 0;
          ensureGridVisible(L);
          ensureTrackVisible(L);
          if (doubleClick) {
            lastClickIdx_ = -1;
            playAlbumAt(idx);
          } else {
            lastClickIdx_ = idx;
            lastClickTime_ = now;
          }
        }
      }
    } else {
      // Click on the peeked (cut-off) next row: page the grid down.
      scrollGrid(1);
    }
    return true;
  }

  if (tab_ == 1 && m.x >= L.bigCoverX &&
      m.x < L.bigCoverX + L.bigCoverW && m.y >= L.mainY &&
      m.y < L.mainY + L.innerH) {
    player_.togglePause();
    return true;
  }

  if (m.x >= L.trackX && m.x < L.trackX + L.trackW &&
      m.y >= L.trackHeaderY && m.y < L.trackHeaderY + L.trackRows) {
    const int ti = trackScroll_ + (m.y - L.trackHeaderY);
    if (ti >= 0 && ti < trackCount()) {
      selTrack_ = ti;
      ensureTrackVisible(L);
      focus_ = Focus::Tracks;
      playSelectedTrack();
    }
    return true;
  }
  if (L.specVisible && m.x >= L.specX) return true;
  return false;
}

// -------------------------------------------------------------- selection --

AlbumPtr TuiApp::selectedAlbum() const {
  if (selAlbum_ >= 0 && selAlbum_ < (int)filtered_.size())
    return library_->albums()[filtered_[selAlbum_]];
  return nullptr;
}

AlbumPtr TuiApp::currentAlbum() const {
  if (tab_ == 1) {
    auto snap = player_.snapshot();
    if (snap.album) return snap.album;
    return selectedAlbum();
  }
  return selectedAlbum();
}

int TuiApp::trackCount() const {
  auto album = currentAlbum();
  return album ? (int)album->tracks.size() : 0;
}

void TuiApp::playSelectedTrack() {
  auto album = currentAlbum();
  if (!album) return;
  if (selTrack_ < 0 || selTrack_ >= (int)album->tracks.size()) return;
  player_.play(album, selTrack_);
}

void TuiApp::playAlbumAt(int filteredIdx) {
  if (filteredIdx < 0 || filteredIdx >= (int)filtered_.size()) return;
  auto album = library_->albums()[filtered_[filteredIdx]];
  if (!album || album->tracks.empty()) return;
  selTrack_ = 0;
  player_.play(album, 0);
}

void TuiApp::ensureGridVisible(const Layout& L) {
  if (selAlbum_ < 0) selAlbum_ = 0;
  const int n = (int)filtered_.size();
  const int maxRow = std::max(0, (n + L.cols - 1) / L.cols - 1);
  const int row = std::min(selAlbum_ / std::max(1, L.cols), maxRow);
  const int maxScroll = std::max(0, maxRow - L.gridRows + 1);
  gridScrollRow_ = std::clamp(gridScrollRow_, 0, maxScroll);
  if (row < gridScrollRow_) gridScrollRow_ = row;
  if (row >= gridScrollRow_ + L.gridRows) gridScrollRow_ = row - L.gridRows + 1;
  gridScrollRow_ = std::clamp(gridScrollRow_, 0, maxScroll);
}

void TuiApp::ensureTrackVisible(const Layout& L) {
  const int n = trackCount();
  if (n <= 0) { trackScroll_ = 0; return; }
  selTrack_ = std::clamp(selTrack_, 0, n - 1);
  trackScroll_ = std::clamp(trackScroll_, 0, std::max(0, n - L.trackRows));
  if (selTrack_ < trackScroll_) trackScroll_ = selTrack_;
  if (selTrack_ >= trackScroll_ + L.trackRows)
    trackScroll_ = selTrack_ - L.trackRows + 1;
  trackScroll_ = std::clamp(trackScroll_, 0, std::max(0, n - L.trackRows));
}

void TuiApp::scrollGrid(int dir) {
  const Layout L = layout();
  const int rows = std::max(0, ((int)filtered_.size() + L.cols - 1) / L.cols);
  const int maxScroll = std::max(0, rows - L.gridRows);
  gridScrollRow_ = std::clamp(gridScrollRow_ + dir, 0, maxScroll);
}

void TuiApp::scrollTracks(int dir) {
  const Layout L = layout();
  const int n = trackCount();
  const int maxScroll = std::max(0, n - L.trackRows);
  trackScroll_ = std::clamp(trackScroll_ + dir, 0, maxScroll);
}

void TuiApp::seekFromX(const Layout& L, int x) {
  auto snap = player_.snapshot();
  if (snap.dur <= 0) return;
  const double ratio =
      std::clamp((double)(x - L.prog.x - 1) / std::max(1, L.progInner), 0.0, 1.0);
  player_.seekTo(ratio * snap.dur);
}

void TuiApp::setVolumeFromX(const Layout& L, int x) {
  const double ratio = std::clamp((double)(x - L.vol.x - 4) / 8.0, 0.0, 1.0);
  player_.setVolume((int)(ratio * 100.0 + 0.5));
}

void TuiApp::filter() {
  filtered_.clear();
  const std::string q = lower_ascii(search_);
  const auto& albums = library_->albums();
  for (int i = 0; i < (int)albums.size(); ++i) {
    const Album& a = *albums[i];
    if (q.empty() ||
        lower_ascii(a.title).find(q) != std::string::npos ||
        lower_ascii(a.artist).find(q) != std::string::npos) {
      filtered_.push_back(i);
    }
  }
  selAlbum_ = std::clamp(selAlbum_, 0, std::max(0, (int)filtered_.size() - 1));
  selTrack_ = 0;
  gridScrollRow_ = 0;
  trackScroll_ = 0;
}

// ---------------------------------------------------------- folder browser --

void TuiApp::loadBrowseDir() {
  browse_.clear();
  browse_.push_back({"..", true});
  std::vector<std::filesystem::path> dirs, files;
  std::error_code ec;
  std::filesystem::directory_iterator it(
      browsePath_, std::filesystem::directory_options::skip_permission_denied,
      ec);
  std::filesystem::directory_iterator end;
  while (!ec && it != end) {
    const auto entry = *it;
    std::error_code ec2;
    const std::string name = entry.path().filename().string();
    if (!name.empty() && name[0] != '.') {
      if (entry.is_directory(ec2))
        dirs.push_back(entry.path());
      else if (!ec2 && entry.is_regular_file(ec2))
        files.push_back(entry.path());
    }
    ec2.clear();
    it.increment(ec);
  }
  auto byName = [](const std::filesystem::path& a,
                   const std::filesystem::path& b) {
    return lower_ascii(a.filename().string()) <
           lower_ascii(b.filename().string());
  };
  std::sort(dirs.begin(), dirs.end(), byName);
  std::sort(files.begin(), files.end(), byName);
  for (const auto& d : dirs) browse_.push_back({d.filename().string(), true});
  for (const auto& f : files) browse_.push_back({f.filename().string(), false});
  browseSel_ = std::clamp(browseSel_, 0, std::max(0, (int)browse_.size() - 1));
  browseScroll_ = 0;
}

void TuiApp::browseEnsureVisible(const Layout& L) {
  browseSel_ = std::clamp(browseSel_, 0, std::max(0, (int)browse_.size() - 1));
  const int maxScroll = std::max(0, (int)browse_.size() - L.browRows);
  browseScroll_ = std::clamp(browseScroll_, 0, maxScroll);
  if (browseSel_ < browseScroll_) browseScroll_ = browseSel_;
  if (browseSel_ >= browseScroll_ + L.browRows)
    browseScroll_ = browseSel_ - L.browRows + 1;
  browseScroll_ = std::clamp(browseScroll_, 0, maxScroll);
}

void TuiApp::browseMove(int delta) {
  browseSel_ =
      std::clamp(browseSel_ + delta, 0, std::max(0, (int)browse_.size() - 1));
  browseEnsureVisible(layout());
}

void TuiApp::browseUp() {
  const std::filesystem::path parent = browsePath_.parent_path();
  if (!browsePath_.empty() && parent == browsePath_) return;  // already at root
  browsePath_ = parent.empty() ? std::filesystem::path("/") : parent;
  browseSel_ = 0;
  loadBrowseDir();
}

void TuiApp::browseDescend(const std::string& name) {
  browsePath_ /= name;
  browseSel_ = 0;
  loadBrowseDir();
}

void TuiApp::browseActivate() {
  if (browseSel_ <= 0 || browseSel_ >= (int)browse_.size()) return;
  const auto& e = browse_[browseSel_];
  if (e.dir) {
    browseDescend(e.name);
    return;
  }
  if (is_audio_file(browsePath_ / e.name)) startScan(browsePath_);
}

void TuiApp::startScan(const std::filesystem::path& p) {
  st_.music_dir = p.string();
  music_root_ = st_.music_dir;
  library_->scanAsync(p);
  tab_ = 0;
  selTrack_ = 0;
  notify();
}

// --------------------------------------------------------------- geometry --

TuiApp::Layout TuiApp::computeLayout(int w, int h) const {
  Layout L;
  L.W = w;
  L.H = h;
  L.ok = w >= 90 && h >= 20;
  if (!L.ok) return L;

  L.mainY = 4;
  L.innerW = w - 2;
  L.innerH = h - 8;

  // top bar
  L.tab1 = Rect{2, 1, 13, 1};
  L.tab2 = Rect{17, 1, 17, 1};
  L.tab3 = Rect{36, 1, 12, 1};
  const int slen = (int)searchLabelText().size();
  L.search = Rect{w - 1 - slen, 1, std::max(1, slen), 1};

  // bottom bar
  const int barY = h - 2;
  const int fixed = 69;
  L.progInner = std::clamp(L.innerW - fixed, 8, 30);
  int x = 2;
  L.prevB = Rect{x, barY, 5, 1}; x += 6;
  L.playB = Rect{x, barY, 6, 1}; x += 7;
  L.nextB = Rect{x, barY, 5, 1}; x += 7;
  L.prog = Rect{x, barY, L.progInner + 2, 1}; x += L.progInner + 3;
  L.timeR = Rect{x, barY, 11, 1}; x += 14;
  L.vol = Rect{x, barY, 13, 1}; x += 16;
  L.shuf = Rect{x, barY, 6, 1}; x += 8;
  L.rep = Rect{x, barY, 7, 1};

  // main zone
  L.bigCoverX = 1;
  // Big cover: up to 176x88, clamped to the terminal.
  L.bigCoverH = std::clamp(L.innerH - 3, 6, 88);
  L.bigCoverW = std::min(176, std::min(L.bigCoverH * 2,
                                       std::max(22, L.innerW - 26)));
  L.bigCoverH = std::min(L.bigCoverH, std::max(6, L.bigCoverW / 2));
  L.specVisible = (tab_ == 1 && spectrumOn_);
  L.trackHeaderY = L.mainY + 3;
  L.trackRows = std::max(1, L.innerH - 3);

  const int rightLimit = w - 2;
  if (tab_ == 0) {
    // Library: exactly two covers per row, tracks panel on the right.
    // Cover size adapts: up to 80x40 on wide terminals, smaller on narrow.
    L.gridX = 1;
    const int trackWwant = 44;
    const int gridAvail = rightLimit - L.gridX - 3 - trackWwant;
    L.cols = gridAvail >= 36 ? 2 : 1;
    int cellW = std::clamp((gridAvail - 1) / L.cols, 18, 82);
    // Cap height at innerH-5 so a 3-line peek of the next row always fits.
    int coverH = std::clamp((cellW - 2) / 2, 6, std::max(6, L.innerH - 5));
    int coverW = coverH * 2;
    if (coverW > cellW - 2) {
      coverW = cellW - 2;
      coverH = coverW / 2;
    }
    L.coverW = coverW;
    L.coverH = coverH;
    L.cellW = coverW + 2;
    L.cellH = coverH + 2;
    L.gridW = L.cols * L.cellW;
    L.trackX = L.gridX + L.gridW + 2;
    L.trackW = std::clamp(rightLimit - L.trackX + 1, 20, 44);
    // Reserve 3 lines for the peek strip when more than one row exists.
    const bool multiple_rows = (int)filtered_.size() > L.cols;
    L.gridRows = std::max(1, (L.innerH - (multiple_rows ? 3 : 0)) / L.cellH);
  } else if (tab_ == 2) {
    L.browListY = L.mainY + 2;
    L.browRows = std::max(1, L.innerH - 3);
    L.scanBtn = Rect{1, L.mainY + L.innerH - 1, 22, 1};
  } else {
    L.trackX = L.bigCoverX + L.bigCoverW + 2;
    if (L.specVisible) {
      // Spectrum stretches over ALL remaining width, to the right edge.
      L.trackW = 44;
      L.specX = L.trackX + L.trackW + 1;
      L.specW = rightLimit - L.specX + 1;
      if (L.specW < 16) {  // cramped terminal: shrink the track panel a bit
        L.trackW = std::clamp(rightLimit - L.trackX - 17, 20, 44);
        L.specX = L.trackX + L.trackW + 1;
        L.specW = rightLimit - L.specX + 1;
      }
    } else {
      L.trackW = std::clamp(rightLimit - L.trackX + 1, 20, 44);
    }
    L.cols = 1;
    L.gridRows = 1;
  }
  return L;
}

TuiApp::Layout TuiApp::layout() const {
  int w = staticW_, h = staticH_;
  if (w <= 0 || h <= 0) {
    if (!termSize(w, h)) {
      w = 100;
      h = 30;
    }
  }
  return computeLayout(w, h);
}

ftxui::Element TuiApp::render() {
  const Layout L = layout();
  if (!L.ok)
    return ftxui::vbox({ftxui::text("asciamp: terminal is too small."),
                        ftxui::text("At least 90x20 is required.")});
  return ftxui::vbox({
      topBar(L),
      mainZone(L),
      playerBar(L),
  });
}
