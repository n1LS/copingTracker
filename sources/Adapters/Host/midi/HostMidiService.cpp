/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "HostMidiService.h"
#include "Application/Model/Config.h"
#include "Foundation/Variables/Variable.h"
#include "System/Console/Trace.h"
#include <algorithm>
#include <libremidi/libremidi.hpp>

// the names are kept as long as the config holds them, 17 characters
std::string fitName(const std::string &name) {
  return name.substr(0, MAX_MIDI_PORT_NAME_LENGTH);
}

HostMidiInDevice::HostMidiInDevice(const char *name) : MidiInDevice(name) {
}

void HostMidiInDevice::SetPort(const std::string &portName) {
  if (portName == portName_ && in_ && in_->is_port_open()) {
    return;
  }
  closeDriver();
  portName_ = portName;
}

HostMidiInDevice::~HostMidiInDevice() {
  closeDriver();
}

bool HostMidiInDevice::initDriver() {
  return true;
}

bool HostMidiInDevice::Start() {
  return startDriver();
}

void HostMidiInDevice::Stop() {
  stopDriver();
}

bool HostMidiInDevice::startDriver() {
  if (in_ && in_->is_port_open()) {
    return true;
  }
  if (portName_.empty()) {
    return false;
  }

  try {
    libremidi::observer observer;
    auto ports = observer.get_input_ports();
    auto port = std::find_if(ports.begin(), ports.end(),
                             [this](const libremidi::input_port &p) { return fitName(p.port_name) == portName_; });
    if (port == ports.end()) {
      Trace::Log("MIDI", "MIDI input port %s is not there", portName_.c_str());
      return false;
    }

    libremidi::input_configuration config;
    // the bytes as they come, the same parser as on the device handles them (clock, start and stop included)
    config.on_raw_data = [this](std::span<const uint8_t> bytes, libremidi::timestamp) {
      std::lock_guard<std::mutex> lock(mutex_);
      pending_.insert(pending_.end(), bytes.begin(), bytes.end());
    };
    config.ignore_sysex = true;
    config.ignore_timing = false;
    config.ignore_sensing = true;

    in_ = std::make_unique<libremidi::midi_in>(config);
    in_->open_port(*port);
    Trace::Log("MIDI", "MIDI input %s", port->port_name.c_str());
    isRunning_ = in_->is_port_open();
  } catch (const std::exception &e) {
    Trace::Error("MIDI input failed: %s", e.what());
    in_.reset();
    isRunning_ = false;
  }
  return isRunning_;
}

void HostMidiInDevice::stopDriver() {
  closeDriver();
}

void HostMidiInDevice::closeDriver() {
  if (in_) {
    in_->close_port();
    in_.reset();
  }
  isRunning_ = false;
  std::lock_guard<std::mutex> lock(mutex_);
  pending_.clear();
}

void HostMidiInDevice::poll() {
  std::vector<uint8_t> bytes;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    bytes.swap(pending_);
  }
  for (uint8_t byte : bytes) {
    processMidiData(byte);
  }
}

HostMidiOutDevice::HostMidiOutDevice(const char *name) : MidiOutDevice(name) {
}

void HostMidiOutDevice::SetPort(const std::string &portName) {
  if (portName == portName_ && out_ && out_->is_port_open()) {
    return;
  }
  Close();
  portName_ = portName;
}

HostMidiOutDevice::~HostMidiOutDevice() {
  Close();
}

bool HostMidiOutDevice::Init() {
  return Start();
}

bool HostMidiOutDevice::Start() {
  if (out_ && out_->is_port_open()) {
    return true;
  }
  if (portName_.empty()) {
    return false;
  }

  try {
    libremidi::observer observer;
    auto ports = observer.get_output_ports();
    auto port = std::find_if(ports.begin(), ports.end(),
                             [this](const libremidi::output_port &p) { return fitName(p.port_name) == portName_; });
    if (port == ports.end()) {
      Trace::Log("MIDI", "MIDI output port %s is not there", portName_.c_str());
      return false;
    }

    out_ = std::make_unique<libremidi::midi_out>();
    out_->open_port(*port);
    Trace::Log("MIDI", "MIDI output %s", port->port_name.c_str());
    return out_->is_port_open();
  } catch (const std::exception &e) {
    Trace::Error("MIDI output failed: %s", e.what());
    out_.reset();
    return false;
  }
}

void HostMidiOutDevice::Close() {
  if (out_) {
    out_->close_port();
    out_.reset();
  }
}

void HostMidiOutDevice::SendMessage(MidiMessage &msg) {
  if (!out_ || !out_->is_port_open()) {
    return;
  }

  // the same bytes as the UART of the device sends
  unsigned char bytes[3] = {msg.status_, 0, 0};
  size_t size = 1;
  if (msg.status_ < 0xF0) {
    bytes[size++] = msg.data1_;
    if (msg.data2_ != MidiMessage::UNUSED_BYTE) {
      bytes[size++] = msg.data2_;
    }
  }
  out_->send_message(bytes, size);
}

HostMidiService::PortList::PortList(Token id) : index(id, labels, MaxPorts + 1, 0) {
  names.push_back("Off");
  for (auto &label : labels) {
    label = "";
  }
  labels[0] = "Off";
}

void HostMidiService::PortList::Rebuild(const std::vector<std::string> &ports, Token configToken) {
  names.clear();
  names.push_back("Off");
  for (const auto &port : ports) {
    if (static_cast<int>(names.size()) > MaxPorts) {
      break;
    }
    names.push_back(fitName(port));
  }
  for (size_t i = 0; i < MaxPorts + 1; ++i) {
    labels[i] = i < names.size() ? names[i].c_str() : "";
  }

  // the port of the config is the chosen one if it is there, the config keeps its name if it is not
  int chosen = 0;
  if (Variable *configVar = Config::GetInstance()->FindVariable(configToken)) {
    const std::string wanted = configVar->GetString().c_str();
    for (size_t i = 1; i < names.size(); ++i) {
      if (names[i] == wanted) {
        chosen = static_cast<int>(i);
        break;
      }
    }
  }
  index.SetInt(chosen, false);
}

HostMidiService::HostMidiService()
    : in_("Host MIDI In"), out_("Host MIDI Out"), inPorts_(Token::VarMidiInPort), outPorts_(Token::VarMidiOutPort) {
  outList_.insert(outList_.end(), &out_);
  inList_.insert(inList_.end(), &in_);
}

HostMidiService::~HostMidiService() {
}

bool HostMidiService::Init() {
  MidiService::Init();

  inPorts_.index.AddObserver(*this);
  outPorts_.index.AddObserver(*this);
  RefreshPorts();
  return true;
}

void HostMidiService::Poll() {
  in_.poll();
}

Variable *HostMidiService::PortVariable(MidiPortDirection direction) {
  return direction == MIDI_PORT_IN ? &inPorts_.index : &outPorts_.index;
}

int HostMidiService::PortCount(MidiPortDirection direction) {
  return static_cast<int>((direction == MIDI_PORT_IN ? inPorts_ : outPorts_).names.size());
}

void HostMidiService::RefreshPorts() {
  std::vector<std::string> inNames;
  std::vector<std::string> outNames;
  try {
    libremidi::observer observer;
    for (const auto &port : observer.get_input_ports()) {
      inNames.push_back(port.port_name);
    }
    for (const auto &port : observer.get_output_ports()) {
      outNames.push_back(port.port_name);
    }
  } catch (const std::exception &e) {
    Trace::Error("MIDI ports failed: %s", e.what());
  }

  inPorts_.Rebuild(inNames, Token::VarMidiInPort);
  outPorts_.Rebuild(outNames, Token::VarMidiOutPort);
  applyIn();
  applyOut();
}

std::string HostMidiService::chosenName(PortList &list) const {
  const int chosen = list.index.GetInt();
  if (chosen <= 0 || chosen >= static_cast<int>(list.names.size())) {
    return "";
  }
  return list.names[chosen];
}

void HostMidiService::applyIn() {
  in_.SetPort(chosenName(inPorts_));
  in_.Start();
}

void HostMidiService::applyOut() {
  out_.SetPort(chosenName(outPorts_));
  out_.Start();
  updateActiveDevicesList(0);
}

void HostMidiService::Update(Observable &o, I_ObservableData *d) {
  const bool isIn = &o == static_cast<Observable *>(&inPorts_.index);
  const bool isOut = &o == static_cast<Observable *>(&outPorts_.index);
  if (!isIn && !isOut) {
    MidiService::Update(o, d);
    return;
  }

  // the port is kept by name
  PortList &list = isIn ? inPorts_ : outPorts_;
  if (Variable *configVar = Config::GetInstance()->FindVariable(isIn ? Token::VarMidiInPort : Token::VarMidiOutPort)) {
    configVar->SetString(chosenName(list).c_str());
  }
  if (isIn) {
    applyIn();
  } else {
    applyOut();
  }
}

void HostMidiService::updateActiveDevicesList(uint16_t config) {
  // the setting of the midi device is not used here, the output is the port that was chosen
  activeOutDevices_.clear();
  if (out_.HasPort()) {
    activeOutDevices_.insert(activeOutDevices_.end(), &out_);
  }
}
