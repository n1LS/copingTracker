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

#include "RenderProgressModal.h"
#include "Application/Player/Player.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include <new>

static const char *messages[20] = {
    "Cooking" char_indicator_ellipsis_s,       "Blending" char_indicator_ellipsis_s,
    "Converting" char_indicator_ellipsis_s,    "Polishing" char_indicator_ellipsis_s,
    "Fine-tuning" char_indicator_ellipsis_s,   "Balancing" char_indicator_ellipsis_s,
    "Processing" char_indicator_ellipsis_s,    "Assembling" char_indicator_ellipsis_s,
    "Combining" char_indicator_ellipsis_s,     "Mixing tracks" char_indicator_ellipsis_s,
    "Shaping sound" char_indicator_ellipsis_s, "Adding shine" char_indicator_ellipsis_s,
    "One more pass" char_indicator_ellipsis_s, "Making magic" char_indicator_ellipsis_s,
    "Building mix" char_indicator_ellipsis_s,  "Exporting" char_indicator_ellipsis_s,
    "Wrapping up" char_indicator_ellipsis_s,   "Finalizing" char_indicator_ellipsis_s,
    "Almost there" char_indicator_ellipsis_s,  "Finishing up" char_indicator_ellipsis_s,
};

bool RenderProgressModal::inUse_ = false;
alignas(RenderProgressModal) static unsigned char RenderProgressModalStorage[sizeof(RenderProgressModal)];
void *RenderProgressModal::storage_ = RenderProgressModalStorage;

RenderProgressModal *RenderProgressModal::Create(View &view, const char *title, const char *message, Readout readout) {
  if (inUse_) {
    auto *existing = reinterpret_cast<RenderProgressModal *>(storage_);
    existing->~RenderProgressModal();
    inUse_ = false;
  }
  inUse_ = true;
  return new (storage_) RenderProgressModal(view, title, message, readout);
}

RenderProgressModal::RenderProgressModal(View &view, const char *title, const char *message, Readout readout)
    : ProgressModal(view, title, readout), readout_(readout), progress_(viewData_) {
  SetStatus(message);
  SetCancelHandler(CancelHandler::create<RenderProgressModal, &RenderProgressModal::onCancel>(*this));
}

RenderProgressModal::~RenderProgressModal() {
}

void RenderProgressModal::Destroy() {
  this->~RenderProgressModal();
  inUse_ = false;
}

void RenderProgressModal::onCancel() {
  // If player is still running, stop it first
  Player *player = Player::GetInstance();
  if (player && player->IsRunning()) {
    player->Stop();
  }
}

void RenderProgressModal::OnTick() {
  // This runs on core0 (UI thread). Keep updating progress every UI tick
  // while rendering so the dialog stays responsive even if PET_UPDATE events
  // are sparse during stems.
  if (IsDone()) {
    return;
  }

  Player *player = Player::GetInstance();
  const bool isRunning = player && player->IsRunning();

  if (isRunning) {
    if (readout_ == Readout::ElapsedTime) {
      SetElapsedSeconds(static_cast<uint32_t>(player->GetPlayTime()));
    }
    progress_.Update();
    SetProgress(static_cast<uint8_t>(progress_.Percent()));
    SetStatus(messages[progress_.Percent() / 5]);
  } else if (progress_.Started()) {
    progress_.Finish();
    SetStatus("Rendering done.");
    SetDone();
  }
}
