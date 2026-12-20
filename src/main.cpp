#include "core/library.hpp"
#include "core/metadata.hpp"
#include "settings.hpp"
#include "ui/app.hpp"

#include <iostream>
#include <string>

namespace {
void usage() {
  std::cout
      << "asciamp - ASCII art music player (FTXUI + libmpv)\n\n"
      << "usage:\n"
      << "  asciamp [DIR]              run the player (DIR = music folder,\n"
      << "                             defaults to music_dir from the config)\n"
      << "  asciamp --music-dir DIR    same, saves DIR into the config\n"
      << "\n"
      << "keys: space play/pause | n/p next/prev | s shuffle | r repeat\n"
      << "      arrows navigate | enter play | / search | v spectrum\n"
      << "      c color covers | +/- volume | 1/2/3 tabs (3 = folder picker)\n"
      << "      F5 rescan | q quit\n"
      << "\ndebug:\n"
      << "  --dump-library DIR         print scanned albums and exit\n"
      << "  --render-test DIR [W H]    render one static frame and exit\n"
      << "  --render-tab N             (render-test) render tab N (0/1/2)\n"
      << "  --sync-covers              (render-test) build covers "
         "synchronously\n";
}
} // namespace

int main(int argc, char **argv) {
  silence_taglib_warnings();

  Settings st = load_settings();
  std::string dump = "";
  std::string renderTest;
  int rw = 120, rh = 34;
  bool syncCovers = false;
  int renderTab = 0;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--music-dir" || a == "-d") {
      if (i + 1 < argc)
        st.music_dir = argv[++i];
    } else if (a.rfind("--music-dir=", 0) == 0) {
      st.music_dir = a.substr(12);
    } else if (a == "--dump-library") {
      if (i + 1 < argc) {
        dump = argv[++i];
      }
    } else if (a == "--render-test") {
      if (i + 1 < argc) {
        renderTest = argv[++i];
      }
      if (i + 1 < argc) {
        rw = atoi(argv[++i]);
      }
      if (i + 1 < argc) {
        rh = atoi(argv[++i]);
      }
    } else if (a == "--render-tab") {
      if (i + 1 < argc) {
        renderTab = atoi(argv[++i]);
      }
    } else if (a == "--sync-covers") {
      syncCovers = true;
    } else if (a == "--help" || a == "-h") {
      usage();
      return 0;
    } else if (!a.empty() && a[0] != '-') {
      st.music_dir = a;
    }
  }

  if (!dump.empty()) {
    Library lib;
    lib.scanSync(dump);
    for (const auto &album : lib.albums()) {
      std::cout << "== " << album->artist << " - " << album->title << " ["
                << album->tracks.size() << " tracks]\n";
      for (size_t i = 0; i < album->tracks.size(); ++i) {
        const Track &t = album->tracks[i];
        std::cout << "   " << (i + 1 < 10 ? " " : "") << i + 1 << ". "
                  << t.title << " (" << t.seconds << "s) " << t.path.string()
                  << "\n";
      }
    }
    return 0;
  }

  auto lib = std::make_shared<Library>();

  if (!renderTest.empty()) {
    st.music_dir = renderTest;
    lib->scanSync(renderTest);
    TuiApp app(st, lib);
    app.setTab(renderTab);
    std::cout << app.renderStatic(rw, rh, syncCovers) << std::endl;
    return 0;
  }

  TuiApp app(st, lib);
  app.run();
  return 0;
}
