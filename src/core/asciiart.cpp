#include "core/asciiart.hpp"

#include <algorithm>

AsciiImage rgb_to_ascii(const uint8_t *rgb, int sw, int sh, int cw, int ch,
                        bool color) {
  static const char kRamp[] = " .:-=+*#%@";
  const int ramp_n = (int)sizeof(kRamp) - 1;

  AsciiImage out;
  out.w = cw;
  out.h = ch;
  out.chars.assign((size_t)cw * ch, ' ');
  if (color)
    out.colors.assign((size_t)cw * ch, {0, 0, 0});
  if (!rgb || sw <= 0 || sh <= 0 || cw <= 0 || ch <= 0) {
    return out;
  }

  for (int ty = 0; ty < ch; ++ty) {
    int y0 = (int)((int64_t)ty * sh / ch);
    int y1 = (int)((int64_t)(ty + 1) * sh / ch);
    if (y1 <= y0)
      y1 = std::min(sh, y0 + 1);
    if (y1 > sh)
      y1 = sh;
    for (int tx = 0; tx < cw; ++tx) {
      int x0 = (int)((int64_t)tx * sw / cw);
      int x1 = (int)((int64_t)(tx + 1) * sw / cw);
      if (x1 <= x0)
        x1 = std::min(sw, x0 + 1);
      if (x1 > sw)
        x1 = sw;

      uint64_t r = 0, g = 0, b = 0;
      int count = 0;
      for (int y = y0; y < y1; ++y) {
        const uint8_t *row = rgb + ((size_t)y * sw + x0) * 3;
        for (int x = x0; x < x1; ++x) {
          r += row[0];
          g += row[1];
          b += row[2];
          row += 3;
          ++count;
        }
      }
      if (count == 0)
        continue;
      const uint8_t ar = (uint8_t)(r / count);
      const uint8_t ag = (uint8_t)(g / count);
      const uint8_t ab = (uint8_t)(b / count);
      const int lum = (ar * 299 + ag * 587 + ab * 114) / 1000;
      const int idx = lum * (ramp_n - 1) / 255;
      out.chars[(size_t)ty * cw + tx] = kRamp[idx];
      if (color)
        out.colors[(size_t)ty * cw + tx] = {ar, ag, ab};
    }
  }
  return out;
}

AsciiImage ascii_placeholder(int w, int h) {
  AsciiImage out;
  out.w = w;
  out.h = h;
  out.chars.assign((size_t)w * h, '.');
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      char c;
      if (x == 0 || x == w - 1 || y == 0 || y == h - 1)
        c = '@';
      else if ((x + y) % 7 == 0)
        c = '+';
      else
        c = '.';
      out.chars[(size_t)y * w + x] = c;
    }
  }
  return out;
}
