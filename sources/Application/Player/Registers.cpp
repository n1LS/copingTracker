/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "Registers.h"
#include <string.h>

uint8_t Registers::banks_[REGISTER_BANKS][REGISTERS_PER_BANK];

void Registers::Clear() {
  memset(banks_, 0, sizeof(banks_));
}

uint8_t Registers::Get(int bank, int reg) {
  if (bank < 0 || bank >= REGISTER_BANKS || reg < 0 || reg >= REGISTERS_PER_BANK) {
    return 0;
  }
  return banks_[bank][reg];
}

void Registers::Set(int bank, int reg, uint8_t value) {
  if (bank < 0 || bank >= REGISTER_BANKS || reg < 0 || reg >= REGISTERS_PER_BANK) {
    return;
  }
  banks_[bank][reg] = value;
}

bool Registers::IsRegisterCommand(Token command) {
  const uint16_t c = command.raw();
  return c >= Token::InstrumentCommandRegisterAdd && c <= Token::InstrumentCommandRegisterIfNotEqual;
}

bool Registers::IsConditional(Token command) {
  const uint16_t c = command.raw();
  return c >= Token::InstrumentCommandRegisterIfGreater && c <= Token::InstrumentCommandRegisterIfNotEqual;
}

int Registers::bank(int digit, int localBank) {
  if (digit == 0) {
    return localBank;
  }
  if (digit >= 1 && digit <= 8) {
    return digit;
  }
  if (digit == 0xF) {
    return REGISTER_BANK_FLOW;
  }
  return -1;
}

Registers::Result Registers::Execute(Token command, uint16_t param, int localBank) {
  if (!IsRegisterCommand(command)) {
    return NotRegisterCommand;
  }
  const int b = bank((param >> 12) & 0xF, localBank);
  if (b < 0 || localBank < 0 || localBank >= REGISTER_BANKS) {
    return Done;
  }
  uint8_t &reg = banks_[b][(param >> 8) & 0xF];
  const uint8_t value = param & 0xFF;

  switch (command) {
    case Token::InstrumentCommandRegisterAdd:
      reg = static_cast<uint8_t>(reg + value);
      break;
    case Token::InstrumentCommandRegisterSub:
      reg = static_cast<uint8_t>(reg - value);
      break;
    case Token::InstrumentCommandRegisterMul:
      reg = static_cast<uint8_t>(reg * value);
      break;
    case Token::InstrumentCommandRegisterDiv:
      reg = value == 0 ? 0xFF : static_cast<uint8_t>(reg / value);
      break;
    case Token::InstrumentCommandRegisterSet:
      reg = value;
      break;
    case Token::InstrumentCommandRegisterCopy:
      {
        const int target = bank((param >> 4) & 0xF, localBank);
        if (target >= 0) {
          banks_[target][param & 0xF] = reg;
        }
        break;
      }
    case Token::InstrumentCommandRegisterIfGreater:
      return reg > value ? ConditionTrue : ConditionFalse;
    case Token::InstrumentCommandRegisterIfLess:
      return reg < value ? ConditionTrue : ConditionFalse;
    case Token::InstrumentCommandRegisterIfEqual:
      return reg == value ? ConditionTrue : ConditionFalse;
    case Token::InstrumentCommandRegisterIfNotEqual:
      return reg != value ? ConditionTrue : ConditionFalse;
    default:
      break;
  }
  return Done;
}
