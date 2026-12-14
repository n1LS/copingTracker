/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _SAMPLE_STREAM_CONFIG_H_
#define _SAMPLE_STREAM_CONFIG_H_

// Sample streaming settings, see docs/SAMPLE_STREAMING.md.
// Each can be overridden from the build (-DSTREAM_VOICES=8) without touching the code.

// Number of voices that can play a streamed sample at the same time. Every slot costs
// 2 * STREAM_PAGE_BYTES of RAM and one open file. Going to 8 voices on a chip with more RAM
// only needs this number to change.
#ifndef STREAM_VOICES
#define STREAM_VOICES 2
#endif

// Number of sample files kept open for streaming. Opening a file walks the whole path on the card and takes
// milliseconds, so files stay open after a voice is done with them and a voice that takes over a slot
// reuses an open file when there is one. Should be at least STREAM_VOICES; more means fewer reopens when
// the song uses more streamed samples than there are stream voices.
#ifndef STREAM_FILES
#define STREAM_FILES 4
#endif

// Size of one page read from the SD card. Pages are read at multiples of their own size
// from the start of the file, so they never cross a cluster boundary of the card (4 KB or
// bigger), which is what keeps every read a single card transaction. Must be a power of
// two, at least 512 and at most the cluster size. A slot holds two neighbouring pages.
#ifndef STREAM_PAGE_BYTES
#define STREAM_PAGE_BYTES 1024
#endif

// Samples larger than this are streamed from the SD card instead of being copied to flash.
#ifndef STREAM_MIN_BYTES
#define STREAM_MIN_BYTES (128 * 1024)
#endif

#endif
