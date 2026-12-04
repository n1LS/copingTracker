# libremidi is the MIDI backend of the host build (CoreMIDI, ALSA, WinMM), a submodule in Externals. The firmware does
# not use it, so it is added here and not in Externals/CMakeLists.txt.
set(LIBREMIDI_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LIBREMIDI_TESTS OFF CACHE BOOL "" FORCE)
set(LIBREMIDI_NO_BOOST ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../Externals/libremidi "${CMAKE_BINARY_DIR}/Externals/libremidi")

add_library(platform_midi
  HostMidiService.cpp
)

target_link_libraries(platform_midi PUBLIC services_midi libremidi)
target_include_directories(platform_midi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
