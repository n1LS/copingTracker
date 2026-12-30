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

#include "AppWindow.h"

#include <algorithm>

#ifdef __PICO__
#include "Adapters/copingTracker/system/picoTrackerProjectLoader.h"
#else
#include "Adapters/Host/system/HostProjectLoader.h"
#endif

#include "Application/Commands/ApplicationCommandDispatcher.h"
#include "Application/Commands/EventDispatcher.h"
#include "Application/Instruments/InstrumentBank.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Mixer/MixerService.h"
#include "Application/Model/Mixer.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Player/TablePlayback.h"
#include "Application/Utility/ProjectLoader.h"
#include "Application/Utils/char.h"
#include "Application/Views/BaseClasses/AnimationPool.h"
#include "Application/Views/ViewPool.h"
#include "Application/Views/Views.h"
#include "BaseClasses/View.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "Player/Player.h"
#include "Services/Midi/MidiService.h"
#include "System/Console/Trace.h"
#include "System/FileSystem/FileSystem.h"
#include "System/System/System.h"
#include "UIFramework/Interfaces/I_GUIWindowFactory.h"
#include "Views/UIController.h"
#include <nanoprintf.h>
#include <string.h>

const uint16_t AUTOSAVE_INTERVAL_IN_SECONDS = 1 * 60;

#define MINIMUM_ALLOWED_BATTERY_PERCENTAGE 2

#define MIN_BATT_POWEROFF_SEC 15

AppWindow *instance = 0;

ScreenCharacter AppWindow::_screen[SCREEN_CHARS];
ScreenCharacter AppWindow::_preScreen[SCREEN_CHARS];
color_t AppWindow::_screenColor[SCREEN_CHARS];
color_t AppWindow::_preScreenColor[SCREEN_CHARS];

GUIColor AppWindow::colorPalette_[NUM_COLORS] = {
    GUIColor(0x00, 0x00, 0x00), // 0: black
    GUIColor(0x80, 0x00, 0x00), // 1: dark red
    GUIColor(0x00, 0x80, 0x00), // 2: dark green
    GUIColor(0x80, 0x80, 0x00), // 3: dark yellow
    GUIColor(0x00, 0x00, 0x80), // 4: dark blue
    GUIColor(0x80, 0x00, 0x80), // 5: dark magenta
    GUIColor(0x00, 0x80, 0x80), // 6: dark cyan
    GUIColor(0x80, 0x80, 0x80), // 7: gray
    GUIColor(0xc6, 0xc6, 0xc6), // 8: light gray
    GUIColor(0xFF, 0x00, 0x00), // 9: red
    GUIColor(0x00, 0xFF, 0x00), // 10: green
    GUIColor(0xFF, 0xFF, 0x00), // 11: yellow
    GUIColor(0x00, 0x00, 0xFF), // 12: blue
    GUIColor(0xFF, 0x00, 0xFF), // 13: magenta
    GUIColor(0x00, 0xFF, 0xFF), // 14: cyan
    GUIColor(0xFF, 0xFF, 0xFF), // 15: white
};

// Initialize the animation frame counter
uint32_t AppWindow::animationFrameCounter_ = 0;

// What the pooled views are built with, see poolEntry()
struct ViewPoolContext {
  GUIWindow &window;
  ViewData &viewData;
  I_Observer &observer;
};

template <typename T> static void *constructPooledView(void *memory, void *context) {
  static_assert(alignof(T) <= ViewPool::kAlign, "the pool aligns its views to kAlign");
  auto &c = *static_cast<ViewPoolContext *>(context);
  // the views used to be static (zeroed), members that a constructor does not set must not see the previous view
  memset(memory, 0, sizeof(T));
  T *view = new (memory) T(c.window, &c.viewData);
  view->AddObserver(c.observer);
  return static_cast<View *>(view);
}

template <typename T> static void destructPooledView(void *object) {
  static_cast<T *>(static_cast<View *>(object))->~T();
}

// `parent`s are the views that stay open underneath the view while it is open (the ones it returns to with its state)
template <typename T>
static constexpr ViewPoolEntry poolEntry(ViewType type, ViewType parent0 = VT_BOOT, ViewType parent1 = VT_BOOT,
                                         ViewType parent2 = VT_BOOT) {
  return {
      type,
      static_cast<uint8_t>((parent0 != VT_BOOT ? 1 : 0) + (parent1 != VT_BOOT ? 1 : 0) + (parent2 != VT_BOOT ? 1 : 0)),
      {parent0, parent1, parent2},
      ViewPool::RoundUp(sizeof(T)),
      &constructPooledView<T>,
      &destructPooledView<T>};
}

// Only the views for editing the song (song, chain, phrase, piano roll, table, instrument) and the boot view are
// allocated for good. Every other view is built into the shared pool when it is opened and destroyed when the user
// leaves it. Every view that is reachable from another pooled view and returns to it (device -> theme -> theme import)
// lists that view as parent, the pool is sized for the biggest of these chains.
static constexpr ViewPoolEntry viewPoolTable[] = {
    poolEntry<DeviceView>(VT_DEVICE),
    poolEntry<HelpView>(VT_HELP, VT_DEVICE),
    poolEntry<ThemeView>(VT_THEME, VT_DEVICE),
    poolEntry<ThemeImportView>(VT_THEME_IMPORT, VT_THEME),
    poolEntry<ProjectView>(VT_PROJECT),
    poolEntry<MasterView>(VT_MASTER, VT_PROJECT),
    poolEntry<SelectProjectView>(VT_SELECTPROJECT, VT_PROJECT),
    poolEntry<SampleImportView>(VT_IMPORT, VT_PROJECT, VT_ROMPLER_EDIT),
    poolEntry<SampleEditorView>(VT_SAMPLE_EDITOR, VT_IMPORT, VT_SAMPLE_SLICES, VT_ROMPLER_EDIT),
    poolEntry<SampleSlicesView>(VT_SAMPLE_SLICES),
    poolEntry<RomplerEditView>(VT_ROMPLER_EDIT),
    poolEntry<RomplerPresetView>(VT_ROMPLER_PRESET, VT_ROMPLER_EDIT),
    poolEntry<InstrumentImportView>(VT_INSTRUMENT_IMPORT),
    poolEntry<ModulationView>(VT_MODULATION),
    poolEntry<MixerView>(VT_MIXER),
    poolEntry<GrooveView>(VT_GROOVE),
    poolEntry<RegisterView>(VT_REGISTER),
};
static constexpr size_t viewPoolBytes = ViewPool::RequiredCapacity(viewPoolTable);
static_assert(viewPoolBytes < ViewPool::kInvalid, "the parents of the pooled views are looping or nested too deep");

struct AppWindowViews {
  SongView songView;
  ChainView chainView;
  PhraseView phraseView;
  PianoRollView pianoRollView;
  InstrumentView instrumentView;
  TableView tableView;
  BootView bootView;

  alignas(ViewPool::kAlign) uint8_t poolStorage[viewPoolBytes];
  ViewPoolContext poolContext;
  ViewPool pool;

  void Reset() {
    pool.Clear();
    bootView.Reset();
    songView.Reset();
    chainView.Reset();
    phraseView.Reset();
    tableView.Reset();
    instrumentView.Reset();
  };

  void AddObservers(I_Observer &window) {
    songView.AddObserver(window);
    chainView.AddObserver(window);
    phraseView.AddObserver(window);
    pianoRollView.AddObserver(window);
    instrumentView.AddObserver(window);
    tableView.AddObserver(window);
    bootView.AddObserver(window);

    auto config = Config::GetInstance();
    auto caseVar = (WatchedVariable *)config->FindVariable(Token::VarTextCase);
    caseVar->AddObserver(window);
  };

  // the view that is open for the type (a pooled one is built first), nullptr for a type that is not a view
  View *Open(ViewType type) {
    // the theme selection is the theme view as well
    const ViewType pooled = type == VT_SELECTTHEME ? VT_THEME : type;
    if (pool.Handles(pooled)) {
      View *view = static_cast<View *>(pool.Open(pooled));
      if (!view) {
        Trace::Error("View pool: no room for view %d", static_cast<int>(type));
        pool.Clear();
        view = &songView;
      }
      return view;
    }
    View *fixed = fixedView(type);
    if (fixed) {
      pool.Clear();
    }
    return fixed;
  }

  AppWindowViews(GUIWindow &w, ViewData &viewData, I_Observer &observer)
      : songView(w, &viewData), chainView(w, &viewData), phraseView(w, &viewData), pianoRollView(w, &viewData),
        instrumentView(w, &viewData), tableView(w, &viewData), bootView(w, &viewData),
        poolContext{w, viewData, observer}, pool(poolStorage, sizeof(poolStorage), viewPoolTable,
                                                 sizeof(viewPoolTable) / sizeof(viewPoolTable[0]), &poolContext) {
  }

private:
  View *fixedView(ViewType type) {
    switch (type) {
      case VT_SONG:
        return &songView;
      case VT_CHAIN:
        return &chainView;
      case VT_PHRASE:
        return &phraseView;
      case VT_PIANOROLL:
        return &pianoRollView;
      case VT_INSTRUMENT:
        return &instrumentView;
      case VT_TABLE:
      case VT_TABLE2:
      case VT_TABLE_FLOW:
        return &tableView;
      case VT_BOOT:
        return &bootView;
      default:
        return nullptr;
    }
  }
};

AppWindow *AppWindow::GetInstance() {
  return instance;
}

void AppWindow::defineColor(Token colorCode, GUIColor &color, int paletteIndex) {
  Config *config = Config::GetInstance();
  auto rgbVar = config->FindVariable(colorCode);
  if (rgbVar) {
    const int32_t rgbValue = rgbVar->GetInt();
    uint16_t r, g, b;
    r = (rgbValue >> 16) & 0xFF;
    g = (rgbValue >> 8) & 0xFF;
    b = rgbValue & 0xFF;
    // Always preserve the palette index when updating colors
    color = GUIColor(r, g, b, paletteIndex);
  } else {
    // Even if we don't update the RGB values, ensure the palette index is
    // correct
    color.paletteIndex_ = paletteIndex;
  }
}

AppWindow::AppWindow(I_GUIWindowImp &imp, const char *projectName)
    : GUIWindow(imp), project_(projectName), viewData_(&project_), views_(nullptr), currentView_(nullptr),
      projectLoader_(*this, project_) {

  instance = this;

  // Init all members

  currentView_ = nullptr;
  mask_ = BM_EMPTY;
  lowBatteryMessageShown_ = false;
  sdCardMissing_ = false;
  sdCardMessageShown_ = false;

  npf_snprintf(projectName_, sizeof(projectName_), "%s", projectName);

  EventDispatcher *ed = EventDispatcher::GetInstance();
  ed->SetWindow(this);

  Status::Install(this);

  // Init midi services
  MidiService::GetInstance()->Init();

  UpdateColorsFromConfig();

  // load text CASE Setting
  auto caseVar = Config::GetInstance()->FindVariable(Token::VarTextCase);
  case_ = static_cast<TextCase>(caseVar->GetInt());

  GUIWindow::Clear();

  static AppWindowViews views(*this, viewData_, *this);
  views_ = &views;

  currentView_ = &views_->bootView;
  views_->bootView.SetDirty(true);

  views_->AddObservers(*this);

  memset(_preScreen, 0, SCREEN_CHARS * sizeof(ScreenCharacter));
  memset(_screen, ' ', SCREEN_CHARS * sizeof(ScreenCharacter));
  memset(_screenColor, 0, SCREEN_CHARS);

  ToastView::Init(*this, &viewData_);

  Redraw();

  // there is some sort of race that if we call LoadProject() from here directly
  // causes audio init to fail, so instead set this flag which will then cause
  // LoadProject() to be called from within the next time that AnimationUpdate()
  // is called
  // loadProject_ = true;
}

// Static callback wrapper for SamplePool to notify InstrumentBank
static void OnSampleRemovedFromPool(int removedIndex) {
  AppWindow *window = instance;
  if (window) {
    InstrumentBank *bank = window->GetProject().GetInstrumentBank();
    if (bank) {
      bank->OnSampleRemoved(removedIndex);
    }
  }
}

AppWindow::~AppWindow() {
  MidiService::GetInstance()->Close();
}

void AppWindow::SetSdCardPresent(bool present) {
  sdCardMissing_ = !present;
  SetDirty();
}

void appwindow_set_sdcard_present(bool present) {
  if (instance) {
    instance->SetSdCardPresent(present);
  }
}

void AppWindow::DrawString(int x, int y, const char *string, Font font) {
  if (!string) {
    return;
  }

  for (const char *current = string; *current; ++current, ++x) {
    DrawChar(x, y, *current, font);
  }
}

void AppWindow::DrawChar(int x, int y, char c, Font font, bool transparent) {
  if (y < 0 || y >= SCREEN_HEIGHT || x < 0 || x >= SCREEN_WIDTH) {
    return;
  }

  // repact user settable case, only for text: the codes of the graphic font are glyphs, not letters
  if (font != fGraphic) {
    switch (case_) {
      case tcUpper:
        if (c >= 'a' && c <= 'z') {
          c -= 'a' - 'A';
        }
        break;
      case tcLower:
        if (c >= 'A' && c <= 'Z') {
          c += 'a' - 'A';
        }
        break;
      default:
        break;
    }
  }

  int index = x + SCREEN_WIDTH * y;
  _screen[index].font = font;
  _screen[index].character = c;

  if (transparent) {
    _screenColor[index].fg = color_.fg;
  } else {
    _screenColor[index] = color_;
  }
}

void AppWindow::Clear() {
  color_t base = (color_t){.fg = Theme::View::fg, .bg = Theme::View::bg};

  memset(_screen, 0, SCREEN_CHARS * sizeof(ScreenCharacter));
  memset(_screenColor, base.byte, SCREEN_CHARS);
}

void AppWindow::ClearTextRect(GUIRect r) {
  int x = r.Left();
  int y = r.Top();
  int w = r.Width();
  int h = r.Height();

  // Clamp rectangle to screen bounds.
  if (x < 0) {
    w += x; // Reduce width by the amount we're off-screen
    x = 0;
  }
  if (y < 0) {
    h += y; // Reduce height by the amount we're off-screen
    y = 0;
  }
  if (x + w > SCREEN_WIDTH) {
    w = SCREEN_WIDTH - x;
  }
  if (y + h > SCREEN_HEIGHT) {
    h = SCREEN_HEIGHT - y;
  }

  // Only clear if there's a valid region.
  if (w <= 0 || h <= 0) {
    return;
  }

  ScreenCharacter *st = _screen + x + (SCREEN_WIDTH * y);
  color_t *pr = _screenColor + x + (SCREEN_WIDTH * y);
  for (int i = 0; i < h; i++) {
    for (int j = 0; j < w; j++) {
      st->word = 0;
      st++;
      *pr++ = {.byte = 0};
    }
    st += (SCREEN_WIDTH - w);
    pr += (SCREEN_WIDTH - w);
  }
}

void AppWindow::ForgetTextRect(GUIRect r, Color fg, Color bg) {
  // The cells of this buffer are replayed to the text layer on every flush. They have to be the blank ones the text
  // layer is made to now, or the replay sees a difference and paints the cells over the pixels drawn there.
  const int left = std::max(r.Left(), 0);
  const int top = std::max(r.Top(), 0);
  const int right = std::min(r.Right(), static_cast<int>(SCREEN_WIDTH));
  const int bottom = std::min(r.Bottom(), static_cast<int>(SCREEN_HEIGHT));
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      const int index = x + SCREEN_WIDTH * y;
      _screen[index].word = 0;
      _screenColor[index] = {.fg = fg, .bg = bg};
    }
  }
  GUIWindow::ForgetTextRect(r, fg, bg);
}

static bool isAnimated(ViewTransition type) {
  return type == vtRevealFromLeft || type == vtRevealFromRight || type == vtRevealFromTop ||
         type == vtRevealFromBottom || type == vtRevealFromCenter || type == vtCollapse;
}

// Center reveal opens a window that grows from the focus rect the old view had to the full screen and shows the new
// view. Collapse closes the window again onto the focus rect of the last center reveal and shows the old view inside
// it. Nothing is scaled, both views stay at their own positions.
void AppWindow::FlushWindow() {
  const bool reveal = transitionType_ == vtRevealFromCenter;
  const int step = transitionFrame_ + 1;
  const int steps = VIEW_TRANSITION_FRAMES + 1;

  // the origin is the remembered focus rect, the center of the screen when there is none
  int ol = originRect_.Left();
  int ot = originRect_.Top();
  int orr = ol + originRect_.Width();
  int ob = ot + originRect_.Height();
  if (originRect_.Width() <= 0 || originRect_.Height() <= 0 || ol < 0 || ot < 0 || orr > SCREEN_WIDTH ||
      ob > SCREEN_HEIGHT) {
    ol = orr = SCREEN_WIDTH / 2;
    ot = ob = SCREEN_HEIGHT / 2;
  }

  // the visible window, right and bottom are exclusive. It is the origin at 0 and the screen at steps.
  const int grown = reveal ? step : steps - step;
  const int left = ol - ol * grown / steps;
  const int top = ot - ot * grown / steps;
  const int right = orr + (SCREEN_WIDTH - orr) * grown / steps;
  const int bottom = ob + (SCREEN_HEIGHT - ob) * grown / steps;

  for (int y = 0; y < SCREEN_HEIGHT; y++) {
    for (int x = 0; x < SCREEN_WIDTH; x++) {
      const bool inside = x >= left && x < right && y >= top && y < bottom;
      const bool isNew = (inside == reveal);
      const int index = x + y * SCREEN_WIDTH;
      const ScreenCharacter *c = isNew ? _screen + index : _preScreen + index;
      const color_t *color = isNew ? _screenColor + index : _preScreenColor + index;
      GUIWindow::SetColor(color->fg);
      GUIWindow::SetBackgroundColor(color->bg);
      GUIWindow::DrawChar(x, y, c->character, c->font);
    }
  }
}

// Directional transitions push the old view out while the new one slides in from the named side. The old view is the
// snapshot taken when the switch happened, the offset grows by an equal step each frame.
void AppWindow::FlushPush() {
  const bool horizontal = transitionType_ == vtRevealFromLeft || transitionType_ == vtRevealFromRight;
  const bool fromStart = transitionType_ == vtRevealFromLeft || transitionType_ == vtRevealFromTop;
  const int extent = horizontal ? SCREEN_WIDTH : SCREEN_HEIGHT;
  // how much of the new view is visible
  const int shown = extent * (transitionFrame_ + 1) / (VIEW_TRANSITION_FRAMES + 1);

  for (int y = 0; y < SCREEN_HEIGHT; y++) {
    for (int x = 0; x < SCREEN_WIDTH; x++) {
      const int pos = horizontal ? x : y;
      bool isNew;
      int source;
      if (fromStart) {
        isNew = pos < shown;
        source = isNew ? pos + extent - shown : pos - shown;
      } else {
        isNew = pos >= extent - shown;
        source = isNew ? pos - (extent - shown) : pos + shown;
      }
      const int sx = horizontal ? source : x;
      const int sy = horizontal ? y : source;
      const int index = sx + sy * SCREEN_WIDTH;
      const ScreenCharacter *c = isNew ? _screen + index : _preScreen + index;
      const color_t *color = isNew ? _screenColor + index : _preScreenColor + index;
      GUIWindow::SetColor(color->fg);
      GUIWindow::SetBackgroundColor(color->bg);
      GUIWindow::DrawChar(x, y, c->character, c->font);
    }
  }
}

void AppWindow::FlushTransition() {
  if (transitionType_ == vtRevealFromCenter || transitionType_ == vtCollapse) {
    FlushWindow();
    return;
  }
  if (transitionType_ != vtDissolve) {
    FlushPush();
    return;
  }
  for (int y = 0; y < SCREEN_HEIGHT; y++) {
    for (int x = 0; x < SCREEN_WIDTH; x++) {
      ScreenCharacter *current = _screen + y * SCREEN_WIDTH + x;
      color_t *currentColor = _screenColor + y * SCREEN_WIDTH + x;
      GUIPoint pos = {x, y};
      bool draw = ((x & 1) == 0 && (y & 1) == 0) || (transitionFrame_ >= 1 && (x & 1) == 1 && (y & 1) == 1);
      if (draw) {
        GUIWindow::SetColor(currentColor->fg);
        GUIWindow::SetBackgroundColor(currentColor->bg);
        GUIWindow::DrawChar(pos.x_, pos.y_, current->character, current->font);
      }
    }
  }
}

//
// Flush current screen to display
//
void AppWindow::Flush() {
  // draw the ToastView, it handles its own visibility
  ToastView::GetInstance()->Draw(*this);

  Lock();

  // Start with an invalid color to force color setting on first character
  Color currentFG = (Color)-1;
  Color currentBG = (Color)-1;
  GUIPoint pos(0, 0);

  ScreenCharacter *current = _screen;
  color_t *currentColor = _screenColor;

  if (transitionType_ != vtNone) {
    FlushTransition();
  } else {
    // the animations are drawn over the view only for this flush, the screen is put back after it. A modal hides them.
    const bool animate = !currentView_->HasModalView();
    if (animate) {
      AnimationPool::Apply(_screen, SCREEN_WIDTH, SCREEN_HEIGHT);
    }
    // regular drawing
    for (int y = 0; y < SCREEN_HEIGHT; y++) {
      pos = {0, y};
      for (int x = 0; x < SCREEN_WIDTH; x++, current++, currentColor++, pos.x_++) {
        // Extract invert flag from properties
        Color fg = (Color)currentColor->fg;
        Color bg = (Color)currentColor->bg;

        // Extract color index from properties and check if it's different from
        // current color
        if (fg != currentFG) {
          currentFG = fg;
          GUIWindow::SetColor(fg);
        }

        if (bg != currentBG) {
          currentBG = bg;
          GUIWindow::SetBackgroundColor(bg);
        }

        GUIWindow::DrawChar(pos.x_, pos.y_, current->character, (Font)current->font);
      }
    }
    if (animate) {
      AnimationPool::Restore();
    }
  }

  GUIWindow::SetFocusRect(currentView_->GetFocusRect());
  // the focus rect keeps moving with the view while it transitions in, and the
  // redraw after it changes the colors under the focus once more
  if (transitionType_ != vtNone || snapFocusAfterTransition_) {
    GUIWindow::SnapFocusRect();
    snapFocusAfterTransition_ = false;
  }

  GUIWindow::Flush();

  Unlock();

  // skip flipping during transitions
  if (transitionType_ != vtNone) {
    const int lastFrame = isAnimated(transitionType_) ? VIEW_TRANSITION_FRAMES - 1 : 1;
    if (transitionFrame_ < lastFrame) {
      transitionFrame_++;
    } else {
      transitionType_ = vtNone;
      redrawAfterTransition_ = true;
    }
    return;
  }
}

// ============================================================================
// ProjectLoaderProtocol implementation
// ============================================================================

void AppWindow::onLoadPhaseAComplete() {
  // Phase A completed — the project is loaded into memory and samples are
  // being loaded asynchronously. BootView is already showing.
}

void AppWindow::onLoadProgress(uint32_t index, uint32_t total, const char *message) {
  // Progress is polled from BootView via GetProjectLoadProgress()
  (void)index;
  (void)total;
  (void)message;
}

void AppWindow::onLoadPhaseCComplete(bool success, const char *projectName) {
  // Phase C: view-level completion work after sample loading
  // do not trigger that if loading the default project failed otherwise we end up in a loop
  if (!success) {
    if (strcmp(projectName, UNNAMED_PROJECT_NAME) == 0) {
      // TODO nILS: Loading the default project failed. We need to create a new one and stop.
      return;
    }

    Trace::Error("Failed to load project '%s'. Waiting for key press to load untitled", projectName);
    npf_snprintf(projectName_, sizeof(projectName_), "%s", projectName);
    awaitingProjectLoadAck_ = true;

    char buffer[32];
    npf_snprintf(buffer, sizeof(buffer), "\"%s\"", projectName);
    MessageBox *mb = MessageBox::Create(views_->bootView, "Project load failed", "Invalid Project:", buffer, MBBF_OK);
    views_->bootView.DoModal(mb);
    return;
  }

  Player *player = Player::GetInstance();
  Project *project = &project_;

  // Register callback to update instruments when samples are removed
  SamplePool::SetSampleRemovedCallback(&OnSampleRemovedFromPool);

  WatchedVariable::Disable();

  // Register as an observer of the project name variable
  Variable *projectNameVar = project->FindVariable(Token::VarProjectName);
  if (projectNameVar) {
    WatchedVariable *watchedVar = (WatchedVariable *)projectNameVar;
    if (watchedVar) {
      watchedVar->RemoveObserver(*this);
      watchedVar->AddObserver(*this);
      project->GetProjectName(projectName_);
    }
  }

  WatchedVariable::Enable();

  // Update view data
  viewData_.Load(project);

  if (views_) {
    views_->Reset();
  }

  bool playerOK = true;
  if (!playerInitialized_) {
    playerOK = player->Init(project, &viewData_);
    player->AddObserver(*this);
    playerInitialized_ = true;
  } else {
    player->BindProject(project, &viewData_);
  }

  UIController *controller = UIController::GetInstance();
  controller->Init(project, &viewData_);

  views_->pool.Clear();
  currentView_ = &views_->songView;
  AnimationPool::SetOwner(currentView_);
  currentView_->OnFocus();

  if (!playerOK) {
    MessageBox *mb = MessageBox::Create(views_->songView, "Audio", "Failed to initialize audio", MBBF_OK);
    views_->songView.DoModal(mb);
  }

  if (currentView_) {
    currentView_->SetDirty(true);
    SetDirty();
  }

  // The load is complete; clear the "About to load project" status that was
  // printed during Phase A (Project::Load()). This prevents the stale message
  // from persisting in the frame buffer and randomly reappearing on screen.
  Status::Set("");
}

LoadProjectResult AppWindow::LoadProject(const char *projectName) {
  if (projectLoader_.LoadProject(projectName, createProjectOnLoad_)) {
    createProjectOnLoad_ = false;
    return LoadProjectResult::LOAD_OK;
  }
  return LoadProjectResult::LOAD_FAILED;
}

AppWindow *AppWindow::Create(GUICreateWindowParams &params, const char *projectName) {
  I_GUIWindowImp &imp = I_GUIWindowFactory::GetInstance()->CreateWindowImp(params);
  alignas(AppWindow) static char appWindowMemBuf[sizeof(AppWindow)];
  AppWindow *w = new (appWindowMemBuf) AppWindow(imp, projectName);
  return w;
}

void AppWindow::SetDirty() {
  if (currentView_) {
    currentView_->SetDirty(true);
  }
}

bool AppWindow::IsProjectLoadInProgress() const {
  return projectLoader_.IsLoadInProgress();
}

void AppWindow::GetProjectLoadProgress(uint32_t *index, uint32_t *total, char *msgBuf, size_t bufSize) const {
  picoTrackerProjectLoader::GetProgress(index, total, msgBuf, bufSize);
}

void AppWindow::UpdateColorsFromConfig() {
  // now assign custom colors if they have been set device config
  defineColor(Token::VarColor_0, colorPalette_[0], 0);
  defineColor(Token::VarColor_1, colorPalette_[1], 1);
  defineColor(Token::VarColor_2, colorPalette_[2], 2);
  defineColor(Token::VarColor_3, colorPalette_[3], 3);
  defineColor(Token::VarColor_4, colorPalette_[4], 4);
  defineColor(Token::VarColor_5, colorPalette_[5], 5);
  defineColor(Token::VarColor_6, colorPalette_[6], 6);
  defineColor(Token::VarColor_7, colorPalette_[7], 7);
  defineColor(Token::VarColor_8, colorPalette_[8], 8);
  defineColor(Token::VarColor_9, colorPalette_[9], 9);
  defineColor(Token::VarColor_A, colorPalette_[10], 10);
  defineColor(Token::VarColor_B, colorPalette_[11], 11);
  defineColor(Token::VarColor_C, colorPalette_[12], 12);
  defineColor(Token::VarColor_D, colorPalette_[13], 13);
  defineColor(Token::VarColor_E, colorPalette_[14], 14);
  defineColor(Token::VarColor_F, colorPalette_[15], 15);

  GetImpWindow()->SetPalette(colorPalette_, NUM_COLORS);
}

bool AppWindow::onEvent(GUIEvent &event) {
  // We need to tell the app to quit once we're out of the
  // mixer lock, otherwise the windows driver will never return

  shouldQuit_ = false;

  ApplyPendingSwitch();

  ButtonMask v = static_cast<ButtonMask>(1 << event.GetValue());

  switch (event.GetType()) {
    case ET_PADBUTTONDOWN:
      mask_ = static_cast<ButtonMask>(mask_ | v);
      if (currentView_)
        currentView_->ProcessButton(v, static_cast<ButtonMask>(mask_ & ~v), true);
      break;

    case ET_PADBUTTONUP:
      mask_ = static_cast<ButtonMask>(mask_ & ~v);
      if (currentView_)
        currentView_->ProcessButton(v, static_cast<ButtonMask>(mask_ & ~v), false);
      break;

    default:
      break;
  }

  // View dirty flag will be checked in AnimationUpdate to determine if redraw
  // is needed
  return false;
}

void AppWindow::onUpdate(bool redraw) {
  if (redraw) {
    Clear();
    // Mark as dirty to trigger redraw in AnimationUpdate
    SetDirty();
  }
  // No Flush here - AnimationUpdate will handle it
}

void AppWindow::DelayedProjectLoad() {
  // This method is re-entered on every AnimationUpdate once a load's samples
  // have finished loading, solely so we can call FinalizeLoad() (Phase C) at
  // that point. It is important therefore that we only *start* a load when
  // none is in flight AND no completed load is already awaiting finalization;
  // otherwise we would (re)start a fresh load and orphan the pending one.
  if (!projectLoader_.IsLoadInProgress() && !projectLoader_.IsSampleLoadDone()) {
    if (projectLoader_.LoadProject(projectName_, createProjectOnLoad_)) {
      createProjectOnLoad_ = false;
      bootLoadTriggered_ = true;
      Trace::Log("APPWINDOW", "Auto-triggering boot load of project: %s", projectName_);
    }
  }

  // When sample loading is done, finalize the load (Phase C) and transition
  // to the main view. If we are still on BootView, wait for its animation to
  // complete first so the user sees the full boot animation.
  if (projectLoader_.IsSampleLoadDone()) {
    bool canFinalize = true;
    if (currentView_ == &views_->bootView) {
      canFinalize = views_->bootView.IsAnimationDone();
    }
    if (canFinalize) {
      projectLoader_.FinalizeLoad();
    }
  }
}

void AppWindow::AnimationUpdate() {
  ApplyPendingSwitch();

  if (redrawAfterTransition_ && transitionType_ == vtNone) {
    redrawAfterTransition_ = false;
    snapFocusAfterTransition_ = true;
    SetDirty();
  }

  // Increment the animation frame counter
  animationFrameCounter_++;
  char failedProjectName_[MAX_PROJECT_NAME_LENGTH + 1] = {0};

  if (awaitingProjectLoadAck_) {
    if (mask_ != 0) {
      FileSystem::GetInstance()->DeleteFile(PROJECT_STATE_FILE);
      createProjectOnLoad_ = false;
      projectLoader_.SetProjectName(UNNAMED_PROJECT_NAME);
      npf_snprintf(projectName_, sizeof(projectName_), "%s", UNNAMED_PROJECT_NAME);
      projectLoader_.LoadProject(UNNAMED_PROJECT_NAME, true);
      awaitingProjectLoadAck_ = false;
      Trace::Error("Falling back to untitled after failed load of '%s'", failedProjectName_);
    }
    return;
  }

  // Auto-trigger load on boot if BootView is showing and load hasn't started
  // yet, or re-enter to finalize a load once its samples have finished loading
  // (Phase C runs only after this, so the project data actually gets loaded).
  if ((!bootLoadTriggered_ && currentView_ == &views_->bootView) || projectLoader_.IsSampleLoadDone()) {
    DelayedProjectLoad();
  }

  // Drive the async load progress
  projectLoader_.Update();

  // Check for ToastView animation updates (needs to run frequently for smooth
  // animation)
  ToastView::GetInstance()->UpdateTimer();

  if (lowBatteryState_ && !lowBatteryMessageShown_) {
    if (!currentView_->HasModalView()) {
      FullScreenBox *mb = FullScreenBox::Create(*currentView_, "Battery", "Low battery!", "Connect charger", 0);
      currentView_->DoModal(mb);
      lowBatteryMessageShown_ = true;
      SetDirty();
    }
  } else if (!lowBatteryState_ && lowBatteryMessageShown_) {
    ModalView *modal = currentView_->GetModalView();
    if (modal) {
      modal->EndModal(0);
      currentView_->DismissModal();
      Trace::Debug("Close Low Batt dialog");
    }
    lowBatteryMessageShown_ = false;
    SetDirty();
  }

  if (sdCardMissing_ && !sdCardMessageShown_) {
    if (currentView_ && !currentView_->HasModalView()) {
      FullScreenBox *mb = FullScreenBox::Create(*currentView_, "SD Card", "SD Card Missing", "Insert SD Card", 0);
      currentView_->DoModal(mb);
      sdCardMessageShown_ = true;
      SetDirty();
    }
  } else if (!sdCardMissing_ && sdCardMessageShown_) {
    ModalView *modal = currentView_ ? currentView_->GetModalView() : nullptr;
    if (modal) {
      modal->EndModal(0);
      currentView_->DismissModal();
    }
    sdCardMessageShown_ = false;
    // reinserted SD card means we need to either leave the view or reload the current directory in all views
    if (currentView_) {
      // todo: change this to just back out as little as possible, but for now just jump to the song view
      GUIWindow::SnapFocusRect();
      views_->pool.Clear();
      currentView_ = &views_->songView;
      AnimationPool::SetOwner(currentView_);
      currentView_->OnFocus();
    }
    SetDirty();
  }

  // If we need a full redraw due to state changes from key events
  if (currentView_ && currentView_->isDirty()) {
    currentView_->Redraw(); // Draw main content
  }

  // Handle view updates
  if (currentView_) {
    // Always update the main view even if modal is active because things like
    // batt gauge still need redrawing and visibility even with a modal onscreen
    currentView_->AnimationUpdate();
    // Now check if there's an active modal view and
    ModalView *modalView = currentView_->GetModalView();
    if (modalView) {
      // Update the modal view
      modalView->AnimationUpdate();
      // Modal can complete from animation updates (e.g. timed hold confirms).
      currentView_->DismissModal();
    }
    // the animations belong to the view on the screen, they pause while a modal is open over it
    AnimationPool::SetOwner(currentView_);
    if (transitionType_ == vtNone && !currentView_->HasModalView()) {
      AnimationPool::Tick();
    }
  }

  // Always flush after AnimationUpdate to ensure consistent state
  Flush();

  // *attempt* to auto save every AUTOSAVE_INTERVAL_IN_SECONDS
  // will return false if auto save was unsuccessful because eg. the sequencer
  // is running
  // we do this here because for sheer convenience because this
  // this callback is called etClock_HZ times a second and we have easy
  // access in this class to the player, projectname and persistence service
  if ((++lastAutoSave / etClock_HZ) > AUTOSAVE_INTERVAL_IN_SECONDS) {
    if (AutoSave()) {
      lastAutoSave = 0;
    }
  }
}

void AppWindow::LayoutChildren() {};

void AppWindow::SetTransition(ViewTransition type) {
  transitionType_ = type;
  transitionFrame_ = 0;
}

void AppWindow::SwitchToView(ViewType type, ViewTransition transition) {
  // the focus of the old view, the center reveal opens from there and a later collapse closes onto it again
  if (transition == vtRevealFromCenter) {
    originRect_ = GUIWindow::GetFocusRect();
  }
  GUIWindow::SnapFocusRect();
  if (currentView_) {
    currentView_->LoseFocus();
  }
  // this destroys the pooled views that are not underneath the new one, the old current view may be one of them
  View *next = views_->Open(type);
  if (next) {
    currentView_ = next;
  }
  // the animations of the old view end, the new one can queue its own from SetFocus on
  AnimationPool::SetOwner(currentView_);
  currentView_->SetFocus(type);
  SetDirty();
  // keep the old screen for the push transitions
  memcpy(_preScreen, _screen, sizeof(_screen));
  memcpy(_preScreenColor, _screenColor, sizeof(_screenColor));
  Clear();
  SetTransition(transition);
}

void AppWindow::ShowBootView() {
  GUIWindow::SnapFocusRect();
  views_->pool.Clear();
  currentView_ = &views_->bootView;
  AnimationPool::SetOwner(currentView_);
  currentView_->OnFocus();
  bootLoadTriggered_ = false;
  SetDirty();
  Clear();
}

// A pooled view asks for a switch from inside its own button handler, so the switch waits until nothing of it is on
// the stack anymore: before the next button event and the next animation tick.
void AppWindow::ApplyPendingSwitch() {
  const PendingSwitch pending = pendingSwitch_;
  pendingSwitch_ = PendingSwitch::None;
  if (pending == PendingSwitch::View) {
    SwitchToView(pendingView_.type, pendingView_.transition);
  } else if (pending == PendingSwitch::Boot) {
    ShowBootView();
  }
}

void AppWindow::Update(Observable &o, I_ObservableData *d) {
  if (d == nullptr)
    return;

  switch (uintptr_t(d)) {
    case (uintptr_t)Token::VarTextCase:
      case_ = (TextCase)Config::GetInstance()->FindVariable(Token::VarTextCase)->GetInt();
      return;
  }

  if ((uintptr_t)d == (uintptr_t)Token::VarProjectName) {
    // Update the stored project name from the project
    Project *project = viewData_.project_;
    if (project) {
      project->GetProjectName(projectName_);
      Trace::Log("APPWINDOW", "Project name retrieved: %s", projectName_);
    } else {
      Trace::Error("APPWINDOW: Project name retrieval failed!");
    }
    return;
  }

  ViewEvent *ve = (ViewEvent *)d;

  switch (ve->GetType()) {

    case vetSwitchView:
      {
        ViewEventData *ved = (ViewEventData *)ve->GetData();
        if (currentView_ && views_->pool.Contains(currentView_)) {
          // the view that asks for this is part of the pool and is still running, it is destroyed when it has returned
          pendingSwitch_ = PendingSwitch::View;
          pendingView_ = *ved;
        } else {
          SwitchToView(ved->type, ved->transition);
        }
        break;
      }

    case vetPlayerPositionUpdate:
      {
        PlayerEvent *pt = (PlayerEvent *)ve;
        if (currentView_) {
          // Check if the current view has a modal view
          const bool hasModal = currentView_->HasModalView();
          if (hasModal) {
            currentView_->GetModalView()->OnPlayerUpdate(pt->GetType(), pt->GetTickCount());
          } else {
            currentView_->OnPlayerUpdate(pt->GetType(), pt->GetTickCount());
          }
        }
        break;
      }

    case vetLoadProject:
      {
        if (!projectLoader_.IsLoadInProgress()) {
          const char *name = static_cast<const char *>(ve->GetData());
          npf_snprintf(projectName_, sizeof(projectName_), "%s", name);
          if (currentView_ == &views_->bootView) {
            bootLoadTriggered_ = false;
          } else if (currentView_ && views_->pool.Contains(currentView_)) {
            pendingSwitch_ = PendingSwitch::Boot;
          } else {
            ShowBootView();
          }
        }
        break;
      }
    case vetNewProject:
      {
        if (!projectLoader_.IsLoadInProgress()) {
          npf_snprintf(projectName_, sizeof(projectName_), "%s", UNNAMED_PROJECT_NAME);
          createProjectOnLoad_ = true;
          projectLoader_.LoadProject(UNNAMED_PROJECT_NAME, true);
        }
        break;
      }
    default: // vetListSelect, vetUpdate
      break;
  }
}

void AppWindow::Print(char *line) {
  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::fg);

  int lineCount = 1;

  char *s = line;
  while (*s) {
    lineCount += (*s == '\n');
    s++;
  }

  // Start near the bottom of the screen
  int current_y = 21 - lineCount;
  if (current_y < 14) {
    current_y = 14;
  }

  // Use strtok to split the string by newline characters.
  // strtok(line, "\n") returns NULL for an empty line; treat that as a single
  // blank line so that Status::Set("") actually blanks the status area and
  // clears any previously printed status (e.g. a stale "About to load project"
  // left over from Project::Load()).
  char *token = (line && line[0]) ? strtok(line, "\n") : nullptr;

  char emptyLine[SCREEN_WIDTH + 1];
  memset(emptyLine, ' ', sizeof(emptyLine) - 1);
  emptyLine[SCREEN_WIDTH] = 0;

  // Always blank the intended number of status lines and draw the token text on
  // top when present. Running the loop for lineCount rows even when line is
  // empty guarantees a blank Status::Set() clears any stale status text.
  for (int row = 0; row < lineCount && current_y <= 22; row++, current_y++) {
    // Horizontally center the current line of text
    int position = 32; // Assumes a screen width of 32 characters
    if (token) {
      position -= strlen(token);
      position /= 2;
    }

    DrawString(0, current_y, emptyLine);
    if (token) {
      DrawString(position, current_y, token);
    }

    // Get the next line
    if (token) {
      token = strtok(NULL, "\n");
    }
  }
}

void AppWindow::SwapColors() {
  Color temp = color_.fg;
  color_.fg = color_.bg;
  color_.bg = temp;
}

void AppWindow::SetColor(Color color) {
  color_.fg = color;
}

void AppWindow::SetBackgroundColor(Color color) {
  color_.bg = color;
}

bool AppWindow::AutoSave() {
  Player *player = Player::GetInstance();
  if (!views_ || !currentView_) {
    return false;
  }

  // only auto save when sequencer is not running and the user is in an autosave-safe view.
  bool dontAutoSave = currentView_ == &views_->bootView;

  if (!player->IsRunning() && !dontAutoSave) {
    Trace::Log("APPWINDOW", "AutoSaving Project Data");
    // get persistence service and call autosave
    PersistencyService *ps = PersistencyService::GetInstance();
    auto result = ps->AutoSaveProjectData(projectName_);
    if (result != PERSIST_SAVED) {
      Trace::Error("APPWINDOW", "Failed to auto-save project data");
      // we dont return false here as we dont want to go into a bombardment of
      // auto save attempts and instead just attempt to auto save again after
      // the next interval
    }
    return true;
  }
  return false;
}

void AppWindow::SetProjectName(const char *name) {
  npf_snprintf(projectName_, sizeof(projectName_), "%s", name);
}
