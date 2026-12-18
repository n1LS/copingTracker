/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "SlicerInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "System/Console/Trace.h"
#include "System/Console/nanoprintf.h"
#include <algorithm>
#include <string.h>

static const char *const interpolationTypes[] = {"lin", "non"};

SlicerInstrument::SlicerInstrument()
    : SampledInstrument(&variables_), sample_(Token::SampleInstrumentSample),
      interpolation_(Token::SampleInstrumentInterpolation, interpolationTypes, 2, 0),
      rootNote_(Token::SampleInstrumentRootNote, 60), fineTune_(Token::SampleInstrumentFineTune, 0x7F),
      start_(Token::SampleInstrumentStart, 0),
      loopMode_(Token::SampleInstrumentLoopMode, SampledLoopModeNames, SILM_LAST, 0),
      loopStart_(Token::SampleInstrumentLoopStart, 0), loopEnd_(Token::SampleInstrumentEnd, 0),
      attack_(Token::SampleInstrumentAttack, 0), decay_(Token::SampleInstrumentDecay, 0),
      sustain_(Token::SampleInstrumentSustain, 0xFF), release_(Token::SampleInstrumentRelease, 0),
      slicePointsVar_(*this) {

  // Initialize instruments settings
  source_ = nullptr;
  dirty_ = false;
  sampleData_ = nullptr;
  sampleLength_ = 0;

  sample_.AddObserver(*this);

  loopMode_.SetInt(0);
  loopEnd_.AddObserver(*this);
  start_.AddObserver(*this);
  loopStart_.AddObserver(*this);

  slicePoints_.fill(0);

  // the voice's lastMidiNote (-1 = no note yet) is seeded by sampled_voice_t::init() when a fresh voice is acquired
  // via AcquireVoice()
  InsertBaseVariables();
  variables_.push_back(&sample_);
  variables_.push_back(&interpolation_);
  variables_.push_back(&rootNote_);
  variables_.push_back(&fineTune_);
  variables_.push_back(&start_);
  variables_.push_back(&loopMode_);
  variables_.push_back(&loopStart_);
  variables_.push_back(&loopEnd_);
  variables_.push_back(&slicePointsVar_);
  variables_.push_back(&attack_);
  variables_.push_back(&decay_);
  variables_.push_back(&sustain_);
  variables_.push_back(&release_);
}

SlicerInstrument::~SlicerInstrument() {
}

bool SlicerInstrument::Init() {
  SamplePool *pool = SamplePool::GetInstance();
  int index = sample_.GetInt();
  if (index != NO_SAMPLE) {
    Trace::Log("SAMPLEINSTRUMENT", "unexpected sample value for new instrument: %d", index);
    return false;
  }
  source_ = (index >= 0) ? pool->GetSource(index) : 0;
  return SampledInstrument::Init();
}

bool SlicerInstrument::IsEmpty() {
  return sample_.GetInt() == NO_SAMPLE;
}

void SlicerInstrument::Purge() {
  auto it = Variables()->begin();
  for (size_t i = 0; i < Variables()->size(); i++) {
    (*it)->Reset();
    it++;
  }
  source_ = NULL;
  slicePoints_.fill(0);
}

bool SlicerInstrument::UsesSample(int index) {
  return index >= 0 && sample_.GetInt() == index;
}

void SlicerInstrument::OnSampleRemoved(int removedIndex) {
  int currentSampleIndex = sample_.GetInt();

  if (currentSampleIndex == removedIndex) {
    // This instrument was using the removed sample - set to NO_SAMPLE
    sample_.SetInt(NO_SAMPLE);
    Trace::Log("InstrumentBank", "Instrument %p sample cleared (was using removed sample %d)", this, removedIndex);
  } else if (currentSampleIndex > removedIndex) {
    // This instrument was using a sample that shifted - decrement index
    sample_.SetInt(currentSampleIndex - 1);
    Trace::Log("InstrumentBank", "Instrument %p sample index updated from %d to %d", this, currentSampleIndex,
               currentSampleIndex - 1);
  }
  // If currentSampleIndex < removedIndex, no change needed
}

void SlicerInstrument::prepareStart() {
  // look if we're dirty & need to update this instrument's data
  if (dirty_) {
    updateInstrumentData(false);
  }
}

bool SlicerInstrument::resolveZone(uint8_t note, sampled_zone_t &zone) {
  zone.buffer = (const int16_t *)source_->GetSampleBuffer(note);
  if (zone.buffer == nullptr) {
    return false;
  }
  zone.channelCount = static_cast<uint8_t>(source_->GetChannelCount(note));
  const int sampleSize = source_->GetSize(note);
  const uint32_t sampleSizeU = sampleSize > 0 ? static_cast<uint32_t>(sampleSize) : 0;
  zone.length = sampleSize;
  zone.sampleRate = source_->GetSampleRate(note);
  zone.rootNote = static_cast<int16_t>((rootNote_.GetInt() - 60) + source_->GetRootNote(note));
  zone.fineTune = static_cast<int16_t>(fineTune_.GetInt() - 0x7F);
  zone.start = start_.GetInt();
  zone.loopStart = loopStart_.GetInt();
  zone.loopEnd = loopEnd_.GetInt();
  zone.loopMode = static_cast<uint8_t>(loopMode_.GetInt());
  zone.attack = static_cast<uint8_t>(attack_.GetInt());
  zone.decay = static_cast<uint8_t>(decay_.GetInt());
  zone.sustain = static_cast<uint8_t>(sustain_.GetInt());
  zone.release = static_cast<uint8_t>(release_.GetInt());
  zone.volume = 0xFF;
  zone.slice = false;

  size_t sliceIndex = 0;
  const bool sliceActive = shouldUseSlice(note, sliceIndex, sampleSizeU);
  // only play valid slices
  if (!sliceActive && HasSlicesForPlayback() && note >= SliceNoteBase &&
      note < static_cast<unsigned char>(SliceNoteBase + MaxSlices)) {
    return false;
  }
  if (sliceActive) {
    const uint32_t sliceStart = computeSliceStart(sliceIndex, sampleSizeU);
    const uint32_t sliceEnd = computeSliceEnd(sliceIndex, sampleSizeU);
    if (sliceStart < sliceEnd) {
      // played once from the start of the slice to its end, at the rate of the sample
      zone.slice = true;
      zone.start = static_cast<int32_t>(sliceStart);
      zone.loopStart = static_cast<int32_t>(sliceStart);
      zone.loopEnd = static_cast<int32_t>(sliceEnd);
    }
  }
  return true;
}

SlicePointsVariable::SlicePointsVariable(SlicerInstrument &instrument)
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

uint32_t SlicerInstrument::GetSlicePoint(size_t index) const {
  if (index >= MaxSlices) {
    return 0;
  }
  return slicePoints_[index];
}

void SlicerInstrument::SetSlicePoint(size_t index, uint32_t start) {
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

void SlicerInstrument::ClearSlices() {
  bool hadSlices = hasAnySliceValue();
  slicePoints_.fill(0);
  if (hadSlices) {
    SetChanged();
    NotifyObservers();
  }
}

void SlicerInstrument::ClearSlicesFrom(size_t index) {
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

bool SlicerInstrument::HasSlicesForPlayback() const {
  return hasAnySliceValue();
}

bool SlicerInstrument::HasSlicesForWarning() const {
  return hasAnySliceValue();
}

bool SlicerInstrument::IsSliceDefined(size_t index) const {
  return isSliceIndexActive(index);
}

bool SlicerInstrument::ShouldDisplaySliceForNote(uint8_t midinote) const {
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

bool SlicerInstrument::GetSliceNoteRange(uint8_t &first, uint8_t &last) const {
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

bool SlicerInstrument::hasAnySliceValue() const {
  for (auto value : slicePoints_) {
    if (value > 0) {
      return true;
    }
  }
  return false;
}

bool SlicerInstrument::isSliceIndexActive(size_t index) const {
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

bool SlicerInstrument::shouldUseSlice(unsigned char midinote, size_t &sliceIndex, uint32_t sampleSize) const {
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

uint32_t SlicerInstrument::computeSliceStart(size_t index, uint32_t sampleSize) const {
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

uint32_t SlicerInstrument::computeSliceEnd(size_t index, uint32_t sampleSize) const {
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

void SlicerInstrument::clampSlicePoints(uint32_t sampleSize) {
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

void SlicerInstrument::AssignSample(int i) {

  Variable *v = FindVariable(Token::SampleInstrumentSample);
  v->SetInt(i);
}

int SlicerInstrument::GetSampleIndex() {
  Variable *v = FindVariable(Token::SampleInstrumentSample);
  return v->GetInt();
}

int SlicerInstrument::GetSampleSize(int channel) {
  if (source_) {
    // UI queries with channel == -1: no specific channel, so do a plain size query.
    if (channel < 0 || channel >= SONG_CHANNEL_COUNT) {
      return source_->GetSize(0);
    }
    return source_->GetSize(voices_[channel].sampled.midiNote);
  };
  return 0;
}

float SlicerInstrument::GetLengthInSec() {
  if (source_) {
    return source_->GetLengthInSec();
  } else {
    return 0.0f;
  }
}

bool SlicerInstrument::IsInitialized() {
  return (source_ != 0);
}

void SlicerInstrument::updateInstrumentData(bool search) {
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

void SlicerInstrument::initFromSampleEntry(const SampleEntry *entry, const void *sampleStorageBase) {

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

void SlicerInstrument::Update(Observable &o, I_ObservableData *d) {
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

// Get the sample file name from the SampleInstrumentSample variable
etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> SlicerInstrument::GetSampleFileName() {
  Variable *v = this->FindVariable(Token::SampleInstrumentSample);
  if (v) {
    return v->GetString();
  }
  return etl::string<MAX_INSTRUMENT_FILENAME_LENGTH>();
}

etl::string<MAX_INSTRUMENT_NAME_LENGTH> SlicerInstrument::GetDisplayName() {
  // Check if user has explicitly set a name
  auto userSetName = I_Instrument::GetUserSetName();
  if (!userSetName.empty()) {
    // User has set a custom name, use that
    return userSetName;
  }

  // No user-set name, use the sample file name without file extension
  auto sampleFileName = GetSampleFileName();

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
void SlicerInstrument::SaveContent(JsonWriter &writer) {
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

bool SlicerInstrument::RestoreKey(JsonReader &reader) {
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

void SlicerInstrument::noteDisplay(uint8_t note, char (&out)[4]) {
  // special handling for slices
  if (HasSlicesForPlayback()) {
    if (ShouldDisplaySliceForNote(note)) {
      uint8_t sliceIndex = static_cast<uint8_t>(note - SlicerInstrument::SliceNoteBase);
      npf_snprintf(out, sizeof(out), "S%02u", static_cast<unsigned>(sliceIndex));
      return;
    }

    npf_snprintf(out, sizeof(out), "S**");
    return;
  }

  // default handling regular notes
  I_Instrument::noteDisplay(note, out);
}

void SlicerInstrument::noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) {
  // special handling for slices
  if (HasSlicesForPlayback()) {
    npf_snprintf(line1, sizeof(line1), "SL");

    if (ShouldDisplaySliceForNote(note)) {
      uint8_t sliceIndex = static_cast<uint8_t>(note - SlicerInstrument::SliceNoteBase);
      npf_snprintf(line2, sizeof(line2), "%02u", static_cast<unsigned>(sliceIndex));
    } else {
      npf_snprintf(line2, sizeof(line2), "**");
    }

    return;
  }

  // default handling regular notes
  I_Instrument::noteDisplayCondensed(note, line1, line2);
}

bool SlicerInstrument::IsTransposable() {
  // sliced instruments do not support transposition or scales
  return !HasSlicesForPlayback();
}
