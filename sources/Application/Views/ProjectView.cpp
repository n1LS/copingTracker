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

#include "ProjectView.h"
#include "Application/Model/Scale.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Utils/randomnames.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/ModalDialogs/RenderProgressModal.h"
#include "Application/Views/SampleEditorView.h"
#include "Application/Views/SampleImportView.h"
#include "Application/Views/ToastView.h"
#include "BaseClasses/AnimationPool.h"
#include "BaseClasses/TextReplacementAnimation.h"
#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UIStaticField.h"
#include "BaseClasses/UITempoField.h"
#include "BaseClasses/View.h"
#include "BaseClasses/ViewEvent.h"
#include "Services/Midi/MidiService.h"
#include "System/System/System.h"
#include "UIFramework/SimpleBaseClasses/EventManager.h"
#include <nanoprintf.h>

#define TOAST_SAVE_SUCCESS()                                                                                           \
  {                                                                                                                    \
    ToastView::GetInstance()->Show("Project saved successfully.", &ttSuccess, ToastDuration::regular);                 \
  }
#define TOAST_SAVE_FAILURE()                                                                                           \
  {                                                                                                                    \
    ToastView::GetInstance()->Show("Failed to save project.", &ttError, ToastDuration::regular);                       \
  }

static void CreateNewProjectCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    // first clear out any existing "unnamed" project
    PersistencyService::GetInstance()->PurgeUnnamedProject();

    ViewEvent ve(vetNewProject);
    ((ProjectView &)v).SetChanged();
    ((ProjectView &)v).NotifyObservers(&ve);
  }
}

static bool Save(const char *projName, const char *oldName, bool saveAs) {
  PersistencyService *persist = PersistencyService::GetInstance();

  if (persist->Save(projName, oldName, saveAs) != PERSIST_SAVED) {
    return false;
  }

  if (persist->SaveProjectState(projName) != PERSIST_SAVED) {
    return false;
  }

  return true;
}

static void SaveAsOverwriteCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_CANCEL) {
    ((ProjectView &)v).cancelExit();
    return;
  }

  const char *projName = ((ProjectView &)v).getProjectName().c_str();
  const char *oldProjName = ((ProjectView &)v).getOldProjectName().c_str();

  if (Save(projName, oldProjName, true)) {
    ((ProjectView &)v).clearSaveAsFlag(); // clear flag after saving
    ((ProjectView &)v).getProject()->SetProjectName(projName);
    TOAST_SAVE_SUCCESS();
    ((ProjectView &)v).finishExit(); // does nothing unless the save was asked for by leaving the view
  } else {
    TOAST_SAVE_FAILURE();
    ((ProjectView &)v).cancelExit();
  }
}

// "Save project rename?": Yes saves the rename (as Save does), No leaves with the saved name again
static void RenameSaveCallback(View &v, ModalView &dialog) {
  ProjectView &pv = (ProjectView &)v;

  if (dialog.GetReturnCode() != MBL_YES) {
    pv.discardRename();
    pv.finishExit();
    return;
  }

  char projName[MAX_PROJECT_NAME_LENGTH + 1];
  pv.getProject()->GetProjectName(projName);

  if (PersistencyService::GetInstance()->Exists(projName)) {
    MessageBox *mb = MessageBox::Create(pv, "Save", "Overwrite EXISTING project?", MBBF_OK_CANCEL);
    pv.DoModal(mb, ModalViewCallback::create<&SaveAsOverwriteCallback>());
    return;
  }

  if (Save(projName, pv.getOldProjectName().c_str(), true)) {
    pv.clearSaveAsFlag();
    pv.getProject()->SetProjectName(projName);
    TOAST_SAVE_SUCCESS();
    pv.finishExit();
  } else {
    TOAST_SAVE_FAILURE();
    pv.cancelExit();
  }
}

static void PurgeCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    ((ProjectView &)v).OnPurge();
  }
}

static void PurgeInstrumentsCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    ((ProjectView &)v).OnPurgeInstruments();
  }
}

static void RenderStopCallback(View &v, ModalView &dialog) {
  // If the user clicked OK, stop the rendering
  if (dialog.GetReturnCode() == MBL_OK) {
    Player *player = Player::GetInstance();
    if (player->IsRunning()) {
      player->Stop();

      // Show cancellation message
      MessageBox *cancelDialog = MessageBox::Create(((ProjectView &)v), "Render", "Rendering Stopped", MBBF_OK);
      ((ProjectView &)v).DoModal(cancelDialog);
    }
  }
}

bool ProjectView::canRenderFromFirstSongRow() const {
  if (project_ == nullptr) {
    return false;
  }

  const unsigned char *songRow = project_->song_.Row(0).chains;
  for (int channel = 0; channel < SONG_CHANNEL_COUNT; channel++) {
    const unsigned char chain = songRow[channel];
    if (chain == EMPTY_SONG_VALUE) {
      continue;
    }

    for (int phrase = 0; phrase < PHRASES_PER_CHAIN; phrase++) {
      const unsigned char phraseId = project_->song_.chain_.Step(chain, phrase).phrase;
      if (phraseId != EMPTY_SONG_VALUE) {
        return true;
      }
    }
  }

  return false;
}

ProjectView::ProjectView(GUIWindow &w, ViewData *data) : FieldView(w, data) {

  lastClock_ = 0;
  lastTick_ = 0;

  project_ = data->project_;

  GUIPoint position = GetAnchor();

  // Fields are created top to bottom, one row each; blank rows separate groups.
  // save existing fields horizontal alignment
  const int xalign = position.x_;
  // x offset of the buttons following a row title ("Remove", "Render")
  const int buttonOffset = 7;

  auto addAction = [&](const char *name, Token token) {
    actionField_.emplace_back(name, token, position);
    fieldList_.insert(fieldList_.end(), &actionField_.back());
    actionField_.back().AddObserver(*this);
  };

  auto addRowTitle = [&](const char *title, Color color = Theme::View::fg) {
    staticField_.emplace_back(position, title);
    staticField_.back().color_ = color;
    fieldList_.insert(fieldList_.end(), &staticField_.back());
    return staticField_.back();
  };

  // Project name
  Variable *v = project_->FindVariable(Token::VarProjectName);
  auto label = etl::make_string_with_capacity<MAX_UITEXTFIELD_LABEL_LENGTH>("Project  ");
  auto defaultName = etl::make_string_with_capacity<MAX_PROJECT_NAME_LENGTH>(UNNAMED_PROJECT_NAME);
  textField_.emplace_back(*v, position, label, Token::ActionProjectRename, defaultName);
  textField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  nameField_ = &textField_.back();
  nameField_->AddObserver(*this);
  fieldList_.insert(fieldList_.end(), nameField_);

  // Project actions
  position.y_ += 1;
  position.x_ = xalign + 21;
  addRowTitle(char_key_up_s, Theme::View::inactive);

  position.y_ += 1;
  position.x_ = xalign;
  addAction("Browse", Token::ActionBrowse);

  position.x_ += 8;
  addAction("Save", Token::ActionSave);

  position.x_ += 6;
  addAction("New", Token::ActionNewProject);

  position.x_ += 5;
  addAction("Random", Token::ActionRandomName);
  position.x_ = xalign;

  // Scale root
  position.y_ += 2;
  v = project_->FindVariable(Token::VarScaleRoot);
  intVarField_.emplace_back(position, *v, "Scale root   :%-12s", 0, 11, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // if scale name is not found, set the default chromatic scale
  v = project_->FindVariable(Token::VarScale);
  if (v->GetInt() < 0) {
    v->SetInt(0);
  }
  position.y_ += 1;
  intVarField_.emplace_back(position, *v, "Scale        :%-12s", 0, numScales - 1, 1, 10);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  v = project_->FindVariable(Token::VarTranspose);
  position.y_ += 1;
  intVarField_.emplace_back(position, *v, "Transpose    :%-12d", -48, 48, 0x1, 0xC);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // Phrase length
  position.y_ += 2;
  v = project_->FindVariable(Token::VarPhraseLength);
  intVarField_.emplace_back(position, *v, "Phrase length:%-12d", 2, 16, 1, 4);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // Phrase division
  position.y_ += 1;
  v = project_->FindVariable(Token::VarPhraseDivision);
  intVarField_.emplace_back(position, *v, "Steps/Beat   :%-12d", 2, 16, 1, 4);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // Master volume
  position.y_ += 2;
  v = project_->FindVariable(Token::VarMasterVolume);
  intVarField_.emplace_back(position, *v, "Master volume:%3d%%        ", 0, 100, 1, 5);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // Tempo
  position.y_ += 1;
  v = project_->FindVariable(Token::VarTempo);
  tempoField_.emplace_back(Token::ActionBPMChanged, position, *v, "Tempo        :" char_symbol_bpm_s " %-10d",
                           MIN_TEMPO, MAX_TEMPO, 1, 10);
  tempoField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &tempoField_.back());
  tempoField_.back().AddObserver(*this);

  // Master output, sample pool
  position.y_ += 2;
  addAction("Master Bus FX", Token::ActionMasterOut);

  position.y_ += 1;
  addAction("Sample Pool", Token::ActionImport);

  // Remove unused ...
  position.y_ += 2;
  addRowTitle("Remove");
  position.x_ = xalign + buttonOffset;
  addAction("unused samples", Token::ActionPurge);

  position.y_ += 1;
  addAction("unused instruments", Token::ActionPurgeInstrument);

  // Render ...
  position.y_ += 1;
  position.x_ = xalign;
  addRowTitle("Render");
  position.x_ = xalign + buttonOffset;
  addAction("Mixdown", Token::ActionRenderMixdown);

  position.y_ += 1;
  addAction("Stems", Token::ActionRenderStems);
}

ProjectView::~ProjectView() {
}

bool ProjectView::NavigationDown(ButtonMask direction) {
  switch (direction) {
    case BM_DOWN:
    case BM_UP:
      // an unsaved rename asks first when leaving up/down (requestExit shows a dialog)
      requestExit(direction == BM_DOWN ? VT_SONG : VT_DEVICE,
                  direction == BM_DOWN ? vtRevealFromBottom : vtRevealFromTop);
      return true;
    default:
      break;
  }
  return false;
}

void ProjectView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  FieldView::ButtonDown(newButton, mask);

  if (IsChord(newButton, mask, BM_PLAY)) {
    Player *player = Player::GetInstance();
    player->OnStartButton(PM_SONG, viewData_->songX_, false, viewData_->songX_);
  }
}

void ProjectView::Reset() {
  lastClock_ = 0;
  lastTick_ = 0;
  saveAsFlag_ = false;
  oldProjName_ = getProjectName();
}

void ProjectView::drawTitleText() {
  Variable *v = viewData_->project_->FindVariable(Token::VarProjectName);
  const auto name = v->GetString();

  char buffer[SCREEN_WIDTH + 1];
  const int width = INDICATOR_PLAY_STATUS_X - 11;

  npf_snprintf(buffer, sizeof(buffer), "Workspace %-*.*s", width, width, name.c_str());

  if (name.size() > width)
    buffer[10 + width - 1] = CHAR(char_indicator_ellipsis_s);

  DrawTitle(buffer);
}

void ProjectView::DrawView() {
  Clear();

  // Draw title
  drawTitleText();

  // Draw map first: the Browse button's left border sits on the map's last column
  drawMap();
  FieldView::Redraw();
}

void ProjectView::AlertRenderFail(const char *title) {
  MessageBox *mb = MessageBox::Create(*this, title, "Rendering failed:", "Song row 00 has no phrases", MBBF_OK);
  DoModal(mb);
}

void ProjectView::Update(Observable &, I_ObservableData *data) {

  if (!hasFocus_) {
    return;
  }

  uintptr_t token = (uintptr_t)data;

  UIField *focus = GetFocus();
  if (token != Token::ActionBPMChanged) {
    focus->ClearFocus();
    focus->Draw(w_);
    focus->SetFocus();
  } else {
    focus = &tempoField_[0];
  }
  Player *player = Player::GetInstance();

  switch (token) {
    case Token::ActionMasterOut:
      requestExit(VT_MASTER, vtRevealFromCenter);
      break;
    case Token::ActionPurge:
      {
        MessageBox *mb = MessageBox::Create(*this, "Purge", "Remove unused samples?", MBBF_YES_NO);
        DoModal(mb, ModalViewCallback::create<&PurgeCallback>());
        break;
      }
    case Token::ActionPurgeInstrument:
      {
        MessageBox *mb = MessageBox::Create(*this, "Purge", "Remove unused instruments?", MBBF_YES_NO);
        DoModal(mb, ModalViewCallback::create<&PurgeInstrumentsCallback>());
        break;
      }
    case Token::ActionRandomName:
      {
        char previous[MAX_PROJECT_NAME_LENGTH + 1];
        // an empty name shows as the default one
        const auto shown = nameField_->GetString();
        npf_snprintf(previous, sizeof(previous), "%s", shown.empty() ? UNNAMED_PROJECT_NAME : shown.c_str());
        char name[17];
        getRandomName(name, 17);
        project_->SetProjectName(name);
        animateName(previous, name);
        saveAsFlag_ = true;
        break;
      }
    case Token::ActionSave:
      {
        PersistencyService *persist = PersistencyService::GetInstance();
        char projName[MAX_PROJECT_NAME_LENGTH + 1];
        project_->GetProjectName(projName);

        if (saveAsFlag_) {
          // first need to check if project with this name already exists
          if (persist->Exists(projName)) {
            Trace::Error("project already exists ask user to confirm overwrite");
            MessageBox *mb = MessageBox::Create(*this, "Save", "Overwrite EXISTING project?", MBBF_OK_CANCEL);
            DoModal(mb, ModalViewCallback::create<&SaveAsOverwriteCallback>());
            return;
          }
        }

        // the project is written (a plain save too, it used to only write the project state), and the project
        // name goes to the project state
        if (Save(projName, saveAsFlag_ ? oldProjName_.c_str() : projName, saveAsFlag_)) {
          clearSaveAsFlag();
          TOAST_SAVE_SUCCESS();
        } else {
          TOAST_SAVE_FAILURE();
        }
        break;
      }
    case Token::ActionProjectRename:
      // a name typed in replaces the one that is still turning into the random one
      AnimationPool::Cancel(nameAnimation_);
      nameAnimation_ = AnimationPool::InvalidSlot;
      Trace::Log("PROJECTVIEW", "Project renamed! prev name:%s", nameField_->GetString().c_str());
      saveAsFlag_ = true;
      break;
    case Token::ActionBrowse:
      {
        requestExit(VT_SELECTPROJECT, vtRevealFromCenter);
        break;
      }
    case Token::ActionNewProject:
      {
        MessageBox *mb =
            MessageBox::Create(*this, "New Project", "Create a new project and", "   lose all changes?", MBBF_YES_NO);
        DoModal(mb, ModalViewCallback::create<&CreateNewProjectCallback>());
        break;
      }
    case Token::ActionBPMChanged:
      break;
    case Token::ActionRenderMixdown:
      if (!player->IsRunning()) {
        if (!canRenderFromFirstSongRow()) {
          AlertRenderFail("Mixdown");
          break;
        }
        // Show a dialog with a Stop button during rendering
        RenderProgressModal *renderDialog = RenderProgressModal::Create(
            *this, "Mixdown", "Rendering" char_indicator_ellipsis_s, RenderProgressModal::Readout::Percent);
        DoModal(renderDialog, ModalViewCallback::create<&RenderStopCallback>());

        // Start playback in rendering mode with MSM_FILE
        player->Start(PM_SONG, true, MSM_FILE, true);
      }
      break;
    case Token::ActionRenderStems:
      if (!player->IsRunning()) {
        if (!canRenderFromFirstSongRow()) {
          AlertRenderFail("Stems Rendering");
          break;
        }
        // Show a dialog with a Stop button during rendering
        RenderProgressModal *renderDialog =
            RenderProgressModal::Create(*this, "Stems Rendering", "", RenderProgressModal::Readout::Percent);
        DoModal(renderDialog, ModalViewCallback::create<&RenderStopCallback>());

        // Start playback in rendering mode with MSM_FILESPLIT
        player->Start(PM_SONG, true, MSM_FILESPLIT, true);
      }
      break;
    case Token::ActionImport:
      // Switch to the SampleImportView **BUT** to show the Project Pool by default
      ConfirmStopPlayback(Token::ActionImport);
      break;
    default:
      NInvalid;
      break;
  };
  focus->Draw(w_);
  isDirty_ = true;
}

void ProjectView::OnPurge() {
  int removed = project_->PurgeSamples();
  char buffer[32];
  npf_snprintf(buffer, sizeof(buffer), "Removed %d sample%s.", removed, removed == 1 ? "" : "s");
  ToastView::GetInstance()->Show(buffer, &ttSuccess, ToastDuration::regular);
}

void ProjectView::OnPurgeInstruments() {
  int removed = project_->PurgeInstruments();
  char buffer[32];
  npf_snprintf(buffer, sizeof(buffer), "Removed %d instrument%s.", removed, removed == 1 ? "" : "s");
  ToastView::GetInstance()->Show(buffer, &ttSuccess, ToastDuration::regular);
}

void ProjectView::OnFocus() {
  // only store current project name for use in a "save as" operation if it's
  // not already been modified by the user pending a save which is indicated
  // by the saveAsFlag_ flag being set
  if (!saveAsFlag_) {
    oldProjName_ = getProjectName();
  }
}

// the name is set already, the animation only shows the old one turning into it on the screen, in 1/4 second
void ProjectView::animateName(const char *from, const char *to) {
  AnimationPool::Cancel(nameAnimation_);
  const GUIPoint position = nameField_->GetPosition();
  const TextReplacementAnimation animation(position.x_ + nameField_->GetFocusOffset(), position.y_, from, to,
                                           etClock_HZ / 4, System::GetInstance()->GetRandomNumber());
  nameAnimation_ = AnimationPool::QueueAnimation(*this, animation);
}

void ProjectView::requestExit(ViewType target, ViewTransition transition) {
  if (!saveAsFlag_) {
    Navigate(target, transition);
    return;
  }

  exitPending_ = true;
  exitTarget_ = target;
  exitTransition_ = transition;
  MessageBox *mb = MessageBox::Create(*this, "Save", "Save project rename?", MBBF_YES_NO);
  DoModal(mb, ModalViewCallback::create<&RenameSaveCallback>());
}

void ProjectView::finishExit() {
  if (!exitPending_) {
    return;
  }
  exitPending_ = false;
  Navigate(exitTarget_, exitTransition_);
}

void ProjectView::cancelExit() {
  exitPending_ = false;
}

void ProjectView::discardRename() {
  // back to the saved name, the typed or random name is dropped (the field shows the project name)
  project_->SetProjectName(oldProjName_.c_str());
  saveAsFlag_ = false;
}

void ProjectView::goToSampleImport() {
  // First check if the samplelib exists
  bool samplelibExists = FileSystem::GetInstance()->exists(SAMPLES_LIB_DIR);

  if (!samplelibExists) {
    MessageBox *mb = MessageBox::Create(*this, "Error", "Can't access the samplelib", MBBF_OK);
    DoModal(mb);
  } else {
    SampleImportView::SetSourceViewType(VT_PROJECT);
    // Set to show project pool dir in SampleImportView
    viewData_->isShowingSampleEditorProjectPool = true;

    // Go to import sample
    Navigate(VT_IMPORT, vtRevealFromCenter);
  }
}

void ProjectView::ConfirmedStop(Token source) {
  switch (source) {
    case Token::ActionImport:
      goToSampleImport();
      break;
  }
}
