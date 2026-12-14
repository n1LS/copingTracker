#pragma once

#include "Application/AppWindow.h"
#include "Application/Views/BaseClasses/View.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include "System/System/System.h"
#include <string.h>

constexpr int maxLineWidth = (SCREEN_WIDTH - 6);
constexpr int maxLines = 8;

struct ToastType {
  const char *symbol;
  Color color;
};

enum ToastDuration { quick = 500, regular = 1500, extended = 5000, forever = 65535 };

constexpr ToastType ttInfo = {.symbol = gchar_icon_info_s, .color = Theme::Dialog::Icon::info};
constexpr ToastType ttError = {.symbol = gchar_icon_no_s, .color = Theme::Dialog::Icon::error};
constexpr ToastType ttSuccess = {.symbol = gchar_icon_yes_s, .color = Theme::Dialog::Icon::success};
constexpr ToastType ttWarning = {.symbol = gchar_icon_warning_s, .color = Theme::Dialog::Icon::warning};

class ToastView : public View {
public:
  virtual ~ToastView();

  static void Init(GUIWindow &w, ViewData *viewData);
  static ToastView *GetInstance();

  void Show(const char *text, const ToastType *type, uint32_t msTime);
  void Draw(GUIWindow &w);
  void UpdateTimer();

private:
  static ToastView *instance_;
  char lines_[maxLines][SCREEN_WIDTH + 1];
  ToastType type_ = ttInfo;
  uint32_t dismissTime_ = 0;
  uint32_t animationStartTime_ = 0;
  int32_t lineCount_ = 0;
  int animationOffset_ = 0;
  bool visible_ = false;

  ToastView(GUIWindow &w, ViewData *viewData);
  void WrapText(const char *message);

  // view virtual methods
  virtual void OnFocus() override {};
  virtual void DrawView() override {};
  virtual void AnimationUpdate() override {};
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int tick) override {};
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask) override {};
};