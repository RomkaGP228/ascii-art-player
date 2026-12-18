#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct Track {
  std::filesystem::path path;
  std::string title;
  std::string artist;
  int number = 0;   // track number from tags, 0 = unknown
  int seconds = 0;  // duration, 0 = unknown
};

struct Album {
  std::string title;
  std::string artist;
  std::string label;  // display title; may carry a dir suffix for duplicates
  std::filesystem::path dir;  // representative directory (cover fallback source)
  std::vector<Track> tracks;
};

using AlbumPtr = std::shared_ptr<const Album>;
