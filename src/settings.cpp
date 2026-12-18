#include "settings.hpp"

#include <cstdlib>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

static std::string home_dir() {
  const char* h = getenv("HOME");
  return h ? h : "/tmp";
}

std::string config_path() {
  const char* xdg = getenv("XDG_CONFIG_HOME");
  std::string dir = xdg && *xdg ? xdg : home_dir() + "/.config";
  return dir + "/asciamp/config";
}

Settings load_settings() {
  Settings s;
  std::ifstream in(config_path());
  if (!in) return s;
  std::string line;
  while (std::getline(in, line)) {
    auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = line.substr(0, eq);
    std::string val = line.substr(eq + 1);
    if (key == "music_dir") s.music_dir = val;
    else if (key == "volume") s.volume = atoi(val.c_str());
    else if (key == "color") s.color = (val == "1" || val == "true" || val == "yes");
  }
  return s;
}

void save_settings(const Settings& s) {
  std::string path = config_path();
  // mkdir -p the parent directory.
  std::string dir = path.substr(0, path.find_last_of('/'));
  // Create each path component (no <filesystem> mkdir with perms here to stay simple).
  std::string acc;
  size_t pos = 0;
  while (true) {
    size_t next = dir.find('/', pos);
    acc = dir.substr(0, next == std::string::npos ? dir.size() : next);
    if (!acc.empty()) ::mkdir(acc.c_str(), 0755);
    if (next == std::string::npos) break;
    pos = next + 1;
  }
  std::ofstream out(path);
  if (!out) return;
  out << "music_dir=" << s.music_dir << "\n";
  out << "volume=" << s.volume << "\n";
  out << "color=" << (s.color ? "1" : "0") << "\n";
}
