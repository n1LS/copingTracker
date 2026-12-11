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

#ifndef _CONFIG_H_
#define _CONFIG_H_

#include "Application/Persistency/JsonReader.h"
#include "Application/Persistency/JsonWriter.h"
#include "Foundation/T_Singleton.h"
#include "Foundation/Variables/StringVariable.h"
#include "Foundation/Variables/VariableContainer.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "System/Console/Trace.h"

#define DEFAULT_PREVIEW_VOLUME 60

// Defaults of the config variables, see VariableDefaults.cpp
constexpr int DEFAULT_LINEOUT = 0x2;
// Where the audio of the device goes: the TRS output, USB (the TRS output is silent) or both. With USB the device
// is a USB audio input of the host, that is part of its USB descriptors: the value is applied at boot and a change
// needs a reboot. Not used on the host.
enum AudioOutMode { AUDIO_OUT_TRS = 0, AUDIO_OUT_USB = 1, AUDIO_OUT_TRS_USB = 2 };
constexpr int DEFAULT_AUDIOOUT = AUDIO_OUT_TRS; // 0, so it is not listed in VariableDefaults.cpp
constexpr int DEFAULT_MIDIDEVICE = 0x0;
constexpr int DEFAULT_MIDISYNC = 0x0;
constexpr int DEFAULT_REMOTEUI = 0x1;
constexpr int DEFAULT_BACKLIGHT_LEVEL = 0xFF; // Default to max brightness (255)
constexpr int DEFAULT_OUTPUT_VOLUME = 40;
constexpr int DEFAULT_IMPORT_RESAMPLER = 0; // default for picoTracker is none (as original)
constexpr int DEFAULT_USE_COMMAND_PICKER = 1;
constexpr int DEFAULT_KEY_DELAY = 500;
constexpr int DEFAULT_KEY_REPEAT = 30;
constexpr int DEFAULT_METRONOME = 0;

// the names of the midi ports are kept as long as this, the longer ones are cut
static const int MAX_MIDI_PORT_NAME_LENGTH = 17;

class Config : public T_Singleton<Config>, public VariableContainer {
public:
  Config();
  ~Config();
  int GetValue(Token token);
  void ProcessArguments(int argc, char **argv);
  bool Save();

  // Theme-related methods (replacing Theme class)
  void SaveTheme(JsonWriter &writer);
  bool LoadTheme(JsonReader &reader);
  bool ExportTheme(const char *themeName, bool overwrite);
  bool ImportTheme(const char *themeName);

private:
  etl::vector<Variable *, 36> variables_;
  // Config variables (kept as members to avoid heap allocation)
  WatchedVariable color0_;
  WatchedVariable color1_;
  WatchedVariable color2_;
  WatchedVariable color3_;
  WatchedVariable color4_;
  WatchedVariable color5_;
  WatchedVariable color6_;
  WatchedVariable color7_;
  WatchedVariable color8_;
  WatchedVariable color9_;
  WatchedVariable color10_;
  WatchedVariable color11_;
  WatchedVariable color12_;
  WatchedVariable color13_;
  WatchedVariable color14_;
  WatchedVariable color15_;

  WatchedVariable lineOut_;
  WatchedVariable audioOut_;
  WatchedVariable midiDevice_;
  WatchedVariable midiSync_;
#ifndef __PICO__
  // the midi ports of the host, the device has fixed ones
  StringVariable<MAX_MIDI_PORT_NAME_LENGTH> midiInPort_;
  StringVariable<MAX_MIDI_PORT_NAME_LENGTH> midiOutPort_;
#endif
  WatchedVariable mirrorUI_;
  WatchedVariable importResampler_;
  WatchedVariable commandInputMode_;
  WatchedVariable textCase_;
  StringVariable<MAX_VARIABLE_STRING_LENGTH> themeName_;
  WatchedVariable backlightLevel_;
  WatchedVariable outputVolume_;
  WatchedVariable keyDelay_;
  WatchedVariable keyRepeat_;
  WatchedVariable previewVolume_;
  WatchedVariable metronome_;

  void SaveContent(JsonWriter &writer);
  bool LoadContent(JsonReader &reader);
  void writeColors(JsonWriter &writer);
  void readColors(JsonReader &reader);
  Variable *findVariableByName(const char *name, bool colors);
  void useDefaultConfig();
};

#endif
