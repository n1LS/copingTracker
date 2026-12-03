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

#include "SampleEditProgressModal.h"
#include "Application/Instruments/SampleEditAction.h"
#include "System/System/System.h"
#include <new>

// How long one UI update may spend on the edit before it hands back to the UI
static constexpr uint32_t kStepBudgetMs = 20;

bool SampleEditProgressModal::inUse_ = false;
alignas(SampleEditProgressModal) static unsigned char SampleEditProgressModalStorage[sizeof(SampleEditProgressModal)];
void *SampleEditProgressModal::storage_ = SampleEditProgressModalStorage;

SampleEditProgressModal *SampleEditProgressModal::Create(View &view, const char *title, const char *status,
                                                         SampleEditAction &action) {
  if (inUse_) {
    auto *existing = reinterpret_cast<SampleEditProgressModal *>(storage_);
    existing->~SampleEditProgressModal();
    inUse_ = false;
  }
  inUse_ = true;
  return new (storage_) SampleEditProgressModal(view, title, status, action);
}

SampleEditProgressModal::SampleEditProgressModal(View &view, const char *title, const char *status,
                                                 SampleEditAction &action)
    : ProgressModal(view, title, Readout::Percent), action_(action) {
  SetStatus(status);
  SetCancelHandler(CancelHandler::create<SampleEditProgressModal, &SampleEditProgressModal::onCancel>(*this));
}

SampleEditProgressModal::~SampleEditProgressModal() {
}

void SampleEditProgressModal::Destroy() {
  this->~SampleEditProgressModal();
  inUse_ = false;
}

void SampleEditProgressModal::onCancel() {
  action_.Cancel();
}

void SampleEditProgressModal::OnTick() {
  System *sys = System::GetInstance();
  const uint32_t start = sys->Millis();
  do {
    action_.Step();
  } while (!action_.Done() && (sys->Millis() - start) < kStepBudgetMs);

  SetProgress(action_.Percent());
  SetCancelable(action_.CanCancel());

  if (action_.Done()) {
    EndModal(0);
  }
}
