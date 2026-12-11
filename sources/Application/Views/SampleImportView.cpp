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

#include "SampleImportView.h"
#include "Application/Audio/AudioFileStreamer.h"
#include "Application/Instruments/SampleInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Utils/char.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/SampleEditorView.h"
#include "Externals/etl/include/etl/string.h"
#include "Externals/etl/include/etl/to_string.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "System/Console/Trace.h"
#include "ViewUtils.h"
#include <memory>
#include <nanoprintf.h>

// Static callback for delete confirmation
static void RemoveSampleCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    ((SampleImportView &)v).ConfirmRemoveSample();
  }
}

// Configuration for the FileListView base class
static FileListConfig kSampleImportConfig{.title = "Import Sample",
                                          .startDirectory = SAMPLES_LIB_DIR,
                                          .fileExtension = ".wav",
                                          .listFlags = loFiles | loFolders,
                                          .backNavigationTarget = VT_PROJECT,
                                          .pageSize = SCREEN_HEIGHT - 5,
                                          .allowDirectoryNavigation = true,
                                          .showDirectories = true,
                                          .directoriesAreSelectable = false,
                                          .allowTabSelection = false,
                                          .directories = nullptr,
                                          .directoryCount = 0,
                                          .currentDirectoryIndex = 0,
                                          .useButtonSystem = true,
                                          .enterOnRelease = true}; // Open dir on ENTER release

// Initialize static member
ViewType SampleImportView::sourceViewType_ = VT_PROJECT;

void SampleImportView::SetSourceViewType(ViewType vt) {
  sourceViewType_ = vt;
}

SampleImportView::SampleImportView(GUIWindow &w, ViewData *viewData) : FileListView(w, viewData, kSampleImportConfig) {
}

SampleImportView::~SampleImportView() {
}

void SampleImportView::Reset() {
  FileListView::Reset();
  playKeyHeld_ = false;
  editKeyHeld_ = false;
  inProjectSampleDir_ = false;

  // Reset the import view preference when leaving the view
  viewData_->importViewShowProjectPool = false;
}

const char *SampleImportView::GetEmptyStateMessage() const {
  return "Sample pool is empty.";
}

void SampleImportView::OnFocus() {
  // Reset state before setup
  inProjectSampleDir_ = false;

  // Check if we should show project pool
  // First check if coming from SampleEditorView (one-time override)
  // Then fall back to user's saved preferenceπ
  bool shouldShowProjectPool = viewData_->isShowingSampleEditorProjectPool || viewData_->importViewShowProjectPool;

  // Reset the one-time flag after using it
  if (viewData_->isShowingSampleEditorProjectPool) {
    viewData_->isShowingSampleEditorProjectPool = false;
  }

  if (shouldShowProjectPool) {
    inProjectSampleDir_ = true;

    // Set back navigation to return to ProjectView
    SetBackNavigationTarget(VT_PROJECT);

    chdirToSource(true);
  } else {
    // Not in project pool mode - ensure we're in the general library
    // Set back navigation to return to InstrumentView
    SetBackNavigationTarget(VT_INSTRUMENT);

    chdirToSource(false);
  }

  updateTitle();

  // Reset navigation state and refresh
  ResetNavigationState();
  RefreshFileList();

  // Call base class hook for any additional setup (but skip its directory setup)
  OnDirectorySetup();
}

void SampleImportView::updateTitle() {
  SetTitle(inProjectSampleDir_ ? "Import Sample (Pool)" : "Import Sample (SD)");
}

bool SampleImportView::OnNavDoubleTap() {
  // toggle from sdcard "import sample" & project pool listing
  inProjectSampleDir_ = !inProjectSampleDir_;
  viewData_->importViewShowProjectPool = inProjectSampleDir_;
  chdirToSource(inProjectSampleDir_);
  updateTitle();
  selectedButton_ = 0;

  // the directory is a new root, not a subdirectory of the one before
  ResetNavigationState();
  RefreshFileList();
  isDirty_ = true;
  return true;
}

void SampleImportView::chdirToSource(bool pool) {
  auto fs = GetFileSystem();
  if (pool) {
    // PROJECTS_DIR / projectName / samples
    StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &projectNameVar =
        const_cast<StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &>(viewData_->project_->GetProjectNameString());
    etl::string<MAX_PROJECT_NAME_LENGTH> projectName = projectNameVar.GetString();
    fs->chdir(PROJECTS_DIR);
    fs->chdir(projectName.c_str());
    fs->chdir(PROJECT_SAMPLES_DIR);
  } else if (!fs->chdir(SAMPLES_LIB_DIR)) {
    Trace::Error("SAMPLEIMPORT", "Failed to chdir to SAMPLES_LIB_DIR");
  }
}

void SampleImportView::OnDirectorySetup() {
  // No additional setup needed after directory switch
}

void SampleImportView::PrepareItemDrawing(int index, bool isSelected, Color *fg, Color *bg, char *buffer,
                                          size_t bufferSize) {
  (void)bufferSize; // Unused - use fixed size
  // Get filename
  char temp[PFILENAME_SIZE];
  GetFileName(index, temp, PFILENAME_SIZE);

  // Set colors based on selection
  *bg = Theme::View::Selection::bg(isSelected);
  *fg = Theme::View::Selection::fg(isSelected);

  bool isDirectory = IsDirectory(index);

  // Determine the symbol to use
  char symbol;
  if (isDirectory) {
    // Use return symbol for ".." directory
    symbol = (strcmp(temp, "..") == 0) ? CHAR(char_symbol_return_s) : CHAR(char_file_folder_s);
    if (!isSelected) {
      *fg = Theme::FileList::directory;
    }
  } else {
    // single cycle waveforms get their own icon
    unsigned fileIndex = MemoryPool::FileList()[index];
    bool singleCycle = GetFileSystem()->getFileSize(fileIndex) <= SINGLE_CYCLE_MAX_SAMPLE_SIZE;
    symbol = singleCycle ? CHAR(char_file_cycle_s) : CHAR(char_file_wave_s);
    if (!isSelected) {
      *fg = Theme::FileList::file;
    }
  }

  // Draw the item with symbol and filename
  int len = FILE_LIST_LINE_LENGTH - 2;
  npf_snprintf(buffer, SCREEN_WIDTH, "%c %-*.*s", symbol, len, len, temp);
}

static void FormatSize(char *buffer, size_t bufferSize, uint32_t size) {
  if (size < 1024) {
    npf_snprintf(buffer, bufferSize, "%d B", size);
  } else if (size < 1024 * 1024) {
    npf_snprintf(buffer, bufferSize, "%.1f kB", size / 1024.0f);
  } else {
    npf_snprintf(buffer, bufferSize, "%.2f MB", size / (1024.0f * 1024.0f));
  }
}

void SampleImportView::DrawView() {
  FileListView::DrawView();

  // the tabs are on the last row, the two rows above show the size of the selected file and the sample pool usage
  const int fileRow = SCREEN_HEIGHT - 3;
  const int poolRow = SCREEN_HEIGHT - 2;

  uint32_t fileSize = 0;
  if (!IsEmpty()) {
    auto fs = GetFileSystem();
    unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
    if (fs->getFileType(fileIndex) == PFT_FILE) {
      fileSize = (uint32_t)fs->getFileSize(fileIndex);
    }
  }

  SamplePool *pool = SamplePool::GetInstance();
  const uint32_t total = pool->GetTotalSampleStorageSpace();
  const uint32_t available = pool->GetAvailableSampleStorageSpace();
  const uint32_t used = total > available ? total - available : 0;
  const uint8_t percentUsed = total > 0 ? static_cast<uint8_t>((static_cast<uint64_t>(used) * 100) / total) : 0;

  char sizeStr[16];
  FormatSize(sizeStr, sizeof(sizeStr), fileSize);

  char line[SCREEN_WIDTH + 1];
  npf_snprintf(line, sizeof(line), "%-*s", SCREEN_WIDTH, sizeStr);

  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::bg);
  DrawString(1, fileRow, line);

  // used / total in kB on the left, the usage bar graph right aligned
  const int barWidth = 10;
  char usage[SCREEN_WIDTH + 1];
  npf_snprintf(usage, sizeof(usage), "%u/%u kB", static_cast<unsigned>(used / 1024),
               static_cast<unsigned>(total / 1024));
  npf_snprintf(line, sizeof(line), "%-*.*s", SCREEN_WIDTH - barWidth, SCREEN_WIDTH - barWidth, usage);
  DrawString(1, poolRow, line);

  char barGraph[barWidth + 1];
  horizontal_bar_graph_10(barGraph, percentUsed);
  DrawString(SCREEN_WIDTH - barWidth - 1, poolRow, barGraph, fGraphic);
}

void SampleImportView::DrawButtons(int selectedButton) {
  int y = SCREEN_HEIGHT - 1;
  int x = 0;

  // ensure selectedButton is valid
  uint8_t buttonCount = buttonCountForMode();
  if (selectedButton_ < 0 || selectedButton_ >= buttonCount) {
    selectedButton_ = 0;
  }

  if (!inProjectSampleDir_) {
    x += DrawTab(x, y, "Import", selectedButton_ == 0);
    DrawTab(x, y, "Edit", selectedButton_ == 1);
  } else {
    // Load (only when the sample goes to an instrument) / Edit / Remove
    int first = poolLoadAvailable() ? 0 : 1;
    if (poolLoadAvailable()) {
      x += DrawTab(x, y, "Load", selectedButton_ == 0);
    }
    x += DrawTab(x, y, "Edit", selectedButton_ == 1 - first);
    DrawTab(x, y, "Remove", selectedButton_ == 2 - first);
  }
}

bool SampleImportView::poolLoadAvailable() const {
  return sourceViewType_ == VT_INSTRUMENT;
}

uint8_t SampleImportView::buttonCountForMode() const {
  return (inProjectSampleDir_ && poolLoadAvailable()) ? 3 : 2;
}

bool SampleImportView::OnButtonOverride(ButtonMask button, ButtonMask mask, bool pressed) {
  // Key release events
  if (!pressed) {
    // Open selected directory only when ENTER is released
    if (enterKeyHeld_ && button == BM_ENTER) {
      enterKeyHeld_ = false;
      if (pendingDirEnterOnRelease_ && !IsEmpty()) {
        unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
        auto fs = GetFileSystem();
        if (fs->getFileType(fileIndex) == PFT_DIR) {
          char name[PFILENAME_SIZE];
          fs->getFileName(fileIndex, name, PFILENAME_SIZE);
          if (strcmp(name, "..") == 0) {
            NavigateToParent();
          } else {
            NavigateToDirectory(name);
          }
        }
      }
      pendingDirEnterOnRelease_ = false;
      return true;
    }

    // Play key released
    if (playKeyHeld_ && button == BM_PLAY) {
      playKeyHeld_ = false;
      if (Player::GetInstance()->IsPlaying()) {
        Player::GetInstance()->StopStreaming();
      }
      return true;
    }

    // Edit key released
    if (editKeyHeld_ && button == BM_EDIT) {
      editKeyHeld_ = false;
      isDirty_ = true; // Mark view as dirty to force redraw
      return true;
    }
    return false;
  }

  // Key press events
  auto fs = GetFileSystem();
  const bool hasFiles = !IsEmpty();

  // EDIT+LEFT: go to parent directory
  if (IsChord(button, mask, BM_LEFT, BM_EDIT) && !AtLocalRoot()) {
    NavigateToParent();
    isDirty_ = true;
    return true;
  }

  if (button == BM_EDIT) {
    editKeyHeld_ = true;
  }

  if (button == BM_PLAY) {
    if (!hasFiles) {
      return false;
    }
    unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
    char name[PFILENAME_SIZE];
    fs->getFileName(fileIndex, name, PFILENAME_SIZE);

    if (mask == BM_ALT) {
      Trace::Log("IMPORT", "SHIFT play - import");
      playKeyHeld_ = true;
      import();
    } else if (mask == 0) {
      Trace::Log("IMPORT", "play key pressed - start preview");
      playKeyHeld_ = true;
      preview(name);
    }
    return true;
  }

  if (button == BM_ENTER) {
    if (!enterKeyHeld_) {
      enterKeyHeld_ = true;
      pendingDirEnterOnRelease_ = true;
    }
    if (mask != 0) {
      // chord: no directory enter on release, no action
      pendingDirEnterOnRelease_ = false;
      return true;
    }

    if (inProjectSampleDir_) {
      if (!hasFiles) {
        pendingDirEnterOnRelease_ = false;
        return false;
      }
      // 0 Load, 1 Edit, 2 Remove, without Load the first button is Edit
      int action = selectedButton_ + (poolLoadAvailable() ? 0 : 1);
      if (action == 0) { // Load
        import();
      } else if (action == 1) { // Edit
        unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
        char name[PFILENAME_SIZE];
        fs->getFileName(fileIndex, name, PFILENAME_SIZE);
        showSampleEditor(name, true);
      } else if (action == 2) { // Remove
        remove();
      }
      return true;
    }

    if (!hasFiles) {
      pendingDirEnterOnRelease_ = false;
      return false;
    }
    unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
    // we can't import or edit dirs!
    if (fs->getFileType(fileIndex) != PFT_DIR) {
      if (selectedButton_ == 0) { // Import
        import();
      } else if (selectedButton_ == 1) { // Edit
        char name[PFILENAME_SIZE];
        fs->getFileName(fileIndex, name, PFILENAME_SIZE);
        showSampleEditor(name, false);
      }
    }
    return true;
  }

  // A button pressed while ENTER is held consumes the pending directory enter
  if (mask == BM_ENTER) {
    pendingDirEnterOnRelease_ = false;
    return true;
  }

  // handle changing selected "bottom button"
  if ((button == BM_LEFT || button == BM_RIGHT) && mask == 0) {
    if (inProjectSampleDir_ && IsEmpty()) {
      return false;
    }
    uint8_t buttonCount = buttonCountForMode();
    int direction = button == BM_LEFT ? -1 : 1;
    selectedButton_ = (selectedButton_ + buttonCount + direction) % buttonCount;
    isDirty_ = true;
    return true;
  }

  return false;
}

void SampleImportView::OnFileSelected(const char *filename) {
  // For now, just import the sample
  // This can be customized later
  Trace::Log("SAMPLEIMPORT", "Selected: %s", filename);
}

void SampleImportView::warpToNextSample(bool goUp) {
  if (IsEmpty()) {
    return;
  }

  if (goUp) {
    if (GetCurrentIndex() > 0) {
      SetCurrentIndex(GetCurrentIndex() - 1);
    }
  } else {
    if (GetCurrentIndex() < ListView::GetItemCount() - 1) {
      SetCurrentIndex(GetCurrentIndex() + 1);
    }
  }
}

void SampleImportView::import() {
  if (IsEmpty()) {
    return;
  }

  auto fs = GetFileSystem();
  unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
  char name[PFILENAME_SIZE];
  fs->getFileName(fileIndex, name, PFILENAME_SIZE);

  Trace::Log("SAMPLEIMPORT", "Importing sample: %s", name);

  if (inProjectSampleDir_) {
    if (!poolLoadAvailable()) {
      return;
    }
    // already in the pool: nothing is copied, the sample is only handed to the instrument
    uint32_t index = SamplePool::GetInstance()->FindSampleIndexByName(name);
    if (static_cast<int>(index) < 0 || static_cast<int>(index) >= SamplePool::GetInstance()->GetNameListSize()) {
      Trace::Error("SAMPLEIMPORT", "Sample %s not found in the pool", name);
      return;
    }
    viewData_->lastImportedSampleIndex = static_cast<int>(index);
    Navigate(sourceViewType_, vtCollapse);
    return;
  }

  // Get project name for import
  StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &projectNameVar =
      const_cast<StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &>(viewData_->project_->GetProjectNameString());
  etl::string<MAX_PROJECT_NAME_LENGTH> projectName = projectNameVar.GetString();

  // Import the sample using SamplePool
  int result = SamplePool::GetInstance()->ImportSample(name, projectName.c_str());
  if (result >= 0) {
    Trace::Log("SAMPLEIMPORT", "Sample imported successfully at index: %d", result);
    // Store the imported sample index for auto-assignment
    viewData_->lastImportedSampleIndex = result;
    // Navigate back to the source view after successful import
    Navigate(sourceViewType_, vtCollapse);
  } else {
    Trace::Error("SAMPLEIMPORT", "Failed to import sample, error code: %d", result);
  }
}

void SampleImportView::preview(char *name) {
  Trace::Log("SAMPLEIMPORT", "Previewing sample: %s", name);

  // Stop any currently playing preview
  if (Player::GetInstance()->IsPlaying()) {
    Player::GetInstance()->StopStreaming();
  }

  // Start preview using Player's StartStreaming method
  Player::GetInstance()->StartStreaming(name);
}

void SampleImportView::showSampleEditor(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> filename, bool isProjectSample) {
  Trace::Log("SAMPLEIMPORT", "Opening sample editor for: %s", filename.c_str());

  // Set the filename in viewData so SampleEditorView knows which file to load
  viewData_->sampleEditorFilename = filename;
  // the editor shows the project pool: no "Save & Load" there, and coming back opens the pool again
  viewData_->isShowingSampleEditorProjectPool = isProjectSample;

  // the editor is opened from here, so cancel/back return to this browser,
  // which in turn returns to wherever it was opened from (instrument/project)
  SampleEditorView::SetSourceViewType(VT_IMPORT);

  // Navigate to the sample editor view using ScreenView's Navigate method
  // The SampleEditorView will handle loading the sample from the current directory
  Navigate(VT_SAMPLE_EDITOR, vtRevealFromCenter);
}

void SampleImportView::onConfirmRemoveProjectSample(View &view, ModalView &dialog) {
  Trace::Log("SAMPLEIMPORT", "Confirm remove project sample");

  // Get the current sample filename
  auto fs = GetFileSystem();
  unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
  char name[PFILENAME_SIZE];
  fs->getFileName(fileIndex, name, PFILENAME_SIZE);

  // Get project name
  StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &projectNameVar =
      const_cast<StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &>(viewData_->project_->GetProjectNameString());
  etl::string<MAX_PROJECT_NAME_LENGTH> projectName = projectNameVar.GetString();

  // Remove the sample from the pool
  bool success = SamplePool::GetInstance()->RemoveSample(name, projectName.c_str());

  if (success) {
    Trace::Log("SAMPLEIMPORT", "Sample removed successfully: %s", name);
    // Refresh the file list to reflect the change
    RefreshFileList();
  } else {
    Trace::Error("SAMPLEIMPORT", "Failed to remove sample: %s", name);
  }
}

void SampleImportView::remove() {
  if (IsEmpty()) {
    return;
  }

  // Only allow removing from project pool, not from general library
  if (!inProjectSampleDir_) {
    Trace::Log("SAMPLEIMPORT", "Cannot remove samples from general library");
    return;
  }

  // Get the current sample filename
  auto fs = GetFileSystem();
  unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
  char name[PFILENAME_SIZE];
  fs->getFileName(fileIndex, name, PFILENAME_SIZE);

  // Show confirmation dialog
  etl::string<32> confirmMsg = "Delete ";
  confirmMsg += name;
  MessageBox *mb = MessageBox::Create(*this, "Delete", confirmMsg.c_str(), "Confirm deletion?", MBBF_YES | MBBF_NO);
  DoModal(mb, ModalViewCallback::create<&RemoveSampleCallback>());
}

void SampleImportView::ConfirmRemoveSample() {
  // Get the current sample filename
  auto fs = GetFileSystem();
  unsigned fileIndex = MemoryPool::FileList()[GetCurrentIndex()];
  char name[PFILENAME_SIZE];
  fs->getFileName(fileIndex, name, PFILENAME_SIZE);

  // Get project name
  StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &projectNameVar =
      const_cast<StringWatchedVariable<MAX_PROJECT_NAME_LENGTH> &>(viewData_->project_->GetProjectNameString());
  etl::string<MAX_PROJECT_NAME_LENGTH> projectName = projectNameVar.GetString();

  // Remove the sample from the pool
  bool success = SamplePool::GetInstance()->RemoveSample(name, projectName.c_str());

  if (success) {
    Trace::Log("SAMPLEIMPORT", "Sample removed successfully: %s", name);
    // Refresh the file list to reflect the change
    RefreshFileList();
  } else {
    Trace::Error("SAMPLEIMPORT", "Failed to remove sample: %s", name);
  }
}
