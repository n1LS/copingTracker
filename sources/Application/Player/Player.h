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

#ifndef _PLAYER_H_
#define _PLAYER_H_
#include "Application/Views/BaseClasses/ViewEvent.h"
#include "Application/Views/ViewData.h"
#include "Externals/etl/include/etl/string.h"
#include "Foundation/Observable.h"
#include "Foundation/T_Singleton.h"
#include "PlayerMixer.h"
#include "Registers.h"
#include "SyncMaster.h"
#include "System/Timer/Timer.h"
#include "config/StringLimits.h"

#define NO_LOOP -1

enum PlayerEventType { PET_START, PET_UPDATE, PET_STOP };

enum SequencerMode { SM_SONG, SM_LIVE };

enum QueueingMode { QM_NONE, QM_CHAINSTART, QM_PHRASESTART, QM_CHAINSTOP, QM_PHRASESTOP, QM_TICKSTART };

typedef uint32_t MixerStereoLevel;

class I_Instrument;

class PlayerEvent : public ViewEvent {
public:
  PlayerEvent(PlayerEventType type, unsigned int tickCount = 0);
  PlayerEventType GetType();
  unsigned int GetTickCount();

private:
  PlayerEventType type_;
  unsigned int tickCount_;
};

class Player : public I_Observer, public Observable, public T_Singleton<Player> {
private: // Singleton
  friend class etl::singleton<Player>;
  Player();

public:
  bool Init(Project *, ViewData *);
  void BindProject(Project *, ViewData *);
  void Reset();
  void Close();

  virtual void Update(Observable &o, I_ObservableData *d);

  // basic interface

  void Start(PlayMode mode, bool forceSongMode, MixerServiceMode msmMode, bool stopAtEnd = false);
  void Stop();

  void SetLoopPoints(int start, int end);

  void SetSequencerMode(SequencerMode mode);
  SequencerMode GetSequencerMode();

  void OnStartButton(PlayMode origin, unsigned int from, bool startFromLastPos, unsigned char chainPos,
                     MixerServiceMode msmMode = MSM_AUDIO, bool stopAtEnd = false);
  void OnSongStartButton(unsigned int from, unsigned int to, bool requestStop, bool forceImmediate,
                         MixerServiceMode msmMode = MSM_AUDIO, bool stopAtEnd = false);
  bool IsPlaying();

  bool IsRunning();
  bool GetStopAtEnd() {
    return stopAtEnd_;
  }

  void ProcessCommands(bool delayExpired[SONG_CHANNEL_COUNT] = nullptr);
  bool ProcessChannelCommand(int channel, Token cmd, uint16_t param);

  void StartStreaming(const char *name, int startSample = 0);
  void StartLoopingStreaming(const char *name);
  void StopStreaming();

  // Channel data

  bool IsChannelPlaying(int channel);
  void SetChannelMute(int channel, bool mute);
  bool IsChannelMuted(int channel);

  // Live queuing

  QueueingMode GetQueueingMode(int i);
  unsigned char GetQueuePosition(int i);
  unsigned char GetQueueChainPosition(int i);
  void QueueChannel(int i, QueueingMode mode, unsigned char position, unsigned char chainpos = 0);

  const char *GetLiveIndicator(int channel);
  double GetPlayTime();

  int GetChannelNote(int channel);
  uint8_t GetPlayedInstrument(int channel);
  bool GetPlayedSliceIndex(int channel, uint8_t &sliceIndex);

  // info
  int GetPlayedBufferPercentage();

  etl::array<stereosample, SONG_CHANNEL_COUNT> *GetMixerLevels();

  // master out, last avg level while playing
  stereosample GetMasterLevel();

  etl::string<STRING_AUDIO_API_MAX> GetAudioAPI();
  etl::string<STRING_AUDIO_DEVICE_MAX> GetAudioDevice();
  int GetAudioBufferSize();
  int GetAudioRequestedBufferSize();
  int GetAudioPreBufferCount();

  Project *GetProject() {
    return project_;
  }

  // Direct note playback methods for MIDI
  void PlayNote(uint16_t instrumentIndex, uint16_t channel, unsigned char note, unsigned char velocity);
  void StopNote(uint16_t instrumentIndex, uint16_t channel);

protected:
  void updateSongPos(int position, int channel, int chainPos = 0, int hop = -1);
  void updateChainPos(int position, int channel, int hop = 0);
  void updatePhrasePos(int pos, int channel);
  void playCursorPosition(int channel);
  void StepAutomationTableForRetrigger(int channel, I_Instrument *instrument);
  void RetriggerChannelInstrument(int channel, int semitoneOffset, bool stepAutomationTable);
  int getChannelHop(int channel, int pos);
  void moveToNextStep();
  void moveToNextPhrase(int channel, int hop = -1);
  void moveToNextChain(int channel, int hop);

  void triggerLiveChains();

  // The flow track (song mode only): it plays the table of the song row of the leading channel, one table step per
  // phrase of that channel. The commands flagged before run when the leader starts the phrase of the step, the ones
  // flagged after when it ends it.
  // a channel enters a song row: prevRow / wasPlaying are where it was before
  void flowOnSongPos(int channel, int row, int prevRow, bool wasPlaying);
  // a channel starts / ends the phrase at a chain position
  void flowOnPhraseStart(int channel, int chainPos);
  // returns true when the commands after the phrase hopped: the leader does not move on by itself
  bool flowOnPhraseEnd(int channel);
  // A HOP of the flow track moves every track. It is kept until the tracks have moved on in this tick and done then,
  // still before the notes of the tick play (the target's before commands may hop again, up to kFlowHopsPerTick)
  // the HOP / STP of the flow track that wait for the end of the tick's moves (STP wins)
  void flowRunPending();
  void flowRunPendingHop();
  // stops everything from inside the player (the mixer is locked already, Stop() would lock it again)
  void stopFromPlayer();
  // a STP 0000 in a phrase: only that track stops
  void stopTrack(int channel);
  void flowHop(uint16_t param);
  // the target of a HOP of the flow track (a chain step or a song row of the leader), false when it does nothing
  bool flowHopTarget(uint16_t param, int &target);
  static constexpr int kFlowHopsPerTick = 8;
  void flowStop();
  // runs the columns of the current step with the flag after (or before)
  void flowRunBlock(bool after);

  void SetAudioActive(bool active);

  bool isPlayable(int row, int col, int chainPos = 0);
  bool findPlayable(uint8_t *row, int col, uint8_t chainPos = 0);

private:
  PlayerMixer mixer_;
  ViewData *viewData_;
  Project *project_;

  SequencerMode sequencerMode_;
  PlayMode mode_;
  bool isRunning_;
  bool stopAtEnd_;

  int loopA_ = NO_LOOP;
  int loopB_ = NO_LOOP;

  // the flow track: playing, its song row, table, step, the channel it follows, whether the after commands of the
  // step are still to run, and the conditionals of the step (the before commands gate the after ones)
  bool flowActive_ = false;
  int flowRow_ = -1;
  int flowTable_ = -1;
  int flowStep_ = -1;
  int flowLeader_ = -1;
  bool flowAfterPending_ = false;
  CommandGate flowGate_;
  bool flowHopPending_ = false;
  bool stopPending_ = false;
  uint16_t flowHopParam_ = 0;

  unsigned long startClock_; // Used to time display live queued chains for blinking effect
  unsigned long now_;
  int lastPercentage_;
  unsigned int lastBeatCount_;
  unsigned char lastSongPos_;
  bool firstPlayCycle_;
  bool triggerLiveChains_;

  double startTime_;

  uint8_t instrumentOnChannel_[SONG_CHANNEL_COUNT];

  // Live queuing system

  unsigned char liveQueuePosition_[SONG_CHANNEL_COUNT];
  QueueingMode liveQueueingMode_[SONG_CHANNEL_COUNT];
  unsigned char liveQueueChainPosition_[SONG_CHANNEL_COUNT];
  unsigned int timeToLive_[SONG_CHANNEL_COUNT];
  unsigned int timeToStart_[SONG_CHANNEL_COUNT];

  bool retrigAllImmediate_;
  unsigned char retrigPos_;
};

#endif
