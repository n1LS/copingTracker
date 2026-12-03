/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "SongRenderProgress.h"
#include "Application/Model/Song.h"
#include "Application/Views/ViewData.h"

SongRenderProgress::SongRenderProgress(const ViewData *viewData) : viewData_(viewData) {
}

void SongRenderProgress::Update() {
  started_ = true;
  bool hasActiveRow = false;
  const int currentRow = currentRenderedSongRow(&hasActiveRow);
  if (!hasActiveRow) {
    return;
  }
  if (!startRowCaptured_) {
    startSongRow_ = currentRow;
    startRowCaptured_ = true;
    initializeTracking();
  }
  if (progressChannel_ >= 0) {
    const int renderedUnits = channelRenderedUnits(progressChannel_, startSongRow_);
    if (renderedUnits > renderedUnits_) {
      renderedUnits_ = renderedUnits;
    }
    percent_ = calculatePercent();
  }
}

void SongRenderProgress::Finish() {
  finished_ = true;
  percent_ = 100;
}

int SongRenderProgress::currentRenderedSongRow(bool *hasActive) const {
  if (hasActive != nullptr) {
    *hasActive = false;
  }
  if (viewData_ == nullptr) {
    return 0;
  }

  int currentRow = 0;
  bool foundActive = false;
  for (int channel = 0; channel < SONG_CHANNEL_COUNT; channel++) {
    if (viewData_->currentPlayPhrase_[channel] == EMPTY_SONG_VALUE) {
      continue;
    }
    const int row = viewData_->songPlayPos_[channel];
    if (!foundActive || row > currentRow) {
      currentRow = row;
      foundActive = true;
    }
  }

  if (hasActive != nullptr) {
    *hasActive = foundActive;
  }

  if (currentRow < 0) {
    currentRow = 0;
  } else if (currentRow >= SONG_ROW_COUNT) {
    currentRow = SONG_ROW_COUNT - 1;
  }
  return currentRow;
}

int SongRenderProgress::chainPhraseCount(int songRow, int channel) const {
  if (viewData_ == nullptr || viewData_->song_ == nullptr) {
    return 0;
  }
  if (songRow < 0 || songRow >= SONG_ROW_COUNT || channel < 0 || channel >= SONG_CHANNEL_COUNT) {
    return 0;
  }

  const Song *song = viewData_->song_;
  const unsigned char chain = song->Cell(songRow, channel);
  if (chain == EMPTY_SONG_VALUE) {
    return 0;
  }

  int phraseCount = 0;
  for (int i = 0; i < PHRASES_PER_CHAIN; i++) {
    if (song->chain_.Step(chain, i).phrase == EMPTY_SONG_VALUE) {
      break;
    }
    phraseCount++;
  }
  return phraseCount;
}

int SongRenderProgress::channelTotalUnits(int channel, int startSongRow) const {
  if (startSongRow < 0 || startSongRow >= SONG_ROW_COUNT) {
    return 0;
  }

  int totalUnits = 0;
  for (int row = startSongRow; row < SONG_ROW_COUNT; row++) {
    const int phraseCount = chainPhraseCount(row, channel);
    if (phraseCount <= 0) {
      break;
    }
    totalUnits += phraseCount * STEPS_PER_PHRASE;

    if (row + 1 >= SONG_ROW_COUNT || chainPhraseCount(row + 1, channel) <= 0) {
      break;
    }
  }

  return totalUnits;
}

int SongRenderProgress::channelRenderedUnits(int channel, int startSongRow) const {
  if (startSongRow < 0 || startSongRow >= SONG_ROW_COUNT || viewData_ == nullptr) {
    return 0;
  }
  if (channel < 0 || channel >= SONG_CHANNEL_COUNT) {
    return 0;
  }

  int currentSongRow = viewData_->songPlayPos_[channel];
  if (currentSongRow < startSongRow) {
    return 0;
  }

  int renderedUnits = 0;
  for (int row = startSongRow; row < currentSongRow && row < SONG_ROW_COUNT; row++) {
    const int phraseCount = chainPhraseCount(row, channel);
    if (phraseCount <= 0) {
      return renderedUnits;
    }
    renderedUnits += phraseCount * STEPS_PER_PHRASE;
  }

  if (currentSongRow >= SONG_ROW_COUNT) {
    return totalUnits_;
  }

  const int currentPhraseCount = chainPhraseCount(currentSongRow, channel);
  if (currentPhraseCount <= 0) {
    return renderedUnits;
  }

  int chainPos = viewData_->chainPlayPos_[channel];
  if (chainPos < 0) {
    chainPos = 0;
  } else if (chainPos >= currentPhraseCount) {
    chainPos = currentPhraseCount - 1;
  }

  int phrasePos = viewData_->phrasePlayPos_[channel];
  if (phrasePos < 0) {
    phrasePos = 0;
  } else if (phrasePos >= STEPS_PER_PHRASE) {
    phrasePos = STEPS_PER_PHRASE - 1;
  }

  renderedUnits += chainPos * STEPS_PER_PHRASE + phrasePos;
  if (renderedUnits > totalUnits_) {
    renderedUnits = totalUnits_;
  }
  return renderedUnits;
}

void SongRenderProgress::initializeTracking() {
  progressChannel_ = -1;
  totalUnits_ = 1;
  renderedUnits_ = 0;

  int bestTotalUnits = 0;
  for (int channel = 0; channel < SONG_CHANNEL_COUNT; channel++) {
    const int totalUnits = channelTotalUnits(channel, startSongRow_);
    if (totalUnits <= 0) {
      continue;
    }
    if (progressChannel_ < 0 || totalUnits < bestTotalUnits) {
      progressChannel_ = channel;
      bestTotalUnits = totalUnits;
    }
  }

  if (progressChannel_ >= 0 && bestTotalUnits > 0) {
    totalUnits_ = bestTotalUnits;
  }
}

int SongRenderProgress::calculatePercent() const {
  if (finished_) {
    return 100;
  }
  if (!started_ || !startRowCaptured_ || progressChannel_ < 0) {
    return 0;
  }

  int totalUnits = totalUnits_;
  if (totalUnits <= 0) {
    totalUnits = 1;
  }

  int renderedUnits = renderedUnits_;
  if (renderedUnits < 0) {
    renderedUnits = 0;
  } else if (renderedUnits > totalUnits) {
    renderedUnits = totalUnits;
  }

  int percent = (renderedUnits * 100) / totalUnits;
  if (percent > 99) {
    percent = 99;
  }

  return percent;
}
