#pragma once

#include <string>

struct Settings {
  std::string music_dir;
  int volume = 70;
  bool color = false;
};

std::string config_path();
Settings load_settings();
void save_settings(const Settings& s);
