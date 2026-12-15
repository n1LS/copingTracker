/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "StackInstrument.h"

#define range(a, b, c) std::min((c), std::max((b), (a)))

// extract a signed nibble from the lowest nibble of a uint
#define int4(value) ((value & 0x08) ? (value & 0x0f) - 16 : value & 0x0f)

StackInstrument::StackInstrument()
    : I_Instrument(&variables_), spread_(Token::StackInstrumentSpread, stackDefaultSpread),
      wave_(Token::StackInstrumentWave, stackWaveNames, stackNumWaveforms, stackDefaultWave),
      transpose_(Token::StackInstrumentTranspose, stackDefaultTranspose),
      attack_(Token::StackInstrumentAttack, stackDefaultAttack), decay_(Token::StackInstrumentDecay, stackDefaultDecay),
      sustain_(Token::StackInstrumentSustain, stackDefaultSustain),
      release_(Token::StackInstrumentRelease, stackDefaultRelease),
      brightness_(Token::StackInstrumentBrightness, stackDefaultBrightness),
      glide_(Token::StackInstrumentGlide, stackDefaultGlide), chord_(Token::StackInstrumentChord, stackDefaultChord) {

  // Initialize exported variables
  // name_ is now an etl::string in the base class, not a Variable
  InsertBaseVariables();
  variables_.push_back(&spread_);
  variables_.push_back(&wave_);
  variables_.push_back(&transpose_);
  variables_.push_back(&attack_);
  variables_.push_back(&decay_);
  variables_.push_back(&sustain_);
  variables_.push_back(&release_);
  variables_.push_back(&brightness_);
  variables_.push_back(&glide_);
  variables_.push_back(&chord_);
}

StackInstrument::~StackInstrument() {
}

void StackInstrument::Stop(int channel) {
  ClearNoteRetrigger(channel);
  voices_[channel].stack.stop();
}

void StackInstrument::InitVoice(int channel) {
  voices_[channel].stack.init();
}

bool StackInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  RememberNote(channel, note, volume);
  // get the instrument parameters from the instrument and pass them to the
  // current voice
  uint8_t calculatedVolume = EffectiveVolume(channel, volume);

  voices_[channel].stack.note_on(note, calculatedVolume, retrigger, getInstrumentParameters());

  return true;
}

bool StackInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  // PROFILE_SCOPE("StackInstrument::Render");
  if (updateTick) {
    TickNoteRetrigger(channel);
  }

  UpdateFilter(channel);
  auto &voice = voices_[channel].stack;

  for (int s = 0; s < size; s++) {
    fixed mono = voice.sample_mono();
    fixed unused;
    Filter(channel, &mono, &unused, true);
    voice.pan_out(mono, buffer, buffer + 1);

    // Output to both channels
    buffer += 2;
  }

  return true;
}

void StackInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  switch (token) {
    case Token::InstrumentCommandRetrigger:
      ArmNoteRetrigger(channel, value);
      break;

    case Token::InstrumentCommandSetInstrumentParameter:
      if (!SetBaseParameter(channel, value >> 8, value & 0xFF)) {
        voices_[channel].stack.set_instrument_parameter(value >> 8, value & 0xFF);
      }
      break;

    case Token::InstrumentCommandArpeggiator:
      break;

    case Token::InstrumentCommandKill:
    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandCrush:
      voices_[channel].stack.bitcrush = value & 0x0f;
      voices_[channel].stack.drive = value >> 8;
      break;

    case Token::InstrumentCommandVibrato:
      break;

    case Token::InstrumentCommandPan:
      break;

    case Token::InstrumentCommandPitchSlide:
      break;

    case Token::InstrumentCommandLegato:
      break;

    case Token::InstrumentCommandVolume:
      voices_[channel].stack.volume = value & 0xff;
      break;

    case Token::InstrumentCommandPitchFineTune:
      break;

    case Token::InstrumentCommandInstrumentRetrigger:
      break;

    case Token::InstrumentCommandChordUp:
      voices_[channel].stack.set_chord((value & 0xf000) >> 12, (value & 0x0f00) >> 8, (value & 0x00f0) >> 4,
                                       value & 0x000f);
      break;

    case Token::InstrumentCommandChordDown:
      voices_[channel].stack.set_chord(-((value & 0xf000) >> 12), -((value & 0x0f00) >> 8), -((value & 0x00f0) >> 4),
                                       -(value & 0x000f));
      break;

    case Token::InstrumentCommandChordBidirectional:
      voices_[channel].stack.set_chord(int4(value >> 12), int4(value >> 8), int4(value >> 4), int4(value));
      break;
  }
}

// TODO nILS: implement and adjust accordingly
bool StackInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandRetrigger:
    case Token::InstrumentCommandArpeggiator:
    case Token::InstrumentCommandChordBidirectional:
    case Token::InstrumentCommandChordDown:
    case Token::InstrumentCommandChordUp:
    case Token::InstrumentCommandCrush:
    case Token::InstrumentCommandGateOff:
    case Token::InstrumentCommandInstrumentRetrigger:
    case Token::InstrumentCommandKill:
    case Token::InstrumentCommandLegato:
    case Token::InstrumentCommandPan:
    case Token::InstrumentCommandPitchFineTune:
    case Token::InstrumentCommandPitchSlide:
    case Token::InstrumentCommandSetInstrumentParameter:
    case Token::InstrumentCommandVibrato:
    case Token::InstrumentCommandVolume:
      return true;
    default:
      return false;
  }
}

void StackInstrument::ApplyPan(int channel, uint8_t pan) {
  voices_[channel].stack.pan.set(pan);
}

void StackInstrument::SetStepVolume(int channel, uint8_t volume) {
  uint8_t calculatedVolume = EffectiveVolume(channel, volume);
  voices_[channel].stack.set_step_volume(calculatedVolume);
}

stack_parameters_t StackInstrument::getInstrumentParameters() {
  stack_parameters_t params;

  params.spread = spread_.GetInt();
  params.attack = attack_.GetInt();
  params.decay = decay_.GetInt();
  params.sustain = sustain_.GetInt();
  params.release = release_.GetInt();
  params.brightness = brightness_.GetInt();
  params.glide = glide_.GetInt();
  params.wave = range(0, wave_.GetInt(), (int)stackWaveNone);
  params.transpose = transpose_.GetInt();
  params.chord = chord_.GetInt();
  params.pan = EffectivePan();

  return params;
}
