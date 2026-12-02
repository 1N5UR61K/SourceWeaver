cmake_minimum_required(VERSION 3.22)
# Mac: run on macOS 11+ and build for both Apple Silicon and Intel (one "universal" file).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS supported")
if (APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
# v0.0 "the Trickster": the grid hides a few secrets.
project(Sourceweaver VERSION 0.0.0 LANGUAGES C CXX)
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
  add_subdirectory(third_party/recursive)   # Recursive's modules (hidden in the void next to the grid)
  add_subdirectory(plugin)
endif()
