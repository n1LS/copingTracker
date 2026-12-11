/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "picoTrackerSystem.h"
#include "Adapters/copingTracker/audio/picoTrackerAudio.h"
#include "Adapters/copingTracker/filesystem/picoTrackerFileSystem.h"
#include "Adapters/copingTracker/gui/GUIFactory.h"
#include "Adapters/copingTracker/gui/mirrorUI.h"
#include "Adapters/copingTracker/gui/picoTrackerEventManager.h"
#include "Adapters/copingTracker/gui/picoTrackerGUIWindowImp.h"
#include "Adapters/copingTracker/midi/picoTrackerMidiService.h"
#include "Adapters/copingTracker/system/picoTrackerSamplePool.h"
#include "Adapters/copingTracker/timer/picoTrackerTimer.h"
#include "Adapters/copingTracker/usb/usb_audio.h"
#include "Application/Commands/NodeList.h"
#include "Application/Model/Config.h"
#include "Application/Player/SyncMaster.h"
#include "hardware/gpio.h"
#include "input.h"
#include "pico/multicore.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "tusb.h"
#include <assert.h>
#include <fcntl.h>
#include <memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "Adapters/copingTracker/gui/InputTester.h"
#include "Adapters/copingTracker/platform/platform.h"
#include "critical_error_message.h"
#include "hardware/adc.h"
#include "hardware/structs/watchdog.h"
#include "pico/stdlib.h"

EventManager *picoTrackerSystem::eventManager_ = NULL;
bool picoTrackerSystem::invert_ = false;
unsigned int picoTrackerSystem::lastBeatCount_ = 0;

int picoTrackerSystem::MainLoop() {
  return eventManager_->MainLoop();
}

// With USB audio out the USB stack, and with it this callback, runs in an interrupt (see usb_audio.h). The mirror
// UI sends the whole screen when it connects, that is put off to the main loop then: -1 nothing, else the dtr state
static volatile int8_t deferredLineState_ = -1;

static void cdcLineStateChanged(bool dtr) {
  if (dtr) {
    // Host application opened the serial port - connection established
    Trace::Log("USB_CDC", "Host connected (DTR set)");
    picoTrackerGUIWindowImp::instance_->mirrorUIConnectionChanged(true);
  } else {
    // Host application closed the serial port
    Trace::Log("USB_CDC", "Host disconnected (DTR cleared)");
    picoTrackerGUIWindowImp::instance_->mirrorUIConnectionChanged(false);
  }
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
  (void)itf;
  (void)rts;

  if (usb_audio_enabled()) {
    deferredLineState_ = dtr ? 1 : 0;
    return;
  }
  cdcLineStateChanged(dtr);
}

void picoTrackerSystem::ProcessDeferredUSB() {
  const int8_t state = deferredLineState_;
  if (state < 0) {
    return;
  }
  deferredLineState_ = -1;
  cdcLineStateChanged(state != 0);
}

static bool pollForValidSDCard() {
  drawInputTester();

  alignas(picoTrackerFileSystem) static char fsMemBuf[sizeof(picoTrackerFileSystem)];
  FileSystem::Install(new (fsMemBuf) picoTrackerFileSystem());

  auto fs = FileSystem::GetInstance();
  return ((picoTrackerFileSystem *)fs)->isCardPresent();
}

void picoTrackerSystem::Boot(int argc, char **argv) {

  // Register core0 as a lockout victim. This allows core1 (during project
  // loading) to pause core0 while writing to flash. Core0 runs entirely from
  // flash (XIP), so it must be pausable to avoid hang/corruption when the
  // other core programs/erases flash.
  multicore_lockout_victim_init();

  // Install System
  alignas(picoTrackerSystem) static char systemMemBuf[sizeof(picoTrackerSystem)];
  System::Install(new (systemMemBuf) picoTrackerSystem());

  // Install GUI Factory
  alignas(GUIFactory) static char guiMemBuf[sizeof(GUIFactory)];
  I_GUIWindowFactory::Install(new (guiMemBuf) GUIFactory());

  // Install Timers
  alignas(picoTrackerTimerService) static char timerMemBuf[sizeof(picoTrackerTimerService)];
  TimerService::GetInstance()->Install(new (timerMemBuf) picoTrackerTimerService());

  // Install FileSystem
  alignas(picoTrackerFileSystem) static char fsMemBuf[sizeof(picoTrackerFileSystem)];
  FileSystem::Install(new (fsMemBuf) picoTrackerFileSystem());

  // First check for SDCard
  picoTrackerFileSystem *fs = (picoTrackerFileSystem *)FileSystem::GetInstance();
  if (!fs->isCardPresent() || scanKeys()) {
    Trace::Log("COPINGTRACKERSYSTEM", "SDCARD MISSING!!");
    critical_error_message("SDCARD MISSING", 0x01, pollForValidSDCard);
  }

  // Install MIDI
  // **NOTE**: MIDI install MUST happen before Audio install because it triggers
  // reading config file and config file needs to have MidiService already
  // installed in order to apply midi settings read from the config file
  alignas(picoTrackerMidiService) static char midiMemBuf[sizeof(picoTrackerMidiService)];
  MidiService::Install(new (midiMemBuf) picoTrackerMidiService());

  // The config file is on the card, so only now it is known whether the audio goes out by USB. That is part of
  // the USB descriptors, the device was kept disconnected from the host until here (see main).
  usb_start(Config::GetInstance()->GetValue(Token::VarAudioOut) != AUDIO_OUT_TRS);

  // Install Sound
  AudioSettings hint;
  hint.bufferSize_ = 1024;
  hint.preBufferCount_ = 8;
  alignas(picoTrackerAudio) static char audioMemBuf[sizeof(picoTrackerAudio)];
  Audio::Install(new (audioMemBuf) picoTrackerAudio(hint));

  // Install SamplePool
  alignas(picoTrackerSamplePool) static char samplePoolMemBuf[sizeof(picoTrackerSamplePool)];
  SamplePool::Install(new (samplePoolMemBuf) picoTrackerSamplePool());

  eventManager_ = I_GUIWindowFactory::GetInstance()->GetEventManager();
  eventManager_->Init();

#if PICO_RP2040
  // init GPIO for use as ADC: hi-Z, no pullups, etc
  adc_gpio_init(BATT_VOLTAGE_IN);

  adc_init();

  // select analog MUX, GPIO 26=0, 27=1, 28=1, 29=3
  adc_select_input(3);

  Trace::Log("COPINGTRACKERSYSTEM", "ADC INIT DONE");
#endif
}

void picoTrackerSystem::Shutdown() {
  delete Audio::GetInstance();
}

static int secbase;

unsigned long picoTrackerSystem::GetClock() {
  struct timeval tp;

  gettimeofday(&tp, NULL);
  if (!secbase) {
    secbase = tp.tv_sec;
    return long(tp.tv_usec / 1000.0);
  }
  return long((tp.tv_sec - secbase) * 1000 + tp.tv_usec / 1000.0);
}

void picoTrackerSystem::GetBatteryState(BatteryState &state) {
  uint32_t adc_reading = adc_read(); // raw voltage from ADC
  // 0.8mV per unit of ADC
  // * 2 because picoTracker use voltage divider for voltage on ADC pin
  // mV =^= adc_reading * 1.6
  state.voltage_mv = (adc_reading * 8) / 5; // equals adc_reading * 1.6;

  // clamp the ends of the valid voltage range
  if (state.voltage_mv < 3325) {
    state.percentage = 0;
  } else if (state.voltage_mv > 3900) {
    state.percentage = 100;
  } else {
    // the function f(x) = 100 - (x - 3,900)^2 / 3,250 closely maps the original
    // measurements. It can be optimized for the rp2040 in integer math as
    //      100 - (100 * x - 390,000) ^ 2 / 33,000,000
    // with x / 33,000,000 being approximated by x >> 25 (2^25 = 33,554,432)
    // --> (100 - (100 * x - 390,000) ^ 2) >> 25
    uint32_t q = 100 * state.voltage_mv - 390000; // 100 * x - 390,000
    q *= q;                                       // q ^ 2
    q >>= 25;                                     // q / 33,000,000
    state.percentage = 100 - q;                   // 100 - q
  }

  state.charging = state.voltage_mv > 4000;
}

void picoTrackerSystem::SetDisplayBrightness(unsigned char value) {
  platform_brightness(value);
}

unsigned int picoTrackerSystem::GetMemoryUsage() {
  return 0;
}

void picoTrackerSystem::SystemPutChar(int c) {
  putchar(c);
}

uint32_t picoTrackerSystem::GetRandomNumber() {
  return get_rand_32();
}

void picoTrackerSystem::SystemBootloader() {
  platform_bootloader();
}

void picoTrackerSystem::SystemReboot() {
  // let go of the bus, so the host sees the device leave: it may come back with other interfaces (audio out)
  tud_disconnect();
  platform_reboot();
}

void picoTrackerSystem::SystemMassStorage() {
  // Write magic value to watchdog scratch register 5
  // Scratch registers survive a watchdog reboot
  watchdog_hw->scratch[5] = 0x4D534400; // "MSD\0"

  // Disconnect USB cleanly before rebooting so the host detects the old
  // (CDC+MIDI) device going away. Without this, the watchdog reboot
  // is so fast that the host never sees a disconnect and won't
  // re-enumerate the new MSC device after reboot.
  tud_disconnect();
  sleep_ms(1000);

  platform_reboot();
}

uint32_t picoTrackerSystem::Micros() {
  return micros();
}

uint32_t picoTrackerSystem::Millis() {
  return millis();
}

SysMutex *picoTrackerSystem::GetMutex() {
  return platform_mutex();
}

void picoTrackerSystem::Sleep(uint32_t millis) {
  sleep_ms(millis);
}