#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// A tiny image made of terminal characters (pure ASCII ramp).
struct AsciiImage {
  int w = 0;
  int h = 0;
  std::string chars;                          // w*h characters
  std::vector<std::array<uint8_t, 3>> colors; // per-cell RGB, empty in mono mode
};

// Box-average downscale of an RGB image into cw x ch character cells, then
// luminance -> ASCII ramp. `color` also stores the average cell color.
AsciiImage rgb_to_ascii(const uint8_t* rgb, int sw, int sh, int cw, int ch,
                        bool color);

// Pure-ASCII placeholder pattern (diagonal texture inside a frame).
AsciiImage ascii_placeholder(int w, int h);
