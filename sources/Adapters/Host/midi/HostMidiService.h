/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef HOST_MIDI_SERVICE_H_
#define HOST_MIDI_SERVICE_H_

#include "Foundation/Variables/WatchedVariable.h"
#include "Services/Midi/MidiInDevice.h"
#include "Services/Midi/MidiOutDevice.h"
#include "Services/Midi/MidiService.h"
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace libremidi {
class midi_in;
class midi_out;
} // namespace libremidi

// The ports of the host are the MIDI ports of the system (libremidi), virtual ones included. The user picks one port to
// receive from and one to send to, the choice is kept by name (VarMidiInPort, VarMidiOutPort), so it survives ports
// coming and going. A port that is not there is not used, and is used again when it is back.
// the name of a port as the config keeps it
std::string fitName(const std::string &name);

class HostMidiInDevice : public MidiInDevice {
public:
  explicit HostMidiInDevice(const char *name);
  virtual ~HostMidiInDevice();

  // the port to receive from, "" for none. A port that is open is closed.
  void SetPort(const std::string &portName);

  virtual bool Start() override;
  virtual void Stop() override;

  // the messages come from the thread of the system MIDI, they are processed here on the main loop
  virtual void poll() override;

protected:
  virtual bool initDriver() override;
  virtual bool startDriver() override;
  virtual void stopDriver() override;
  virtual void closeDriver() override;

private:
  std::string portName_;
  std::unique_ptr<libremidi::midi_in> in_;
  std::mutex mutex_;
  std::vector<uint8_t> pending_;
};

class HostMidiOutDevice : public MidiOutDevice {
public:
  explicit HostMidiOutDevice(const char *name);
  virtual ~HostMidiOutDevice();

  // the port to send to, "" for none. A port that is open is closed.
  void SetPort(const std::string &portName);
  bool HasPort() const {
    return !portName_.empty();
  }

  virtual bool Init() override;
  virtual void Close() override;
  virtual bool Start() override;
  virtual void Stop() override {
  }
  virtual void SendMessage(MidiMessage &msg) override;

private:
  std::string portName_;
  std::unique_ptr<libremidi::midi_out> out_;
};

class HostMidiService : public MidiService {
public:
  HostMidiService();
  virtual ~HostMidiService();

  virtual bool Init() override;
  virtual void Poll() override;

  virtual Variable *PortVariable(MidiPortDirection direction) override;
  virtual int PortCount(MidiPortDirection direction) override;
  virtual void RefreshPorts() override;

protected:
  virtual void Update(Observable &o, I_ObservableData *d) override;
  virtual void updateActiveDevicesList(uint16_t config) override;

private:
  // the entries of the lists: "Off" and then the ports, as many as fit
  static constexpr int MaxPorts = 16;

  struct PortList {
    PortList(Token id);
    // the list is rebuilt, the chosen port is the one named in the config if it is there, else Off
    void Rebuild(const std::vector<std::string> &ports, Token configToken);

    std::vector<std::string> names; // names[0] is "Off", the others the ports
    const char *labels[MaxPorts + 1];
    WatchedVariable index;
  };

  void applyIn();
  void applyOut();
  // the name of the port that is chosen in the list, "" for Off
  std::string chosenName(PortList &list) const;

  HostMidiInDevice in_;
  HostMidiOutDevice out_;
  PortList inPorts_;
  PortList outPorts_;
};

#endif
