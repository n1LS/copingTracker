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

#ifndef _I_INSTRUMENT_H_
#define _I_INSTRUMENT_H_

#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Persistency/Persistent.h"
#include "Application/Player/TablePlayback.h"
#include "Application/Utils/fixed.h"
#include "Compressor.h"
#include "Equalizer.h"
#include "Externals/etl/include/etl/string.h"
#include "Filters.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "Foundation/Observable.h"
#include "Foundation/Variables/VariableContainer.h"
#include "Panning.h"

#include "ChiptuneInstrument/ChiptuneEngine.h"
#include "DrumInstrument/DrumEngine.h"
#include "LSDJKitInstrument/LSDJKitEngine.h"
#include "MidiInstrumentTypes.h"
#include "NoneInstrumentTypes.h"
#include "SampledEngine.h"
#include "StackInstrument/StackEngine.h"

#include "System/Console/Trace.h"
#include "config/AudioConstants.h"

typedef union alignas(4) Voice {
  none_voice_t none;
  chiptune_voice_t chiptune;
  drum_voice_t drum;
  sampled_voice_t sampled;
  midi_voice_t midi;
  stack_voice_t stack;
  lsdjkit_voice_t lsdj_kit;
} Voice;

// it's fine to reorder the the instruments, as long as the type names below are reordered accordingly
enum InstrumentType : uint8_t {
  IT_NONE = 0,
  IT_ROMPLER,
  IT_CHIPTUNE,
  IT_SLICER,
  IT_STACK,
  IT_DRUM,
  IT_LSDJKIT,
  IT_MIDI,
  IT_LAST
};

// Where an instrument sends its output to, in addition to its channel bus.
// Effects are single instance and shared by all instruments sending to them.
enum OutputEffect { OE_NONE = 0, OE_DELAY, OE_LAST };

static const char *const OutputEffectNames[OE_LAST] = {"--", "Delay"};

// non-linear volume (4-bit) mapping to volume scaler
static const uint8_t volumeLUT[16] = {0, 1, 4, 9, 16, 27, 41, 58, 79, 103, 130, 160, 193, 228, 245, 255};

typedef struct InstrumentTypeName {
  const char *full;
  const char *compact;
  const char *graphical;
  const char *persistence;
} InstrumentTypeName;

// in the order of InstrumentType: the tables are indexed by it
static const InstrumentTypeName InstrumentTypeNames[IT_LAST] = {
    {.full = "-", .compact = "----", .graphical = gchar_instrument_name_none, .persistence = "none"},
    {.full = "Rompler", .compact = "Romp", .graphical = gchar_instrument_name_rmpl, .persistence = "rompler"},
    {.full = "Chiptune", .compact = "Chip", .graphical = gchar_instrument_name_chip, .persistence = "chiptune"},
    {.full = "Slicer", .compact = "Slcr", .graphical = gchar_instrument_name_slcr, .persistence = "slicer"},
    {.full = "Stack", .compact = "Stck", .graphical = gchar_instrument_name_stck, .persistence = "stack"},
    {.full = "Drum", .compact = "Drum", .graphical = gchar_instrument_name_drum, .persistence = "drum"},
    {.full = char_lsdj_s "Kit",
     .compact = char_lsdj_s "Kt",
     .graphical = gchar_instrument_name_lsdj,
     .persistence = "lsdj-kit"},
    {.full = "MIDI", .compact = "MIDI", .graphical = gchar_instrument_name_midi, .persistence = "midi"},
};

static const char *const LongInstrumentNames[IT_LAST] = {
    InstrumentTypeNames[IT_NONE].full,    InstrumentTypeNames[IT_ROMPLER].full, InstrumentTypeNames[IT_CHIPTUNE].full,
    InstrumentTypeNames[IT_SLICER].full,  InstrumentTypeNames[IT_STACK].full,   InstrumentTypeNames[IT_DRUM].full,
    InstrumentTypeNames[IT_LSDJKIT].full, InstrumentTypeNames[IT_MIDI].full,
};

static const char *const GraphicInstrumentNames[IT_LAST] = {
    InstrumentTypeNames[IT_NONE].graphical,     InstrumentTypeNames[IT_ROMPLER].graphical,
    InstrumentTypeNames[IT_CHIPTUNE].graphical, InstrumentTypeNames[IT_SLICER].graphical,
    InstrumentTypeNames[IT_STACK].graphical,    InstrumentTypeNames[IT_DRUM].graphical,
    InstrumentTypeNames[IT_LSDJKIT].graphical,  InstrumentTypeNames[IT_MIDI].graphical,
};

static const char *const CompactInstrumentNames[IT_LAST] = {
    InstrumentTypeNames[IT_NONE].compact,     InstrumentTypeNames[IT_ROMPLER].compact,
    InstrumentTypeNames[IT_CHIPTUNE].compact, InstrumentTypeNames[IT_SLICER].compact,
    InstrumentTypeNames[IT_STACK].compact,    InstrumentTypeNames[IT_DRUM].compact,
    InstrumentTypeNames[IT_LSDJKIT].compact,  InstrumentTypeNames[IT_MIDI].compact,
};

// the instrument types that play samples (SampledInstrument): the Slicer (one sample with slices) and the Rompler
// (up to 8 samples over the keyboard or a GM preset)
static inline bool IsSampleBasedType(InstrumentType type) {
  return type == IT_SLICER || type == IT_ROMPLER;
}

// The filter, equalizer and compressor settings of an instrument. Plain bytes instead
// of Variables: every instrument slot would otherwise carry 12 more Variables
// plus their list entries. The modulation view edits them through temporary
// Variables, persistence goes through Get/SetEffectParameter.
// The low pass filter runs before the equalizer and compressor. Mode is a FilterMode.
typedef struct filter_params_t {
  uint8_t cutoff = 0xFF;
  uint8_t resonance = 0x00;
  uint8_t mix = 0x00;
  uint8_t mode = FM_OFF;
} filter_params_t;

typedef struct eq_params_t {
  uint8_t on = false;
  uint8_t low = EQ_UNITY_GAIN;
  uint8_t mid = EQ_UNITY_GAIN;
  uint8_t high = EQ_UNITY_GAIN;
} eq_params_t;

typedef struct comp_params_t {
  uint8_t on = false;
  uint8_t threshold = COMP_DEFAULT_THRESHOLD;
  uint8_t ratio = COMP_DEFAULT_RATIO;
  uint8_t release = COMP_DEFAULT_RELEASE;
} comp_params_t;

class I_Instrument : public VariableContainer, public Observable, public Persistent {
protected:
  etl::string<MAX_INSTRUMENT_NAME_LENGTH> name_;

public:
  I_Instrument(etl::ivector<Variable *> *list, const char *nodeName = JSON_NODE_INSTRUMENT,
               bool registerWithPersistence = false)
      : VariableContainer(list), Persistent(nodeName, registerWithPersistence),
        volume_(Token::InstrumentParameterVolume, 0xff), pan_(Token::InstrumentParameterPan, 0x80),
        table_(Token::InstrumentParameterTable, VAR_OFF),
        tableAutomation_(Token::InstrumentParameterTableAutomation, false),
        outputEffect_(Token::InstrumentParameterOutput, OutputEffectNames, OE_LAST, OE_NONE) {};
  virtual ~I_Instrument();

  // Initialisation routine

  virtual bool Init() = 0;

  // The voices are a union shared by all instrument types, so a channel's
  // voice holds stale data from whatever instrument used it last. The player
  // calls AcquireVoice() before Start() so the voice gets re-initialised
  // whenever the channel changes owner.
  void AcquireVoice(int channel) {
    if (voiceOwner_[channel] != this) {
      InitVoice(channel);
      filters_[channel].reset();
      ResetChannelFilter(channel);
      equalizers_[channel].reset();
      compressors_[channel].reset();
      voiceOwner_[channel] = this;
    }
  }

  // Forget voice ownership, must be called before an instrument is destroyed
  // so a new instrument at the same address does not inherit its voices
  static void ReleaseVoices(I_Instrument *instrument);
  static void ReleaseAllVoices();

  // Puts the channel's voice into a clean state, called by AcquireVoice()
  virtual void InitVoice(int channel) = 0;

  // Start & stop the instument
  virtual bool Start(int channel, unsigned char note, uint8_t volume, bool retrigger = true) = 0;
  virtual void Stop(int channel) = 0;

  // Engine playback  start callback

  virtual void OnStart() = 0;

  // size refers to the number of samples
  // should always fill interleaved stereo / 16bit
  // return value is true if any audio was rendered
  virtual bool Render(int channel, fixed *buffer, int size, bool updateTick) = 0;

  virtual bool IsInitialized() = 0;

  virtual bool AffectNote(uint8_t *note, int sign, bool small) {
    return false;
  }
  virtual void SetStepVolume(int channel, uint8_t volume) = 0;

  virtual bool IsEmpty() = 0;

  virtual bool IsTransposable() {
    return true;
  }

  // highest note that can be entered for this instrument in the phrase editor
  virtual uint8_t GetHighestNote() {
    return HIGHEST_NOTE;
  }

  // Folds the instrument's own volume together with the per step volume from
  // the phrase into the single value the engines use as their gain. Engines
  // must not read volume_ themselves: doing this once here keeps the
  // multiply out of the per sample path, since every engine already caches a
  // precomputed level that is only refreshed at 100 Hz.
  //
  // The channel's volume set by a SetInstrumentParameter command replaces the
  // instrument's own volume until the next note. The step volume is
  // remembered per channel so such a command can refold it into a playing voice.
  uint8_t EffectiveVolume(int channel, uint8_t stepVolume) {
    channel_params_t &params = channelParams_[channel];
    params.stepVolume = stepVolume;
    // 256 (not 255) so an unset step volume is exact unity
    uint32_t step = (stepVolume == NO_VOLUME) ? 256 : volumeLUT[stepVolume];
    uint32_t volume = (params.volume >= 0) ? params.volume : (uint32_t)volume_.GetInt();
    return (uint8_t)((volume * step) >> 8);
  }

  // The instrument's pan position, clamped to the panlaw table's index range.
  uint8_t EffectivePan() {
    return std::min(0xff, std::max(pan_.GetInt(), 0x00));
  }

  // The first parameters of the SetInstrumentParameter command are the same
  // for all instrument types, the ones of a type start after them.
  enum BaseParameter : uint8_t { BP_VOLUME = 0, BP_PAN, BP_TABLE, BP_AUTOMATE, BP_COUNT };

  // Handles a SetInstrumentParameter command for the parameters all instruments share. Returns false when the index
  // belongs to the instrument type, which then has to handle it itself.
  bool SetBaseParameter(int channel, uint8_t index, uint8_t value);

  // A new note on the channel forgets what SetInstrumentParameter changed, to be called before Start()
  void BeginNote(int channel) {
    channelParams_[channel].volume = -1;
    channelParams_[channel].pan = -1;
    channelParams_[channel].automate = -1;
  }

  // Starts the table of the channel (anything that is not a table number stops it), as an automation table when
  // automated is true
  void StartChannelTable(int channel, int table, bool automated);

  // Moves the channel's playing voice to this pan position (0..255, 0x80 is the centre), instrument types without
  // panning ignore it
  virtual void ApplyPan(int channel, uint8_t pan) {
  }

  OutputEffect GetOutputEffect() {
    int effect = outputEffect_.GetInt();
    return (effect > OE_NONE && effect < OE_LAST) ? (OutputEffect)effect : OE_NONE;
  }

  filter_params_t &FilterParams() {
    return filter_;
  }
  eq_params_t &EqParams() {
    return eq_;
  }
  comp_params_t &CompParams() {
    return comp_;
  }

  // The tokens the filter, equalizer and compressor parameters are saved under
  static constexpr Token EffectParameterTokens[12] = {
      Token::SampleInstrumentFilterCutOff, Token::SampleInstrumentFilterResonance,
      Token::SampleInstrumentFilterType,   Token::SampleInstrumentFilterMode,
      Token::InstrumentParameterEqOn,      Token::InstrumentParameterEqLow,
      Token::InstrumentParameterEqMid,     Token::InstrumentParameterEqHigh,
      Token::InstrumentParameterCompOn,    Token::InstrumentParameterCompThreshold,
      Token::InstrumentParameterCompRatio, Token::InstrumentParameterCompRelease};

  // The byte behind one of the EffectParameterTokens, nullptr for any other
  uint8_t *EffectParameter(Token token);

  // The byte behind the effect parameter of this persistence name, nullptr if there is none
  uint8_t *EffectParameterByName(const char *name, bool &isSwitch);

  void ResetEffects();
  bool EffectsModified();
  void CopyEffectsFrom(I_Instrument &other);

  // Computes the channel's filter coefficients, per buffer or k-rate tick and never per sample. Cutoff and
  // resonance are 0..1, the mix and mode come from the instrument's filter parameters.
  void UpdateFilter(int channel, fixed cutoff, fixed resonance);
  // Same with the instrument's own cutoff and resonance, for engines without modulation
  void UpdateFilter(int channel);

  // The filter commands (FCt, FRs, Flt) set the channel's cutoff and resonance at once, no slide. The values replace
  // the instrument's own until ResetChannelFilter(), the filter follows immediately.
  void SetFilterCutoff(int channel, uint8_t cutoff);
  void SetFilterResonance(int channel, uint8_t resonance);
  void SetFilterCutoffResonance(int channel, uint8_t cutoff, uint8_t resonance);
  void ResetChannelFilter(int channel) {
    channelFilter_[channel].cutoff = -1;
    channelFilter_[channel].resonance = -1;
  }
  // Same as UpdateFilter(channel) with what the filter commands set for the channel
  void UpdateChannelFilter(int channel);

  // One sample of the instrument's filter, engines call it where they want it in their chain. Does nothing when the
  // filter lets everything pass. Mono runs the left channel only and copies it to the right.
  inline void Filter(int channel, fixed *left, fixed *right, bool isMono) {
    filter_t &flt = filters_[channel];
    if (!flt.active) {
      return;
    }
    *left = filter_step(flt, 0, *left);
    if (isMono) {
      *right = *left;
      return;
    }
    *right = filter_step(flt, 1, *right);
  }

  // Runs the instrument's equalizer over a rendered buffer (interleaved
  // stereo, size is the number of sample pairs). Does nothing when the
  // equalizer is off, any instrument type gets it for free.
  void ProcessEqualizer(int channel, fixed *buffer, int size);

  // Same for the compressor, to be called after the equalizer
  void ProcessCompressor(int channel, fixed *buffer, int size);

  virtual void noteDisplay(uint8_t note, char (&out)[4]);
  virtual void noteDisplayCondensed(uint8_t note, char (&line1)[3], char (&line2)[3]);
  virtual void focusedNoteDisplay(uint8_t note, char (&line)[12]);

  virtual InstrumentType GetType() = 0;

  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDefaultName() {
    return etl::string<MAX_INSTRUMENT_NAME_LENGTH>(InstrumentTypeNames[GetType()].full);
  };

  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetUserSetName() {
    return name_;
  };

  // Set the instrument name
  virtual void SetName(const char *name) {
    name_ = name;
    SetChanged();
    NotifyObservers();
  };

  // Set the instrument name from a Variable
  virtual void SetNameFromVariable(Variable *nameVar) {
    if (nameVar) {
      name_ = nameVar->GetString();
      SetChanged();
      NotifyObservers();
    }
  };

  // return the name to display in the UI
  // will be the user set name if available other the default name is returned
  virtual etl::string<MAX_INSTRUMENT_NAME_LENGTH> GetDisplayName() {
    auto name = GetUserSetName();
    if (!name.empty()) {
      return name;
    }
    return GetDefaultName();
  }

  virtual void ProcessCommand(int channel, Token token, uint16_t value) = 0;

  // True if the instrument handles the command itself in ProcessCommand.
  // Commands handled by the player or table playback return false (see docs/COMMANDS.md).
  virtual bool SupportsCommand(Token token) = 0;

  // Retrigger for the engines without a retrigger of their own: restarts the note of the channel every
  // (value & 0xFF) ticks, 0 turns it off. Start of a new note and Stop clear it.
  void ArmNoteRetrigger(int channel, uint16_t value);
  // called once per tick from Render (updateTick): restarts the note when it is due
  void TickNoteRetrigger(int channel);
  // remembers the note a Start plays, a new note clears the retrigger
  void RememberNote(int channel, unsigned char note, uint8_t volume);
  void ClearNoteRetrigger(int channel);

  virtual void Purge();

  virtual int GetTable() = 0;
  virtual bool GetTableAutomation() = 0;

  // Instruments that can keep the position of an automation table themselves (shared by all channels) say so here.
  // For the others the table playback of the channel keeps its own position.
  virtual bool HasTableState() {
    return false;
  }
  virtual void GetTableState(TableSaveState &state) = 0;
  virtual void SetTableState(TableSaveState &state) = 0;
  virtual etl::ivector<Variable *> *Variables() = 0;

  // Persistent implementation
  virtual void SaveContent(JsonWriter &writer) override;
  virtual void RestoreContent(JsonReader &reader) override;
  // reads the value of the member the reader is at (type, version, name, variables, effects), false when the key is
  // not one of an instrument: the value is not consumed then. Instrument types with more content extend it.
  virtual bool RestoreKey(JsonReader &reader);
  // after the members of the instrument have been read, RestoreContent does it itself
  virtual void RestoreFinished();

  // Written as "format" right after the type when above 0: tells a newer layout of an instrument type apart from an
  // older one that was saved under the same type name (the instrument bank reads it before it creates the instrument)
  virtual int PersistenceFormat() {
    return 0;
  }

protected:
  // A member of "variables" that is none of the instrument's variables (e.g. one an older version had), false skips
  // it. Has to consume the value when it returns true.
  virtual bool RestoreUnknownVariable(JsonReader &reader) {
    return false;
  }

  // Adds the variables owned by this base class to the instrument's variable
  // list. Must be called from the derived class constructor *body*: the list
  // lives in the derived class, so it isn't constructed yet while this base
  // class is being constructed.
  void InsertBaseVariables() {
    auto list = Variables();
    // a list without room silently drops the last variables, FindVariable() then returns nullptr for them
    if (list->available() < 5) {
      Trace::Error("Instrument variable list has no room for the base variables");
    }
    list->push_back(&volume_);
    list->push_back(&pan_);
    list->push_back(&table_);
    list->push_back(&tableAutomation_);
    list->push_back(&outputEffect_);
  }

  Variable volume_;
  Variable pan_;
  Variable table_;
  Variable tableAutomation_;
  Variable outputEffect_;
  filter_params_t filter_;
  eq_params_t eq_;
  comp_params_t comp_;

  // What the commands of a channel changed for the note playing there, -1 is not changed
  typedef struct channel_params_t {
    int16_t volume = -1;
    int16_t pan = -1;
    int8_t automate = -1;
    uint8_t stepVolume = NO_VOLUME;
  } channel_params_t;
  static channel_params_t channelParams_[SONG_CHANNEL_COUNT];

  // What the filter commands set for the note of a channel, -1 is the instrument's own value
  typedef struct channel_filter_t {
    int16_t cutoff = -1;
    int16_t resonance = -1;
  } channel_filter_t;
  static channel_filter_t channelFilter_[SONG_CHANNEL_COUNT];

  static Voice voices_[SONG_CHANNEL_COUNT];
  static I_Instrument *voiceOwner_[SONG_CHANNEL_COUNT];
  // filter state per channel, kept out of the voice union since it is shared by all instrument types
  static filter_t filters_[SONG_CHANNEL_COUNT];
  static equalizer_t equalizers_[SONG_CHANNEL_COUNT];
  static compressor_t compressors_[SONG_CHANNEL_COUNT];
  // retrigger state per channel, kept out of the voice union like the filter state
  typedef struct note_retrigger_t {
    uint8_t note;
    uint8_t volume;
    uint8_t loop;
    uint8_t count;
    bool active;
  } note_retrigger_t;
  static note_retrigger_t retrigger_[SONG_CHANNEL_COUNT];
};
#endif
