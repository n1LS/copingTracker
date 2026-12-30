add_library(application_views
  BootView.cpp
  CommandView.cpp
  FieldView.cpp
  GraphField.cpp
  ChainView.cpp
  GrooveView.cpp
  PhraseEditingView.cpp
  PianoRollView.cpp
  HelpView.cpp
  SampleImportView.cpp
  InstrumentImportView.cpp
  InstrumentView.cpp
  ThemeImportView.cpp
  DeviceView.cpp
  PhraseView.cpp
  ProjectView.cpp
  RegisterView.cpp
  SelectProjectView.cpp
  SongView.cpp
  TableView.cpp
  ThemeView.cpp
  ToastView.cpp
  UIController.cpp
  ViewData.cpp
  MixerView.cpp
  MasterView.cpp
  ModulationView.cpp
  SampleEditorView.cpp
  SampleSlicesView.cpp
  RomplerEditView.cpp
  RomplerPresetView.cpp
)

target_link_libraries(application_views PUBLIC
  application_views_baseclasses
  application_instruments
  etl
  application_utils
  platform_display
)


target_link_libraries(application_views PUBLIC
  platform_audio
)

target_include_directories(application_views PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

include_directories(${PROJECT_SOURCE_DIR})

add_subdirectory(BaseClasses)
add_subdirectory(ModalDialogs)
