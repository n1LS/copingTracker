/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "GraphField.h"

#include "Application/AppWindow.h"
#include <algorithm>
#include <cmath>
#include <cstring>

WaveformBuilder GraphField::builder_;

GraphField::GraphField(GUIPoint &position, int32_t width, int32_t height)
    : UIField(position), width_(width), height_(height), showBaseline_(true), borderNormal_(Theme::View::bg),
      borderFocused_(Theme::View::fg), waveformValid_(false), needsFullRedraw_(true), sampleSize_(0), zoomLevel_(0),
      maxZoomLevel_(0), viewStart_(0), viewEnd_(0), markerCount_(0) {
  resetMarkerCache();
}

void GraphField::Draw(GUIWindow &w, int offset) {
}

Color GraphField::ColorForIndex(int i) {
  return 1 + (8 + i) % 15;
}

void GraphField::Reset() {
  showBaseline_ = true;
  borderNormal_ = Theme::View::bg;
  borderFocused_ = Theme::View::fg;
  waveformValid_ = false;
  needsFullRedraw_ = true;
  sampleSize_ = 0;
  zoomLevel_ = 0;
  maxZoomLevel_ = 0;
  viewStart_ = 0;
  viewEnd_ = 0;
  markerCount_ = 0;
  resetMarkerCache();
}

int32_t GraphField::columns() const {
  return std::min<int32_t>(width_, CacheSize);
}

void GraphField::SetShowBaseline(bool show) {
  showBaseline_ = show;
}

void GraphField::SetBorderColors(Color normal, Color focused) {
  borderNormal_ = normal;
  borderFocused_ = focused;
}

void GraphField::SetSampleSize(uint32_t sampleSize) {
  sampleSize_ = sampleSize;

  // Every zoom level shows half of the samples of the one before, until the window is down to one sample
  // per column, which is the last level and always reachable. A sample that has fewer samples than columns
  // does not zoom, every sample is wider than a column already.
  maxZoomLevel_ = 0;
  const uint32_t width = static_cast<uint32_t>(columns());
  if (width > 0 && sampleSize_ > width) {
    uint32_t span = sampleSize_;
    while ((span >> 1) > width) {
      span >>= 1;
      maxZoomLevel_++;
    }
    maxZoomLevel_++;
  }
  if (zoomLevel_ > maxZoomLevel_) {
    zoomLevel_ = maxZoomLevel_;
  }
}

uint32_t GraphField::spanForLevel(uint8_t level) const {
  const uint32_t width = static_cast<uint32_t>(columns());
  if (sampleSize_ <= width) {
    return sampleSize_;
  }
  if (level >= maxZoomLevel_) {
    return width;
  }
  return sampleSize_ >> level;
}

uint32_t GraphField::SampleSize() const {
  return sampleSize_;
}

uint8_t GraphField::ZoomLevel() const {
  return zoomLevel_;
}

uint8_t GraphField::MaxZoomLevel() const {
  return maxZoomLevel_;
}

uint32_t GraphField::ViewStart() const {
  return viewStart_;
}

uint32_t GraphField::ViewEnd() const {
  return viewEnd_;
}

bool GraphField::WaveformValid() const {
  return waveformValid_;
}

bool GraphField::UpdateZoomWindow(uint32_t centerSample) {
  if (sampleSize_ == 0) {
    bool changed = (viewStart_ != 0 || viewEnd_ != 0);
    viewStart_ = 0;
    viewEnd_ = 0;
    return changed;
  }

  uint32_t viewSpan = spanForLevel(zoomLevel_);
  if (viewSpan == 0) {
    viewSpan = 1;
  }
  if (viewSpan >= sampleSize_) {
    viewSpan = sampleSize_;
  }

  uint32_t center = std::min(centerSample, sampleSize_ > 0 ? sampleSize_ - 1 : 0U);

  uint32_t start = 0;
  if (viewSpan < sampleSize_) {
    uint32_t half = viewSpan / 2;
    if (center > half) {
      start = center - half;
    }
    if (start + viewSpan > sampleSize_) {
      start = sampleSize_ - viewSpan;
    }
  }
  uint32_t end = start + viewSpan;

  bool changed = (start != viewStart_) || (end != viewEnd_);
  viewStart_ = start;
  viewEnd_ = end;
  if (changed) {
    resetMarkerCache();
  }
  return changed;
}

bool GraphField::AdjustZoom(int32_t delta, uint32_t centerSample) {
  if (sampleSize_ == 0) {
    return false;
  }
  int32_t newLevel = zoomLevel_ + static_cast<int32_t>(delta);
  if (newLevel < 0) {
    newLevel = 0;
  }
  if (newLevel >= maxZoomLevel_) {
    newLevel = static_cast<int32_t>(maxZoomLevel_);
  }
  if (newLevel == zoomLevel_) {
    return false;
  }
  zoomLevel_ = static_cast<uint8_t>(newLevel);
  return UpdateZoomWindow(centerSample);
}

void GraphField::BeginWaveformBuild() {
  waveformValid_ = false;
  builder_.Begin(hasValidWindow() ? viewEnd_ - viewStart_ : 0, columns());
}

void GraphField::AccumulateSample(uint32_t sampleIndex, int16_t sampleValue) {
  if (!hasValidWindow() || sampleIndex < viewStart_ || sampleIndex >= viewEnd_) {
    return;
  }
  builder_.Add(sampleIndex - viewStart_, sampleValue);
}

void GraphField::FinalizeWaveformBuild() {
  if (!hasValidWindow()) {
    waveformValid_ = false;
    return;
  }
  builder_.Finish();
  waveformValid_ = true;
  needsFullRedraw_ = true;
}

void GraphField::InvalidateWaveform() {
  waveformValid_ = false;
  needsFullRedraw_ = true;
}

void GraphField::SetWaveformValid(bool valid) {
  waveformValid_ = valid;
  if (valid) {
    needsFullRedraw_ = true;
  }
}

void GraphField::RequestFullRedraw() {
  needsFullRedraw_ = true;
}

void GraphField::SetMarker(size_t index, uint32_t sample, bool visible) {
  if (index >= MaxMarkers) {
    return;
  }

  markers_[index].sample = sample;
  markers_[index].visible = visible;
}

int32_t GraphField::SampleToPixel(uint32_t sample) const {
  if (!hasValidWindow() || sample < viewStart_) {
    return -1;
  }
  // a loop that runs to the end of the sample has its end marker one past the last sample: it is drawn on the last
  // column when the window ends at the end of the sample
  const bool atSampleEnd = (viewEnd_ == sampleSize_) && (sample == sampleSize_);
  if (sample >= viewEnd_ && !atSampleEnd) {
    return -1;
  }

  uint32_t clamped = std::min(sample, sampleSize_ > 0 ? sampleSize_ - 1 : 0U);
  uint32_t viewSpan = viewEnd_ - viewStart_;
  uint32_t rel = clamped - viewStart_;
  int32_t local = static_cast<int32_t>((static_cast<uint64_t>(rel) * width_) / viewSpan);

  // the columns are x_ .. x_ + width_ - 1, so the last one (and a marker on the last sample) is on the screen
  return x_ + local;
}

void GraphField::DrawGraph(View &view) {
  // the transition draws the text cells over the pixels, the graph waits for it to be done
  if (view.IsTransitioning()) {
    return;
  }

  if (needsFullRedraw_) {
    // The pixels are drawn over the text cells below, and the text layer still remembers the characters the previous
    // view had there: when such a cell is blank in this view it is repainted blank later, over the graph. The cells
    // are made blank to the text layer before the graph is drawn.
    const int32_t cellLeft = x_ / CHAR_WIDTH;
    const int32_t cellTop = y_ / CHAR_HEIGHT;
    const int32_t cellRight = (x_ + width_ + CHAR_WIDTH - 1) / CHAR_WIDTH;
    const int32_t cellBottom = (y_ + height_ + CHAR_HEIGHT - 1) / CHAR_HEIGHT;
    view.ForgetTextRect(GUIRect(cellLeft, cellTop, cellRight - cellLeft, cellBottom - cellTop), Theme::View::fg,
                        Theme::View::bg);

    // clear area

    GUIRect area(x_, y_, width_, height_);
    view.DrawRect(area, Theme::View::bg);

    // baseline

    if (showBaseline_) {
      int32_t centerY = y_ + height_ / 2;
      GUIRect baseline(x_, centerY, width_, 1);
      view.DrawRect(baseline, Theme::Waveform::baseline);
    }

    // draw waveform

    drawWaveform(view);

    // draw markers
    if (sampleSize_ > 0) {
      DrawMarkers(view, true);
    }

    needsFullRedraw_ = false;
    return;
  }

  if (!hasValidWindow()) {
    return;
  }

  DrawMarkers(view);
}

void GraphField::DrawMarker(View &view, int index) {
  int32_t x = SampleToPixel(markers_[index].sample);

  if (x >= x_ && x < x_ + width_) {
    GUIRect marker(x, y_, 1, height_);
    view.DrawRect(marker, ColorForIndex(index));
  }
}

void GraphField::DrawMarkers(View &view, bool force) {
  // the graph is only touched where a marker moved or appeared or went away, it is not redrawn every frame
  int32_t newX[MaxMarkers];
  bool changed = force;
  for (size_t i = 0; i < markerCount_; ++i) {
    newX[i] = markers_[i].visible ? SampleToPixel(markers_[i].sample) : -1;
    if (newX[i] != markers_[i].x) {
      changed = true;
    }
  }
  if (!changed) {
    return;
  }

  if (!force) {
    // put the waveform back where a marker was
    for (size_t i = 0; i < markerCount_; ++i) {
      if (newX[i] != markers_[i].x && markers_[i].x >= 0) {
        redrawWaveformColumn(view, markers_[i].x);
      }
    }
  }

  // markers on the same column share it: they are drawn from the last index down, so the lowest index (the start,
  // then the loop start) is the one on top
  for (size_t i = 0; i < markerCount_; ++i) {
    markers_[i].x = newX[i];
  }
  for (size_t i = markerCount_; i-- > 0;) {
    if (newX[i] >= 0) {
      DrawMarker(view, i);
    }
  }
}

void GraphField::redrawWaveformColumn(View &view, int32_t x) {
  if (x < x_ || x >= x_ + width_) {
    return;
  }
  GUIRect clearRect(x, y_, 1, height_);
  view.DrawRect(clearRect, Theme::View::bg);

  if (showBaseline_) {
    int32_t centerY = y_ + height_ / 2;
    GUIRect baseline(x, centerY, 1, 1);
    view.DrawRect(baseline, Theme::Waveform::baseline);
  }

  int32_t top;
  int32_t bottom;
  if (columnRows(x - x_, top, bottom)) {
    view.DrawRect(GUIRect(x, top, 1, bottom - top + 1), Theme::View::fg);
  }
}

bool GraphField::columnRows(int32_t column, int32_t &top, int32_t &bottom) const {
  if (!waveformValid_ || !hasValidWindow() || !builder_.HasData() || column < 0 || column >= columns()) {
    return false;
  }

  // 8 bit values: 127 and -128 are the top and the bottom of the graph, from the lowest to the highest value
  // of the column. Every column is at least one pixel, so the silence is a line.
  const int32_t half = height_ / 2;
  const int32_t centerY = y_ + half;
  top = centerY - ((static_cast<int32_t>(builder_.Max(column)) * half) >> 7);
  bottom = centerY - ((static_cast<int32_t>(builder_.Min(column)) * half) >> 7);

  top = std::max(top, static_cast<int32_t>(y_) + 1);
  bottom = std::min(bottom, static_cast<int32_t>(y_) + height_ - 1);
  return top <= bottom;
}

void GraphField::drawWaveform(View &view) {
  // columns next to each other with the same rows are drawn as one rectangle, zoomed in that is most of them
  const int32_t count = columns();
  for (int32_t column = 0; column < count;) {
    int32_t top;
    int32_t bottom;
    if (!columnRows(column, top, bottom)) {
      ++column;
      continue;
    }

    int32_t run = 1;
    while (column + run < count) {
      int32_t nextTop;
      int32_t nextBottom;
      if (!columnRows(column + run, nextTop, nextBottom) || nextTop != top || nextBottom != bottom) {
        break;
      }
      ++run;
    }

    view.DrawRect(GUIRect(x_ + column, top, run, bottom - top + 1), Theme::View::fg);
    column += run;
  }
}

void GraphField::drawMarkersAt(View &view, int32_t x) {
  if (!hasValidWindow()) {
    return;
  }

  // the last index first, so the lowest index is on top where markers share a column
  for (size_t i = markerCount_; i-- > 0;) {
    if (!markers_[i].visible) {
      continue;
    }

    if (SampleToPixel(markers_[i].sample) != x) {
      continue;
    }

    DrawMarker(view, i);
  }
}

void GraphField::resetMarkerCache() {
  for (size_t i = 0; i < MaxMarkers; ++i) {
    markers_[i].x = -1;
    markerVisibleCache_[i] = false;
  }
}

bool GraphField::hasValidWindow() const {
  return sampleSize_ > 0 && viewEnd_ > viewStart_;
}

void GraphField::SetMarkerCount(size_t count) {
  if (count > MaxMarkers) {
    count = MaxMarkers;
  }

  if (count != markerCount_) {
    markerCount_ = count;
    resetMarkerCache();
    needsFullRedraw_ = true;
  }
}
