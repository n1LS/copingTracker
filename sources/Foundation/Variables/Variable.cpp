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

#include "Variable.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "System/Console/Trace.h"
#include "System/Console/n_assert.h"
#include <System/Console/nanoprintf.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Variable::Variable(Token id, float value) : id_(id), listSize_(0), list_(nullptr) {
  value_.float_ = value;
  NAssert(GetVariableDefault(id).float_ == value); // the constructor value has to match the Token's table default
  type_ = Float;
}

Variable::Variable(Token id, int value) : id_(id), listSize_(0), list_(nullptr) {
  value_.int_ = value;
  NAssert(GetVariableDefault(id).int_ == value);
  type_ = Integer;
}

Variable::Variable(Token id, bool value) : id_(id), listSize_(0), list_(nullptr) {
  value_.bool_ = value;
  NAssert(GetVariableDefault(id).bool_ == value);
  type_ = Bool;
}

Variable::Variable(Token id, const char *const *list, int size, int index) : id_(id), listSize_(size), list_(list) {
  value_.index_ = index;
  NAssert(GetVariableDefault(id).index_ == index);
  type_ = CharList;
}

Variable::~Variable() {};

VariableType Variable::GetType() {
  return type_;
}

Token Variable::GetToken() {
  return id_;
}

const char *Variable::GetName() {
  return Token(id_).c_str();
}

void Variable::SetFloat(float value, bool notify) {
  switch (type_) {
    case Float:
      value_.float_ = value;
      break;
    case Integer:
      value_.int_ = int(value);
      break;
    case Bool:
      value_.bool_ = bool(value != 0);
      break;
    case CharList:
      value_.index_ = int(value);
      break;
    case String:
      char buf[10];
      npf_snprintf(buf, sizeof(buf), "%f", value);
      setStringValue(buf);
      break;
  };
  if (notify) {
    onChange();
  }
}

void Variable::SetInt(int value, bool notify) {
  switch (type_) {
    case Float:
      value_.float_ = float(value);
      break;
    case Integer:
      value_.int_ = value;
      break;
    case Bool:
      value_.bool_ = bool(value != 0);
      break;
    case CharList:
      value_.index_ = value;
      break;
    case String:
      char buf[10];
      npf_snprintf(buf, sizeof(buf), "%d", value);
      setStringValue(buf);
      break;
  };
  if (notify) {
    onChange();
  }
}

void Variable::SetBool(bool value, bool notify) {
  switch (type_) {
    case Float:
      value_.float_ = float(value);
      break;
    case Integer:
      value_.int_ = int(value);
      break;
    case Bool:
      value_.bool_ = value;
      break;
    case CharList:
      value_.index_ = int(value);
      break;
    case String:
      setStringValue(value ? "true" : "false");
      break;
  };
  if (notify) {
    onChange();
  }
}

float Variable::GetFloat() {
  switch (type_) {
    case Float:
      return value_.float_;
    case Integer:
      return float(value_.int_);
    case Bool:
      return float(value_.bool_);
    case CharList:
      return float(value_.index_);
    case String:
      return float(atof(list_.string->c_str()));
  };
  return 0.0f;
}

int Variable::GetInt() {
  switch (type_) {
    case Float:
      return int(value_.float_);
    case Integer:
      return value_.int_;
    case Bool:
      return int(value_.bool_);
    case CharList:
      return value_.index_;
    case String:
      return atoi(list_.string->c_str());
  };
  return 0;
}

bool Variable::GetBool() {
  switch (type_) {
    case Float:
      return bool(value_.float_ != 0);
    case Integer:
      return bool(value_.int_ != 0);
    case Bool:
      return value_.bool_;
    case CharList:
      return bool(value_.index_ != 0);
    case String:
      return false;
  };
  return false;
}

void Variable::SetString(const char *string, bool notify) {
  NAssert(string);
  switch (type_) {
    case Float:
      value_.float_ = float(atof(string));
      break;
    case Integer:
      value_.int_ = atoi(string);
      break;
    case Bool:
      value_.bool_ = (!strcmp("false", string) ? false : true);
      break;
    case String:
      setStringValue(string);
      break;
    case CharList:
      value_.index_ = -1;
      for (int i = 0; i < listSize_; i++) {
        if (list_.list[i]) {
          if (strcasecmp(string, list_.list[i]) == 0) {
            value_.index_ = i;
            break;
          }
        }
      };
      break;
  };
  if (notify) {
    onChange();
  }
}

etl::string<MAX_VARIABLE_STRING_LENGTH> Variable::GetString() {
  char buf[MAX_VARIABLE_STRING_LENGTH];
  switch (type_) {
    // !!! NOTE !!! we don't want to enable nanoprintf's float support so we just
    // cast to int here because we don't really display floats anyway
    case Float:
      npf_snprintf(buf, sizeof(buf), "%f", (int)value_.float_);
      break;
    case Integer:
      npf_snprintf(buf, sizeof(buf), "%d", value_.int_);
      break;
    case Bool:
      npf_snprintf(buf, sizeof(buf), "%s", value_.bool_ ? char_symbol_indicatorFull_s : " ");
      break;
    case String:
      if (list_.string) {
        return etl::string<MAX_VARIABLE_STRING_LENGTH>(list_.string->c_str());
      }
      return "";
    case CharList:
      if ((value_.index_ < 0) || (value_.index_ >= listSize_)) {
        return "";
      } else {
        return list_.list[value_.index_];
      }
      break;
  };

  return etl::string<MAX_VARIABLE_STRING_LENGTH>(buf, etl::strlen(buf));
}

etl::string<MAX_VARIABLE_STRING_LENGTH> Variable::GetPersistenceString() {
  char buf[MAX_VARIABLE_STRING_LENGTH];
  switch (type_) {
    // !!! NOTE !!! we don't want to enable nanoprintf's float support so we just
    // cast to int here because we don't really display floats anyway
    case Float:
      npf_snprintf(buf, sizeof(buf), "%f", (int)value_.float_);
      break;
    case Integer:
      npf_snprintf(buf, sizeof(buf), "%d", value_.int_);
      break;
    case Bool:
      npf_snprintf(buf, sizeof(buf), "%s", value_.bool_ ? "true" : "false");
      break;
    case String:
      if (list_.string) {
        return etl::string<MAX_VARIABLE_STRING_LENGTH>(list_.string->c_str());
      }
      return "";
    case CharList:
      if ((value_.index_ < 0) || (value_.index_ >= listSize_)) {
        return "";
      } else {
        return list_.list[value_.index_];
      }
      break;
  };

  return etl::string<MAX_VARIABLE_STRING_LENGTH>(buf, etl::strlen(buf));
}

void Variable::CopyFrom(Variable &other) {
  type_ = other.type_;
  value_ = other.value_;
  list_ = other.list_;
  listSize_ = other.listSize_;
  onChange();
}

const char *const *Variable::GetListPointer() {
  NAssert(type_ == CharList);
  return list_.list;
}

uint8_t Variable::GetListSize() {
  NAssert(type_ == CharList);
  return listSize_;
}

void Variable::Reset() {
  const ValueType def = GetVariableDefault(id_);
  switch (type_) {

    case Float:
      value_.float_ = def.float_;
      break;
    case Integer:
      value_.int_ = def.int_;
      break;
    case Bool:
      value_.bool_ = def.bool_;
      break;
    case CharList:
      value_.index_ = def.index_;
      break;
    case String:
      // TODO: Check if this may be needed in the future, not used at this time
      setStringValue("");
      break;
  }
  onChange();
}

void Variable::setStringValue(const char *value) {
  NAssert(list_.string != nullptr);
  list_.string->assign(value);
}

bool Variable::IsModified() {
  const ValueType def = GetVariableDefault(id_);
  switch (type_) {
    case Float:
      return value_.float_ != def.float_;
    case Integer:
      return value_.int_ != def.int_;
    case Bool:
      return value_.bool_ != def.bool_;
    case CharList:
      return value_.index_ != def.index_;
    case String:
      // For string types, just compare against empty string
      return (list_.string != nullptr) && (list_.string->size() > 0);
  }
  return false;
}
