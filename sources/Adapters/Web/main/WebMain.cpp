/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "Adapters/Host/system/HostSystem.h"
#include "Application/Application.h"
#include "Services/Midi/MidiService.h"
#include "UIFramework/BasicDatas/GUICreateWindowParams.h"
#include <SDL2/SDL.h>
#include <emscripten.h>
#include <iostream>

// called by shell/midi.js: the browser grants the MIDI access asynchronously, long after the boot
extern "C" EMSCRIPTEN_KEEPALIVE void coping_midi_ports_changed() {
  if (MidiService *midi = MidiService::GetInstance()) {
    midi->RefreshPorts();
  }
}

int main(int argc, char *argv[]) {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) < 0) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
    return 1;
  }

  HostSystem::Boot(argc, argv);

  GUICreateWindowParams params;
  params.title = "copingTracker";

  Application::GetInstance()->Init(params);

  // does not return: the browser drives the frames from here on, nothing is shut down
  return HostSystem::MainLoop();
}
