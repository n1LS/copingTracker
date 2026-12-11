/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "usb_audio.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/structs/usb.h"
#include "hardware/sync.h"
#include "pico/platform.h"
#include "pico/stdio.h"
#include "tusb.h"
#if LIB_PICO_STDIO_USB
#include "pico/stdio_usb.h"
#endif

// the aliases of the USB registers that set / clear bits atomically (as in the RP2040 driver of tinyusb)
#ifndef usb_hw_set
#define usb_hw_set ((usb_hw_t *)hw_set_alias_untyped(usb_hw))
#define usb_hw_clear ((usb_hw_t *)hw_clear_alias_untyped(usb_hw))
#endif

// One USB frame of silence, the most the endpoint sends at once
static const uint8_t silence_[CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX] = {0};

static bool enabled_ = false;

//--------------------------------------------------------------------+
// The USB stack in an interrupt
//--------------------------------------------------------------------+
// As the USB stdio of the pico-sdk does it when it owns the stack: the USB interrupt (which only queues events) sets
// a second, low priority interrupt pending, that one runs tud_task. It is the lowest priority so the audio DMA and
// the timers are not held up by it.

static bool serviceActive_ = false;
static uint8_t serviceIrq_ = 0;
static uint8_t serviceCore_ = 0;
static int lockDepth_ = 0;

static void usbIrqTrigger() {
  irq_set_pending(serviceIrq_);
}

static void serviceIrqHandler() {
  tud_task();
}

// the lock is the service interrupt being disabled, that only works for the thread of the core it runs on
static inline bool lockApplies() {
  return serviceActive_ && get_core_num() == serviceCore_ && __get_current_exception() == 0;
}

void usb_lock() {
  if (!lockApplies()) {
    return;
  }
  irq_set_enabled(serviceIrq_, false);
  lockDepth_++;
}

void usb_unlock() {
  if (!lockApplies()) {
    return;
  }
  if (--lockDepth_ == 0) {
    // an event that came in meanwhile left the interrupt pending, it runs now
    irq_set_enabled(serviceIrq_, true);
  }
}

bool usb_audio_enabled() {
  return enabled_;
}

void usb_start(bool audioOut) {
  enabled_ = audioOut;

  if (audioOut) {
#if LIB_PICO_STDIO_USB
    // The USB stdio driver runs tud_task on its own, from whoever prints. That cannot be locked, so with USB audio
    // the log (debug builds) only goes to the UART.
    stdio_set_driver_enabled(&stdio_usb, false);
#endif
    serviceCore_ = (uint8_t)get_core_num();
    serviceIrq_ = (uint8_t)user_irq_claim_unused(true);
    irq_set_exclusive_handler(serviceIrq_, serviceIrqHandler);
    irq_set_priority(serviceIrq_, PICO_LOWEST_IRQ_PRIORITY);
    irq_add_shared_handler(USBCTRL_IRQ, usbIrqTrigger, PICO_SHARED_IRQ_HANDLER_LOWEST_ORDER_PRIORITY);
    serviceActive_ = true;
    irq_set_enabled(serviceIrq_, true);
  }

  // only now the host gets to see the device, and asks for the descriptors
  tud_connect();
}

//--------------------------------------------------------------------+
// From the audio driver to the endpoint
//--------------------------------------------------------------------+
// The audio driver plays chunks (one buffer of the engine, or a short blank one on an underrun) with a DMA channel.
// Every USB frame the frames that were played since the last one are copied to the FIFO of the endpoint (feed), the
// rest of a chunk when it is done (usb_audio_chunk_end, in the DMA interrupt). So the FIFO gets the frames at the
// rate of the I2S clock, in portions of a millisecond, and the class driver sends 44 or 45 of them per USB frame to
// keep the FIFO half full.
//
// chunk_ and the writes to the FIFO are shared by the DMA interrupt and the USB service (a lower priority
// interrupt of the same core), they are only touched with the interrupts disabled. The copies are short, at most
// what the FIFO holds.

static struct {
  const uint8_t *data; // nullptr: nothing is played, the endpoint gets silence
  uint32_t frames;
  uint32_t sent; // the frames of the chunk that are in the FIFO already
} chunk_ = {nullptr, 0, 0};

static unsigned int dmaChannel_ = 0;
// the host has selected the alternate setting with the endpoint
static volatile bool streaming_ = false;
// counts the USB frames while there is no chunk, for the 44.1 frames per millisecond of the silence
static uint8_t silencePhase_ = 0;

// what does not fit in the FIFO is dropped
static inline void pushFrames(const uint8_t *data, uint32_t frames) {
  if (frames > USB_AUDIO_FIFO_FRAMES) {
    frames = USB_AUDIO_FIFO_FRAMES;
  }
  tud_audio_write(data, (uint16_t)(frames * USB_AUDIO_BYTES_PER_FRAME));
}

// the frames of the chunk the DMA channel has read so far
static inline uint32_t playedFrames() {
  // the upper bits of the register are the mode on the RP2350
  const uint32_t remaining = dma_channel_hw_addr(dmaChannel_)->transfer_count & 0x0fffffffu;
  return remaining < chunk_.frames ? chunk_.frames - remaining : 0;
}

void usb_audio_set_source(unsigned int dmaChannel) {
  dmaChannel_ = dmaChannel;
}

void usb_audio_chunk_begin(const void *frames, uint32_t frameCount) {
  if (!enabled_) {
    return;
  }
  const uint32_t state = save_and_disable_interrupts();
  chunk_.data = (const uint8_t *)frames;
  chunk_.frames = frameCount;
  chunk_.sent = 0;
  restore_interrupts(state);
}

void usb_audio_chunk_end() {
  if (!enabled_) {
    return;
  }
  const uint32_t state = save_and_disable_interrupts();
  if (streaming_ && chunk_.data && chunk_.sent < chunk_.frames) {
    pushFrames(chunk_.data + chunk_.sent * USB_AUDIO_BYTES_PER_FRAME, chunk_.frames - chunk_.sent);
  }
  chunk_.data = nullptr;
  restore_interrupts(state);
}

// once per USB frame, before the class driver takes the next packet out of the FIFO
static void feed() {
  const uint32_t state = save_and_disable_interrupts();
  if (chunk_.data) {
    const uint32_t played = playedFrames();
    if (played > chunk_.sent) {
      pushFrames(chunk_.data + chunk_.sent * USB_AUDIO_BYTES_PER_FRAME, played - chunk_.sent);
      chunk_.sent = played;
    }
  } else {
    // 44.1 frames per millisecond: 44, and 45 every tenth time
    uint32_t frames = USB_AUDIO_SAMPLE_RATE / 1000;
    if (++silencePhase_ >= 10) {
      silencePhase_ = 0;
      frames++;
    }
    pushFrames(silence_, frames);
  }
  restore_interrupts(state);
}

// the stream starts with a half full FIFO of silence and with what is played from now on
static void startStream() {
  const uint32_t state = save_and_disable_interrupts();
  tud_audio_clear_ep_in_ff();
  uint32_t frames = USB_AUDIO_FIFO_FRAMES / 2;
  while (frames > 0) {
    const uint32_t n = frames < sizeof(silence_) / USB_AUDIO_BYTES_PER_FRAME
                           ? frames
                           : (uint32_t)(sizeof(silence_) / USB_AUDIO_BYTES_PER_FRAME);
    pushFrames(silence_, n);
    frames -= n;
  }
  if (chunk_.data) {
    chunk_.sent = playedFrames();
  }
  streaming_ = true;
  restore_interrupts(state);
}

//--------------------------------------------------------------------+
// Callbacks of the audio class driver (in tud_task)
//--------------------------------------------------------------------+

bool tud_audio_tx_done_pre_load_cb(uint8_t rhport, uint8_t func_id, uint8_t ep_in, uint8_t cur_alt_setting) {
  (void)rhport;
  (void)func_id;
  (void)ep_in;
  (void)cur_alt_setting;
  if (streaming_) {
    feed();
  }
  return true;
}

// the host selected an alternate setting of the streaming interface (there is only the one interface with them)
bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
  (void)rhport;
  streaming_ = false;
  if (TU_U16_LOW(p_request->wValue) != 0) {
    startStream();
  }
  return true;
}

// Takes back the packet that is armed on the endpoint of the stream.
//
// The class driver always has the next packet armed. When the host selects alternate setting 0 it stops asking
// for packets, and tinyusb does not close the endpoint on the RP2040 (the isochronous endpoints are allocated
// once and only activated again), so that packet stays armed. The next alternate setting 1 arms a packet on top
// of it, which the RP2040 driver answers with panic("ep was already available"): the device freezes. Hosts do
// 1 -> 0 -> 1 when they look at the device after plugging in, and whenever a recording stops and starts.
static void abortEndpointIn() {
  const unsigned int number = USB_AUDIO_EP_IN & 0x0f;
  const uint32_t bit = 1u << (number * 2); // the IN endpoints are the even bits

  const uint32_t state = save_and_disable_interrupts();
#if PICO_RP2040
  // the abort flag only works from the B2 revision of the chip on (erratum RP2040-E2)
  const bool canAbort = rp2040_chip_version() >= 2;
#else
  const bool canAbort = true;
#endif
  if (canAbort) {
    // the controller ignores the buffer control of the endpoint from here, and says when it is safe to change it
    // (it is idle at once unless a packet is on the wire, that takes well under a millisecond)
    usb_hw_set->abort = bit;
    for (uint32_t wait = 0; wait < 100000 && !(usb_hw->abort_done & bit); wait++) {
    }
  }
  usb_dpram->ep_buf_ctrl[number].in = 0;
  if (canAbort) {
    usb_hw_clear->abort_done = bit;
    usb_hw_clear->abort = bit;
  }
  // a packet that did go out meanwhile is not reported for the closed stream
  usb_hw_clear->buf_status = bit;
  restore_interrupts(state);
}

bool tud_audio_set_itf_close_EP_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
  (void)rhport;
  (void)p_request;
  streaming_ = false;
  abortEndpointIn();
  return true;
}

// The only entity with controls is the clock: its frequency (the one value) and that it is valid.
bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
  const uint8_t entity = TU_U16_HIGH(p_request->wIndex);
  const uint8_t control = TU_U16_HIGH(p_request->wValue);
  if (entity != USB_AUDIO_ENTITY_CLOCK) {
    return false;
  }

  if (control == AUDIO_CS_CTRL_SAM_FREQ) {
    if (p_request->bRequest == AUDIO_CS_REQ_CUR) {
      audio_control_cur_4_t current;
      current.bCur = USB_AUDIO_SAMPLE_RATE;
      return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &current, sizeof(current));
    }
    if (p_request->bRequest == AUDIO_CS_REQ_RANGE) {
      audio_control_range_4_n_t(1) range;
      range.wNumSubRanges = 1;
      range.subrange[0].bMin = USB_AUDIO_SAMPLE_RATE;
      range.subrange[0].bMax = USB_AUDIO_SAMPLE_RATE;
      range.subrange[0].bRes = 0;
      return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &range, sizeof(range));
    }
    return false;
  }

  if (control == AUDIO_CS_CTRL_CLK_VALID && p_request->bRequest == AUDIO_CS_REQ_CUR) {
    audio_control_cur_1_t valid;
    valid.bCur = 1;
    return tud_audio_buffer_and_schedule_control_xfer(rhport, p_request, &valid, sizeof(valid));
  }
  return false;
}

// The host sets the frequency of the clock before it starts the stream, only the one frequency is accepted.
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *pBuff) {
  (void)rhport;
  const uint8_t entity = TU_U16_HIGH(p_request->wIndex);
  const uint8_t control = TU_U16_HIGH(p_request->wValue);
  if (entity != USB_AUDIO_ENTITY_CLOCK || control != AUDIO_CS_CTRL_SAM_FREQ ||
      p_request->bRequest != AUDIO_CS_REQ_CUR || p_request->wLength != sizeof(audio_control_cur_4_t)) {
    return false;
  }
  return tu_unaligned_read32(pBuff) == USB_AUDIO_SAMPLE_RATE;
}
