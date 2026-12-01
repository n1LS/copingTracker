add_library(foundation_variables
  Variable.cpp
  VariableContainer.cpp
  WatchedVariable.cpp
)

target_include_directories(foundation_variables PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

include_directories(${PROJECT_SOURCE_DIR})

# Variable looks the default values up in the table of the application (Application/Model/VariableDefaults.cpp).
# That is a circular dependency between two static libraries, which CMake resolves by repeating them on the link line.
target_link_libraries(foundation_variables PUBLIC application_model)
