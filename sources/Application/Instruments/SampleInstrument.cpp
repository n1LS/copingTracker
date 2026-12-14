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

#include <algorithm>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Application/Instruments/Filters.h"
#include "Application/Instruments/Panning.h"
#include "Application/Model/Table.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Player/SyncMaster.h"
#include "Application/Utils/fixed.h"
#include "CommandList.h"
#include "Foundation/Constants/SineTable.h"
#include "GMBank.h"
#include "GMBank_data.generated.h"
#include "SampleInstrument.h"
#include "SampleInstrumentDatas.h"
#include "SamplePool.h"
#include "SampleVariable.h"
#include "Services/Audio/Audio.h"
#include "System/Console/Trace.h"
#include "System/Console/nanoprintf.h"
#include "System/io/Status.h"

bool SampleInstrument::useDirtyDownsampling_ = false;

#define SHOULD_KILL_CLICKS false

// Control-rate (k-rate) updates run every KRATE_SAMPLE_COUNT samples. Historically it was hard set to 100 leading to
// a 441 Hz update frequency on the original hardware at 44.1Hz sampling rate. Deriving it from SAMPLE_RATE_HZ pins
// the (rounded) absolute control rate to 441 Hz, so the envelope and vibrato timing stay sample-rate independent
// (the ramps convert back through the same constant and are self-normalizing)
#define KRATE_SAMPLE_COUNT (SAMPLE_RATE_HZ / 441)

SlicePointsVariable::SlicePointsVariable(SampleInstrument &instrument)
    : Variable(Token::SampleInstrumentSlicePoints, 0), instrument_(instrument) {
}

void SlicePointsVariable::CopyFrom(Variable &other) {
  // same token, so the same class
  instrument_.slicePoints_ = static_cast<SlicePointsVariable &>(other).instrument_.slicePoints_;
  instrument_.SetChanged();
  instrument_.NotifyObservers();
}

void SlicePointsVariable::Reset() {
  instrument_.ClearSlices();
}

bool SlicePointsVariable::IsModified() {
  return instrument_.hasAnySliceValue();
}

SampleInstrument::SampleInstrument()
    : I_Instrument(&variables_), sample_(Token::SampleInstrumentSample),
      interpolation_(Token::SampleInstrumentInterpolation, interpolationTypes, 2, 0),
      crush_(Token::SampleInstrumentCrush, 16), drive_(Token::SampleInstrumentCrushVolume, 0xFF),
      downsample_(Token::SampleInstrumentDownsample, 0), rootNote_(Token::SampleInstrumentRootNote, 60),
      fineTune_(Token::SampleInstrumentFineTune, 0x7F), cutoff_(Token::SampleInstrumentFilterCutOff, 0xFF),
      reso_(Token::SampleInstrumentFilterResonance, 0x00), filterMix_(Token::SampleInstrumentFilterType, 0x00),
      filterMode_(Token::SampleInstrumentFilterMode, filterMode, 3, 0), start_(Token::SampleInstrumentStart, 0),
      loopMode_(Token::SampleInstrumentLoopMode, loopTypes, SILM_LAST, 0),
      loopStart_(Token::SampleInstrumentLoopStart, 0), loopEnd_(Token::SampleInstrumentEnd, 0),
      attack_(Token::SampleInstrumentAttack, 0), decay_(Token::SampleInstrumentDecay, 0),
      sustain_(Token::SampleInstrumentSustain, 0xFF), release_(Token::SampleInstrumentRelease, 0),
      gmInstrument_(Token::SampleInstrumentGMInstrument, NO_GM_INSTRUMENT), slicePointsVar_(*this) {

  // Per-channel lastMidiNote_ sentinel (-1 = no note yet) is seeded by
  // sample_voice_t::init() when a fresh voice is acquired via AcquireVoice().

  // Initialize instruments settings
  source_ = 0;
  dirty_ = false;
  running_ = false;
  sampleData_ = nullptr;
  sampleLength_ = 0;

  // Initialize exported variables
  // name_ is now an etl::string in the base class, not a Variable
  sample_.AddObserver(*this);

  InsertBaseVariables();
  variables_.push_back(&sample_);
  variables_.push_back(&interpolation_);
  variables_.push_back(&crush_);
  variables_.push_back(&drive_);
  variables_.push_back(&downsample_);
  variables_.push_back(&rootNote_);
  variables_.push_back(&fineTune_);
  variables_.push_back(&cutoff_);
  variables_.push_back(&reso_);
  variables_.push_back(&filterMix_);
  variables_.push_back(&filterMode_);
  variables_.push_back(&start_);
  variables_.push_back(&loopMode_);
  variables_.push_back(&loopStart_);
  variables_.push_back(&loopEnd_);
  variables_.push_back(&gmInstrument_);
  variables_.push_back(&slicePointsVar_);
  variables_.push_back(&attack_);
  variables_.push_back(&decay_);
  variables_.push_back(&sustain_);
  variables_.push_back(&release_);

  loopMode_.SetInt(0);
  loopEnd_.AddObserver(*this);
  start_.AddObserver(*this);
  loopStart_.AddObserver(*this);

  tableState_.Reset();
  slicePoints_.fill(0);
}

SampleInstrument::~SampleInstrument() {
}

uint32_t SampleInstrument::GetSlicePoint(size_t index) const {
  if (index >= MaxSlices) {
    return 0;
  }
  return slicePoints_[index];
}

void SampleInstrument::SetSlicePoint(size_t index, uint32_t start) {
  if (index >= MaxSlices) {
    return;
  }
  uint32_t clamped = start;
  if (source_ && !source_->IsMulti()) {
    int size = source_->GetSize(0);
    if (size > 0) {
      uint32_t limit = static_cast<uint32_t>(size);
      if (clamped > limit) {
        clamped = limit;
      }
    }
  }
  if (index > 0) {
    uint32_t prev = slicePoints_[index - 1];
    if (clamped < prev) {
      clamped = prev;
    }
  }

  bool changed = false;
  if (slicePoints_[index] != clamped) {
    slicePoints_[index] = clamped;
    changed = true;
  }

  for (size_t i = index + 1; i < MaxSlices; ++i) {
    if (slicePoints_[i] == 0) {
      break;
    }
    if (slicePoints_[i] < clamped) {
      slicePoints_[i] = clamped;
      changed = true;
    }
  }

  if (changed) {
    SetChanged();
    NotifyObservers();
  }
}

void SampleInstrument::ClearSlices() {
  bool hadSlices = hasAnySliceValue();
  slicePoints_.fill(0);
  if (hadSlices) {
    SetChanged();
    NotifyObservers();
  }
}

void SampleInstrument::ClearSlicesFrom(size_t index) {
  bool changed = false;
  for (size_t i = index; i < MaxSlices; ++i) {
    if (slicePoints_[i] != 0) {
      slicePoints_[i] = 0;
      changed = true;
    }
  }
  if (changed) {
    SetChanged();
    NotifyObservers();
  }
}

bool SampleInstrument::HasSlicesForPlayback() const {
  return hasAnySliceValue();
}

bool SampleInstrument::HasSlicesForWarning() const {
  return hasAnySliceValue();
}

bool SampleInstrument::IsSliceDefined(size_t index) const {
  return isSliceIndexActive(index);
}

bool SampleInstrument::ShouldDisplaySliceForNote(uint8_t midinote) const {
  if (!HasSlicesForPlayback()) {
    return false;
  }
  if (source_ == nullptr || source_->IsMulti()) {
    return false;
  }
  if (midinote < SliceNoteBase) {
    return false;
  }
  size_t index = midinote - SliceNoteBase;
  if (index >= MaxSlices) {
    return false;
  }
  if (!isSliceIndexActive(index)) {
    return false;
  }
  int size = source_->GetSize(0);
  if (size <= 0) {
    return false;
  }
  uint32_t sampleSize = static_cast<uint32_t>(size);
  uint32_t start = computeSliceStart(index, sampleSize);
  uint32_t end = computeSliceEnd(index, sampleSize);
  return start < end;
}

bool SampleInstrument::GetSliceNoteRange(uint8_t &first, uint8_t &last) const {
  if (!HasSlicesForPlayback()) {
    return false;
  }
  bool found = false;
  size_t firstIndex = 0;
  size_t lastIndex = 0;
  for (size_t i = 0; i < MaxSlices; ++i) {
    if (isSliceIndexActive(i)) {
      if (!found) {
        firstIndex = i;
        found = true;
      }
      lastIndex = i;
    }
  }
  if (!found) {
    return false;
  }
  first = static_cast<uint8_t>(SliceNoteBase + firstIndex);
  last = static_cast<uint8_t>(SliceNoteBase + lastIndex);
  return true;
}

bool SampleInstrument::hasAnySliceValue() const {
  for (auto value : slicePoints_) {
    if (value > 0) {
      return true;
    }
  }
  return false;
}

bool SampleInstrument::isSliceIndexActive(size_t index) const {
  if (index >= MaxSlices) {
    return false;
  }
  if (index == 0) {
    if (slicePoints_[0] > 0) {
      return true;
    }
    for (size_t i = 1; i < MaxSlices; ++i) {
      if (slicePoints_[i] > 0) {
        return true;
      }
    }
    return false;
  }
  return slicePoints_[index] > 0;
}

bool SampleInstrument::shouldUseSlice(unsigned char midinote, size_t &sliceIndex, uint32_t sampleSize) const {
  if (!HasSlicesForPlayback()) {
    return false;
  }
  if (source_ == nullptr || source_->IsMulti()) {
    return false;
  }
  if (midinote < SliceNoteBase) {
    return false;
  }
  size_t index = midinote - SliceNoteBase;
  if (index >= MaxSlices) {
    return false;
  }
  if (!isSliceIndexActive(index)) {
    return false;
  }
  // Ensure slice start is within range
  uint32_t start = computeSliceStart(index, sampleSize);
  uint32_t end = computeSliceEnd(index, sampleSize);
  if (start >= end) {
    return false;
  }
  sliceIndex = index;
  return true;
}

uint32_t SampleInstrument::computeSliceStart(size_t index, uint32_t sampleSize) const {
  if (index >= MaxSlices || sampleSize == 0) {
    return 0;
  }
  uint32_t stored = slicePoints_[index];
  if (index == 0 && stored == 0) {
    return 0;
  }
  if (stored > sampleSize) {
    return sampleSize;
  }
  return stored;
}

uint32_t SampleInstrument::computeSliceEnd(size_t index, uint32_t sampleSize) const {
  if (sampleSize == 0) {
    return 0;
  }
  uint32_t start = computeSliceStart(index, sampleSize);
  uint32_t end = sampleSize;
  for (size_t i = index + 1; i < MaxSlices; ++i) {
    uint32_t candidate = slicePoints_[i];
    if (candidate > start) {
      if (candidate < end) {
        end = candidate;
      }
    }
  }
  if (end <= start) {
    end = std::min(start + 1, sampleSize);
  }
  return end;
}

void SampleInstrument::clampSlicePoints(uint32_t sampleSize) {
  bool changed = false;
  if (sampleSize == 0) {
    for (auto &value : slicePoints_) {
      if (value != 0) {
        value = 0;
        changed = true;
      }
    }
  } else {
    for (auto &value : slicePoints_) {
      if (value > sampleSize) {
        value = sampleSize;
        changed = true;
      }
    }
  }
  if (changed) {
    SetChanged();
    NotifyObservers();
  }
}

bool SampleInstrument::Init() {
  SamplePool *pool = SamplePool::GetInstance();
  Variable *vSample = FindVariable(Token::SampleInstrumentSample);
  NAssert(vSample);
  int index = vSample->GetInt();
  if (index != NO_SAMPLE) {
    Trace::Log("SAMPLEINSTRUMENT", "unexpected sample value for new instrument: %d", index);
    return false;
  }
  source_ = (index >= 0) ? pool->GetSource(index) : 0;
  tableState_.Reset();
  return true;
}

void SampleInstrument::OnStart() {
  tableState_.Reset();
}

void SampleInstrument::InitVoice(int channel) {
  voices_[channel].sample.init();

  // the filter state lives outside the voice but is just as stale
  reset_filter(channel);
}

bool SampleInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  // Look if we're dirty & need to update this instrument's data

  Variable *v = FindVariable(Token::SampleInstrumentGMInstrument);

  if (dirty_ || (v->GetInt() != NO_GM_INSTRUMENT)) {
    updateInstrumentData(false);
  }

  running_ = true;

  if (source_ == 0)
    return false;

  // Get Rendering params for current voice & fill init data. The voice is
  // kept across notes so lastMidiNote_ (legato/retrig base) survives between
  // notes, AcquireVoice() seeds it with -1 when the channel changes owner.
  sample_voice_t *rp = &voices_[channel].sample;
  rp->midiNote_ = note;

  if (rp->lastMidiNote_ == -1) {
    // To prevent First LEGA to go bonkers
    rp->lastMidiNote_ = note;
  }

  // Duplicate variable value to local rendering
  // to alter with commands

  rp->sampleBuffer_ = source_->GetSampleBuffer(rp->midiNote_);
  if (rp->sampleBuffer_ == 0) {
    return false;
  }
  rp->channelCount_ = source_->GetChannelCount(rp->midiNote_);
  int sampleSize = source_->GetSize(rp->midiNote_);
  uint32_t sampleSizeU = sampleSize > 0 ? static_cast<uint32_t>(sampleSize) : 0;

  int rootNote = (rootNote_.GetInt() - 60) + source_->GetRootNote(rp->midiNote_);

  // step volume
  uint32_t calculatedVolume = EffectiveVolume(channel, volume);
  rp->volume_ = rp->baseVolume_ = i2fp(calculatedVolume);

  rp->pan_ = rp->basePan_ = i2fp(pan_.GetInt());

  if (!source_->IsMulti()) {
    rp->rendLoopStart_ = loopStart_.GetInt();
    rp->rendLoopEnd_ = loopEnd_.GetInt();
  } else {
    long start = source_->GetLoopStart(rp->midiNote_);
    if (start > 0) {
      rp->rendLoopStart_ = source_->GetLoopStart(rp->midiNote_); // hack at the moment
      rp->rendLoopEnd_ = source_->GetLoopEnd(rp->midiNote_);
      loopMode_.SetInt(SILM_LOOP);
    } else {
      rp->rendLoopStart_ = 0;                             // hack at the moment
      rp->rendLoopEnd_ = source_->GetSize(rp->midiNote_); // hack at the moment
      loopMode_.SetInt(SILM_ONESHOT);
    };
  }
  SampleInstrumentLoopMode loopmode = (SampleInstrumentLoopMode)loopMode_.GetInt();

  size_t sliceIndex = 0;
  bool sliceActive = shouldUseSlice(note, sliceIndex, sampleSizeU);
  // Only play valid slices
  if (!sliceActive && HasSlicesForPlayback() && note >= SliceNoteBase &&
      note < static_cast<unsigned char>(SliceNoteBase + MaxSlices)) {
    return false;
  }
  uint32_t sliceStart = 0;
  uint32_t sliceEnd = 0;
  if (sliceActive) {
    sliceStart = computeSliceStart(sliceIndex, sampleSizeU);
    sliceEnd = computeSliceEnd(sliceIndex, sampleSizeU);
    if (sliceStart >= sliceEnd) {
      sliceActive = false;
    }
  }

  rp->sliceActive_ = sliceActive;
  rp->activeSliceIndex_ = sliceActive ? static_cast<uint8_t>(sliceIndex) : 0;

  if (sliceActive) {
    loopmode = SILM_ONESHOT;
  }
  rp->loopModeValue_ = static_cast<int>(loopmode);
  rp->reverse_ = false;

  float driverRate = float(Audio::GetInstance()->GetSampleRate());

  switch (loopmode) {
    case SILM_ONESHOT:
    case SILM_LOOP:
    case SILM_LOOP_PINGPONG:

      // Compute speed factor
      // if instrument sampled below 44.1Khz, should
      // travel slower in sample

      rp->rendFirst_ = start_.GetInt();
      rp->position_ = float(rp->rendFirst_);
      rp->baseSpeed_ = fl2fp(source_->GetSampleRate(rp->midiNote_) / driverRate);
      rp->reverse_ = (rp->rendLoopEnd_ < rp->position_);

      break;

    case SILM_OSC:
      {

        float freq = 261.6255653006f; // C3
        int length = rp->rendLoopEnd_ - rp->rendLoopStart_;
        if (length == 0)
          length = 1;
        if (length < 0) {
          rp->reverse_ = true;
          length = -length;
        };
        rp->baseSpeed_ = fl2fp((freq * length) / driverRate);
        rp->rendFirst_ = rp->rendLoopStart_;
        if (retrigger) {
          rp->position_ = float(rp->rendFirst_);
        }
        break;
      }
    case SILM_LOOPSYNC:
      {
        int length = rp->rendLoopEnd_ - rp->rendLoopStart_;
        if (length < 0) {
          rp->reverse_ = true;
          length = -length;
        };
        SyncMaster *sm = SyncMaster::GetInstance();
        int sampleCount = int(sm->GetTickSampleCount());
        sampleCount *= (6 * 16);
        rp->baseSpeed_ = fl2fp(length / float(sampleCount));
        rp->rendFirst_ = rp->rendLoopStart_;
        if (retrigger) {
          rp->position_ = float(rp->rendFirst_);
        }
        break;
      }
    case SILM_LAST:
      NAssert(0);
      break;
  }

  if (sliceActive) {
    rp->rendLoopStart_ = static_cast<int>(sliceStart);
    rp->rendLoopEnd_ = static_cast<int>(sliceEnd);
    rp->rendFirst_ = static_cast<int>(sliceStart);
    rp->position_ = float(sliceStart);
    rp->reverse_ = false;
  }

  // Compute octave & note difference from root

  int fineTuneValue = fineTune_.GetInt() - 0x7F;
  if (source_->IsMulti()) {
    fineTuneValue += source_->GetFineTune(rp->midiNote_);
  }
  float fineTune = float(fineTuneValue);
  fineTune /= float(0x80);
  int offset = note - rootNote;
  if (sliceActive) {
    offset = 0;
  }
  while (offset > 127) {
    offset -= 12;
  }

  fixed freqFactor = fl2fp(float(pow(2.0, (offset + fineTune) / 12.0)));
  rp->baseSpeed_ = fp_mul(rp->baseSpeed_, freqFactor);
  rp->speed_ = rp->baseSpeed_;

  // set envelope

  uint8_t attackVal, decayVal, sustainVal, releaseVal;

  // If using GMBank source, retrieve ADSR from the sample entry; otherwise use variables
  if (source_ == &gmBankSource_) {
    attackVal = gmBankSource_.GetAttack(rp->midiNote_);
    decayVal = gmBankSource_.GetDecay(rp->midiNote_);
    sustainVal = gmBankSource_.GetSustain(rp->midiNote_);
    releaseVal = gmBankSource_.GetRelease(rp->midiNote_);
  } else {
    Variable *a = FindVariable(Token::SampleInstrumentAttack);
    Variable *d = FindVariable(Token::SampleInstrumentDecay);
    Variable *s = FindVariable(Token::SampleInstrumentSustain);
    Variable *r = FindVariable(Token::SampleInstrumentRelease);

    attackVal = static_cast<uint8_t>(a->GetInt());
    decayVal = static_cast<uint8_t>(d->GetInt());
    sustainVal = static_cast<uint8_t>(s->GetInt());
    releaseVal = static_cast<uint8_t>(r->GetInt());
  }

  rp->envelope_.set_attack(attackVal);
  rp->envelope_.set_decay(decayVal);
  rp->envelope_.set_sustain(sustainVal);
  rp->envelope_.set_release(releaseVal);
  rp->envelope_.trigger();

  // Init k rate counter

  rp->krateCount_ = 0;

  // We allow processing

  rp->finished_ = false;

  // If we do a clean start (there was a instr number on the line)

  if (retrigger) {
    // Clear retrigger data

    rp->retrig_ = false;
    rp->retrigLoop_ = 0;
    rp->retrigCount_ = 0;
    rp->retrigOffset_ = 0;

    // Could click

    rp->couldClick_ = SHOULD_KILL_CLICKS;

    // Init filter params

    rp->cutoff_ = rp->baseFCut_ = fl2fp(cutoff_.GetInt() / 255.0f);
    rp->reso_ = rp->baseFRes_ = fl2fp(reso_.GetInt() / 255.0f);

    // Init crush params
    rp->crush_ = crush_.GetInt();
    rp->drive_ = drive_.GetInt();

    // Init downsampling
    rp->downsample_ = downsample_.GetInt();

    // Clear all active updaters for a new voice (presence in list == active).
    // Only the leading sentinel needs resetting; AddUpdater always writes over
    // the sentinel slot and re-terminates the list.
    rp->activeUpdaters_[0] = -1;
  }
  return true;
}

void SampleInstrument::ApplyPan(int channel, uint8_t pan) {
  // the render path mirrors the pan law at 254, 255 would index outside of it
  sample_voice_t &rp = voices_[channel].sample;
  rp.pan_ = rp.basePan_ = i2fp(std::min<int>(pan, 0xFE));
}

void SampleInstrument::SetStepVolume(int channel, uint8_t volume) {
  uint32_t calculatedVolume = EffectiveVolume(channel, volume);
  voices_[channel].sample.volume_ = voices_[channel].sample.baseVolume_ = i2fp(calculatedVolume);
}

void SampleInstrument::Stop(int channel) {
  voices_[channel].sample.envelope_.release_note();
}

void SampleInstrument::doTickUpdate(int channel) {
  // Process updaters
  sample_voice_t &rp = voices_[channel].sample;
  for (int i = 0; rp.activeUpdaters_[i] != -1; ++i) {
    TriggerUpdater(rp, UpdaterKindFromByte(rp.activeUpdaters_[i]), true);
  }
}

void SampleInstrument::doKRateUpdate(int channel) {
  sample_voice_t *rp = &voices_[channel].sample;
  if (rp == nullptr) {
    return;
  }

  for (int i = 0; rp->activeUpdaters_[i] != -1; ++i) {
    TriggerUpdater(*rp, UpdaterKindFromByte(rp->activeUpdaters_[i]), false);
  }
}

// Size in samples

bool SampleInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {

  bool somethingToMix = false;

  // Get Current render parameters
  sample_voice_t *rp = &voices_[channel].sample;
  rp->lastMidiNote_ = rp->midiNote_;
  bool *rpFinished = &(rp->finished_);

  if (source_) {

    if (*rpFinished)
      return false;

    // clear the fixed point buffer
    // memset(buffer, 0, size * 2 * sizeof(fixed));

    bool hasUpdaters = rp->activeUpdaters_[0] != -1;

    int filterMix = filterMix_.GetInt();
    FilterMode filterMode = (FilterMode)filterMode_.GetInt();
    bool filterBoost = (filterMode == FM_SCREAM);
    bool bassyFilter = (filterMode == FM_BASSY);

    // Be sure filters are properly initialized

    set_filter(channel, FLT_LOWPASS, rp->cutoff_, rp->reso_, filterMix, bassyFilter);

    filter_t *flt = get_filter(channel);
    bool filtering = (rp->cutoff_ < i2fp(1)) || (rp->reso_ > i2fp(0));

    // Process tick-level updates

    if (updateTick) {

      if (hasUpdaters) {

        doTickUpdate(channel);

        struct RUParams rup;
        rup.cutOffset_ = rup.resOffset_ = rup.volumeOffset_ = rup.panOffset_ = 0;
        rup.speedOffset_ = FP_ONE;

        for (int i = 0; rp->activeUpdaters_[i] != -1; ++i) {
          UpdateUpdater(*rp, UpdaterKindFromByte(rp->activeUpdaters_[i]), rup);
        }

        rp->volume_ = rp->baseVolume_ + rup.volumeOffset_;
        rp->speed_ = fp_mul(rp->baseSpeed_, rup.speedOffset_);
        rp->pan_ = rp->basePan_ + rup.panOffset_;
      }

      // Process retrig

      if (rp->retrig_) {
        if (rp->retrigCount_ == 0) {
          int ticks = rp->retrigOffset_ - rp->retrigLoop_;
          long offset = long(ticks * SyncMaster::GetInstance()->GetTickSampleCount());
          rp->position_ += offset * fp2fl(rp->speed_);
          if (rp->position_ < 0) {
            rp->position_ = 0;
          };
          rp->retrigCount_ = rp->retrigLoop_;
        }
        rp->retrigCount_--;
      };
    }

    // Get additional parameters from variables

    // Crush

    int shift = 16 - rp->crush_;
    fixed mask = 0xFFFFFFFF;
    if (shift != 0) {
      mask <<= FIXED_SHIFT + shift;
    }

    // Crush vol

    int crushvol = rp->drive_;
    fixed fpcrushvol = fl2fp(crushvol / 255.0F);

    // downsample

    int downsmpl = rp->downsample_;
    unsigned int dsMask = 0xFFFFFFFF << downsmpl;

    // Loop mode

    SampleInstrumentLoopMode loopMode = (SampleInstrumentLoopMode)rp->loopModeValue_;

    // Interpolation

    int interpol = interpolation_.GetInt();

    // Get sound characteristics

    char *wavbuf = (char *)rp->sampleBuffer_;

    int channelCount = rp->channelCount_;

    int count = size; // number of samples to treat

    fixed *result = buffer;

    // Get volume factor and pan

    fixed volscale = fl2fp(0.003921568627450980392156862745098f);
    fixed volfactor = fp_mul_coef(rp->volume_, volscale);
    fixed env = rp->envelope_.value >> 1;
    volfactor = fp_mul(volfactor, env);
    int pan = fp2i(rp->pan_);
    fixed fixedpanl = panlaw[pan];
    fixed fixedpanr = panlaw[254 - pan];

    // filter constants

    fixed f_k = fl2fp(1.0F / 3.0F);
    fixed f_s = FP_ONE - f_k;

    // Get pan multiplicators, and take volume into account

    int n = int(rp->position_);
    int16_t *input = (int16_t *)(wavbuf + 2 * channelCount * n); // input is the current
                                                                 // sample to the left of position

    fixed fpPos = fl2fp(rp->position_ - n); // fpPos is current pos from input
    fixed fpSpeed = rp->speed_;             // speed in fixed
    if (rp->reverse_) {
      fpSpeed = -rp->speed_;
    }

    fixed s1, s2, t2, eta, inveta;
    s2 = 0;
    t2 = 0;

    int16_t *loopPosition = (int16_t *)(wavbuf + rp->rendLoopStart_ * 2 * channelCount);
    int16_t *lastSample = (int16_t *)(wavbuf + (rp->rendLoopEnd_ - 1) * 2 * channelCount);

    if (rp->reverse_) {
      lastSample = (int16_t *)(wavbuf + rp->rendLoopEnd_ * 2 * channelCount);
    }

    constexpr fixed zerofive = FP_ONE / 2;

    // try to speed up access using pointers rather than structure access

    bool rpReverse = rp->reverse_;
    int rpKrateCount = rp->krateCount_;

    fixed *fltSpeed = flt->speed;
    fixed *fltHeight = flt->height;
    fixed fltMix = flt->mix;
    fixed fltMixInv = FP_ONE - fltMix;
    fixed *fltDelay = flt->hipdelay;
    fixed fltParm1 = flt->freq;
    fixed fltParm2 = flt->reso;
    fixed fltDirt = flt->dirt;

    fixed *fltSpeedPtr = 0;
    fixed *fltDelayPtr = 0;
    fixed *fltHeightPtr = 0;

    int16_t *dsBasePtr = ((int16_t *)wavbuf) + rp->rendFirst_ * channelCount;

    while (count > 0) {
      // look where we are, if we need to

      if (!rpReverse) {
        if (input >= lastSample) {
          switch (loopMode) {
            case SILM_ONESHOT:
              *rpFinished = true;
              break;
            case SILM_LOOP:
            case SILM_OSC:
            case SILM_LOOPSYNC:
              input = loopPosition;
              rpReverse = (loopPosition > lastSample);
              if (rpReverse) {
                fpSpeed = -rp->speed_;
              } else {
                fpSpeed = rp->speed_;
              }
              break;
            case SILM_LOOP_PINGPONG:
              if ((loopPosition > lastSample)) {
                if (input <= lastSample || input >= loopPosition) {
                  rpReverse = !rpReverse;
                  fpSpeed = -fpSpeed;
                }
              } else {
                if (input >= lastSample || input <= loopPosition) {
                  rpReverse = !rpReverse;
                  fpSpeed = -fpSpeed;
                }
              }
              break;
            case SILM_LAST:
              NAssert(0);
              break;
          }
        }
      } else {
        if (input < lastSample) {
          switch (loopMode) {
            case SILM_ONESHOT:
              *rpFinished = true;
              break;
            case SILM_LOOP:
            case SILM_OSC:
            case SILM_LOOPSYNC:
              input = loopPosition;
              rpReverse = (loopPosition > lastSample);
              fpSpeed = rpReverse ? -rp->speed_ : rp->speed_;
              break;
            case SILM_LOOP_PINGPONG:
              if ((loopPosition > lastSample)) {
                if (input <= lastSample || input >= loopPosition) {
                  rpReverse = !rpReverse;
                  fpSpeed = -fpSpeed;
                }
              } else {
                if (input >= lastSample || input <= loopPosition) {
                  rpReverse = !rpReverse;
                  fpSpeed = -fpSpeed;
                }
              }
              break;
            case SILM_LAST:
              NAssert(0);
              break;
          }
        }
      }

      if (*rpFinished) {
        count = -1;
      } else {

        // See if time to process k-rate change

        if (rpKrateCount-- == 0) {
          rpKrateCount = KRATE_SAMPLE_COUNT;

          // update the envelope as well
          if (rp->envelope_.tick()) {
            // envelope.tick() -> true means egState is idle -> mark this channel as finished
            rp->finished_ = true;
          }

          if (hasUpdaters) {
            doKRateUpdate(channel);
            RUParams rup;
            rup.cutOffset_ = 0;
            rup.resOffset_ = 0;
            rup.volumeOffset_ = 0;
            rup.panOffset_ = 0;
            rup.fbMixOffset_ = 0;
            rup.fbTunOffset_ = 0;
            rup.speedOffset_ = FP_ONE;

            for (int i = 0; rp->activeUpdaters_[i] != -1; ++i) {
              UpdateUpdater(*rp, UpdaterKindFromByte(rp->activeUpdaters_[i]), rup);
            }

            rp->volume_ = rp->baseVolume_ + rup.volumeOffset_;
            rp->pan_ = rp->basePan_ + rup.panOffset_;
            rp->speed_ = fp_mul(rp->baseSpeed_, rup.speedOffset_);
            rp->cutoff_ = rp->baseFCut_ + rup.cutOffset_;
            rp->reso_ = rp->baseFRes_ + rup.resOffset_;
            rp->fbMix_ = rp->baseFbMix_ + rup.fbMixOffset_;
            rp->fbTun_ = rp->baseFbTun_ + rup.fbTunOffset_;

            set_filter(channel, FLT_LOWPASS, rp->cutoff_, rp->reso_, filterMix, bassyFilter);
            filtering = (rp->cutoff_ < i2fp(1)) || (rp->reso_ > i2fp(0));

            volfactor = fp_mul(rp->volume_, volscale);
            fpSpeed = rpReverse ? -rp->speed_ : rp->speed_;
          } else {
            // No active updaters: still need to recompute volfactor from the
            // base volume before applying the envelope, otherwise the
            // envelope value would get re-multiplied onto an already
            // enveloped volfactor every k-rate tick, causing volume to
            // decay/flutter exponentially instead of following the envelope.
            volfactor = fp_mul(rp->volume_, volscale);
          }

          fixed env = rp->envelope_.value >> 1;
          volfactor = fp_mul(volfactor, env);
        }

        // get input sample to interpolate from
        // s= left channel
        // t= right channel
        int16_t *i1 = input;
        if (dsMask != 0xFFFFFFFF) {
          if (useDirtyDownsampling_) {
            i1 = (int16_t *)(((uintptr_t)input) & dsMask);
          } else {
            // prevent input ever being lower mem address then dsBasePtr (sample
            // start point) this can occur eg. if doing reverse playback and
            // using RTG cmds
            if (input < dsBasePtr) {
              i1 = dsBasePtr;
            } else {
              unsigned int distance = (unsigned int)(input - dsBasePtr) / channelCount;
              i1 = dsBasePtr + (distance & dsMask) * channelCount;
            }
          }
        }

        int16_t *i2 = i1 + channelCount;

        if (filtering) {
          fltSpeedPtr = fltSpeed;
          fltHeightPtr = fltHeight;
          fltDelayPtr = fltDelay;
        }

        for (int i = 0; i < channelCount; i++) {
          t2 = s2; // move L to R if necessary
          s1 = i2fp(*i1++);
          s2 = i2fp(*i2++);

          switch (interpol) {
            case 0: // Linear interpolation
              eta = fpPos;
              inveta = fp_sub(FP_ONE, eta);

              // interpolate
              s1 = fp_mul_coef(s1, inveta);
              s2 = fp_mul_coef(s2, eta);

              // Compute interpolated sample
              s1 += s2;
              break;

            case 1: // Nearest neighbor
              if (fpPos > zerofive) {
                s1 = s2;
              }
              break;
          }

          // crush predrive
          s2 = fp_mul_coef(s1, fpcrushvol);

          // store result, applying crush
          s2 = (s2 & mask);

          // apply volume
          s2 = fp_mul(s2, volfactor);

          // apply filtering if needed
          if (filtering) {
            fixed lpin = fp_mul_coef(s2, fltMixInv);
            fixed hpin = -fp_mul_coef(s2, fltMix);

            fixed difr = fp_sub(lpin, *fltHeightPtr);

            // Introduce non-linearity if screamin'

            if (filterBoost) {
              if (*fltSpeedPtr < -FP_ONE) {
                *fltSpeedPtr = -f_s;
              } else if (fltSpeed[i] > FP_ONE) {
                *fltSpeedPtr = f_s;
              }
              *fltSpeedPtr = fp_mul(*fltSpeedPtr, fltDirt);
            }

            *fltSpeedPtr = fp_mul_coef(*fltSpeedPtr, fltParm2); // mul by res, it's some kind of inertia.
            // mul by cutoff, less cutoff = no sound, so it's better not be 0.
            *fltSpeedPtr = fp_add(*fltSpeedPtr, fp_mul_coef(difr, fltParm1));

            *fltHeightPtr += *fltSpeedPtr;
            *fltHeightPtr += *fltDelayPtr - hpin;
            s2 = *fltHeightPtr;

            *fltDelayPtr = hpin;
            fltDelayPtr++;
            fltHeightPtr++;
            fltSpeedPtr++;
          }
        }

        if (channelCount == 1) {
          t2 = s2;
        }

        // introduce panning & vol - store result

        *result++ = fp_mul_coef(s2, fixedpanl);
        *result++ = fp_mul_coef(t2, fixedpanr);

        // Computes new pos for next input sample
        // fpPos is always relative to 'input' pointer

        fpPos = fp_add(fpPos, fpSpeed);
        int delta = fp2i(fpPos);
        input += channelCount * delta;
        fpPos = fp_sub(fpPos, i2fp(delta));
        count--;
      }
    }

    // Update 'reverse' mode if changed
    rp->reverse_ = rpReverse;

    // Update final sample position
    rp->position_ = (((char *)input) - wavbuf) / (2 * channelCount) + fp2fl(fpPos);

    somethingToMix = true;

    rp->krateCount_ = rpKrateCount;
  }

  return somethingToMix;
}

void SampleInstrument::AssignSample(int i) {

  Variable *v = FindVariable(Token::SampleInstrumentSample);
  v->SetInt(i);
}

int SampleInstrument::GetSampleIndex() {
  Variable *v = FindVariable(Token::SampleInstrumentSample);
  return v->GetInt();
}

void SampleInstrument::SetVolume(int volume) {
  Variable *v = FindVariable(Token::InstrumentParameterVolume);
  v->SetInt(volume);
}

int SampleInstrument::GetVolume() {
  Variable *v = FindVariable(Token::InstrumentParameterVolume);
  return v->GetInt();
}

int SampleInstrument::GetSampleSize(int channel) {
  if (source_) {
    // UI queries with channel == -1: no specific channel, so do a plain size query.
    if (channel < 0 || channel >= SONG_CHANNEL_COUNT) {
      return source_->GetSize(0);
    }
    sample_voice_t *rp = &voices_[channel].sample;
    return source_->GetSize(rp->midiNote_);
  };
  return 0;
}

float SampleInstrument::GetLengthInSec() {
  if (source_) {
    return source_->GetLengthInSec();
  } else {
    return 0.0f;
  }
}

bool SampleInstrument::IsInitialized() {
  return (source_ != 0);
}

void SampleInstrument::updateInstrumentData(bool search) {
  SamplePool *pool = SamplePool::GetInstance();

  // Get the source index

  Variable *vSample = FindVariable(Token::SampleInstrumentSample);
  int index = vSample->GetInt();
  int instrSize = 0;

  // Reset source first; we may be clearing an assignment
  source_ = nullptr;

  // Clamp to valid range to avoid dangling pointers if pool shrank
  if (index >= pool->GetNameListSize()) {
    index = NO_SAMPLE;
    vSample->SetInt(NO_SAMPLE);
  }

  const void *sampleStorageBase = nullptr;

  if (index != NO_SAMPLE) {
    source_ = pool->GetSource(index);
    if (source_ && (!source_->IsMulti())) {
      instrSize = source_->GetSize(-1);
      sampleStorageBase = source_->GetSampleBuffer(-1);
    }
  } else {
    int gmInstrument = gmInstrument_.GetInt();
    if (gmInstrument >= 0 && gmInstrument < kGMInstrumentCount) {
      // GM bank instruments live in a separate flash blob (pcmData[] in
      // GMBank_data.generated.h) from SamplePool-managed samples, so they
      // can't be exposed through a pool-backed source. GMBankSource adapts
      // that data to the SoundSource interface and reports IsMulti() ==
      // true, so Start() resolves loop points/root note/size per note
      // exactly like it already does for other multi-sample sources -
      // nothing further needs to happen here.
      gmBankSource_.SetInstrument(static_cast<uint16_t>(gmInstrument));
      source_ = &gmBankSource_;
      dirty_ = false;
      return;
    }
  }

  // Build a SampleEntry equivalent to the currently assigned WAV source and
  // feed it through the common initialization path. Root note/fine tune/loop
  // mode are carried over unchanged (this codepath never altered them), so
  // this is a lossless round trip preserving current behavior; loop
  // start/end and the sample length are reset to span the whole sample, also
  // matching current behavior.
  SampleEntry entry;
  entry.pcmOffset = 0;
  entry.length = static_cast<uint32_t>(instrSize);
  entry.loopStart = 0;
  entry.loopEnd = static_cast<uint32_t>(instrSize);
  entry.rootNote = static_cast<uint8_t>(rootNote_.GetInt());
  entry.fineTune = static_cast<int8_t>(fineTune_.GetInt() - 0x7F);
  entry.flags = static_cast<uint16_t>(loopMode_.GetInt()) & SEF_LOOP_MODE_MASK;
  entry.attack = static_cast<uint8_t>(FindVariable(Token::SampleInstrumentAttack)->GetInt());
  entry.decay = static_cast<uint8_t>(FindVariable(Token::SampleInstrumentDecay)->GetInt());
  entry.sustain = static_cast<uint8_t>(FindVariable(Token::SampleInstrumentSustain)->GetInt());
  entry.release = static_cast<uint8_t>(FindVariable(Token::SampleInstrumentRelease)->GetInt());

  initFromSampleEntry(&entry, sampleStorageBase);
}

void SampleInstrument::initFromSampleEntry(const SampleEntry *entry, const void *sampleStorageBase) {

  // Resolve the sample pointer from the shared storage base + pcmOffset.
  // Playback still reads PCM data through source_ (SoundSource interface);
  // this pointer/length pair is kept for a future cTSB-backed source.
  sampleData_ =
      sampleStorageBase
          ? reinterpret_cast<const int16_t *>(static_cast<const uint8_t *>(sampleStorageBase) + entry->pcmOffset)
          : nullptr;
  sampleLength_ = entry->length;

  Variable *v = FindVariable(Token::SampleInstrumentEnd);
  v->SetInt(static_cast<int>(entry->length));
  v = FindVariable(Token::SampleInstrumentLoopStart);
  v->SetInt(static_cast<int>(entry->loopStart));
  v = FindVariable(Token::SampleInstrumentStart);
  v->SetInt(0);

  rootNote_.SetInt(entry->rootNote);
  fineTune_.SetInt(static_cast<int>(entry->fineTune) + 0x7F);

  int loopMode = entry->flags & SEF_LOOP_MODE_MASK;
  if (loopMode >= SILM_LAST) {
    loopMode = SILM_ONESHOT;
  }
  loopMode_.SetInt(loopMode);

  clampSlicePoints(entry->length);
  dirty_ = false;
}

void SampleInstrument::Update(Observable &o, I_ObservableData *d) {
  WatchedVariable &v = (WatchedVariable &)o;
  Token id = v.GetToken();

  switch (id) {
    case Token::SampleInstrumentSample:
      {
        if (running_) {
          dirty_ = true; // we'll update later, when instrument gets re-triggered
        } else {
          updateInstrumentData(true);
          SetChanged();
          NotifyObservers();
        };
      }
      break;

    default:
      //         Trace::Dump("Got notification from
      //         %c%c%c%c",token[0],token[1],token[2],token[3]) ;
      break;
  };
}

bool SampleInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandArpeggiator:
    case Token::InstrumentCommandCrush:
    case Token::InstrumentCommandFilterCut:
    case Token::InstrumentCommandGateOff:
    case Token::InstrumentCommandFilterResonance:
    case Token::InstrumentCommandLegato:
    case Token::InstrumentCommandLoopOffset:
    case Token::InstrumentCommandLowPassFilter:
    case Token::InstrumentCommandPan:
    case Token::InstrumentCommandPitchFineTune:
    case Token::InstrumentCommandPitchSlide:
    case Token::InstrumentCommandPlayOfset:
    case Token::InstrumentCommandRetrigger:
    case Token::InstrumentCommandVibrato:
    case Token::InstrumentCommandVolume:
    case Token::InstrumentCommandSetInstrumentParameter:
      return true;
    default:
      return false;
  }
}

void SampleInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  if (token == Token::InstrumentCommandSetInstrumentParameter) {
    // the instrument type has no parameters of its own yet
    SetBaseParameter(channel, value >> 8, value & 0xFF);
    return;
  }

  if (!source_)
    return;

  sample_voice_t *rp = &voices_[channel].sample;

  switch (token) {
    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandLoopOffset:

      if (value > 0x8000) {
        value = 0x10000 - value;
        if (rp->rendLoopStart_ > value) {
          rp->rendLoopEnd_ -= value;
          rp->rendLoopStart_ -= value;
        }
      } else {
        if (rp->rendLoopEnd_ + value < source_->GetSize(rp->midiNote_)) {
          rp->rendLoopEnd_ += value;
          rp->rendLoopStart_ += value;
        };
      }
      break;

    case Token::InstrumentCommandPlayOfset:
      {
        if (!source_)
          return;
        int wavSize = source_->GetSize(rp->midiNote_);
        float chkSize = wavSize / 256.0f;
        int absShft = value >> 8;
        if (absShft != 0) {
          rp->position_ = chkSize * absShft;
        };
        int relSfht = value & 0xFF;
        if (relSfht > 127)
          relSfht = relSfht - 256;
        rp->position_ += relSfht * chkSize;
        while (rp->position_ < 0) {
          rp->position_ = wavSize + rp->position_;
        };
        while (rp->position_ >= wavSize) {
          rp->position_ -= wavSize;
        };
        rp->couldClick_ = SHOULD_KILL_CLICKS;
      }
      break;

    case Token::InstrumentCommandArpeggiator:
      {
        rp->arp_.SetData(value);
        AddUpdater(*rp, UpdaterKind::Arp);
      }
      break;

    case Token::InstrumentCommandVolume:
      {
        float targetVolume = float(value & 0xFF);
        float speed = float(value >> 8);
        float startVolume = fp2fl(rp->volume_);
        float baseVolume = fp2fl(rp->baseVolume_);

        int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(targetVolume - startVolume) * KRATE_SAMPLE_COUNT / float(speed) / sampleCount;
        rp->volumeRamp_.SetData(targetVolume - baseVolume, speed, startVolume - baseVolume);
        AddUpdater(*rp, UpdaterKind::Volume);
      }
      break;

    case Token::InstrumentCommandPan:
      {
        float targetPan = float(value & 0xFF);
        if (targetPan == 0xFF) {
          targetPan = 0xFE;
        }
        float basePan = fp2fl(rp->basePan_);
        float speed = float(value >> 8);
        float startPan = fp2fl(rp->pan_);
        int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(targetPan - startPan) * KRATE_SAMPLE_COUNT / float(speed) / sampleCount;
        rp->panner_.SetData(targetPan - basePan, speed, startPan - basePan);
        AddUpdater(*rp, UpdaterKind::Pan);
      }
      break;

    case Token::InstrumentCommandFilterCut:
      {
        float target = float(value & 0xFF) / 255.0f;
        float speed = float(value >> 8);
        float start = fp2fl(rp->cutoff_);
        float baseCut = fp2fl(rp->baseFCut_);
        int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(target - start) * KRATE_SAMPLE_COUNT / float(speed) / sampleCount;
        rp->cutRamp_.SetData(target - baseCut, speed, start - baseCut);
        AddUpdater(*rp, UpdaterKind::Cut);
      }
      break;

    case Token::InstrumentCommandFilterResonance:
      {
        float target = float(value & 0xFF) / 255.0f;
        float speed = float(value >> 8);
        float start = fp2fl(rp->reso_);
        float baseRes = fp2fl(rp->baseFRes_);
        int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(target - start) * KRATE_SAMPLE_COUNT / float(speed) / sampleCount;
        rp->resRamp_.SetData(target - baseRes, speed, start - baseRes);
        AddUpdater(*rp, UpdaterKind::Res);
      }
      break;
    case Token::InstrumentCommandPitchSlide:
      {
        int pitch = (char)(value & 0xFF); // number of semi tones
        float speed = float(value >> 8);  // get speed parameter
        if (pitch > 127)
          pitch = pitch - 256;

        // Target speed for the ramp

        float targetSpeed = float(pow(2.0, (pitch) / 12.0));
        float srcSpeed = fp2fl(rp->speed_) / fp2fl(rp->baseSpeed_);

        // speed of ramp

        speed = (speed == 0) ? 0.0f : fp2fl(rp->speed_) * 255.0f / speed / KRATE_SAMPLE_COUNT / 32.0f;

        // Fill ramp data & enable

        rp->speedRamp_.SetData(targetSpeed, speed, srcSpeed);
        AddUpdater(*rp, UpdaterKind::Speed);
      };
      break;

    case Token::InstrumentCommandLegato:
      {
        int pitch = (char)(value & 0xFF); // number of semi tones
        float speed = float(value >> 8);  // get speed parameter

        if (pitch > 127)
          pitch = pitch - 256;

        // Target speed for the ramp, taken from channel' last note
        // if no pitch is given

        float targetSpeed, initSpeed;
        if (pitch == 0) {
          pitch = rp->lastMidiNote_ - rp->midiNote_;
          targetSpeed = 1.0;
          initSpeed = float(pow(2.0f, pitch / 12.0f));
        } else {
          initSpeed = fp2fl(rp->speed_) / fp2fl(rp->baseSpeed_);
          targetSpeed = float(pow(2.0f, pitch / 12.0f));
        }

        // speed of ramp

        speed = (speed == 0) ? 0.0f : float(1 + 50.0 / KRATE_SAMPLE_COUNT / speed);

        // Fill ramp data & enable

        rp->legato_.SetData(targetSpeed, speed, initSpeed);
        AddUpdater(*rp, UpdaterKind::Legato);
      };
      break;

    case Token::InstrumentCommandPitchFineTune:
      {

        float semi = (value & 0xFF) / float(0x80); // number of semi tones
        if (semi > 1)
          semi = semi - 2;

        float speed = float(value >> 8); // get speed parameter

        float initSpeed = IsUpdaterActive(*rp, UpdaterKind::Pfin) ? rp->pfin_.GetCurrent() : 1;
        float targetSpeed = float(pow(2.0f, semi / 12.0f));

        // speed of ramp

        speed = (speed == 0) ? 0.0f : float(1 + 50.0 / KRATE_SAMPLE_COUNT / speed);

        // Fill ramp data & enable

        rp->pfin_.SetData(targetSpeed, speed, initSpeed);

        AddUpdater(*rp, UpdaterKind::Pfin);
      };
      break;

    case Token::InstrumentCommandRetrigger:
      {
        unsigned char loop = (value & 0xFF); // number of ticks before repeat
        unsigned char offset = (value >> 8); // number of ticks to offset at each repeat
        if (loop != 0) {
          rp->retrig_ = true;
          rp->retrigLoop_ = loop;
          rp->retrigCount_ = loop;
          rp->retrigOffset_ = offset;
          rp->couldClick_ = SHOULD_KILL_CLICKS;
        } else {
          rp->retrig_ = false;
        }
      }
      break;
    case Token::InstrumentCommandLowPassFilter:
      {
        float cut = (value >> 8) / 255.0f;   // cutoff frequency (FF=all pass, 0=none pass)
        float res = (value & 0xFF) / 255.0f; // resonance, aka Q (0=none) so default is FF00
        rp->cutoff_ = rp->baseFCut_ = fl2fp(cut);
        rp->reso_ = rp->baseFRes_ = fl2fp(res);
        RemoveUpdater(*rp, UpdaterKind::Cut);
        RemoveUpdater(*rp, UpdaterKind::Res);
      }
      break;
    case Token::InstrumentCommandCrush:
      {
        unsigned char drive = (value >> 8);
        unsigned char crush = (value & 0x0F);
        if (drive > 0)
          rp->drive_ = drive;
        if (crush > 0)
          rp->crush_ = crush;
      }
      break;

    case Token::InstrumentCommandVibrato:
      {
        uint8_t rate = value >> 8;
        uint8_t depth = value & 0xFF;
        // setup the vibrato
        rp->vibrato_.SetData(rate, depth);
        AddUpdater(*rp, UpdaterKind::Vibrato);
      }
      break;

    default:
      break;
  };
}

etl::string<MAX_INSTRUMENT_NAME_LENGTH> SampleInstrument::GetUserSetName() {
  // Return the user-set name from the base class
  return I_Instrument::GetUserSetName();
}

// Get the sample file name from the SampleInstrumentSample variable
etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> SampleInstrument::GetSampleFileName() {
  Variable *v = this->FindVariable(Token::SampleInstrumentSample);
  if (v) {
    return v->GetString();
  }
  return etl::string<MAX_INSTRUMENT_FILENAME_LENGTH>();
}

etl::string<MAX_INSTRUMENT_NAME_LENGTH> SampleInstrument::GetDisplayName() {
  // Check if user has explicitly set a name
  auto userSetName = I_Instrument::GetUserSetName();
  if (!userSetName.empty()) {
    // User has set a custom name, use that
    return userSetName;
  }

  // No user-set name, use the sample file name without file extension
  auto sampleFileName = GetSampleFileName();

  // No sample but a GM bank instrument: its name (a sample takes precedence, as when choosing the source)
  const int gmInstrument = gmInstrument_.GetInt();
  if (sampleFileName.empty() && gmInstrument >= 0 && gmInstrument < kGMInstrumentCount) {
    const char *gmName = GMBank::nameForPreset(gmInstrument);
    etl::string<MAX_INSTRUMENT_NAME_LENGTH> name;
    for (size_t i = 0; gmName[i] != '\0' && i < name.capacity(); i++) {
      name.push_back(gmName[i]);
    }
    return name;
  }

  // If no sample is set (empty filename), return "NONE"
  if (sampleFileName.empty()) {
    return etl::string<MAX_INSTRUMENT_NAME_LENGTH>("No Sample");
  }

  // Strip .wav extension if present
  size_t dotPos = sampleFileName.find_last_of('.');
  if (dotPos != etl::string<MAX_INSTRUMENT_FILENAME_LENGTH>::npos) {
    // remove the filename extension
    return sampleFileName.substr(0, dotPos);
  }

  return sampleFileName;
}

// the slice points that are set: "slices": [start of slice 0, start of slice 1, ...] up to the last one that is set
void SampleInstrument::SaveContent(JsonWriter &writer) {
  I_Instrument::SaveContent(writer);

  size_t count = 0;
  for (size_t i = 0; i < slicePoints_.size(); ++i) {
    if (slicePoints_[i] != 0) {
      count = i + 1;
    }
  }
  if (count > 0) {
    writer.IntArray(JSON_KEY_SLICES, slicePoints_.data(), count);
  }
}

bool SampleInstrument::RestoreKey(JsonReader &reader) {
  if (!reader.KeyIs(JSON_KEY_SLICES)) {
    return I_Instrument::RestoreKey(reader);
  }
  if (!reader.BeginArray()) {
    return true;
  }
  size_t index = 0;
  while (reader.NextElement()) {
    const uint32_t value = reader.ReadUInt();
    if (index < MaxSlices) {
      slicePoints_[index] = value;
    }
    index++;
  }
  return true;
}

void SampleInstrument::Purge() {
  auto it = variables_.begin();
  for (size_t i = 0; i < variables_.size(); i++) {
    (*it)->Reset();
    it++;
  }
  source_ = NULL;
  slicePoints_.fill(0);
}
bool SampleInstrument::IsEmpty() {
  Variable *v = FindVariable(Token::SampleInstrumentSample);
  if (v->GetInt() != NO_SAMPLE) {
    return false;
  }
  return gmInstrument_.GetInt() == NO_GM_INSTRUMENT;
}

int SampleInstrument::GetTable() {
  int result = table_.GetInt();
  if (result > TABLE_COUNT) {
    return VAR_OFF;
  }
  return result;
}

bool SampleInstrument::GetTableAutomation() {
  return tableAutomation_.GetBool();
}

void SampleInstrument::GetTableState(TableSaveState &state) {
  memcpy(state.hopCount_, tableState_.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(state.position_, tableState_.position_, sizeof(int) * 3);
  state.groove_ = tableState_.groove_;
}

void SampleInstrument::SetTableState(TableSaveState &state) {
  memcpy(tableState_.hopCount_, state.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(tableState_.position_, state.position_, sizeof(int) * 3);
  tableState_.groove_ = state.groove_;
}

bool SampleInstrument::IsMulti() {
  return source_->IsMulti();
}

void SampleInstrument::EnableDownsamplingLegacy() {
  useDirtyDownsampling_ = true;
}

void SampleInstrument::noteDisplay(uint8_t note, char (&out)[4]) {
  // special handling for slices
  if (HasSlicesForPlayback()) {
    if (ShouldDisplaySliceForNote(note)) {
      uint8_t sliceIndex = static_cast<uint8_t>(note - SampleInstrument::SliceNoteBase);
      npf_snprintf(out, sizeof(out), "S%02u", static_cast<unsigned>(sliceIndex));
      return;
    }

    npf_snprintf(out, sizeof(out), "S**");
    return;
  }

  // default handling regular notes
  I_Instrument::noteDisplay(note, out);
}

void SampleInstrument::noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) {
  // special handling for slices
  if (HasSlicesForPlayback()) {
    npf_snprintf(line1, sizeof(line1), "SL");

    if (ShouldDisplaySliceForNote(note)) {
      uint8_t sliceIndex = static_cast<uint8_t>(note - SampleInstrument::SliceNoteBase);
      npf_snprintf(line2, sizeof(line2), "%02u", static_cast<unsigned>(sliceIndex));
    } else {
      npf_snprintf(line2, sizeof(line2), "**");
    }

    return;
  }

  // default handling regular notes
  I_Instrument::noteDisplayCondensed(note, line1, line2);
}

bool SampleInstrument::IsTransposable() {
  // sliced instruments do not support transposition or scales
  const bool hasSlices = HasSlicesForPlayback();
  // gm instruments >= 128 are kits and not transposable either
  const bool gmKit = (gmInstrument_.GetInt() >= 128);

  return !(hasSlices || gmKit);
}
