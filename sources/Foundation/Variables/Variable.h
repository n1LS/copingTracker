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

#ifndef _VARIABLE_H_
#define _VARIABLE_H_

#include "Externals/etl/include/etl/string.h"
#include "Foundation/Types/Types.h"

#define VAR_OFF -1

static const int MAX_VARIABLE_STRING_LENGTH = 40;

typedef union ListType {
  const char *const *list;
  etl::istring *string;
} ListType;

typedef union ValueType {
  int int_;
  float float_;
  bool bool_;
  int index_;
} ValueType;

typedef enum VariableType : uint8_t { Integer, Float, Bool, CharList, String } VariableType;

// Default values are not stored per Variable. They live in a const table indexed by Token. The table is defined by
// the application (Application/Model/VariableDefaults.cpp) because it needs the application's default constants.
// A Token that is not in the table defaults to 0. A Token must have one default, shared by all its Variables.
ValueType GetVariableDefault(Token id);

class Variable {

public:
  Variable(Token id, int value = 0);
  Variable(Token id, float value = 0.0f);
  Variable(Token id, bool value = false);
  Variable(Token id, const char *value) = delete; // Use StringVariable
  Variable(Token id, const char *const *list, int size, int index = -1);

  virtual ~Variable();

  Token GetToken();
  const char *GetName();

  VariableType GetType();
  void SetInt(int value, bool notify = true);
  int GetInt();
  void SetFloat(float value, bool notify = true);
  float GetFloat();
  virtual void SetString(const char *string, bool notify = true);
  virtual etl::string<MAX_VARIABLE_STRING_LENGTH> GetString();
  virtual etl::string<MAX_VARIABLE_STRING_LENGTH> GetPersistenceString();
  void SetBool(bool value, bool notify = true);
  bool GetBool();
  virtual void CopyFrom(Variable &other);
  // Not very clean !
  uint8_t GetListSize();
  const char *const *GetListPointer();
  virtual void Reset();

  // Check if the current value differs from the default value
  virtual bool IsModified();

  // A variable that is not persistent is left out when saving. For variables that only hook other state into the
  // variable handling (reset, modified check, clone) and have no value of their own to save. A virtual and no flag,
  // a flag would grow every Variable by 4 bytes (padding).
  virtual bool IsPersistent() {
    return true;
  }

protected:
  virtual void onChange() {};
  void setStringValue(const char *value);

  ValueType value_; // 4

  Token id_;             // 2
  VariableType type_;    // 1
  uint8_t listSize_ = 0; // 1

  // list_ and stringValue_ are mutually exclusive:
  // list_ is only used when type_ == CHAR_LIST
  // stringValue_ is only used when type_ == STRING
  ListType list_; // 4
};

#endif
