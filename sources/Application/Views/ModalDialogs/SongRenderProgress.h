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

#ifndef _SONG_RENDER_PROGRESS_H_
#define _SONG_RENDER_PROGRESS_H_

class ViewData;

// Works out how far a song render has come, from the play positions the player publishes in ViewData.
// No drawing and no player access: call Update() while the render runs and Finish() once it has stopped.
class SongRenderProgress {
public:
  explicit SongRenderProgress(const ViewData *viewData);

  void Update();
  void Finish();

  bool Started() const {
    return started_;
  }
  bool Finished() const {
    return finished_;
  }
  // 0..99 while rendering, 100 after Finish()
  int Percent() const {
    return percent_;
  }

private:
  int currentRenderedSongRow(bool *hasActive) const;
  int chainPhraseCount(int songRow, int channel) const;
  int channelTotalUnits(int channel, int startSongRow) const;
  int channelRenderedUnits(int channel, int startSongRow) const;
  void initializeTracking();
  int calculatePercent() const;

  const ViewData *viewData_;
  bool started_ = false;
  bool finished_ = false;
  bool startRowCaptured_ = false;
  int startSongRow_ = 0;
  int renderedUnits_ = 0;
  int totalUnits_ = 1;
  int progressChannel_ = -1;
  int percent_ = 0;
};

#endif // _SONG_RENDER_PROGRESS_H_
