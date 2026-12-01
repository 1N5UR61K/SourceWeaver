cmake_minimum_required(VERSION 3.22)
project(Sourceweaver VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SRC_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" ON)
option(SRC_BUILD_TOOLS  "Build the offline render test" ON)

# The JUCE-free sound engine. Everything audio lives here.
add_subdirectory(core)

if (SRC_BUILD_TOOLS)
  enable_testing()
  add_subdirectory(tools)
endif()

if (SRC_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()
