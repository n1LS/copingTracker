add_executable(copingTracker
  WebMain.cpp
)

target_link_libraries(copingTracker
  platform_system
  platform_gui
  platform_timer
  platform_mutex
  platform_audio
  platform_midi
  platform_filesystem
  platform_display
  platform
  application
  foundation_services
  foundation
  memory_pool
  SDL2::SDL2
)

set(WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/../shell/shell.html")
set(WEB_PERSISTENCE "${CMAKE_CURRENT_SOURCE_DIR}/../shell/persistence.js")
set(WEB_MIDI "${CMAKE_CURRENT_SOURCE_DIR}/../shell/midi.js")

set_target_properties(copingTracker PROPERTIES
  OUTPUT_NAME "index"
  SUFFIX ".html"
  LINK_DEPENDS "${WEB_SHELL};${WEB_PERSISTENCE};${WEB_MIDI}"
)

# the favicon goes next to index.html. Copied on every build, not only when the page is relinked.
set(WEB_FAVICON "${CMAKE_CURRENT_SOURCE_DIR}/../../../../assets/web/favicon.svg")
add_custom_target(web_favicon ALL
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEB_FAVICON}" "${CMAKE_CURRENT_BINARY_DIR}/favicon.svg"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/favicon.svg"
  VERBATIM
)

# EXPORTED_FUNCTIONS includes what libremidi needs, its own list is removed in ../CMakeLists.txt
target_link_options(copingTracker PRIVATE
  -lidbfs.js
  -sFORCE_FILESYSTEM=1
  -sALLOW_MEMORY_GROWTH=1
  -sINITIAL_MEMORY=67108864
  # the default of 64 KB is far less than the desktop code expects
  -sSTACK_SIZE=1048576
  "-sEXPORTED_FUNCTIONS=_main,_malloc,_free,_libremidi_devices_poll,_libremidi_devices_input,_coping_midi_ports_changed,_coping_virtual_button"
  -sEXPORTED_RUNTIME_METHODS=HEAPU8
  "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$addRunDependency,$removeRunDependency,$lengthBytesUTF8,$stringToUTF8,$UTF8ToString"
  "SHELL:--pre-js ${WEB_PERSISTENCE}"
  "SHELL:--pre-js ${WEB_MIDI}"
  "SHELL:--shell-file ${WEB_SHELL}"
)
