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

#include "Filters.h"
#include "config/AudioConstants.h"
#include <math.h>

void filter_update(filter_t &flt, fixed cutoff, fixed resonance, uint8_t mix, uint8_t mode) {
  const bool bassy = (mode == FM_BASSY);

  flt.dirt = fp_mul(i2fp(100), i2fp(1) - cutoff) + fp_mul(i2fp(5000), cutoff);
  flt.mix = fp_mul(i2fp(mix), fl2fp(1.0f / 255));
  flt.boost = (mode == FM_SCREAM);
  flt.active = (mode != FM_OFF) && ((cutoff < i2fp(1)) || (resonance > i2fp(0)));

  if (cutoff != flt.parm1 || bassy != flt.bassy) {
    flt.parm1 = cutoff;
    flt.bassy = bassy;
    // adjust parm to get the most of the parameters, as the fx are more useful
    // with near-limit parameters.
    if (bassy) {
      // maps the absolute cutoff computed below into the 0..1 normalised
      // range flt.freq is expressed in, so it tracks the engine sample rate.
      // the division happens in float, 1 / NYQUIST_HZ alone is below one fixed point step
      static const fixed fpZeroSix = fl2fp(0.6f);
      static const fixed fpThreeOne = fl2fp(3.1f);

      fixed power = fp_add(fpZeroSix, fp_mul(cutoff, fpThreeOne));
      flt.freq = fl2fp(pow(10.0f, fp2fl(power)) / NYQUIST_HZ);
    } else {
      flt.freq = fp_mul(cutoff, cutoff); // 0 - .5 - 1   =>   0 - .25 - 1
    }
  }

  if (resonance != flt.parm2) {
    flt.parm2 = resonance;
    flt.reso = i2fp(1) - resonance;
    flt.reso = fp_sub(fl2fp(1.f), fp_mul(flt.reso, fp_mul(flt.reso, flt.reso))); // 0 - .5 - 1   =>   0 - .93 - 1
  }
}
