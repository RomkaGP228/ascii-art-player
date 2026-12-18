#include "ui/app.hpp"

#include <ftxui/screen/cell.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

// ---------------------------------------------------------------- helpers --

namespace {
size_t utf8Len(const std::string& s) {
  size_t n = 0;
  for (unsigned char ch : s)
    if ((ch & 0xC0) != 0x80) ++n;
  return n;
}

std::string utf8Trunc(const std::string& s, size_t maxCp) {
  std::string out;
  size_t n = 0;
  for (size_t i = 0; i < s.size() && n < maxCp;) {
    unsigned char ch = s[i];
    size_t len = 1;
    if ((ch & 0xE0) == 0xC0) len = 2;
    else if ((ch & 0xF0) == 0xE0) len = 3;
    else if ((ch & 0xF8) == 0xF0) len = 4;
    out.append(s, i, len);
    ++n;
    i += len;
  }
  return out;
}

std::string utf8Pad(const std::string& s, int width) {
  std::string t = utf8Trunc(s, (size_t)std::max(0, width));
  while ((int)utf8Len(t) < width) t += ' ';
  return t;
}

std::string padLeft(const std::string& s, int width) {
  std::string t = utf8Trunc(s, (size_t)std::max(0, width));
  while ((int)utf8Len(t) < width) t = " " + t;
  return t;
}

std::string fmtTime(double sec) {
  if (sec < 0 || !std::isfinite(sec)) sec = 0;
  const int s = (int)sec;
  char buf[16];
  snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
  return buf;
}
}  // namespace

// ----------------------------------------------------------------- frame --

ftxui::Element TuiApp::frame(ftxui::Element inner) const {
  using namespace ftxui;
  Cell dash;
  dash.character = "-";
  return vbox({
      hbox({text("+"), separator(dash) | flex, text("+")}),
      hbox({vtext("|"), std::move(inner) | xflex, vtext("|")}),
      hbox({text("+"), separator(dash) | flex, text("+")}),
  });
}

// ---------------------------------------------------------------- top bar --

std::string TuiApp::searchLabelText() const {
  if (focus_ == Focus::Search) return "search: " + search_ + "_";
  return search_.empty() ? "search: ( / )" : "search: " + search_;
}

ftxui::Element TuiApp::topBar(const Layout& L) {
  using namespace ftxui;
  (void)L;
  auto mkTab = [](const std::string& label, bool active) {
    Element e = text(label);
    if (active) e = e | inverted;
    return e;
  };
  Elements row;
  row.push_back(text(" "));
  row.push_back(mkTab(" [1] Library ", tab_ == 0));
  row.push_back(text("  "));
  row.push_back(mkTab(" [2] Now Playing ", tab_ == 1));
  row.push_back(text("  "));
  row.push_back(mkTab(" [3] Folder ", tab_ == 2));
  if (library_->scanning()) row.push_back(text("   scanning..."));
  row.push_back(filler());
  Element se = text(searchLabelText());
  if (focus_ == Focus::Search) se = se | inverted;
  row.push_back(std::move(se));
  return frame(hbox(std::move(row)));
}

// -------------------------------------------------------------- main zone --

ftxui::Element TuiApp::mainZone(const Layout& L) {
  using namespace ftxui;
  if (tab_ == 2) return frame(browserZone(L));
  const std::string divider((size_t)std::max(1, L.innerH), '|');
  Elements row;
  if (tab_ == 0) {
    row.push_back(gridZone(L));
    row.push_back(vtext(divider));
    row.push_back(hbox({text(" "), tracksPanel(L)}));
  } else {
    row.push_back(bigCoverZone(L));
    row.push_back(vtext(divider));
    row.push_back(hbox({text(" "), tracksPanel(L)}));
    if (L.specVisible) {
      row.push_back(vtext(divider));
      row.push_back(spectrumZone(L));
    }
  }
  return frame(hbox(std::move(row)));
}

// ----------------------------------------------------------------- covers --

ftxui::Element TuiApp::coverElement(const AsciiImage& img, int maxLines) {
  using namespace ftxui;
  const int h = maxLines < 0 ? img.h : std::min(img.h, maxLines);
  Elements lines;
  for (int y = 0; y < h; ++y) {
    const std::string rowStr = img.chars.substr((size_t)y * img.w, img.w);
    if (img.colors.empty()) {
      lines.push_back(text(rowStr));
    } else {
      Elements segs;
      int x = 0;
      while (x < img.w) {
        const auto c = img.colors[(size_t)y * img.w + x];
        std::string run;
        while (x < img.w && img.colors[(size_t)y * img.w + x] == c) {
          run += img.chars[(size_t)y * img.w + x];
          ++x;
        }
        segs.push_back(text(run) | color(Color::RGB(c[0], c[1], c[2])));
      }
      lines.push_back(hbox(std::move(segs)));
    }
  }
  return vbox(std::move(lines));
}

std::shared_ptr<const AsciiImage> TuiApp::coverImage(const AlbumPtr& album,
                                                     int w, int h) {
  auto img = album ? covers_.get(album, w, h, st_.color) : nullptr;
  if (!img) img = std::make_shared<AsciiImage>(ascii_placeholder(w, h));
  return img;
}

ftxui::Element TuiApp::coverArt(const AlbumPtr& album, int w, int h) {
  return coverElement(*coverImage(album, w, h));
}

// ------------------------------------------------------------- album grid --

ftxui::Element TuiApp::gridZone(const Layout& L) {
  using namespace ftxui;
  Elements rows;
  if (filtered_.empty()) {
    rows.push_back(text(search_.empty()
                            ? " no albums found - press [3] Folder to pick a "
                              "music folder "
                            : " nothing matches the search "));
    rows.push_back(filler());
    return vbox(std::move(rows));
  }
  const int first = gridScrollRow_ * L.cols;
  for (int r = 0; r < L.gridRows; ++r) {
    Elements cells;
    for (int c = 0; c < L.cols; ++c) {
      const int idx = first + r * L.cols + c;
      if (idx >= (int)filtered_.size()) {
        cells.push_back(text(std::string((size_t)L.cellW, ' ')));
        continue;
      }
      auto album = library_->albums()[filtered_[idx]];
      const bool sel = (idx == selAlbum_);
      const bool playing = (player_.snapshot().album == album);
      Element cov = coverArt(album, L.coverW, L.coverH);
      if (sel) cov = cov | inverted;
      const std::string& dispTitle = album->label.empty() ? album->title : album->label;
      const std::string label =
          (playing ? "*" : " ") + utf8Trunc(dispTitle, (size_t)L.cellW - 2);
      const std::string artist =
          " " + utf8Trunc(album->artist, (size_t)L.cellW - 2);
      cells.push_back(hbox({
          text(" "),
          vbox({std::move(cov), text(utf8Pad(label, L.cellW - 2)),
                text(utf8Pad(artist, L.cellW - 2))}),
          text(" "),
      }));
    }
    rows.push_back(hbox(std::move(cells)));
  }

  // Peek strip: a clipped slice of the next row, so it is obvious the grid
  // keeps scrolling below.
  const int used = L.gridRows * L.cellH;
  const int leftover = L.innerH - used;
  const int nextIdx = first + L.gridRows * L.cols;
  if (nextIdx < (int)filtered_.size() && leftover >= 2) {
    const int lines = std::min(leftover, L.coverH);
    Elements cells;
    for (int c = 0; c < L.cols; ++c) {
      const int idx = nextIdx + c;
      if (idx >= (int)filtered_.size()) {
        cells.push_back(text(std::string((size_t)L.cellW, ' ')));
        continue;
      }
      auto album = library_->albums()[filtered_[idx]];
      Element cov = coverElement(*coverImage(album, L.coverW, L.coverH), lines);
      cells.push_back(hbox({text(" "), std::move(cov), text(" ")}));
    }
    rows.push_back(hbox(std::move(cells)));
  }

  rows.push_back(filler());
  return vbox(std::move(rows));
}

// ------------------------------------------------------------ track panel --

ftxui::Element TuiApp::tracksPanel(const Layout& L) {
  using namespace ftxui;
  const int w = L.trackW;
  auto album = currentAlbum();
  Elements rows;
  if (!album) {
    rows.push_back(text(" select an album in the grid <-"));
    rows.push_back(filler());
    return vbox(std::move(rows));
  }
  auto snap = player_.snapshot();
  const std::string& dispTitle = album->label.empty() ? album->title : album->label;
  rows.push_back(text(utf8Pad(" " + dispTitle, w)));
  rows.push_back(text(utf8Pad(
      " " + album->artist + "  -  " + std::to_string(album->tracks.size()) +
          " tracks",
      w)));
  rows.push_back(text(std::string((size_t)w, '-')));
  const int n = (int)album->tracks.size();
  for (int i = 0; i < L.trackRows; ++i) {
    const int ti = trackScroll_ + i;
    if (ti >= n) break;
    const Track& t = album->tracks[ti];
    char mark = ' ';
    if (snap.album == album && snap.index == ti)
      mark = '*';
    else if (ti == selTrack_)
      mark = '>';
    const std::string num =
        t.number > 0 ? std::to_string(t.number) : std::to_string(ti + 1);
    const std::string line =
        std::string(1, mark) + " " +
        utf8Pad(num + ". " + t.title, w - 9) + " " +
        padLeft(fmtTime(t.seconds), 6);
    Element le = text(utf8Pad(line, w));
    if (ti == selTrack_ && focus_ == Focus::Tracks)
      le = le | inverted;
    else if (snap.album == album && snap.index == ti)
      le = le | bold;
    rows.push_back(std::move(le));
  }
  rows.push_back(filler());
  return vbox(std::move(rows));
}

// ---------------------------------------------------------- now playing ----

ftxui::Element TuiApp::bigCoverZone(const Layout& L) {
  using namespace ftxui;
  auto snap = player_.snapshot();
  auto album = snap.album ? snap.album : selectedAlbum();
  Elements rows;
  if (!album) {
    rows.push_back(text(" nothing playing - open the Library tab [1] "));
    rows.push_back(filler());
    return vbox(std::move(rows));
  }
  rows.push_back(coverArt(album, L.bigCoverW, L.bigCoverH));
  rows.push_back(text(utf8Pad(" " + snap.trackTitle, L.bigCoverW)));
  rows.push_back(text(
      utf8Pad(" " + (album->label.empty() ? album->title : album->label) +
                  " - " + album->artist,
              L.bigCoverW)));
  rows.push_back(filler());
  return vbox(std::move(rows));
}

// --------------------------------------------------------------- spectrum --

ftxui::Element TuiApp::spectrumZone(const Layout& L) {
  using namespace ftxui;
  const int w = L.specW;
  const int h = L.innerH;
  Elements rows;
  if (!spectrumOn_) {
    rows.push_back(text("[SPECTRUM OFF] (v)"));
    rows.push_back(filler());
    return vbox(std::move(rows));
  }
  auto [lv, pk] = spectrum_.levels(w);
  static const char* ramp = ".:-=+*#%@";
  for (int y = 0; y < h; ++y) {
    const int rowFromBottom = h - 1 - y;
    std::string line((size_t)w, ' ');
    for (int i = 0; i < w; ++i) {
      const float l = i < (int)lv.size() ? lv[i] : 0.0f;
      const float p = i < (int)pk.size() ? pk[i] : 0.0f;
      const float f = l * h - (float)rowFromBottom;
      char c = ' ';
      if (f > 0) c = ramp[std::min(8, (int)(f * 9))];
      if (p > 0.03f && rowFromBottom == (int)(p * h)) c = '#';
      line[(size_t)i] = c;
    }
    rows.push_back(text(line));
  }
  return vbox(std::move(rows));
}

// ---------------------------------------------------------------- browser --

ftxui::Element TuiApp::browserZone(const Layout& L) {
  using namespace ftxui;
  const int w = L.innerW;
  Elements rows;

  // Current path (keep the tail if it does not fit).
  std::string p = browsePath_.string();
  if ((int)p.size() > w - 4) {
    std::string tail = p.substr(p.size() - (size_t)(w - 7));
    p = "..." + tail.substr(tail.find('/') + 1);
  }
  rows.push_back(text(utf8Pad(" " + p, w)));
  rows.push_back(text(std::string((size_t)w, '-')));

  for (int i = 0; i < L.browRows; ++i) {
    const int idx = browseScroll_ + i;
    if (idx >= (int)browse_.size()) break;
    const auto& e = browse_[idx];
    const std::string name =
        idx == 0 ? ".." : e.name + (e.dir ? "/" : "");
    std::string line = (idx == browseSel_ ? "> " : "  ") + name;
    Element le = text(utf8Pad(line, w));
    if (!e.dir) le = le | dim;
    if (idx == browseSel_) le = le | inverted;
    rows.push_back(std::move(le));
  }
  rows.push_back(filler());
  rows.push_back(hbox({
      text(" [ scan this folder ] ") | inverted,
      filler(),
      text("Enter: open   Backspace: up   double-click: open "),
  }));
  return vbox(std::move(rows));
}

// ------------------------------------------------------------ player bar --

ftxui::Element TuiApp::playerBar(const Layout& L) {
  using namespace ftxui;
  auto snap = player_.snapshot();
  const std::string playLabel =
      (!snap.stopped && !snap.paused) ? "[ || ]" : "[ |> ]";
  std::string prog((size_t)L.progInner, '-');
  if (snap.dur > 0) {
    const int fill = std::clamp(
        (int)(snap.pos / snap.dur * L.progInner), 0, L.progInner);
    for (int i = 0; i < fill; ++i) prog[(size_t)i] = '#';
  }
  const std::string time = padLeft(fmtTime(snap.pos) + "/" + fmtTime(snap.dur), 11);
  const int volFill =
      std::clamp((int)(snap.volume / 100.0 * 8 + 0.5), 0, 8);
  std::string volBar(8, '.');
  for (int i = 0; i < volFill; ++i) volBar[(size_t)i] = '#';
  const std::string shuf = snap.shuffle ? "[SHUF]" : "[shuf]";
  const std::string rep = snap.repeat == Player::Repeat::One  ? "[R:ONE]"
                          : snap.repeat == Player::Repeat::All ? "[R:ALL]"
                                                               : "[r:off]";
  Elements row = {
      text(" "),
      text("[|<<]"), text(" "),
      text(playLabel), text(" "),
      text("[>>|]"), text("  "),
      text("[" + prog + "]"), text(" "),
      text(time), text("   "),
      text("VOL[" + volBar + "]"), text("   "),
      text(shuf), text("  "),
      text(rep),
  };
  return frame(hbox(std::move(row)));
}
