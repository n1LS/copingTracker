/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#include <cstdint>

// The engine runs at exactly this rate on every target, so it is a build time
// constant rather than something negotiated with the driver:
//
//  - on device, clk_sys is deliberately set to 220.5 MHz because it divides
//    evenly by this rate, giving an exact I2S clock (see platform.cpp)
//  - on host, SDL is opened with allowed_changes = 0, so it either grants this
//    rate or fails to open the device
//
// Anything that describes the rate of *foreign* audio data (the GM bank's
// 22050 Hz source PCM, an imported WAV's own header) is a different concept
// and must not use these.
constexpr uint32_t SAMPLE_RATE_HZ = 44100;
constexpr float SAMPLE_RATE_F = 44100.0f;

// Highest frequency the engine can represent. Filter cutoff mapping is
// expressed relative to this.
constexpr float NYQUIST_HZ = SAMPLE_RATE_F / 2.0f;

// Number of audio slices (ticks) the player renders per step, needs to be a
// multiple of 6
constexpr int AUDIO_SLICES_PER_STEP = 6;

// Number of samples the engine renders per block, i.e. per pass of the audio
// thread. Independent of the tempo: the sequencer ticks fall at sample accurate
// positions inside a block (see SyncMaster::SegmentLength()). A block is also
// the largest buffer any Render() call or driver slot ever has to hold.
constexpr int AUDIO_BLOCK_SAMPLES = 512;

// Number of channels in the song.
constexpr int SONG_CHANNEL_COUNT = 8;
