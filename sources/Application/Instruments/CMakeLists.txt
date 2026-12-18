add_library(application_instruments
  ChiptuneInstrument/ChiptuneInstrument.cpp
  DrumInstrument/DrumInstrument.cpp
  LSDJKitInstrument/LSDJKitInstrument.cpp
  RomplerInstrument/RomplerInstrument.cpp
  SlicerInstrument/SlicerInstrument.cpp
  StackInstrument/StackInstrument.cpp
  CommandList.cpp
  Filters.cpp
  GMBank.cpp
  I_Instrument.cpp
  InstrumentBank.cpp
  InstrumentNameVariable.cpp
  MidiInstrument.cpp
  NoneInstrument.cpp
  SampledInstrument.cpp
  SamplePool.cpp
  SampleVariable.cpp
  SoundSource.cpp
  WavFile.cpp
  SampleEditAction.cpp
  WavFileWriter.cpp
  WavHeader.cpp
)

target_link_libraries(application_instruments PUBLIC
  foundation_services
  system_io
  SampleRate::samplerate
  etl
  application_utils
  profiler
)

target_include_directories(application_instruments PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/ChiptuneInstrument
  ${CMAKE_CURRENT_SOURCE_DIR}/DrumInstrument
  ${CMAKE_CURRENT_SOURCE_DIR}/LSDJKitInstrument
  ${CMAKE_CURRENT_SOURCE_DIR}/RomplerInstrument
  ${CMAKE_CURRENT_SOURCE_DIR}/SlicerInstrument
  ${CMAKE_CURRENT_SOURCE_DIR}/StackInstrument
)

include_directories(${PROJECT_SOURCE_DIR})
