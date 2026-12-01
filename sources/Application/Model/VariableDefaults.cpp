/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

// The default value of every Variable, in one const table indexed by Token. A Variable only stores its current value
// and looks its default up here (Reset, IsModified). All Variables of one Token share the default.
//
// A Token that is not listed defaults to 0. That covers the unlisted Variables with a default of 0, the string
// Variables (they keep their default in the subclass), the hook variables and the action tokens.

#include "Application/Instruments/ChiptuneInstrument/ChiptuneEnums.h"
#include "Application/Instruments/Compressor.h"
#include "Application/Instruments/DrumInstrument/DrumEnums.h"
#include "Application/Instruments/Equalizer.h"
#include "Application/Instruments/I_Instrument.h"
#include "Application/Instruments/LSDJKitInstrument/LSDJKitEnums.h"
#include "Application/Instruments/SampleInstrument.h"
#include "Application/Instruments/StackInstrument/StackEnums.h"
#include "Config.h"
#include "Foundation/Variables/Variable.h"
#include "Project.h"
#include "ThemeConstants.h"
#include <stddef.h>

namespace {

// The raw values of the Tokens go up to 261 (Token::VarColorComponent), see Types.h
constexpr size_t kTokenCount = 262;

// The values are stored as the ValueType the Variable reads them with, so float bit patterns are kept as is.
constexpr ValueType intValue(int value) {
  ValueType v{};
  v.int_ = value;
  return v;
}

// Used for Integer and for CharList Variables (the index of the default entry)
constexpr ValueType indexValue(int value) {
  return intValue(value);
}

constexpr ValueType boolValue(bool value) {
  ValueType v{};
  v.int_ = 0;
  v.bool_ = value;
  return v;
}

constexpr ValueType floatValue(float value) {
  ValueType v{};
  v.float_ = value;
  return v;
}

struct DefaultTable {
  ValueType values[kTokenCount];

  constexpr void set(size_t token, ValueType value) {
    values[token] = value;
  }

  constexpr DefaultTable() : values{} {
    // Instruments, shared parameters
    set(Token::InstrumentParameterVolume, intValue(0xFF));
    set(Token::InstrumentParameterPan, intValue(0x80));
    set(Token::InstrumentParameterTable, intValue(VAR_OFF));
    set(Token::InstrumentParameterTableAutomation, boolValue(false));
    set(Token::InstrumentParameterOutput, indexValue(OE_NONE));

    // Sample instrument
    set(Token::SampleInstrumentSample, indexValue(-1));
    set(Token::SampleInstrumentInterpolation, indexValue(0));
    set(Token::SampleInstrumentCrush, intValue(16));
    set(Token::SampleInstrumentCrushVolume, intValue(0xFF));
    set(Token::SampleInstrumentDownsample, intValue(0));
    set(Token::SampleInstrumentRootNote, intValue(60));
    set(Token::SampleInstrumentFineTune, intValue(0x7F));
    set(Token::SampleInstrumentFilterCutOff, intValue(0xFF));
    set(Token::SampleInstrumentFilterResonance, intValue(0x00));
    set(Token::SampleInstrumentFilterType, intValue(0x00));
    set(Token::SampleInstrumentFilterMode, indexValue(0));
    set(Token::SampleInstrumentStart, intValue(0));
    set(Token::SampleInstrumentLoopMode, indexValue(0));
    set(Token::SampleInstrumentLoopStart, intValue(0));
    set(Token::SampleInstrumentEnd, intValue(0));
    set(Token::SampleInstrumentAttack, intValue(0));
    set(Token::SampleInstrumentDecay, intValue(0));
    set(Token::SampleInstrumentSustain, intValue(0xFF));
    set(Token::SampleInstrumentRelease, intValue(0));
    set(Token::SampleInstrumentGMInstrument, intValue(NO_GM_INSTRUMENT));
    set(Token::SampleInstrumentSlicePoints, intValue(0));
    set(Token::SampleInstrumentMaxSlices, intValue(4)); // SampleSlicesView

    // Midi instrument
    set(Token::MidiInstrumentChannel, intValue(0));
    set(Token::MidiInstrumentNoteLength, intValue(0));
    set(Token::MidiInstrumentProgram, intValue(VAR_OFF));

    // Stack instrument
    set(Token::StackInstrumentSpread, intValue(stackDefaultSpread));
    set(Token::StackInstrumentWave, indexValue(stackDefaultWave));
    set(Token::StackInstrumentTranspose, intValue(stackDefaultTranspose));
    set(Token::StackInstrumentAttack, intValue(stackDefaultAttack));
    set(Token::StackInstrumentDecay, intValue(stackDefaultDecay));
    set(Token::StackInstrumentSustain, intValue(stackDefaultSustain));
    set(Token::StackInstrumentRelease, intValue(stackDefaultRelease));
    set(Token::StackInstrumentBrightness, intValue(stackDefaultBrightness));
    set(Token::StackInstrumentGlide, intValue(stackDefaultGlide));
    set(Token::StackInstrumentChord, intValue(stackDefaultChord));

    // LSDJ kit instrument
    set(Token::LSDJKitInstrumentKit1, indexValue(lsdjDefaultKit1));
    set(Token::LSDJKitInstrumentKit2, indexValue(lsdjDefaultKit2));
    set(Token::LSDJKitInstrumentBitDepth, intValue(lsdjDefaultBitDepth));
    set(Token::LSDJKitInstrumentOffset1, intValue(lsdjDefaultOffset));
    set(Token::LSDJKitInstrumentLength1, intValue(lsdjDefaultLength));
    set(Token::LSDJKitInstrumentLoop1, indexValue(lsdjDefaultLoop));
    set(Token::LSDJKitInstrumentOffset2, intValue(lsdjDefaultOffset));
    set(Token::LSDJKitInstrumentLength2, intValue(lsdjDefaultLength));
    set(Token::LSDJKitInstrumentLoop2, indexValue(lsdjDefaultLoop));
    set(Token::LSDJKitInstrumentSpeed, indexValue(lsdjDefaultSpeed));
    set(Token::LSDJKitInstrumentClip, indexValue(lsdjDefaultClip));

    // Chiptune instrument
    set(Token::ChiptuneInstrumentArpSpeed, intValue(defaultArpSpeed));
    set(Token::ChiptuneInstrumentAttack, intValue(defaultAttack));
    set(Token::ChiptuneInstrumentBurst, intValue(defaultBurst));
    set(Token::ChiptuneInstrumentDecay, intValue(defaultDecay));
    set(Token::ChiptuneInstrumentLength, intValue(defaultLength));
    set(Token::ChiptuneInstrumentSweepAmount, intValue(defaultSweepAmount));
    set(Token::ChiptuneInstrumentSweepTime, intValue(defaultSweepTime));
    set(Token::ChiptuneInstrumentTranspose, intValue(defaultTranspose));
    set(Token::ChiptuneInstrumentVibratoDelay, intValue(defaultVibratoDelay));
    set(Token::ChiptuneInstrumentVibrato, intValue(defaultVibratoDepth));
    set(Token::ChiptuneInstrumentWaveform, indexValue(defaultWaveform));

    // Drum instrument
    set(Token::DrumInstrumentParamsVoice0, intValue(defaultInstrument0));
    set(Token::DrumInstrumentParamsVoice1, intValue(defaultInstrument1));
    set(Token::DrumInstrumentParamsVoice2, intValue(defaultInstrument2));
    set(Token::DrumInstrumentParamsVoice3, intValue(defaultInstrument3));
    set(Token::DrumInstrumentParamsVoice4, intValue(defaultInstrument4));
    set(Token::DrumInstrumentParamsVoice5, intValue(defaultInstrument5));
    set(Token::DrumInstrumentParamsVoice6, intValue(defaultInstrument6));
    set(Token::DrumInstrumentParamsVoice7, intValue(defaultInstrument7));
    set(Token::DrumInstrumentParamsVoice8, intValue(defaultInstrument8));
    set(Token::DrumInstrumentParamsVoice9, intValue(defaultInstrument9));
    set(Token::DrumInstrumentParamsVoice10, intValue(defaultInstrument10));
    set(Token::DrumInstrumentParamsVoice11, intValue(defaultInstrument11));
    set(Token::DrumInstrumentParamsCharacter, intValue(defaultCharacter));

    // Project
    set(Token::VarTempo, intValue(DEFAULT_TEMPO));
    set(Token::VarMasterVolume, intValue(DEFAULT_MASTER_VOLUME));
    set(Token::VarChannel1Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel2Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel3Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel4Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel5Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel6Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel7Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarChannel8Volume, intValue(DEFAULT_CHANNEL_VOLUME));
    set(Token::VarWrap, boolValue(false));
    set(Token::VarTranspose, intValue(0));
    set(Token::VarScale, indexValue(0));
    set(Token::VarScaleRoot, indexValue(0));
    set(Token::VarPhraseLength, intValue(16));
    set(Token::VarPhraseDivision, intValue(4));
    set(Token::VarDelayTime, intValue(DEFAULT_DELAY_TIME));
    set(Token::VarDelayFeedback, intValue(DEFAULT_DELAY_FEEDBACK));
    set(Token::VarDelayWet, intValue(DEFAULT_DELAY_WET));
    set(Token::VarMasterEqOn, boolValue(false));
    set(Token::VarMasterEqLow, intValue(EQ_UNITY_GAIN));
    set(Token::VarMasterEqMid, intValue(EQ_UNITY_GAIN));
    set(Token::VarMasterEqHigh, intValue(EQ_UNITY_GAIN));
    set(Token::VarMasterCompOn, boolValue(false));
    set(Token::VarMasterCompThreshold, intValue(COMP_DEFAULT_THRESHOLD));
    set(Token::VarMasterCompRatio, intValue(COMP_DEFAULT_RATIO));
    set(Token::VarMasterCompRelease, intValue(COMP_DEFAULT_RELEASE));

    // Config
    set(Token::VarColor_0, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR0)));
    set(Token::VarColor_1, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR1)));
    set(Token::VarColor_2, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR2)));
    set(Token::VarColor_3, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR3)));
    set(Token::VarColor_4, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR4)));
    set(Token::VarColor_5, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR5)));
    set(Token::VarColor_6, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR6)));
    set(Token::VarColor_7, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR7)));
    set(Token::VarColor_8, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR8)));
    set(Token::VarColor_9, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR9)));
    set(Token::VarColor_A, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR10)));
    set(Token::VarColor_B, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR11)));
    set(Token::VarColor_C, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR12)));
    set(Token::VarColor_D, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR13)));
    set(Token::VarColor_E, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR14)));
    set(Token::VarColor_F, intValue(static_cast<int>(ThemeConstants::DEFAULT_COLOR15)));
    set(Token::VarLineOut, indexValue(DEFAULT_LINEOUT));
    set(Token::VarMidiDevice, indexValue(DEFAULT_MIDIDEVICE));
    set(Token::VarMidiSync, indexValue(DEFAULT_MIDISYNC));
    set(Token::VarMirrorUI, indexValue(DEFAULT_REMOTEUI));
    set(Token::VarImportResampler, indexValue(DEFAULT_IMPORT_RESAMPLER));
    set(Token::VarConfigCommandPicker, indexValue(DEFAULT_USE_COMMAND_PICKER));
    set(Token::VarTextCase, indexValue(ThemeConstants::DEFAULT_CASE));
    set(Token::VarBacklightLevel, intValue(DEFAULT_BACKLIGHT_LEVEL));
    set(Token::VarOutputVolume, intValue(DEFAULT_OUTPUT_VOLUME));
    set(Token::VarKeyDelay, intValue(DEFAULT_KEY_DELAY));
    set(Token::VarKeyRepeat, intValue(DEFAULT_KEY_REPEAT));
    set(Token::VarPreviewVolume, intValue(DEFAULT_PREVIEW_VOLUME));
    set(Token::VarMetronomeEnabled, indexValue(DEFAULT_METRONOME));

    // Views, Variables that only back a field and are not persisted
    set(Token::VarInstrumentType, indexValue(0));
    set(Token::VarSampleEditStart, intValue(0));
    set(Token::VarSampleEditEnd, intValue(0));
    set(Token::VarSampleEditOperation, indexValue(0)); // SampleEditOperation::Trim
    set(Token::VarSampleEditMarker, indexValue(0));
    set(Token::SampleInstrumentSlices, intValue(0));
    set(Token::ActionEdit, intValue(0));
    set(Token::VarColorComponent, intValue(0));
  }
};

constexpr DefaultTable kDefaults;

} // namespace

ValueType GetVariableDefault(Token id) {
  const size_t index = id.raw();
  return index < kTokenCount ? kDefaults.values[index] : ValueType{};
}
