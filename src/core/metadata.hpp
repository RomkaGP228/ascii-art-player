#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Metadata and embedded artwork reading, backed by TagLib.
struct TrackMeta {
  std::string title;
  std::string artist;
  std::string album;
  int track_no = 0;
  int seconds = 0;
  bool has_album_tag = false;
};

struct CoverData {
  std::vector<unsigned char> bytes;
};

bool is_audio_file(const std::filesystem::path& p);
bool is_image_file(const std::filesystem::path& p);

TrackMeta read_meta(const std::filesystem::path& p);
std::optional<CoverData> read_embedded_cover(const std::filesystem::path& p);

// TagLib prints warnings about broken files to stderr; in a TUI that corrupts
// the screen. Install a listener that swallows them.
void silence_taglib_warnings();

std::string lower_ascii(std::string s);
