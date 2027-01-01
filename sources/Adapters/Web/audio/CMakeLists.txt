add_library(platform_audio
  WebAudio.cpp
  WebAudioDriver.cpp
)

target_link_libraries(platform_audio PUBLIC
  services_audio
  application_audio
  application_player
  application_mixer
  SDL2::SDL2
)
# HostSystem includes HostAudio.h, the class is implemented here by WebAudio.cpp
target_include_directories(platform_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../Host/audio)
