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

#include "PlayerChannel.h"
#include "Application/Mixer/MixerService.h"
#include "Application/Model/Mixer.h"
#include "Application/Player/SyncMaster.h"

PlayerChannel::PlayerChannel(int index) {
  index_ = index;
  instr_ = 0;
  muted_ = false;
  mixBus_ = 0;
  busIndex_ = -1;
}

PlayerChannel::~PlayerChannel() {
}

void PlayerChannel::StartInstrument(I_Instrument *instr, unsigned char note, uint8_t volume, bool trigger) {
  if (instr_) {
    // remove the old instrument from the channel before starting a new one
    StopInstrument(true);
  }

  // make sure the shared voice doesn't carry over state from another instrument
  instr->AcquireVoice(index_);
  // what commands changed for the previous note does not carry over
  instr->BeginNote(index_);

  if (instr->Start(index_, note, volume, trigger)) {
    // note could be refused because it's out of the keymap
    instr_ = instr;
  }
}

void PlayerChannel::StopInstrument(bool force) {
  if (instr_) {
    instr_->Stop(index_);

    // instrument cannot always be nil'ed here as things like adsr exist and need to be rendered until they are finished
    if (force) {
      instr_ = 0;
    }
  }
}

bool PlayerChannel::Render(fixed *buffer, int samplecount) {
  // read once: the pointer is cleared when the instrument is released, it must not change while rendering
  I_Instrument *instr = instr_;
  if (instr) {
    bool tableSlice = SyncMaster::GetInstance()->TableSlice();
    bool status = instr->Render(index_, buffer, samplecount, tableSlice) && !muted_;
    if (status) {
      instr->ProcessEqualizer(index_, buffer, samplecount);
      instr->ProcessCompressor(index_, buffer, samplecount);
    }
    // the buffer is still pre fader here, the bus applies the channel volume
    if (status && instr->GetOutputEffect() == OE_DELAY) {
      MixerService::GetInstance()->GetDelay()->AddSend(buffer, samplecount);
    }
    return status;
  }

  return false;
}

I_Instrument *PlayerChannel::GetInstrument() {
  return instr_;
}

void PlayerChannel::SetMute(bool muted) {
  muted_ = muted;
}

bool PlayerChannel::IsMuted() {
  return muted_;
}

void PlayerChannel::SetMixBus(int i) {
  if (i == busIndex_)
    return;

  if (mixBus_) {
    mixBus_->RemoveModule(*this);
  }
  mixBus_ = MixerService::GetInstance()->GetMixBus(i);
  if (mixBus_) {
    mixBus_->AddModule(*this);
    busIndex_ = i;
  } else {
    busIndex_ = -1;
  }
}

void PlayerChannel::Reset() {
  if (mixBus_) {
    mixBus_->RemoveModule(*this);
    mixBus_ = nullptr;
  }
  muted_ = false;
  busIndex_ = -1;
}
