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

#ifndef _RENDER_PROGRESS_MODAL_H_
#define _RENDER_PROGRESS_MODAL_H_

#include "ProgressModal.h"
#include "SongRenderProgress.h"

// Progress dialog for a mixdown / stems render: follows the player and reports how far the song has been rendered.
// All drawing lives in ProgressModal.
class RenderProgressModal : public ProgressModal {
public:
  static RenderProgressModal *Create(View &view, const char *title, const char *message,
                                     Readout readout = Readout::ElapsedTime);

  RenderProgressModal(View &view, const char *title, const char *message, Readout readout);
  virtual ~RenderProgressModal();
  void Destroy() override;

protected:
  void OnTick() override;

private:
  RenderProgressModal(const RenderProgressModal &) = delete;
  RenderProgressModal &operator=(const RenderProgressModal &) = delete;

  void onCancel();

  Readout readout_;
  SongRenderProgress progress_;

  static bool inUse_;
  static void *storage_;
};

#endif // _RENDER_PROGRESS_MODAL_H_
