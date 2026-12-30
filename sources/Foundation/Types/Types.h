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

#ifndef _APP_TYPES_H_
#define _APP_TYPES_H_

#include "Externals/etl/include/etl/enum_type.h"
#include <stdint.h>

enum TextCase { tcRegular, tcUpper, tcLower, Count };

struct Token {
  // The values are used as is in save files. The instrument commands come first, 0..63 are reserved for them,
  // because a command is stored in 7 bits in a PhraseStep (and in 8 in a TableStep). Every other token is 64 or
  // higher, and every value has to be unique.
  enum enum_type {
    InstrumentCommandNone = 0,                    // ---
    InstrumentCommandArpeggiator = 1,             // ARP
    InstrumentCommandCrush = 2,                   // CSH
    InstrumentCommandDelay = 3,                   // DLY
    InstrumentCommandFilterCut = 4,               // FCT
    InstrumentCommandLowPassFilter = 5,           // FLT
    InstrumentCommandFilterResonance = 6,         // FRS
    InstrumentCommandGateOff = 7,                 // GOF
    InstrumentCommandGroove = 8,                  // GRV
    InstrumentCommandHop = 9,                     // HOP
    InstrumentCommandRetrigger = 10,              // RTR
    InstrumentCommandInstrumentRetrigger = 11,    // IRT
    InstrumentCommandKill = 12,                   // KIL
    InstrumentCommandLegato = 13,                 // LEG
    InstrumentCommandLoopOffset = 14,             // LOF
    InstrumentCommandMidiCC = 15,                 // MCC
    InstrumentCommandMidiPC = 16,                 // MPG
    InstrumentCommandPan = 17,                    // PAN
    InstrumentCommandPitchFineTune = 18,          // PFT
    InstrumentCommandPlayOfset = 19,              // POF
    InstrumentCommandPitchSlide = 20,             // PSL
    InstrumentCommandSetInstrumentParameter = 21, // SIP
    InstrumentCommandStop = 22,                   // STP
    InstrumentCommandTable = 23,                  // TBL
    InstrumentCommandTempo = 24,                  // TPO
    InstrumentCommandVelocity = 25,               // VEL
    InstrumentCommandVolume = 26,                 // VOL
    InstrumentCommandVibrato = 27,                // VIB
    InstrumentCommandChordUp = 28,                // CHU
    InstrumentCommandChordDown = 29,              // CHD
    InstrumentCommandChordBidirectional = 30,     // CHB
    InstrumentCommandMaybe = 31,                  // MAY
    // the register commands, see Player/Registers.h
    InstrumentCommandRegisterAdd = 32,        // ADD
    InstrumentCommandRegisterSub = 33,        // SUB
    InstrumentCommandRegisterMul = 34,        // MUL
    InstrumentCommandRegisterDiv = 35,        // DIV
    InstrumentCommandRegisterSet = 36,        // SET
    InstrumentCommandRegisterCopy = 37,       // CPY
    InstrumentCommandRegisterIfGreater = 38,  // IF>
    InstrumentCommandRegisterIfLess = 39,     // IF<
    InstrumentCommandRegisterIfEqual = 40,    // EQL
    InstrumentCommandRegisterIfNotEqual = 41, // NEQ
    InstrumentCommandTimeStretch = 42,        // STR
    InstrumentCommandTapeSlowdown = 43,       // TAP
    // reserved 44..63 for future commands

    InstrumentParameterVolume = 66,
    InstrumentParameterPan = 69,
    InstrumentParameterTable = 157,
    InstrumentParameterTableAutomation = 71,
    InstrumentParameterOutput = 236,
    InstrumentParameterEqOn = 240,
    InstrumentParameterEqLow = 241,
    InstrumentParameterEqMid = 242,
    InstrumentParameterEqHigh = 243,
    InstrumentParameterCompOn = 123,
    InstrumentParameterCompThreshold = 124,
    InstrumentParameterCompRatio = 125,
    InstrumentParameterCompRelease = 126,

    SampleInstrumentSample = 73,
    SampleInstrumentInterpolation = 75,
    SampleInstrumentRootNote = 77,
    SampleInstrumentFineTune = 78,
    SampleInstrumentFilterCutOff = 155,
    SampleInstrumentFilterResonance = 156,
    SampleInstrumentFilterType = 79,
    SampleInstrumentFilterMode = 80,
    SampleInstrumentStart = 81,
    SampleInstrumentLoopMode = 82,
    SampleInstrumentLoopStart = 83,
    SampleInstrumentEnd = 84,
    SampleInstrumentGMInstrument = 191, // GM bank instrument index (0..kGMInstrumentCount-1), -1 = off
    SampleInstrumentAttack = 93,
    SampleInstrumentDecay = 94,
    SampleInstrumentSustain = 95,
    SampleInstrumentRelease = 96,

    MidiInstrumentChannel = 85,
    MidiInstrumentNoteLength = 86,
    MidiInstrumentTableAutomation = 120,
    MidiInstrumentName = 144,
    MidiInstrumentProgram = 160,

    ServicePersistency = 87,

    TrigTempoTap = 65,
    TrigSeqQueueRow = 64,
    TrigVolumeIncrease = 68,
    TrigVolumeDecrease = 67,
    TrigEventEnter = 88,
    TrigEventEdit = 89,
    TrigEventLeft = 90,
    TrigEventRight = 91,
    TrigEventUp = 92,
    TrigEventDown = 98,
    TrigEventAlt = 119,
    TrigEventNav = 132,
    TrigEventPlay = 133,

    VarTempo = 134,
    VarMasterVolume = 135,
    VarPreviewVolume = 161,
    VarWrap = 70,
    VarTranspose = 136,
    VarScale = 137,
    VarScaleRoot = 162,
    VarProjectName = 99,
    VarMidiDevice = 138,
    VarLineOut = 142,
    VarAudioOut = 264, // where the audio of the device goes: TRS or USB, see AudioOutMode

    // Colors
    VarColor_0 = 103,
    VarColor_1 = 104,
    VarColor_2 = 105,
    VarColor_3 = 106,
    VarColor_4 = 107,
    VarColor_5 = 108,
    VarColor_6 = 109,
    VarColor_7 = 110,
    VarColor_8 = 111,
    VarColor_9 = 112,
    VarColor_A = 113,
    VarColor_B = 114,
    VarColor_C = 115,
    VarColor_D = 116,
    VarColor_E = 117,
    VarColor_F = 118,

    // Settings
    VarMidiSync = 152,
    VarMidiInPort = 262,  // name of the midi input port, only used where the ports are the ones of the system
    VarMidiOutPort = 263, // name of the midi output port, as VarMidiInPort
    VarMidiClockSync = 151,
    VarMirrorUI = 140,
    VarTextCase = 158,
    VarThemeName = 173,

    VarChannel1Volume = 163,
    VarChannel2Volume = 164,
    VarChannel3Volume = 165,
    VarChannel4Volume = 166,
    VarChannel5Volume = 167,
    VarChannel6Volume = 168,
    VarChannel7Volume = 169,
    VarChannel8Volume = 170,

    VarInstrumentType = 153,

    ActionBPMChanged = 143,
    ActionPurge = 188,
    ActionPurgeInstrument = 229,
    ActionProjectRename = 102,
    ActionBrowse = 235,
    ActionSave = 250,
    ActionLoadAndSave = 179,
    ActionCancel = 180,
    ActionNewProject = 101,
    ActionRandomName = 100,
    ActionBootSelect = 251,
    ActionEdit = 252,
    ActionExport = 145,
    ActionImport = 146,
    ActionOK = 147,
    InstrumentName = 148,
    ActionRenderMixdown = 149,
    ActionRenderStems = 150,
    ActionShowTheme = 159,
    ActionThemeName = 172,
    SampleInstrumentSlices = 171,
    SampleInstrumentMaxSlices = 249,
    VarBacklightLevel = 174,
    ActionShowSampleEditor = 175,
    ActionShowSampleSlices = 184,
    VarSampleEditStart = 177,
    VarSampleEditEnd = 178,
    VarSampleEditOperation = 181,
    VarSampleEditMarker = 257,
    ActionSampleTrim = 258,
    ActionSampleNormalize = 259,
    SampleInstrumentSlicePoints = 260, // hook variable for the slice points, not persisted
    VarColorComponent = 261,           // scratch variable of the theme editor, not persisted

    // Rompler: the hook variable for the sample slots (not persisted, the instrument saves them as "slots") and the
    // scratch variables and actions of its sample editing view
    RomplerInstrumentSlots = 270,
    ActionShowRomplerEdit = 271,
    ActionRomplerLoad = 272,
    ActionRomplerClear = 273,
    ActionRomplerPreset = 274,
    VarRomplerSlot = 275,
    VarRomplerNoteLow = 276,
    VarRomplerNoteHigh = 277,
    VarRomplerVolume = 278,
    VarRomplerPreset = 279,
    RomplerInstrumentTranspose = 280,
    VarImportResampler = 185,
    VarConfigCommandPicker = 190,

    ActionAutoSlice = 186,
    ActionSlicingRevert = 187,
    ActionSlicingSave = 189,

    ChiptuneInstrumentWaveform = 200,
    ChiptuneInstrumentAttack = 201,
    ChiptuneInstrumentDecay = 202,
    ChiptuneInstrumentLength = 204,
    ChiptuneInstrumentBurst = 205,
    ChiptuneInstrumentVibrato = 206,
    ChiptuneInstrumentVibratoDelay = 207,
    ChiptuneInstrumentTranspose = 208,
    ChiptuneInstrumentSweepTime = 210,
    ChiptuneInstrumentSweepAmount = 211,
    ChiptuneInstrumentArpSpeed = 212,

    LSDJKitInstrumentKit1 = 193,
    LSDJKitInstrumentKit2 = 194,
    LSDJKitInstrumentBitDepth = 199,
    LSDJKitInstrumentOffset1 = 121,
    LSDJKitInstrumentAttack = 231,
    LSDJKitInstrumentLength1 = 122,
    LSDJKitInstrumentLoop1 = 141,
    LSDJKitInstrumentSpeed = 203,
    LSDJKitInstrumentClip = 209,
    LSDJKitInstrumentLength2 = 232,
    LSDJKitInstrumentOffset2 = 233,
    LSDJKitInstrumentLoop2 = 234,

    DrumInstrumentParamsVoice0 = 214,
    DrumInstrumentParamsVoice1 = 215,
    DrumInstrumentParamsVoice2 = 216,
    DrumInstrumentParamsVoice3 = 217,
    DrumInstrumentParamsVoice4 = 218,
    DrumInstrumentParamsVoice5 = 219,
    DrumInstrumentParamsVoice6 = 220,
    DrumInstrumentParamsVoice7 = 221,
    DrumInstrumentParamsVoice8 = 222,
    DrumInstrumentParamsVoice9 = 223,
    DrumInstrumentParamsVoice10 = 224,
    DrumInstrumentParamsVoice11 = 225,
    DrumInstrumentParamsCharacter = 226,

    ActionMassStorage = 253,
    VarOutputVolume = 74,
    ActionModulation = 213,
    ActionDelete = 182,

    VarKeyDelay = 139,
    VarKeyRepeat = 176,
    VarMetronomeEnabled = 248,

    StackInstrumentSpread = 97,
    StackInstrumentWave = 183,
    StackInstrumentTranspose = 192,
    StackInstrumentAttack = 195,
    StackInstrumentDecay = 196,
    StackInstrumentSustain = 197,
    StackInstrumentRelease = 198,
    StackInstrumentBrightness = 227,
    StackInstrumentGlide = 228,
    StackInstrumentChord = 230,

    VarPhraseLength = 254,
    VarPhraseDivision = 255,
    VarDelayTime = 237,
    VarDelayFeedback = 238,
    VarDelayWet = 239,

    VarMasterEqOn = 244,
    VarMasterEqLow = 245,
    VarMasterEqMid = 246,
    VarMasterEqHigh = 247,
    VarMasterCompOn = 127,
    VarMasterCompThreshold = 128,
    VarMasterCompRatio = 129,
    VarMasterCompRelease = 130,
    ActionMasterOut = 131,

    // 250-253 free 4

    Default = 256, // "    "
  };

  uint16_t raw() {
    return static_cast<uint16_t>(*this);
  }

  uint8_t raw8() {
    // this is not lossless and must be used with caution
    return static_cast<uint8_t>(*this);
  }

#define ETL_ENUM_TYPE_16(value, name)                                                                                  \
  static_assert(sizeof(name) <= 17, "ETL_ENUM_TYPE string \"" name "\" exceeds 16 characters");                        \
  ETL_ENUM_TYPE(value, name)

  ETL_DECLARE_ENUM_TYPE(Token, uint16_t)

  // Not all enums need reflection. Only cases where we need reflection is the
  // Token codes that need to be converted to text in order to display on
  // screen
  ETL_ENUM_TYPE_16(InstrumentCommandArpeggiator, "Arp")
  ETL_ENUM_TYPE_16(InstrumentCommandCrush, "Csh")
  ETL_ENUM_TYPE_16(InstrumentCommandKill, "Kil")
  ETL_ENUM_TYPE_16(InstrumentCommandLoopOffset, "LOf")
  ETL_ENUM_TYPE_16(InstrumentCommandVelocity, "Vel")
  ETL_ENUM_TYPE_16(InstrumentCommandVolume, "Vol")
  ETL_ENUM_TYPE_16(InstrumentCommandPitchSlide, "PSl")
  ETL_ENUM_TYPE_16(InstrumentCommandHop, "Hop")
  ETL_ENUM_TYPE_16(InstrumentCommandLegato, "Leg")
  ETL_ENUM_TYPE_16(InstrumentCommandRetrigger, "Rtg")
  ETL_ENUM_TYPE_16(InstrumentCommandTempo, "Tpo")
  ETL_ENUM_TYPE_16(InstrumentCommandMidiCC, "MCC")
  ETL_ENUM_TYPE_16(InstrumentCommandMidiPC, "MPC")
  ETL_ENUM_TYPE_16(InstrumentCommandPlayOfset, "POf")
  ETL_ENUM_TYPE_16(InstrumentCommandLowPassFilter, "Flt")
  ETL_ENUM_TYPE_16(InstrumentCommandTable, "Tbl")
  ETL_ENUM_TYPE_16(InstrumentCommandFilterCut, "FCt")
  ETL_ENUM_TYPE_16(InstrumentCommandFilterResonance, "FRs")
  ETL_ENUM_TYPE_16(InstrumentCommandPan, "Pan")
  ETL_ENUM_TYPE_16(InstrumentCommandGateOff, "GOf")
  ETL_ENUM_TYPE_16(InstrumentCommandGroove, "Grv")
  ETL_ENUM_TYPE_16(InstrumentCommandSetInstrumentParameter, "SIP")
  ETL_ENUM_TYPE_16(InstrumentCommandStop, "Stp")
  ETL_ENUM_TYPE_16(InstrumentCommandNone, "---")
  ETL_ENUM_TYPE_16(InstrumentCommandPitchFineTune, "PFt")
  ETL_ENUM_TYPE_16(InstrumentCommandDelay, "Dly")
  ETL_ENUM_TYPE_16(InstrumentCommandMaybe, "May")
  ETL_ENUM_TYPE_16(InstrumentCommandInstrumentRetrigger, "IRt")
  ETL_ENUM_TYPE_16(InstrumentCommandChordUp, "ChU")
  ETL_ENUM_TYPE_16(InstrumentCommandChordDown, "ChD")
  ETL_ENUM_TYPE_16(InstrumentCommandChordBidirectional, "ChB")
  ETL_ENUM_TYPE_16(InstrumentCommandVibrato, "Vib")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterAdd, "Add")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterSub, "Sub")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterMul, "Mul")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterDiv, "Div")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterSet, "Set")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterCopy, "Cpy")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterIfGreater, "If>")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterIfLess, "If<")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterIfEqual, "Eql")
  ETL_ENUM_TYPE_16(InstrumentCommandRegisterIfNotEqual, "Neq")
  ETL_ENUM_TYPE_16(InstrumentCommandTimeStretch, "Str")
  ETL_ENUM_TYPE_16(InstrumentCommandTapeSlowdown, "Tap")

  ETL_ENUM_TYPE_16(InstrumentParameterVolume, "volume")
  ETL_ENUM_TYPE_16(InstrumentParameterPan, "pan")
  ETL_ENUM_TYPE_16(InstrumentParameterTable, "table")
  ETL_ENUM_TYPE_16(InstrumentParameterTableAutomation, "automate")
  ETL_ENUM_TYPE_16(InstrumentParameterOutput, "output")
  ETL_ENUM_TYPE_16(InstrumentParameterEqOn, "eq-on")
  ETL_ENUM_TYPE_16(InstrumentParameterEqLow, "eq-low")
  ETL_ENUM_TYPE_16(InstrumentParameterEqMid, "eq-mid")
  ETL_ENUM_TYPE_16(InstrumentParameterEqHigh, "eq-high")
  ETL_ENUM_TYPE_16(InstrumentParameterCompOn, "comp-on")
  ETL_ENUM_TYPE_16(InstrumentParameterCompThreshold, "comp-thresh")
  ETL_ENUM_TYPE_16(InstrumentParameterCompRatio, "comp-ratio")
  ETL_ENUM_TYPE_16(InstrumentParameterCompRelease, "comp-release")

  ETL_ENUM_TYPE_16(VarKeyDelay, "key-delay")
  ETL_ENUM_TYPE_16(VarKeyRepeat, "key-repeat")
  ETL_ENUM_TYPE_16(VarLineOut, "line-out")
  ETL_ENUM_TYPE_16(VarAudioOut, "audio-out")
  ETL_ENUM_TYPE_16(VarMidiDevice, "midi-device")
  ETL_ENUM_TYPE_16(VarMidiSync, "midi-sync")
  ETL_ENUM_TYPE_16(VarMidiInPort, "midi-in-port")
  ETL_ENUM_TYPE_16(VarMidiOutPort, "midi-out-port")
  ETL_ENUM_TYPE_16(VarMidiClockSync, "midi-clock-sync")
  ETL_ENUM_TYPE_16(VarMirrorUI, "mirror-ui")
  ETL_ENUM_TYPE_16(VarTextCase, "text-case")
  ETL_ENUM_TYPE_16(VarThemeName, "theme-name")
  ETL_ENUM_TYPE_16(VarScaleRoot, "scale-root")
  ETL_ENUM_TYPE_16(VarPhraseLength, "phrase-length")
  ETL_ENUM_TYPE_16(VarPhraseDivision, "phrase-division")
  ETL_ENUM_TYPE_16(VarDelayTime, "delay-time")
  ETL_ENUM_TYPE_16(VarDelayFeedback, "delay-feedback")
  ETL_ENUM_TYPE_16(VarDelayWet, "delay-wet")
  ETL_ENUM_TYPE_16(VarMetronomeEnabled, "metronome")
  ETL_ENUM_TYPE_16(VarMasterEqOn, "master-eq-on")
  ETL_ENUM_TYPE_16(VarMasterEqLow, "master-eq-low")
  ETL_ENUM_TYPE_16(VarMasterEqMid, "master-eq-mid")
  ETL_ENUM_TYPE_16(VarMasterEqHigh, "master-eq-high")
  ETL_ENUM_TYPE_16(VarMasterCompOn, "mcomp-on")
  ETL_ENUM_TYPE_16(VarMasterCompThreshold, "mcomp-thresh")
  ETL_ENUM_TYPE_16(VarMasterCompRatio, "mcomp-ratio")
  ETL_ENUM_TYPE_16(VarMasterCompRelease, "mcomp-release")
  ETL_ENUM_TYPE_16(SampleInstrumentSample, "Sample")
  ETL_ENUM_TYPE_16(SampleInstrumentInterpolation, "Interpolation")
  ETL_ENUM_TYPE_16(SampleInstrumentRootNote, "RootNote")
  ETL_ENUM_TYPE_16(SampleInstrumentFineTune, "Finetune")
  ETL_ENUM_TYPE_16(SampleInstrumentFilterCutOff, "filter-cutoff")
  ETL_ENUM_TYPE_16(SampleInstrumentFilterResonance, "filter-resonance")
  ETL_ENUM_TYPE_16(SampleInstrumentFilterType, "filter-type")
  ETL_ENUM_TYPE_16(SampleInstrumentFilterMode, "filter-mode")
  ETL_ENUM_TYPE_16(SampleInstrumentStart, "start")
  ETL_ENUM_TYPE_16(SampleInstrumentLoopMode, "loop-mode")
  ETL_ENUM_TYPE_16(SampleInstrumentLoopStart, "loop-start")
  ETL_ENUM_TYPE_16(SampleInstrumentEnd, "end")
  ETL_ENUM_TYPE_16(SampleInstrumentGMInstrument, "gm-instrument")
  ETL_ENUM_TYPE_16(SampleInstrumentSlicePoints, "slice-points")
  ETL_ENUM_TYPE_16(SampleInstrumentAttack, "attack")
  ETL_ENUM_TYPE_16(SampleInstrumentDecay, "decay")
  ETL_ENUM_TYPE_16(SampleInstrumentSustain, "sustain")
  ETL_ENUM_TYPE_16(SampleInstrumentRelease, "release")
  ETL_ENUM_TYPE_16(RomplerInstrumentSlots, "rompler-slots")
  ETL_ENUM_TYPE_16(VarRomplerSlot, "slot")
  ETL_ENUM_TYPE_16(VarRomplerNoteLow, "note-low")
  ETL_ENUM_TYPE_16(VarRomplerNoteHigh, "note-high")
  ETL_ENUM_TYPE_16(VarRomplerVolume, "slot-volume")
  ETL_ENUM_TYPE_16(VarRomplerPreset, "gm-preset")
  ETL_ENUM_TYPE_16(RomplerInstrumentTranspose, "transpose")

  ETL_ENUM_TYPE_16(MidiInstrumentChannel, "channel")

  ETL_ENUM_TYPE_16(InstrumentName, "name")

  ETL_ENUM_TYPE_16(MidiInstrumentName, "midi-name")
  ETL_ENUM_TYPE_16(MidiInstrumentNoteLength, "note-length")
  ETL_ENUM_TYPE_16(MidiInstrumentProgram, "program")

  ETL_ENUM_TYPE_16(StackInstrumentSpread, "spread")
  ETL_ENUM_TYPE_16(StackInstrumentWave, "wave")
  ETL_ENUM_TYPE_16(StackInstrumentTranspose, "transpose")
  ETL_ENUM_TYPE_16(StackInstrumentAttack, "attack")
  ETL_ENUM_TYPE_16(StackInstrumentDecay, "decay")
  ETL_ENUM_TYPE_16(StackInstrumentSustain, "sustain")
  ETL_ENUM_TYPE_16(StackInstrumentRelease, "release")
  ETL_ENUM_TYPE_16(StackInstrumentBrightness, "brightness")
  ETL_ENUM_TYPE_16(StackInstrumentGlide, "glide")
  ETL_ENUM_TYPE_16(StackInstrumentChord, "chord")

  ETL_ENUM_TYPE_16(VarColor_0, "color0")
  ETL_ENUM_TYPE_16(VarColor_1, "color1")
  ETL_ENUM_TYPE_16(VarColor_2, "color2")
  ETL_ENUM_TYPE_16(VarColor_3, "color3")
  ETL_ENUM_TYPE_16(VarColor_4, "color4")
  ETL_ENUM_TYPE_16(VarColor_5, "color5")
  ETL_ENUM_TYPE_16(VarColor_6, "color6")
  ETL_ENUM_TYPE_16(VarColor_7, "color7")
  ETL_ENUM_TYPE_16(VarColor_8, "color8")
  ETL_ENUM_TYPE_16(VarColor_9, "color9")
  ETL_ENUM_TYPE_16(VarColor_A, "color10")
  ETL_ENUM_TYPE_16(VarColor_B, "color11")
  ETL_ENUM_TYPE_16(VarColor_C, "color12")
  ETL_ENUM_TYPE_16(VarColor_D, "color13")
  ETL_ENUM_TYPE_16(VarColor_E, "color14")
  ETL_ENUM_TYPE_16(VarColor_F, "color15")

  ETL_ENUM_TYPE_16(VarTempo, "tempo")
  ETL_ENUM_TYPE_16(VarMasterVolume, "master-volume")
  ETL_ENUM_TYPE_16(VarPreviewVolume, "preview-volume")
  ETL_ENUM_TYPE_16(VarWrap, "wrap")
  ETL_ENUM_TYPE_16(VarTranspose, "transpose")
  ETL_ENUM_TYPE_16(VarScale, "scale")
  ETL_ENUM_TYPE_16(VarProjectName, "project-name")
  ETL_ENUM_TYPE_16(VarInstrumentType, "instrument-type")
  ETL_ENUM_TYPE_16(VarChannel1Volume, "channel1vol")
  ETL_ENUM_TYPE_16(VarChannel2Volume, "channel2vol")
  ETL_ENUM_TYPE_16(VarChannel3Volume, "channel3vol")
  ETL_ENUM_TYPE_16(VarChannel4Volume, "channel4vol")
  ETL_ENUM_TYPE_16(VarChannel5Volume, "channel5vol")
  ETL_ENUM_TYPE_16(VarChannel6Volume, "channel6vol")
  ETL_ENUM_TYPE_16(VarChannel7Volume, "channel7vol")
  ETL_ENUM_TYPE_16(VarChannel8Volume, "channel8vol")

  ETL_ENUM_TYPE_16(ActionEdit, "Edit")
  ETL_ENUM_TYPE_16(ActionExport, "Export")
  ETL_ENUM_TYPE_16(ActionImport, "Import")
  ETL_ENUM_TYPE_16(ActionThemeName, "theme-name")
  ETL_ENUM_TYPE_16(VarBacklightLevel, "backlight-level")
  ETL_ENUM_TYPE_16(VarOutputVolume, "output-volume")
  ETL_ENUM_TYPE_16(VarImportResampler, "import-resampler")
  ETL_ENUM_TYPE_16(VarConfigCommandPicker, "command-picker")

  // Chiptune Instrument Variables
  ETL_ENUM_TYPE_16(ChiptuneInstrumentWaveform, "waveform")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentAttack, "attack")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentDecay, "decay")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentLength, "length")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentBurst, "burst")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentVibrato, "vibrato")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentVibratoDelay, "vibrato-delay")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentTranspose, "transpose")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentSweepTime, "sweep-time")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentSweepAmount, "sweep-amount")
  ETL_ENUM_TYPE_16(ChiptuneInstrumentArpSpeed, "arp-speed")

  // LSDJ Kit Instrument Variables
  ETL_ENUM_TYPE_16(LSDJKitInstrumentKit1, "kit1")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentKit2, "kit2")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentBitDepth, "bit-depth")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentClip, "clip")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentAttack, "attack")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentLength1, "length1")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentLoop1, "loop1")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentOffset1, "offset1")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentLength2, "length2")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentLoop2, "loop2")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentOffset2, "offset2")
  ETL_ENUM_TYPE_16(LSDJKitInstrumentSpeed, "speed")

  // Drum Instrument Variables
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice0, "drum-voice0")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice1, "drum-voice1")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice2, "drum-voice2")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice3, "drum-voice3")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice4, "drum-voice4")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice5, "drum-voice5")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice6, "drum-voice6")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice7, "drum-voice7")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice8, "drum-voice8")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice9, "drum-voice9")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice10, "drum-voice10")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsVoice11, "drum-voice11")
  ETL_ENUM_TYPE_16(DrumInstrumentParamsCharacter, "drum-character")

  ETL_ENUM_TYPE_16(Default, "default")
  ETL_END_ENUM_TYPE
};

typedef uint32_t stereosample;

#endif
