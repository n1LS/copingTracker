/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "DrumInstrument.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "I_Instrument.h"
#include <string.h>

DrumInstrument::DrumInstrument()
    : I_Instrument(&variables_), vVoice0_(Token::DrumInstrumentParamsVoice0, defaultInstrument0),
      vVoice1_(Token::DrumInstrumentParamsVoice1, defaultInstrument1),
      vVoice2_(Token::DrumInstrumentParamsVoice2, defaultInstrument2),
      vVoice3_(Token::DrumInstrumentParamsVoice3, defaultInstrument3),
      vVoice4_(Token::DrumInstrumentParamsVoice4, defaultInstrument4),
      vVoice5_(Token::DrumInstrumentParamsVoice5, defaultInstrument5),
      vVoice6_(Token::DrumInstrumentParamsVoice6, defaultInstrument6),
      vVoice7_(Token::DrumInstrumentParamsVoice7, defaultInstrument7),
      vVoice8_(Token::DrumInstrumentParamsVoice8, defaultInstrument8),
      vVoice9_(Token::DrumInstrumentParamsVoice9, defaultInstrument9),
      vVoice10_(Token::DrumInstrumentParamsVoice10, defaultInstrument10),
      vVoice11_(Token::DrumInstrumentParamsVoice11, defaultInstrument11),
      vCharacter_(Token::DrumInstrumentParamsCharacter, defaultCharacter) {

  // Initialize exported variables
  // name_ is now an etl::string in the base class, not a Variable
  variables_.push_back(&vVoice0_);
  variables_.push_back(&vVoice1_);
  variables_.push_back(&vVoice2_);
  variables_.push_back(&vVoice3_);
  variables_.push_back(&vVoice4_);
  variables_.push_back(&vVoice5_);
  variables_.push_back(&vVoice6_);
  variables_.push_back(&vVoice7_);
  variables_.push_back(&vVoice8_);
  variables_.push_back(&vVoice9_);
  variables_.push_back(&vVoice10_);
  variables_.push_back(&vVoice11_);

  variables_.push_back(&vCharacter_);
  InsertBaseVariables();
}

void DrumInstrument::Stop(int channel) {
  ClearNoteRetrigger(channel);
  voices_[channel].drum.stop();
}

void DrumInstrument::InitVoice(int channel) {
  voices_[channel].drum.init();
}

bool DrumInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  RememberNote(channel, note, volume);
  // get the instrument parameters from the instrument and pass them to the
  // current voice
  uint8_t calculatedVolume = EffectiveVolume(channel, volume);

  voices_[channel].drum.note_on(note, calculatedVolume, retrigger, getInstrumentParameters(note));

  return true;
}

bool DrumInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  // PROFILE_SCOPE("DrumInstrument::Render");
  if (updateTick) {
    TickNoteRetrigger(channel);
  }

  UpdateFilter(channel);
  auto &voice = voices_[channel].drum;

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

void DrumInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  switch (token) {
    case Token::InstrumentCommandRetrigger:
      ArmNoteRetrigger(channel, value);
      break;

    case Token::InstrumentCommandSetInstrumentParameter:
      if (!SetBaseParameter(channel, value >> 8, value & 0xFF)) {
        voices_[channel].drum.set_instrument_parameter(value >> 8, value & 0xFF);
      }
      break;

    case Token::InstrumentCommandArpeggiator:
      break;

    case Token::InstrumentCommandKill:
    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandCrush:
      voices_[channel].drum.bitcrush = value && 0x0f;
      voices_[channel].drum.drive = value >> 8;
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
      voices_[channel].drum.volume = value & 0xff;
      break;

    case Token::InstrumentCommandPitchFineTune:
      break;

    case Token::InstrumentCommandInstrumentRetrigger:
      break;
  }
}

// TODO nILS: implement and adjust accordingly
bool DrumInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandRetrigger:
    case Token::InstrumentCommandArpeggiator:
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

void DrumInstrument::ApplyPan(int channel, uint8_t pan) {
  voices_[channel].drum.pan.set(pan);
}

void DrumInstrument::SetStepVolume(int channel, uint8_t volume) {
  uint8_t calculatedVolume = EffectiveVolume(channel, volume);
  voices_[channel].drum.set_step_volume(calculatedVolume);
}

drum_parameters_t DrumInstrument::getInstrumentParameters(uint8_t note) {
  auto it = variables_.begin();
  std::advance(it, note % 12);
  Variable *var = *it;
  drum_parameters_t params = std::bit_cast<drum_parameters_t>(var->GetInt());
  params.character = vCharacter_.GetInt();
  // The bit_cast carries whatever was stored in the old padding bits, so pan
  // has to be set explicitly rather than inherited.
  params.pan = EffectivePan();
  return params;
}

void DrumInstrument::noteDisplay(uint8_t note, char (&out)[4]) {
  if (note >= LOWEST_NOTE && note <= HIGHEST_NOTE) {
    strcpy(out, drumShortNames[note % 12]);
    return;
  }

  I_Instrument::noteDisplay(note, out);
}

void DrumInstrument::noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]) {
  if (note >= LOWEST_NOTE && note <= HIGHEST_NOTE) {
    int idx = note % 12;

    line1[0] = drumShortNames[idx][0];
    line1[1] = drumShortNames[idx][1];
    line1[2] = '\0';

    line2[0] = drumShortNames[idx][2];
    line2[1] = ' ';
    line2[2] = '\0';

    return;
  }

  I_Instrument::noteDisplayCondensed(note, line1, line2);
}