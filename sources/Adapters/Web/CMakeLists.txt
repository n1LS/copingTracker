cmake_minimum_required(VERSION 3.13)

# The browser build: the Host adapter compiled with Emscripten. Only the audio driver and main() differ, all other
# sources are the ones of ../Host.

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Export compile_commands.json")
set(HOST_BUILD ON)

add_compile_options(
  -Wall
  -Wno-format
  -Wno-unused-variable
  -Wno-array-bounds
  -Wno-unused-parameter
  -Wno-missing-field-initializers
  -Wno-deprecated-declarations
  -Wno-inconsistent-missing-override
  -Wno-non-pod-varargs
  -Wno-incompatible-pointer-types
  -Wno-write-strings
  -Wno-narrowing
  -Wno-pragma-pack
  -Wno-overloaded-virtual
)

project(copingTracker C CXX)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Configure the web build with emcmake")
endif()

# single threaded: no -pthread. Exceptions are off by default in Emscripten, the code catches them.
add_compile_options(-sUSE_SDL=2 -fwasm-exceptions)
add_link_options(-sUSE_SDL=2 -fwasm-exceptions)

# the SDL2 port of Emscripten, under the name the Host libraries link to
add_library(SDL2::SDL2 INTERFACE IMPORTED GLOBAL)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/../../")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/../../config")

add_subdirectory(../../Externals "${CMAKE_BINARY_DIR}/Externals")
add_subdirectory(../../Foundation "${CMAKE_BINARY_DIR}/Foundation")
add_subdirectory(../../System "${CMAKE_BINARY_DIR}/System")
add_subdirectory(../../Services "${CMAKE_BINARY_DIR}/Services")
add_subdirectory(../../UIFramework "${CMAKE_BINARY_DIR}/UIFramework")
add_subdirectory(../../Application "${CMAKE_BINARY_DIR}/Application")

add_subdirectory(main)
add_subdirectory(../Host/system "${CMAKE_BINARY_DIR}/Host/system")
add_subdirectory(../Host/timer "${CMAKE_BINARY_DIR}/Host/timer")
add_subdirectory(../Host/mutex "${CMAKE_BINARY_DIR}/Host/mutex")
add_subdirectory(../Host/display "${CMAKE_BINARY_DIR}/Host/display")
add_subdirectory(../Host/gui "${CMAKE_BINARY_DIR}/Host/gui")
add_subdirectory(audio)
add_subdirectory(../Host/filesystem "${CMAKE_BINARY_DIR}/Host/filesystem")
# libremidi calls abort() without including <cstdlib>, which fails with the libc++ of Emscripten
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdlib>")
add_subdirectory(../Host/midi "${CMAKE_BINARY_DIR}/Host/midi")
# libremidi sets its own EXPORTED_FUNCTIONS, without _malloc, which its JavaScript needs. It would override the list
# of main/CMakeLists.txt.
set_target_properties(libremidi PROPERTIES INTERFACE_LINK_OPTIONS "")
add_subdirectory(../Host/platform "${CMAKE_BINARY_DIR}/Host/platform")
