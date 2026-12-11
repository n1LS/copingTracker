/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "picoTrackerEventManager.h"
#include "Adapters/copingTracker/filesystem/picoTrackerFileSystem.h"
#include "Adapters/copingTracker/midi/picoTrackerMidiService.h"
#include "Adapters/copingTracker/system/input.h"
#include "Adapters/copingTracker/system/picoTrackerSystem.h"
#include "Adapters/copingTracker/utils/utils.h"
#include "Application/AppWindow.h"
#include "Application/Application.h"
#include "Application/Model/Config.h"
#include "Application/Utils/Core0Load.h"
#include "Foundation/Types/Types.h"
#include "Services/Midi/MidiService.h"
#include "System/FileSystem/FileSystem.h"
#include "System/System/System.h"
#include "mirrorUI.h"
#include "picoTrackerGUIWindowImp.h"
#include "usb_audio.h"
#include "usb_utils.h"

// Key debounce time in milliseconds. No state changes for this amount of time
// means we accept the new key state.
#define BM_DEBOUNCE_TIME 10

bool picoTrackerEventManager::finished_ = false;
bool picoTrackerEventManager::redrawing_ = false;
ButtonMask picoTrackerEventManager::buttonMask_ = BM_EMPTY;

bool picoTrackerEventManager::isRepeating_ = false;
unsigned long picoTrackerEventManager::time_ = 0;
unsigned int picoTrackerEventManager::keyRepeat_ = 25;
unsigned int picoTrackerEventManager::keyDelay_ = 500;
unsigned int picoTrackerEventManager::keyKill_ = 5;

unsigned int picoTrackerEventManager::lastDebounceTime_ = 0;
ButtonMask picoTrackerEventManager::debounceMask_ = BM_EMPTY;
ButtonMask picoTrackerEventManager::virtualButtonMask_ = BM_EMPTY;

repeating_timer_t picoTrackerEventManager::timer_ = repeating_timer_t();
SerialDebugUI picoTrackerEventManager::serialDebugUI_ = SerialDebugUI();

uint16_t gTime_ = 0;

picoTrackerEventQueue *queue;

#ifdef SERIAL_REPL
#define INPUT_BUFFER_SIZE 80
char inBuffer[INPUT_BUFFER_SIZE];
#endif

// timer callback at a rate of 1kHz (from a 1ms hardware interrupt timer)
bool timerHandler(repeating_timer_t *rt) {
  queue = picoTrackerEventQueue::GetInstance();
  gTime_++;

  // send a clock (etClock) with the current tick value
  if (gTime_ % etClock_INTERVAL == 0) {
    queue->push(picoTrackerEvent(etClock));
  }
  return true;
}

int readFromUSBCDC(char *buf, int len) {
  int rc = PICO_ERROR_NO_DATA;
  if (tud_cdc_available()) {
    usb_lock();
    int count = (int)tud_cdc_read(buf, (uint32_t)len);
    usb_unlock();
    rc = count ? count : PICO_ERROR_NO_DATA;
  }
  return rc;
}

picoTrackerEventManager::picoTrackerEventManager() {
}

picoTrackerEventManager::~picoTrackerEventManager() {
}

bool picoTrackerEventManager::Init() {
  EventManager::Init();

  // Read config file key repeat/delay
  Config *config = Config::GetInstance();
  keyDelay_ = config->GetValue(Token::VarKeyDelay);
  keyRepeat_ = config->GetValue(Token::VarKeyRepeat);

  // setup a repeating timer for 1ms ticks
  add_repeating_timer_ms(1, timerHandler, NULL, &timer_);
  return true;
}

void picoTrackerEventManager::SetKeyRepeatAndDelay(int repeat, int delay) {
  keyRepeat_ = repeat;
  keyDelay_ = delay;
}

int picoTrackerEventManager::MainLoop() {
  queue = picoTrackerEventQueue::GetInstance();
  int loops = 0;
  int events = 0;

  MidiService *midiService = MidiService::GetInstance();
  while (!finished_) {
    loops++;

#ifdef CORE0_LOAD_METER
    Core0Load::Update(System::GetInstance()->Micros());
#endif

    // process usb interrupts, should this be done somewhere else??
    handleUSBInterrupts();
    picoTrackerSystem::ProcessDeferredUSB();

    // Poll mirrorUI for incoming input commands from USB CDC
    mirrorUI_processCDCInput();

    // Poll MIDI service to process any pending MIDI messages
    if (midiService) {
      picoTrackerMidiService *ptMidiService = (picoTrackerMidiService *)midiService;
      if (ptMidiService) {
        ptMidiService->poll();
      }
    }

    // Poll SD card presence once per second (1.024 seconds...)
    if ((gTime_ & 0x3ff) == 0) {
      picoTrackerFileSystem *fs = static_cast<picoTrackerFileSystem *>(FileSystem::GetInstance());
      bool present = fs && fs->isCardPresent();
      appwindow_set_sdcard_present(present);
    }

    ProcessInputEvent();
    if (!queue->empty()) {
      picoTrackerEvent event(EventType::count);
      queue->pop_into(event);
      events++;
      Core0Load::MarkWork();
      redrawing_ = true;
      picoTrackerGUIWindowImp::ProcessEvent(event);
      redrawing_ = false;
    }
  }
  // TODO: HW Shutdown
  return 0;
}

void picoTrackerEventManager::SetVirtualButtonMask(ButtonMask buttonMask, bool pressed) {
  if (pressed) {
    virtualButtonMask_ = static_cast<ButtonMask>(virtualButtonMask_ | buttonMask);
  } else {
    virtualButtonMask_ = static_cast<ButtonMask>(virtualButtonMask_ & ~buttonMask);
  }
}

void picoTrackerEventManager::ProcessInputEvent() {
  ButtonMask newMask, sendMask;

  if (redrawing_)
    return;
  bool gotEvent = false;

  // Get current mask (physical buttons + virtual buttons for instance via mirrorUI)
  newMask = static_cast<ButtonMask>(scanKeys() | virtualButtonMask_);

  unsigned long now = gTime_;

  if (newMask != debounceMask_) {
    // Key state changed. We begin or continue debouncing.
    debounceMask_ = newMask;
    lastDebounceTime_ = now;
    return;
  } else {
    // Keys have not changed since the last scan. But we cannot
    // continue unless they have not changed for at least BM_DEBOUNCE_TIME ms
    unsigned long settleTime = now - lastDebounceTime_;
    if (settleTime < BM_DEBOUNCE_TIME) {
      return;
    }
  }

  // compute mask to send
  // A change event only reports the buttons that changed, so a held direction
  // is not re-sent when another button is pressed or released. Repeat ticks
  // (no change) re-send the held directions.
  sendMask = static_cast<ButtonMask>((newMask != buttonMask_) ? (newMask ^ buttonMask_) : (newMask & BM_DIRECTIONAL));
  const bool newlyPressed = (newMask & ~buttonMask_) != 0;

  // see if we're repeating
  if (newMask == buttonMask_) {
    if ((isRepeating_) && ((now - time_) > keyRepeat_)) {
      gotEvent = (sendMask != 0);
    }
    if ((!isRepeating_) && ((now - time_) > keyDelay_)) {
      gotEvent = (sendMask != 0);
      if (gotEvent)
        isRepeating_ = true;
    }
  } else {
    if ((now - time_) > keyKill_) {
      gotEvent = (sendMask != 0);
      // a release alone must not interrupt the repeat of a still held direction
      if (gotEvent && newlyPressed)
        isRepeating_ = false;
    }
  }
  if (gotEvent) {
    time_ = gTime_; // Get time here so delay is independant of processing speed
    Core0Load::MarkWork();
    picoTrackerGUIWindowImp::ProcessButtonChange(sendMask, newMask);
    buttonMask_ = newMask;
  }
}
