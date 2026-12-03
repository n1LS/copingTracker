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

#ifndef _SAMPLE_EDIT_PROGRESS_MODAL_H_
#define _SAMPLE_EDIT_PROGRESS_MODAL_H_

#include "ProgressModal.h"

class SampleEditAction;

// Runs a SampleEditAction chunk by chunk from the UI loop and shows how far it is. Closes itself when the action
// is done (finished, failed or cancelled), the owner reads the outcome from the action in its modal callback.
// The Cancel button is only there while the file is still untouched.
class SampleEditProgressModal : public ProgressModal {
public:
  static SampleEditProgressModal *Create(View &view, const char *title, const char *status, SampleEditAction &action);

  SampleEditProgressModal(View &view, const char *title, const char *status, SampleEditAction &action);
  virtual ~SampleEditProgressModal();
  void Destroy() override;

protected:
  void OnTick() override;

private:
  SampleEditProgressModal(const SampleEditProgressModal &) = delete;
  SampleEditProgressModal &operator=(const SampleEditProgressModal &) = delete;

  void onCancel();

  SampleEditAction &action_;

  static bool inUse_;
  static void *storage_;
};

#endif // _SAMPLE_EDIT_PROGRESS_MODAL_H_
