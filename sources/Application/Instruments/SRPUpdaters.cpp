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

#include "SRPUpdaters.h"
#include "Foundation/Constants/SineTable.h"
#include "System/Console/Trace.h"
#include <math.h>

//
// Volume Ramp
//

void VolumeRamp::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  speed_ = (speed == 0) ? 0 : fl2fp(speed);
  current_ = fl2fp(start);
}

void VolumeRamp::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      if (current_ < target_) {
        current_ = fp_add(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
        }
      } else {
        current_ = fp_sub(current_, speed_);
        if (current_ < target_) {
          current_ = target_;
        }
      };
    }
  };
}

void VolumeRamp::UpdateSRP(struct RUParams &rup) {
  rup.volumeOffset_ = fp_add(rup.volumeOffset_, current_);
}

//
// FilterCut off ramp
//

void FCRamp::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  speed_ = (speed == 0) ? 0 : fl2fp(speed);
  current_ = fl2fp(start);
}

void FCRamp::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      if (current_ < target_) {
        current_ = fp_add(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
        }
      } else {
        current_ = fp_sub(current_, speed_);
        if (current_ < target_) {
          current_ = target_;
        }
      };
    }
  };
}

void FCRamp::UpdateSRP(struct RUParams &rup) {
  rup.cutOffset_ = fp_add(rup.cutOffset_, current_);
}

//
// Filter Resonance ramp
//

void FRRamp::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  speed_ = (speed == 0) ? 0 : fl2fp(speed);
  current_ = fl2fp(start);
}

void FRRamp::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      if (current_ < target_) {
        current_ = fp_add(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
        }
      } else {
        current_ = fp_sub(current_, speed_);
        if (current_ < target_) {
          current_ = target_;
        }
      };
    }
  };
}

void FRRamp::UpdateSRP(struct RUParams &rup) {
  rup.resOffset_ = fp_add(rup.resOffset_, current_);
}

//
// Speed/Frequency Ramp
//

void LogSpeedRamp::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  current_ = fl2fp(start);
  if (target_ > current_) {
    speed_ = fl2fp(speed);
  } else {
    if (speed == 0) {
      speed_ = 0;
    } else {
      speed_ = fl2fp(1.0F / speed);
    }
  }
}

float LogSpeedRamp::GetCurrent() {
  return fp2fl(current_);
}

void LogSpeedRamp::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      //			if (current_<target_) {
      if (speed_ > FP_ONE) {
        current_ = fp_mul(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
          speed_ = 0;
        }
      } else {
        if (current_ > target_) {
          current_ = fp_mul_coef(current_, speed_);
          if (current_ < target_) {
            current_ = target_;
          }
        }
      }
    }
  }
}

void LogSpeedRamp::UpdateSRP(struct RUParams &rup) {
  rup.speedOffset_ = fp_mul(rup.speedOffset_, current_);
  //	Trace::Debug("Log: current=%f,offset
  // now=%f",fp2fl(current_),fp2fl(rup.speedOffset_)) ;
}

//
// Linear Speed/Frequency Ramp
//

void LinSpeedRamp::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  current_ = fl2fp(start);

  speed_ = (speed == 0) ? 0 : fl2fp(speed);
}

void LinSpeedRamp::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      if (current_ < target_) {
        current_ = fp_add(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
        }
      } else {
        if (current_ > target_) {
          current_ = fp_sub(current_, speed_);
          if (current_ < target_) {
            current_ = target_;
          }
        }
      };
    }
  };
}

void LinSpeedRamp::UpdateSRP(struct RUParams &rup) {
  rup.speedOffset_ = fp_mul(rup.speedOffset_, current_);
}

//
// Panner
//

void Panner::SetData(float target, float speed, float start) {
  target_ = fl2fp(target);
  current_ = fl2fp(start);

  speed_ = (speed == 0) ? 0 : fl2fp(speed);
}

void Panner::Trigger(bool tableTick) {
  if (!tableTick) {
    if (speed_ == 0) {
      current_ = target_;
    } else {
      if (current_ < target_) {
        current_ = fp_add(current_, speed_);
        if (current_ > target_) {
          current_ = target_;
        }
      } else {
        if (current_ > target_) {
          current_ = fp_sub(current_, speed_);
          if (current_ < target_) {
            current_ = target_;
          }
        }
      };
    }
  };
}

void Panner::UpdateSRP(struct RUParams &rup) {
  rup.panOffset_ = fp_add(rup.panOffset_, current_);
}

//
// Arpegiator
//

void Arp::SetData(uint32_t value) {
  int arp = value;
  int position = 0;
  arp_[0] = 0;
  for (int i = 0; i < 4; i++) {
    arp_[4 - i] = (arp & 0xF);
    if ((arp_[4 - i] != 0) && (position == 0)) {
      // arp_ only has indices 0..4, 5 would read past the array
      position = (i == 0) ? 4 : 5 - i;
    }
    arp = (arp & 0xFFF0) >> 4;
  }
  arpLength_ = position;
  arpPosition_ = 0;
  current_ = fl2fp(1.0);
}

void Arp::Trigger(bool tableTick) {

  if (!tableTick)
    return;
  if (arpLength_ > 0) {
    arpPosition_++;
    if (arpPosition_ > arpLength_ || arpPosition_ >= sizeof(arp_)) {
      arpPosition_ = 0;
    };
    // single precision: avoids soft-float double pow in the tick path
    current_ = fl2fp(powf(2.0f, (arp_[arpPosition_] & 0xF) / 12.0f));
  }
}

void Arp::UpdateSRP(struct RUParams &rup) {
  rup.speedOffset_ = fp_mul(rup.speedOffset_, current_);
}

//
// Vibrato
//

void Vibrato::SetData(uint8_t rate, uint8_t depth) {
  // lower 8 bits: depth, upper 8 bits: speed
  depth_ = depth;
  rate_ = 1 + (rate << 4);

  // reset output and phase
  phase_ = 0;
  current_ = FP_ONE;
}

void Vibrato::Trigger(bool tableTick) {

  // step the lfo phase
  phase_ += rate_;
  // sine is i16, depth u8 -> 23 bit value, shifted down by 10 bits gives a
  // range of 13 bits (~±0.26 -> four semitones)
  current_ = FP_ONE + ((sine_i16_interpolated_64(phase_) * depth_) >> 10);
}

void Vibrato::UpdateSRP(struct RUParams &rup) {
  rup.speedOffset_ = fp_mul(rup.speedOffset_, current_);
}
