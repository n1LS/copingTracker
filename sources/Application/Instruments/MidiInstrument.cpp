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

#include "MidiInstrument.h"
#include "Application/Model/Scale.h"
#include "Application/Player/Player.h"
#include "Application/Utils/char.h"
#include "CommandList.h"
#include "Externals/etl/include/etl/string_stream.h"
#include "Externals/etl/include/etl/to_string.h"
#include "Services/Midi/MidiMessage.h"
#include "System/Console/Trace.h"

#define min(a, b) ((a < b) ? (a) : (b))

MidiService *MidiInstrument::svc_ = 0;
TimerService *MidiInstrument::timerSvc_ = 0;
MidiInstrument::NoteOffInfo MidiInstrument::NoteOffInfo::current = {0, 0};

MidiInstrument::MidiInstrument()
    : I_Instrument(&variables_), channel_(Token::MidiInstrumentChannel, 0),
      noteLen_(Token::MidiInstrumentNoteLength, 0), program_(Token::MidiInstrumentProgram, VAR_OFF) {

  InsertBaseVariables();

  if (svc_ == 0) {
    svc_ = MidiService::GetInstance();
  };

  if (timerSvc_ == 0) {
    timerSvc_ = TimerService::GetInstance();
  };

  // name_ is now an etl::string in the base class, not a Variable
  variables_.push_back(&channel_);
  variables_.push_back(&noteLen_);
  variables_.push_back(&program_);
}

MidiInstrument::~MidiInstrument() {
}

bool MidiInstrument::Init() {
  tableState_.Reset();
  return true;
}

void MidiInstrument::OnStart() {
  tableState_.Reset();

  // Send program change message at the start of playback
  int program = program_.GetInt();

  // Only send program change if a valid program is set
  // 0x80 is used to indicate "OFF"
  if (program != VAR_OFF && program >= 0 && program <= 0x7F) {
    SendProgramChange(channel_.GetInt(), program);
  }

  // send instrument volume for this midi channel when it's not zero
  int volume = volume_.GetInt();
  if (volume > 0) {
    SendControlChange(channel_.GetInt(), MidiCC::CC_VOLUME, volume / 2);
  }

  svc_->RegisterActiveChannel(channel_.GetInt());
}

void MidiInstrument::SetStepVolume(int channel, uint8_t volume) {
  voices_[channel].midi.lastVolume_ = volume == NO_VOLUME ? 256 : volumeLUT[volume];
}

void MidiInstrument::InitVoice(int channel) {
  voices_[channel].midi.init();
}

bool MidiInstrument::Start(int channel, unsigned char note, uint8_t volume, bool retrigger) {
  voices_[channel].midi.first_ = true;
  voices_[channel].midi.lastNotes_[0] = note;
  voices_[channel].midi.lastVolume_ = volume == NO_VOLUME ? 256 : volumeLUT[volume];

  Variable *v = FindVariable(Token::MidiInstrumentNoteLength);
  remainingTicks_ = v->GetInt();
  if (remainingTicks_ == 0) {
    remainingTicks_ = -1;
  }

  // set initial velocity (changed via InstrumentCommandVelocity)
  velocity_ = INITIAL_NOTE_VELOCITY;
  playing_ = true;
  retrig_ = false;
  pitchBend_ = false;
  useLogCurve_ = false;

  return true;
}

void MidiInstrument::Stop(int channel) {
  Variable *v = FindVariable(Token::MidiInstrumentChannel);
  int midiChannel = v->GetInt();

  for (int i = 0; i < MAX_MIDI_CHORD_NOTES + 1; i++) {
    if (voices_[channel].midi.lastNotes_[i] == 0) {
      continue;
    }

    MidiMessage msg;
    msg.status_ = MidiMessage::MIDI_NOTE_OFF + midiChannel;
    msg.data1_ = voices_[channel].midi.lastNotes_[i];
    msg.data2_ = 0x00;

    svc_->QueueMessage(msg);
    Trace::Debug("MIDI chord note OFF[%d]:%d", i, msg.data1_);
  }

  // clear last notes array
  voices_[channel].midi.lastNotes_.fill(0);
  playing_ = false;
}

void MidiInstrument::SetChannel(int channel) {
  Variable *v = FindVariable(Token::MidiInstrumentChannel);
  v->SetInt(channel);
}

bool MidiInstrument::Render(int channel, fixed *buffer, int size, bool updateTick) {
  // We do it here so we have the opportunity to send some command before
  Variable *v = FindVariable(Token::MidiInstrumentChannel);
  int mchannel = v->GetInt();
  if (voices_[channel].midi.first_) {
    // send note
    MidiMessage msg;
    msg.status_ = MidiMessage::MIDI_NOTE_ON + mchannel;
    msg.data1_ = voices_[channel].midi.lastNotes_[0];
    uint8_t volume = (voices_[channel].midi.lastVolume_ * stepVolume_) >> 8;
    msg.data2_ = (volume != NO_VOLUME) ? static_cast<uint8_t>((velocity_ * volume) / 15) : velocity_;
    svc_->QueueMessage(msg);

    voices_[channel].midi.first_ = false;
  }

  // Update pitch bend logic if a pitch bend is active.
  if (updateTick) {
    if (pitchBend_) {
      int8_t prev = pitchBendCurrent_;
      if (pitchBendSpeed_ == 0) {
        pitchBendCurrent_ = pitchBendTarget_;
      } else {
        // Calculate the difference and sign for pitch bend direction.
        float diff = pitchBendTarget_ - pitchBendCurrent_;
        float sign = (diff > 0) ? 1.0f : -1.0f;
        float nextValue = pitchBendCurrent_ + (sign * pitchBendStep_);
        if ((sign > 0 && nextValue >= pitchBendTarget_) || (sign < 0 && nextValue <= pitchBendTarget_)) {
          pitchBendCurrent_ = pitchBendTarget_;
          pitchBend_ = false;
          pitchBendStep_ = 1.0f;
        } else {
          if (useLogCurve_) {
            // Exponential pitch bend calculation.
            float diff = pitchBendTarget_ - pitchBendCurrent_;
            pitchBendCurrent_ += diff * interpolationAlpha_;
            // If the pitch is close enough to the target, snap to target and
            // stop bending.
            if (fabs(diff) < PB_MAX_ALPHA) {
              pitchBendCurrent_ = pitchBendTarget_;
              pitchBend_ = false;
            }
          } else {
            // Linear pitch bend calculation.
            pitchBendStep_ = (diff > 0 ? 1 : -1) * (abs(diff) / static_cast<float>(pitchBendSpeed_));
            pitchBendCurrent_ += pitchBendStep_;
          }
        }
      }
      // If pitch bend value changed, send MIDI pitch bend message.
      if (pitchBendCurrent_ != prev) {
        // Convert internal pitch bend value to MIDI pitch bend range (0-16383).
        int16_t midiValue = ((pitchBendCurrent_ - PB_7BIT_MAX) * PB_CENTER) / PB_7BIT_MAX;
        int16_t bend = midiValue + PB_CENTER;
        // Clamp bend value to valid MIDI range.
        if (bend < 0) {
          bend = 0;
        } else if (bend > PB_MAX) {
          bend = PB_MAX;
        }
        // Create and queue MIDI pitch bend message.
        MidiMessage msg;
        msg.status_ = MidiMessage::MIDI_PITCH_BEND + mchannel;
        msg.data1_ = bend & 0x7F;
        msg.data2_ = (bend >> 7) & 0x7F;
        svc_->QueueMessage(msg);
      }
    }
  }

  if (remainingTicks_ > 0) {
    remainingTicks_--;
    if (remainingTicks_ == 0) {
      if (!retrig_) {
        Stop(channel);
      } else {
        MidiMessage msg;
        remainingTicks_ = retrigLoop_;
        msg.status_ = MidiMessage::MIDI_NOTE_OFF + mchannel;
        msg.data1_ = voices_[channel].midi.lastNotes_[0];
        msg.data2_ = 0x00;
        svc_->QueueMessage(msg);
        msg.status_ = MidiMessage::MIDI_NOTE_ON + mchannel;
        msg.data1_ = voices_[channel].midi.lastNotes_[0];
        uint8_t volume = voices_[channel].midi.lastVolume_;
        msg.data2_ = (volume != NO_VOLUME) ? static_cast<uint8_t>((velocity_ * volume) / 15) : velocity_;
        svc_->QueueMessage(msg);
      };
    };
  };
  return false;
}

bool MidiInstrument::IsInitialized() {
  return true; // Always initialised
}

bool MidiInstrument::SupportsCommand(Token token) {
  switch (token) {
    case Token::InstrumentCommandNone:
    case Token::InstrumentCommandChordBidirectional:
    case Token::InstrumentCommandChordDown:
    case Token::InstrumentCommandChordUp:
    case Token::InstrumentCommandGateOff:
    case Token::InstrumentCommandKill:
    case Token::InstrumentCommandLegato:
    case Token::InstrumentCommandMidiCC:
    case Token::InstrumentCommandMidiPC:
    case Token::InstrumentCommandFilterCut:
    case Token::InstrumentCommandFilterResonance:
    case Token::InstrumentCommandLowPassFilter:
    case Token::InstrumentCommandPan:
    case Token::InstrumentCommandPitchSlide:
    case Token::InstrumentCommandRetrigger:
    case Token::InstrumentCommandSetInstrumentParameter:
    case Token::InstrumentCommandVelocity:
    case Token::InstrumentCommandVolume:
      return true;
    default:
      return false;
  }
}

void MidiInstrument::SendControlChange(int midiChannel, uint8_t controller, uint16_t value) {
  MidiMessage msg;
  msg.status_ = MidiMessage::MIDI_CONTROL_CHANGE + midiChannel;
  msg.data1_ = controller;
  msg.data2_ = min(value, 0x7F);
  svc_->QueueMessage(msg);
}

void MidiInstrument::ProcessCommand(int channel, Token token, uint16_t value) {
  Variable *v = FindVariable(Token::MidiInstrumentChannel);
  int mchannel = v->GetInt();

  switch (token) {

    case Token::InstrumentCommandGateOff:
      Stop(channel);
      break;

    case Token::InstrumentCommandSetInstrumentParameter:
      // the instrument type has no parameters of its own
      SetBaseParameter(channel, value >> 8, value & 0xFF);
      break;

    case Token::InstrumentCommandRetrigger:
      {
        unsigned char loop = (value & 0xFF); // number of ticks before repeat
        if (loop != 0) {
          retrig_ = true;
          retrigLoop_ = loop;
          remainingTicks_ = loop;
        } else {
          retrig_ = false;
        }
      }
      break;

    case Token::InstrumentCommandLegato:
      {
        pitchBendTarget_ = uint8_t(value & 0xFF);
        pitchBendSpeed_ = uint8_t(value >> 8);
        pitchBend_ = true;
        useLogCurve_ = true;

        // Convert to interpolation alpha using a nonlinear curve.
        float growthFactor = PB_MIN_GROWTH_FACTOR +
                             (PB_MAX_GROWTH_FACTOR - PB_MIN_GROWTH_FACTOR) * (1.0f - ((pitchBendSpeed_ - 1) / 253.0f));
        float normalized = (growthFactor - 1.0f) / (PB_MAX_GROWTH_FACTOR - 1.0f);
        interpolationAlpha_ = powf(normalized, PB_CURVE_SHAPE) * PB_MAX_ALPHA;
      }
      break;

    case Token::InstrumentCommandPitchSlide:
      {
        pitchBendTarget_ = uint8_t(value & 0xFF);
        pitchBendSpeed_ = uint8_t(value >> 8);
        pitchBend_ = true;
        pitchBendStep_ = 1.0f;
        useLogCurve_ = false;
      }
      break;

    case Token::InstrumentCommandVelocity:
      {
        // VELM cmds set velocity for MIDI steps
        // Ensure velocity doesn't exceed 127 (MIDI spec maximum)
        velocity_ = value & 0x7F;
      };
      break;

    case Token::InstrumentCommandVolume:
      SendControlChange(mchannel, MidiCC::CC_VOLUME, value / 2);
      break;

    case Token::InstrumentCommandMidiCC:
      SendControlChange(mchannel, (value & 0x7F00) >> 8, value);
      break;

    // the low byte of the sample instrument's values is the target (0..255, 0x80 centre for pan), sent as 7 bit.
    // the speed in the high byte is not sent, MIDI has no glide here
    case Token::InstrumentCommandPan:
      SendControlChange(mchannel, MidiCC::CC_PAN, (value & 0xFF) >> 1);
      break;

    case Token::InstrumentCommandFilterCut:
      SendControlChange(mchannel, MidiCC::CC_FILTER_CUTOFF, (value & 0xFF) >> 1);
      break;

    case Token::InstrumentCommandFilterResonance:
      SendControlChange(mchannel, MidiCC::CC_FILTER_RESONANCE, (value & 0xFF) >> 1);
      break;

    // cutoff in the high byte, resonance in the low byte (as the sample instrument), both sent at once
    case Token::InstrumentCommandLowPassFilter:
      SendControlChange(mchannel, MidiCC::CC_FILTER_CUTOFF, (value >> 8) >> 1);
      SendControlChange(mchannel, MidiCC::CC_FILTER_RESONANCE, (value & 0xFF) >> 1);
      break;

    case Token::InstrumentCommandMidiPC:
      {
        SendProgramChange(mchannel, min(value, 0x7F));
      };
      break;

    case Token::InstrumentCommandChordUp:
    case Token::InstrumentCommandChordDown:
    case Token::InstrumentCommandChordBidirectional:
      {
        // split into 4 note offsets
        for (int i = 0; i < MAX_MIDI_CHORD_NOTES; i++) {
          uint8_t nibble = (value >> (i * 4)) & 0xF;
          if (nibble == 0) {
            continue;
          }

          // ChU adds, ChD subtracts, ChB reads each nibble as a signed 4 bit
          // value (0-7 up, F-8 down)
          bool descending = (token == Token::InstrumentCommandChordDown);
          uint8_t noteOffset = nibble;
          if (token == Token::InstrumentCommandChordBidirectional && nibble > 7) {
            descending = true;
            noteOffset = 16 - nibble;
          }

          // fit the offset into nearest valid note of the currently selected scale
          // Add/remove from offset to match selected scale
          uint8_t rootNote = voices_[channel].midi.lastNotes_[0];
          int scale = Player::GetInstance()->GetProject()->GetScale();
          int scaleRoot = Player::GetInstance()->GetProject()->GetScaleRoot();
          // apply current scale to offset, taking into account the scale root.
          // going down snaps to the next lower note that is on scale.
          uint8_t scaledOffset = descending ? getSemitonesOffsetDown(scale, noteOffset, scaleRoot)
                                            : getSemitonesOffset(scale, noteOffset, scaleRoot);

          // use the existing steps note to calculate each notes offset
          int note = descending ? rootNote - scaledOffset : rootNote + scaledOffset;
          // Trace::Debug("MIDI SCALE note:%d root:%d offset: %d", note, rootNote,
          //              noteOffset);

          // drop notes that fall outside the MIDI range rather than wrapping
          if (note < 0 || note > 0x7F) {
            continue;
          }

          // save the chord note for sending a note off later
          voices_[channel].midi.lastNotes_[i + 1] = note;

          MidiMessage msg;
          msg.status_ = MidiMessage::MIDI_NOTE_ON + mchannel;
          msg.data1_ = note;
          uint8_t volume = voices_[channel].midi.lastVolume_;
          msg.data2_ = (volume != NO_VOLUME) ? static_cast<uint8_t>((velocity_ * volume) / 15) : velocity_;
          // Trace::Debug("MIDI chord note ON[%d]: %d", i, msg.data1_);
          svc_->QueueMessage(msg);
        }
      };
      break;
    case Token::InstrumentCommandKill:
      {
        Stop(channel);
      };
      break;
  }
}

etl::string<MAX_INSTRUMENT_NAME_LENGTH> MidiInstrument::GetDefaultName() {
  // use the channel number as a fallback
  Variable *v = FindVariable(Token::MidiInstrumentChannel);
  int displayChannelNum = v->GetInt() + 1;
  etl::string<MAX_INSTRUMENT_NAME_LENGTH> name;
  etl::string_stream ss(name);
  ss << "MIDI CH " << etl::setfill('0') << etl::setw(2) << displayChannelNum;
  return name;
}

int MidiInstrument::GetTable() {
  Variable *v = FindVariable(Token::InstrumentParameterTable);
  return v->GetInt();
}

bool MidiInstrument::GetTableAutomation() {
  Variable *v = FindVariable(Token::InstrumentParameterTableAutomation);
  return v->GetBool();
}

void MidiInstrument::GetTableState(TableSaveState &state) {
  memcpy(state.hopCount_, tableState_.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(state.position_, tableState_.position_, sizeof(int) * 3);
  state.groove_ = tableState_.groove_;
}

void MidiInstrument::SetTableState(TableSaveState &state) {
  memcpy(tableState_.hopCount_, state.hopCount_, sizeof(uint8_t) * TABLE_STEPS * 3);
  memcpy(tableState_.position_, state.position_, sizeof(int) * 3);
  tableState_.groove_ = state.groove_;
}

void MidiInstrument::SendProgramChange(int channel, int program) {
  MidiMessage msg;
  msg.status_ = MidiMessage::MIDI_PROGRAM_CHANGE + channel;
  msg.data1_ = program;
  msg.data2_ = MidiMessage::UNUSED_BYTE;
  svc_->QueueMessage(msg);
}

void MidiInstrument::SendProgramChangeWithNote(int channel, int program) {
  // First send the program change
  SendProgramChange(channel, program);

  // Send Note On for C3 with velocity 100 (0x64)
  MidiMessage noteOn;
  noteOn.status_ = MidiMessage::MIDI_NOTE_ON + channel;
  noteOn.data1_ = NOTE_C3;
  noteOn.data2_ = 0x64; // Velocity 100
  svc_->QueueMessage(noteOn);

  // Set up the note-off information for the callback
  NoteOffInfo::current.channel = channel;
  NoteOffInfo::current.note = NOTE_C3;

  // Schedule the note-off message after 300ms using TimerService
  // This is non-blocking and will happen asynchronously
  timerSvc_->TriggerCallback(300, NoteOffCallback);
}

void MidiInstrument::NoteOffCallback() {
  // This static callback will be called after the timer expires
  // Send the Note Off message for the stored note
  if (svc_ != nullptr) {
    MidiMessage noteOff;
    noteOff.status_ = MidiMessage::MIDI_NOTE_OFF + NoteOffInfo::current.channel;
    noteOff.data1_ = NoteOffInfo::current.note;
    noteOff.data2_ = 0x00;
    svc_->QueueMessage(noteOff);
  }
}
