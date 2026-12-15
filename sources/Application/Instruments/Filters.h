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

/****************************
some wanabe filter code by Beausoleil S Guillemette
hope it will work :D
[2006-09-25 .. 2006-09-30]
****************************/

/*-------------------------------------------
some useful abstract info:
 there are 8 filters, one per voice. each filter
 is stereo, so there are 2 height and speed vars.
 The filters are static/globals, so that when
 calling the action can be resumed when calling
 buffer rendering again (removing clics)
-------------------------------------------*/

#ifndef _FILTERS_H_
#define _FILTERS_H_

#include "Application/Utils/fixed.h"
#include <stdint.h>

// off is first, it is the default and passes the signal untouched
enum FilterMode : uint8_t {
  FM_OFF = 0,
  FM_ORIGINAL,
  FM_BASSY, // Same as normal but with a new frequency mapping
  FM_SCREAM,
  FM_LAST
};

static const char *const FilterModeNames[FM_LAST] = {"off", "orignal", "bassy", "screamo"};

// only a lowpass is implemented
typedef struct filter_t {
  fixed height[2];
  fixed speed[2];
  fixed hipdelay[2];
  fixed parm1 = -FP_ONE; // cutoff the coefficients were computed for, invalid so the first update computes
  fixed parm2 = -FP_ONE;
  fixed freq = 0, reso = 0;
  fixed dirt = 0;
  fixed mix = 0;
  bool bassy = false;
  bool active = false; // false when the filter lets everything pass
  bool boost = false;  // screamo non-linearity

  void reset() {
    height[0] = height[1] = 0;
    speed[0] = speed[1] = 0;
    hipdelay[0] = hipdelay[1] = 0;
  }
} filter_t;

// computes the coefficients and the active / boost flags, mix is 0..255. Per buffer or tick, never per sample
void filter_update(filter_t &flt, fixed cutoff, fixed resonance, uint8_t mix, uint8_t mode);

// one filter step of one channel (state index 0 or 1)
static inline fixed filter_step(filter_t &flt, int i, fixed in) {
  const fixed f_s = FP_ONE - FP_ONE / 3;
  fixed mixInv = FP_ONE - flt.mix;
  fixed lpin = fp_mul_coef(in, mixInv);
  fixed hpin = -fp_mul_coef(in, flt.mix);

  fixed difr = fp_sub(lpin, flt.height[i]);

  // introduce non-linearity if screamin'
  if (flt.boost) {
    if (flt.speed[i] < -FP_ONE) {
      flt.speed[i] = -f_s;
    } else if (flt.speed[i] > FP_ONE) {
      flt.speed[i] = f_s;
    }
    flt.speed[i] = fp_mul(flt.speed[i], flt.dirt);
  }

  flt.speed[i] = fp_mul_coef(flt.speed[i], flt.reso); // mul by res, it's some kind of inertia
  // mul by cutoff, less cutoff = no sound, so it's better not be 0
  flt.speed[i] = fp_add(flt.speed[i], fp_mul_coef(difr, flt.freq));

  flt.height[i] += flt.speed[i];
  flt.height[i] += flt.hipdelay[i] - hpin;
  flt.hipdelay[i] = hpin;
  return flt.height[i];
}

#endif
