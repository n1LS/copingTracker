#pragma once

// Per cell source of the directional (push) view transitions. The view content slides, the title bar at the top and
// the map in the bottom left corner stay in place and cross dissolve from the old view to the new one instead.
// Header only so it can be tested on the host without the window.
namespace PushTransition {

// the title line and the bar under it
constexpr int TITLE_ROWS = 2;
// the map in the bottom left corner, see View::drawMap
constexpr int MAP_WIDTH = 5;
constexpr int MAP_HEIGHT = 5;

struct Cell {
  bool isNew; // from the new screen, else from the snapshot of the old one
  bool blank; // the source is the map of that screen, it does not slide, the cell is empty view background
  int x;      // the cell of that screen
  int y;
};

inline bool IsFixed(int x, int y, int height) {
  return y < TITLE_ROWS || (x < MAP_WIDTH && y >= height - MAP_HEIGHT);
}

// Cross dissolve on the character grid: an ordered 4x4 dither turns one more share of the cells to the new view each
// frame, the share is the same as the part of the screen the push has moved in.
inline bool DissolvedIn(int x, int y, int frame, int frames) {
  static constexpr unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  return bayer[y & 3][x & 3] * (frames + 1) < 16 * (frame + 1);
}

// horizontal: from the left or right, else from the top or bottom. fromStart: from the left or the top.
// frame runs from 0 to frames - 1. The vertical push moves only the part under the title bar.
inline Cell Source(bool horizontal, bool fromStart, int frame, int frames, int x, int y, int width, int height) {
  if (IsFixed(x, y, height)) {
    return {DissolvedIn(x, y, frame, frames), false, x, y};
  }
  const int origin = horizontal ? 0 : TITLE_ROWS;
  const int extent = horizontal ? width : height - TITLE_ROWS;
  // how much of the new view is visible
  const int shown = extent * (frame + 1) / (frames + 1);
  const int pos = (horizontal ? x : y) - origin;
  bool isNew;
  int source;
  if (fromStart) {
    isNew = pos < shown;
    source = isNew ? pos + extent - shown : pos - shown;
  } else {
    isNew = pos >= extent - shown;
    source = isNew ? pos - (extent - shown) : pos + shown;
  }
  source += origin;
  const int sx = horizontal ? source : x;
  const int sy = horizontal ? y : source;
  return {isNew, IsFixed(sx, sy, height), sx, sy};
}

} // namespace PushTransition
