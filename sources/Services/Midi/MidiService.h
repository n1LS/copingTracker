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

#ifndef _MIDI_SERVICE_H_
#define _MIDI_SERVICE_H_

#include "Externals/etl/include/etl/vector.h"
#include "Foundation/Observable.h"
#include "Foundation/T_Factory.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "MidiInDevice.h"
#include "MidiOutDevice.h"
#include "System/Timer/Timer.h"
#include <string>

#define MIDI_MAX_BUFFERS 20

enum MidiPortDirection { MIDI_PORT_IN, MIDI_PORT_OUT };

class MidiService : public T_Factory<MidiService>, public I_Observer {

public:
  MidiService();
  virtual ~MidiService();

  virtual bool Init();
  void Close();
  bool Start();
  void Stop();

  //! player notification
  void OnPlayerStart();
  void OnPlayerStop();
  void RegisterActiveChannel(uint8_t channel);

  //! Queues a MidiMessage to the current time chunk
  void QueueMessage(MidiMessage &);

  //! Time chunk trigger
  void Trigger();
  void AdvancePlayQueue();

  //! Flush current queue to the output
  void Flush();

  //! Handle MIDI transport messages
  void OnMidiStart();
  void OnMidiStop();
  void OnMidiClock();

  // Called regularly from the main loop of the platform, devices that get their input on another thread hand it over
  // here
  virtual void Poll() {
  }

  // Where the midi ports are the ports of the system (the host) the user picks one per direction. The variable is the
  // index into a list that starts with "Off" and then has the names of the ports, PortCount() is the number of its
  // entries. The chosen port is kept by name. Where the ports are fixed (the device) there is nothing to pick.
  virtual Variable *PortVariable(MidiPortDirection direction) {
    return nullptr;
  }
  virtual int PortCount(MidiPortDirection direction) {
    return 0;
  }
  // the ports are looked at again, a device that was plugged in shows up
  virtual void RefreshPorts() {
  }

protected:
  etl::vector<MidiInDevice *, 2> inList_;
  etl::vector<MidiOutDevice *, 2> outList_;
  etl::vector<MidiOutDevice *, 2> activeOutDevices_;

  virtual void Update(Observable &o, I_ObservableData *d);
  // which output devices get the messages for the setting of the midi device
  virtual void updateActiveDevicesList(uint16_t config);
  void onAudioTick();

  // start the selected midi device
  void startDevice();

  // stop the selected midi device
  void stopDevice();

private:
  WatchedVariable *midiDeviceVar_;
  WatchedVariable *midiSyncVar_;

  void flushOutQueue();

private:
  uint16_t activeMidiChannelMask_;

  etl::array<etl::vector<MidiMessage, MIDI_MAX_MESG_QUEUE>, MIDI_MAX_BUFFERS> queues_;

  int currentPlayQueue_;
  int currentOutQueue_;

  bool sendSync_;
};
#endif
