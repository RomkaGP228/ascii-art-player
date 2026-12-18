#pragma once

#include "audio/mpv_backend.hpp"
#include "audio/spectrum.hpp"
#include "core/cover.hpp"
#include "core/library.hpp"
#include "core/player.hpp"
#include "settings.hpp"

#include <ftxui/component/app.hpp>
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/mouse.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ftxui {
class App;
}

// The terminal UI. One custom-rendered root component with deterministic
// geometry (computed from the terminal size), so every mouse click maps to a
// known rectangle. Pure ASCII: borders are +/-/|, covers are ASCII art.
class TuiApp {
 public:
  TuiApp(Settings& st, std::shared_ptr<Library> library);
  ~TuiApp();

  TuiApp(const TuiApp&) = delete;
  TuiApp& operator=(const TuiApp&) = delete;

  void run();
  std::string renderStatic(int w, int h, bool syncCovers);
  void setTab(int t) { tab_ = t; }  // for --render-test --render-tab

 private:
  enum class Focus { Albums, Tracks, Search };

  struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int mx, int my) const {
      return mx >= x && mx < x + w && my >= y && my < y + h;
    }
  };

  struct Layout {
    bool ok = false;
    int W = 0, H = 0;
    int mainY = 4;   // first content row of the main zone
    int innerH = 0;  // main zone content height (between frame lines)
    int innerW = 0;  // = W - 2
    // top bar
    Rect tab1, tab2, tab3, search;
    // main zone
    int cols = 1, cellW = 22, cellH = 13, coverW = 20, coverH = 10;
    int gridX = 1, gridW = 0, gridRows = 1;
    int trackX = 0, trackW = 0, trackHeaderY = 0, trackRows = 0;
    int bigCoverX = 1, bigCoverW = 44, bigCoverH = 22;
    bool specVisible = false;
    int specX = 0, specW = 30;
    // folder browser (tab 3)
    int browListY = 0, browRows = 0;
    Rect scanBtn;
    // bottom bar
    Rect prevB, playB, nextB, prog, timeR, vol, shuf, rep;
    int progInner = 26;
  };

  Layout computeLayout(int w, int h) const;
  Layout layout() const;
  ftxui::Element render();
  bool handleEvent(ftxui::Event e);
  bool handleKey(ftxui::Event e);
  bool handleMouse(ftxui::Mouse m);

  void filter();
  void notify();
  void quit();
  void syncSpectrum();

  AlbumPtr selectedAlbum() const;
  AlbumPtr currentAlbum() const;  // album shown in the tracks panel
  int trackCount() const;
  void playSelectedTrack();
  void playAlbumAt(int filteredIdx);
  void ensureGridVisible(const Layout& L);
  void ensureTrackVisible(const Layout& L);
  void scrollGrid(int dir);
  void scrollTracks(int dir);
  void seekFromX(const Layout& L, int x);
  void setVolumeFromX(const Layout& L, int x);
  std::string searchLabelText() const;

  // folder browser
  struct BrowseEntry {
    std::string name;
    bool dir = false;
  };
  void loadBrowseDir();
  void browseMove(int delta);
  void browseUp();
  void browseActivate();
  void browseDescend(const std::string& name);
  void browseEnsureVisible(const Layout& L);
  void startScan(const std::filesystem::path& p);

  // widgets (defined in ui/widgets.cpp)
  ftxui::Element topBar(const Layout& L);
  ftxui::Element mainZone(const Layout& L);
  ftxui::Element gridZone(const Layout& L);
  std::shared_ptr<const AsciiImage> coverImage(const AlbumPtr& album, int w,
                                               int h);
  ftxui::Element coverArt(const AlbumPtr& album, int w, int h);
  ftxui::Element coverElement(const AsciiImage& img, int maxLines = -1);
  ftxui::Element tracksPanel(const Layout& L);
  ftxui::Element bigCoverZone(const Layout& L);
  ftxui::Element spectrumZone(const Layout& L);
  ftxui::Element browserZone(const Layout& L);
  ftxui::Element playerBar(const Layout& L);
  ftxui::Element frame(ftxui::Element inner) const;

  Settings& st_;
  std::shared_ptr<Library> library_;
  Player player_;
  MpvBackend backend_;
  Spectrum spectrum_;
  CoverCache covers_;

  ftxui::Component root_;
  ftxui::App* ftx_ = nullptr;
  std::atomic<bool> running_{false};
  std::thread ticker_;
  int staticW_ = 0, staticH_ = 0;  // fixed size for renderStatic()
  std::string music_root_;

  int tab_ = 0;
  Focus focus_ = Focus::Albums;
  std::string search_;
  std::vector<int> filtered_;
  int selAlbum_ = 0;
  int selTrack_ = 0;
  int gridScrollRow_ = 0;
  int trackScroll_ = 0;
  bool spectrumOn_ = true;

  std::string specPath_;
  double specPos_ = -1e9;

  int lastClickIdx_ = -1;
  std::chrono::steady_clock::time_point lastClickTime_;
  enum class Drag { None, Seek, Vol } drag_ = Drag::None;

  // folder browser state
  std::vector<BrowseEntry> browse_;
  std::filesystem::path browsePath_;
  int browseSel_ = 0;
  int browseScroll_ = 0;
  int browseClickIdx_ = -1;
  std::chrono::steady_clock::time_point browseClickTime_;
};
