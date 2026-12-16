/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include "Application/Instruments/SampleBaseInstrument.h"
#include "RomplerEngine.h"
#include <cstdint>

// Sample playback rewritten after the chiptune engine: the voice keeps its own state (RomplerEngine.h) and steps the
// commands itself, the sample source, slices, GM bank and persistence come from SampleBaseInstrument.
class RomplerInstrument : public SampleBaseInstrument {

public:
  RomplerInstrument();
  virtual ~RomplerInstrument() {};

  virtual bool SupportsCommand(Token token) override;

  virtual InstrumentType GetType() {
    return IT_ROMPLER;
  }

  // Start & stop the instument
  virtual void InitVoice(int channel) override;
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true);
  virtual void Stop(int channel);

  virtual void SetStepVolume(int channel, uint8_t volume);
  virtual void ApplyPan(int channel, uint8_t pan);

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick);
  virtual void ProcessCommand(int channel, Token token, uint16_t value);

  etl::ivector<Variable *> *Variables() {
    return &variables_;
  }

protected:
  virtual int ChannelNote(int channel) override;

private:
  // base variables (5) + sample, interpolation, root note, fine tune, start, loop mode, loop start, end,
  // GM instrument, slice points, attack, decay, sustain, release
  etl::vector<Variable *, 19> variables_;
};
