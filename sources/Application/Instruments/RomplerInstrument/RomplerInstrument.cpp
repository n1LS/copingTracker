/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RomplerInstrument.h"
#include "Application/Instruments/Panning.h"
#include "Application/Player/SyncMaster.h"
#include "Services/Audio/Audio.h"
#include <algorithm>
#include <math.h>

RomplerInstrument::RomplerInstrument() : SampleBaseInstrument(&variables_) {
  // the voice's lastMidiNote (-1 = no note yet) is seeded by rompler_voice_t::init() when a fresh voice is acquired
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
  variables_.push_back(&gmInstrument_);
  variables_.push_back(&slicePointsVar_);
  variables_.push_back(&attack_);
  variables_.push_back(&decay_);
  variables_.push_back(&sustain_);
  variables_.push_back(&release_);
}

int RomplerInstrument::ChannelNote(int channel) {
  return voices_[channel].rompler.midiNote;
}

void RomplerInstrument::InitVoice(int channel) {
  voices_[channel].rompler.init();
}

bool RomplerInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  // look if we're dirty & need to update this instrument's data
  if (dirty_ || (gmInstrument_.GetInt() != NO_GM_INSTRUMENT)) {
    updateInstrumentData(false);
  }

  running_ = true;

  if (source_ == nullptr) {
    return false;
  }

  // the voice is kept across notes so lastMidiNote (legato base) survives between notes, AcquireVoice() seeds it
  // with -1 when the channel changes owner
  rompler_voice_t &v = voices_[channel].rompler;
  v.midiNote = note;

  if (v.lastMidiNote == -1) {
    // to prevent the first LEG from going bonkers
    v.lastMidiNote = note;
  }

  v.buffer = (const int16_t *)source_->GetSampleBuffer(note);
  if (v.buffer == nullptr) {
    return false;
  }
  v.channelCount = source_->GetChannelCount(note);
  const int sampleSize = source_->GetSize(note);
  const uint32_t sampleSizeU = sampleSize > 0 ? static_cast<uint32_t>(sampleSize) : 0;

  const int rootNote = (rootNote_.GetInt() - 60) + source_->GetRootNote(note);

  v.volume = v.baseVolume = i2fp(EffectiveVolume(channel, volume));
  // the render path mirrors the pan law at 254, 255 would index outside of it
  v.pan = v.basePan = i2fp(std::min<int>(EffectivePan(), 0xFE));

  if (!source_->IsMulti()) {
    v.loopStart = loopStart_.GetInt();
    v.loopEnd = loopEnd_.GetInt();
  } else {
    // a multi sample source brings its loop with each note
    if (source_->GetLoopStart(note) > 0) {
      v.loopStart = source_->GetLoopStart(note);
      v.loopEnd = source_->GetLoopEnd(note);
      loopMode_.SetInt(SILM_LOOP);
    } else {
      v.loopStart = 0;
      v.loopEnd = sampleSize;
      loopMode_.SetInt(SILM_ONESHOT);
    }
  }
  SampleInstrumentLoopMode loopMode = (SampleInstrumentLoopMode)loopMode_.GetInt();

  size_t sliceIndex = 0;
  bool sliceActive = shouldUseSlice(note, sliceIndex, sampleSizeU);
  // only play valid slices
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
  if (sliceActive) {
    loopMode = SILM_ONESHOT;
  }
  v.loopMode = static_cast<uint8_t>(loopMode);
  v.reverse = false;

  const float driverRate = float(Audio::GetInstance()->GetSampleRate());

  switch (loopMode) {
    case SILM_ONESHOT:
    case SILM_LOOP:
    case SILM_LOOP_PINGPONG:
      // a sample recorded below the driver rate travels slower through the sample
      v.first = start_.GetInt();
      v.position = float(v.first);
      v.baseSpeed = fl2fp(source_->GetSampleRate(note) / driverRate);
      v.reverse = (v.loopEnd < v.position);
      break;

    case SILM_OSC:
      {
        const float freq = 261.6255653006f; // C3
        int length = v.loopEnd - v.loopStart;
        if (length == 0) {
          length = 1;
        }
        if (length < 0) {
          v.reverse = true;
          length = -length;
        }
        v.baseSpeed = fl2fp((freq * length) / driverRate);
        v.first = v.loopStart;
        if (retrigger) {
          v.position = float(v.first);
        }
        break;
      }

    case SILM_LOOPSYNC:
      {
        int length = v.loopEnd - v.loopStart;
        if (length < 0) {
          v.reverse = true;
          length = -length;
        }
        // the loop lasts 16 steps of 6 ticks
        int sampleCount = int(SyncMaster::GetInstance()->GetTickSampleCount());
        sampleCount *= (6 * 16);
        v.baseSpeed = fl2fp(length / float(sampleCount));
        v.first = v.loopStart;
        if (retrigger) {
          v.position = float(v.first);
        }
        break;
      }

    case SILM_LAST:
      NAssert(0);
      break;
  }

  if (sliceActive) {
    v.loopStart = static_cast<int32_t>(sliceStart);
    v.loopEnd = static_cast<int32_t>(sliceEnd);
    v.first = static_cast<int32_t>(sliceStart);
    v.position = float(sliceStart);
    v.reverse = false;
  }

  // octave & note difference from the root
  int fineTuneValue = fineTune_.GetInt() - 0x7F;
  if (source_->IsMulti()) {
    fineTuneValue += source_->GetFineTune(note);
  }
  const float fineTune = float(fineTuneValue) / float(0x80);
  int offset = sliceActive ? 0 : note - rootNote;
  while (offset > 127) {
    offset -= 12;
  }

  const fixed freqFactor = fl2fp(float(pow(2.0, (offset + fineTune) / 12.0)));
  v.baseSpeed = fp_mul(v.baseSpeed, freqFactor);
  v.speed = v.baseSpeed;

  // envelope, a GM bank source brings its own
  if (source_ == &gmBankSource_) {
    v.envelope.set_attack(gmBankSource_.GetAttack(note));
    v.envelope.set_decay(gmBankSource_.GetDecay(note));
    v.envelope.set_sustain(gmBankSource_.GetSustain(note));
    v.envelope.set_release(gmBankSource_.GetRelease(note));
  } else {
    v.envelope.set_attack(static_cast<uint8_t>(attack_.GetInt()));
    v.envelope.set_decay(static_cast<uint8_t>(decay_.GetInt()));
    v.envelope.set_sustain(static_cast<uint8_t>(sustain_.GetInt()));
    v.envelope.set_release(static_cast<uint8_t>(release_.GetInt()));
  }
  v.envelope.trigger();

  v.krateCount = 0;
  v.finished = false;

  // a clean start (there was an instrument on the step) forgets what the commands did
  if (retrigger) {
    v.retrig = false;
    v.retrigLoop = 0;
    v.retrigCount = 0;
    v.retrigOffset = 0;
    v.mods = 0;
    ResetChannelFilter(channel);
  }
  return true;
}

void RomplerInstrument::Stop(int channel) {
  voices_[channel].rompler.envelope.release_note();
}

void RomplerInstrument::ApplyPan(int channel, uint8_t pan) {
  // the render path mirrors the pan law at 254, 255 would index outside of it
  rompler_voice_t &v = voices_[channel].rompler;
  v.basePan = i2fp(std::min<int>(pan, 0xFE));
  v.pan = (v.mods & rmPan) ? fp_add(v.basePan, v.panRamp.current) : v.basePan;
}

void RomplerInstrument::SetStepVolume(int channel, uint8_t volume) {
  rompler_voice_t &v = voices_[channel].rompler;
  v.baseVolume = i2fp(EffectiveVolume(channel, volume));
  v.volume = (v.mods & rmVolume) ? fp_add(v.baseVolume, v.volumeRamp.current) : v.baseVolume;
}

bool RomplerInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  rompler_voice_t &v = voices_[channel].rompler;
  v.lastMidiNote = v.midiNote;

  if (source_ == nullptr || v.finished) {
    return false;
  }

  UpdateChannelFilter(channel);

  if (updateTick) {
    if (v.mods) {
      v.tick_table();
    }

    // position retrigger
    if (v.retrig) {
      if (v.retrigCount == 0) {
        const int ticks = v.retrigOffset - v.retrigLoop;
        const long offset = long(ticks * SyncMaster::GetInstance()->GetTickSampleCount());
        v.position += offset * fp2fl(v.speed);
        if (v.position < 0) {
          v.position = 0;
        }
        v.retrigCount = v.retrigLoop;
      }
      v.retrigCount--;
    }
  }

  const SampleInstrumentLoopMode loopMode = (SampleInstrumentLoopMode)v.loopMode;
  const int interpol = interpolation_.GetInt();
  const int channelCount = v.channelCount;
  const int16_t *wavbuf = v.buffer;

  // volume (0..255) and envelope
  const fixed volscale = fl2fp(0.003921568627450980392156862745098f);
  fixed volfactor = fp_mul_coef(v.volume, volscale);
  volfactor = fp_mul(volfactor, (fixed)(v.envelope.value >> 1));

  // pan, once per buffer
  const int pan = std::clamp(fp2i(v.pan), 0, 0xFE);
  const fixed panLeft = panlaw[pan];
  const fixed panRight = panlaw[0xFE - pan];

  // input is the frame to the left of the position, fpPos the distance to it
  const int n = int(v.position);
  const int16_t *input = wavbuf + channelCount * n;
  fixed fpPos = fl2fp(v.position - n);

  bool reverse = v.reverse;
  fixed fpSpeed = reverse ? -v.speed : v.speed;

  const int16_t *loopPosition = wavbuf + v.loopStart * channelCount;
  const int16_t *lastSample = wavbuf + (v.loopEnd - (reverse ? 0 : 1)) * channelCount;

  constexpr fixed zerofive = FP_ONE / 2;
  int krateCount = v.krateCount;
  fixed *result = buffer;
  int count = size;

  while (count > 0) {
    // the end of the sample or loop
    if (!reverse ? (input >= lastSample) : (input < lastSample)) {
      switch (loopMode) {
        case SILM_ONESHOT:
          v.finished = true;
          break;
        case SILM_LOOP:
        case SILM_OSC:
        case SILM_LOOPSYNC:
          input = loopPosition;
          reverse = (loopPosition > lastSample);
          fpSpeed = reverse ? -v.speed : v.speed;
          break;
        case SILM_LOOP_PINGPONG:
          if (loopPosition > lastSample) {
            if (input <= lastSample || input >= loopPosition) {
              reverse = !reverse;
              fpSpeed = -fpSpeed;
            }
          } else {
            if (input >= lastSample || input <= loopPosition) {
              reverse = !reverse;
              fpSpeed = -fpSpeed;
            }
          }
          break;
        case SILM_LAST:
          NAssert(0);
          break;
      }
    }

    if (v.finished) {
      // the rest of the buffer is silent, the mixer does not clear it
      memset(result, 0, count * 2 * sizeof(fixed));
      break;
    }

    // k-rate: envelope and commands
    if (krateCount-- == 0) {
      krateCount = ROMPLER_KRATE_SAMPLE_COUNT;

      if (v.envelope.tick()) {
        // the envelope is idle, the note is over after this sample
        v.finished = true;
      }

      if (v.mods) {
        v.tick_krate();
        volfactor = fp_mul(v.volume, volscale);
        fpSpeed = reverse ? -v.speed : v.speed;
      } else {
        // from the volume again, otherwise the envelope would be applied on top of the previous one
        volfactor = fp_mul(v.volume, volscale);
      }
      volfactor = fp_mul(volfactor, (fixed)(v.envelope.value >> 1));
    }

    // one frame, channel 0 is the left one, channel 1 the right one
    const int16_t *i1 = input;
    const int16_t *i2 = input + channelCount;
    fixed ch[2] = {0, 0};

    for (int i = 0; i < channelCount; i++) {
      fixed s1 = i2fp(*i1++);
      fixed s2 = i2fp(*i2++);

      if (interpol == 0) {
        // linear
        s1 = fp_mul_coef(s1, fp_sub(FP_ONE, fpPos)) + fp_mul_coef(s2, fpPos);
      } else if (fpPos > zerofive) {
        // nearest neighbour
        s1 = s2;
      }
      ch[i] = fp_mul(s1, volfactor);
    }

    Filter(channel, &ch[0], &ch[1], channelCount == 1);

    // a mono sample (filter off) only has ch[0]
    *result++ = fp_mul_coef(ch[0], panLeft);
    *result++ = fp_mul_coef(ch[channelCount - 1], panRight);

    // the next position, fpPos stays relative to input
    fpPos = fp_add(fpPos, fpSpeed);
    const int delta = fp2i(fpPos);
    input += channelCount * delta;
    fpPos = fp_sub(fpPos, i2fp(delta));
    count--;
  }

  v.reverse = reverse;
  v.position = (input - wavbuf) / channelCount + fp2fl(fpPos);
  v.krateCount = krateCount;

  return true;
}

bool RomplerInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandArpeggiator:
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

void RomplerInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  if (token == Token::InstrumentCommandSetInstrumentParameter) {
    // the instrument type has no parameters of its own yet
    SetBaseParameter(channel, value >> 8, value & 0xFF);
    return;
  }

  if (source_ == nullptr) {
    return;
  }

  rompler_voice_t &v = voices_[channel].rompler;

  switch (token) {
    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandLoopOffset:
      // moves the loop by value frames, above 0x8000 backwards
      if (value > 0x8000) {
        value = 0x10000 - value;
        if (v.loopStart > value) {
          v.loopEnd -= value;
          v.loopStart -= value;
        }
      } else {
        if (v.loopEnd + value < source_->GetSize(v.midiNote)) {
          v.loopEnd += value;
          v.loopStart += value;
        }
      }
      break;

    case Token::InstrumentCommandPlayOfset:
      {
        // high byte: absolute position in 1/256 of the sample, low byte: signed relative move
        const int wavSize = source_->GetSize(v.midiNote);
        const float chunkSize = wavSize / 256.0f;
        const int absolute = value >> 8;
        if (absolute != 0) {
          v.position = chunkSize * absolute;
        }
        int relative = value & 0xFF;
        if (relative > 127) {
          relative = relative - 256;
        }
        v.position += relative * chunkSize;
        while (v.position < 0) {
          v.position = wavSize + v.position;
        }
        while (v.position >= wavSize) {
          v.position -= wavSize;
        }
        break;
      }

    case Token::InstrumentCommandArpeggiator:
      v.arp.set(value);
      v.mods |= rmArp;
      break;

    case Token::InstrumentCommandVolume:
      {
        // high byte: duration in ticks, low byte: target volume
        const float target = float(value & 0xFF);
        float speed = float(value >> 8);
        const float start = fp2fl(v.volume);
        const float base = fp2fl(v.baseVolume);
        const int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(target - start) * ROMPLER_KRATE_SAMPLE_COUNT / speed / sampleCount;
        v.volumeRamp.set(target - base, speed, start - base);
        v.mods |= rmVolume;
        break;
      }

    case Token::InstrumentCommandPan:
      {
        // high byte: duration in ticks, low byte: target pan
        float target = float(value & 0xFF);
        if (target == 0xFF) {
          target = 0xFE;
        }
        float speed = float(value >> 8);
        const float start = fp2fl(v.pan);
        const float base = fp2fl(v.basePan);
        const int sampleCount = int(4 * SyncMaster::GetInstance()->GetTickSampleCount());
        speed = (speed == 0) ? 0 : fabs(target - start) * ROMPLER_KRATE_SAMPLE_COUNT / speed / sampleCount;
        v.panRamp.set(target - base, speed, start - base);
        v.mods |= rmPan;
        break;
      }

    // the filter commands take effect at once, there is no slide
    case Token::InstrumentCommandFilterCut:
      SetFilterCutoff(channel, value & 0xFF);
      break;

    case Token::InstrumentCommandFilterResonance:
      SetFilterResonance(channel, value & 0xFF);
      break;

    case Token::InstrumentCommandLowPassFilter:
      // high byte: cutoff (FF = all pass), low byte: resonance
      SetFilterCutoffResonance(channel, value >> 8, value & 0xFF);
      break;

    case Token::InstrumentCommandPitchSlide:
      {
        // high byte: speed, low byte: signed semitones
        const int pitch = (int8_t)(value & 0xFF);
        float speed = float(value >> 8);
        const float target = float(pow(2.0, pitch / 12.0));
        const float start = v.pitch_ratio();
        speed = (speed == 0) ? 0.0f : fp2fl(v.speed) * 255.0f / speed / ROMPLER_KRATE_SAMPLE_COUNT / 32.0f;
        v.slide.set(target, speed, start);
        v.mods |= rmSlide;
        break;
      }

    case Token::InstrumentCommandLegato:
      {
        // high byte: speed, low byte: signed semitones, 0 slides from the previous note
        int pitch = (int8_t)(value & 0xFF);
        float speed = float(value >> 8);
        float target, start;
        if (pitch == 0) {
          pitch = v.lastMidiNote - v.midiNote;
          target = 1.0f;
          start = float(pow(2.0f, pitch / 12.0f));
        } else {
          start = v.pitch_ratio();
          target = float(pow(2.0f, pitch / 12.0f));
        }
        speed = (speed == 0) ? 0.0f : float(1 + 50.0 / ROMPLER_KRATE_SAMPLE_COUNT / speed);
        v.legato.set(target, speed, start);
        v.mods |= rmLegato;
        break;
      }

    case Token::InstrumentCommandPitchFineTune:
      {
        // high byte: speed, low byte: signed fraction of a semitone (0x80 = one semitone)
        float semi = (value & 0xFF) / float(0x80);
        if (semi > 1) {
          semi = semi - 2;
        }
        float speed = float(value >> 8);
        const float start = (v.mods & rmFineTune) ? fp2fl(v.fineTune.current) : 1.0f;
        const float target = float(pow(2.0f, semi / 12.0f));
        speed = (speed == 0) ? 0.0f : float(1 + 50.0 / ROMPLER_KRATE_SAMPLE_COUNT / speed);
        v.fineTune.set(target, speed, start);
        v.mods |= rmFineTune;
        break;
      }

    case Token::InstrumentCommandRetrigger:
      {
        // low byte: ticks before the repeat, high byte: ticks to offset at each repeat
        const uint8_t loop = value & 0xFF;
        if (loop != 0) {
          v.retrig = true;
          v.retrigLoop = loop;
          v.retrigCount = loop;
          v.retrigOffset = value >> 8;
        } else {
          v.retrig = false;
        }
        break;
      }

    case Token::InstrumentCommandVibrato:
      // high byte: rate, low byte: depth
      v.vibrato.set(value >> 8, value & 0xFF);
      v.mods |= rmVibrato;
      break;

    default:
      break;
  }
}
