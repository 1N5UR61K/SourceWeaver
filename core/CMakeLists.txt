add_library(source_core STATIC
  src/Engine.cpp
  src/Timing.cpp
  src/WavFile.cpp)

target_include_directories(source_core PUBLIC include)
target_compile_features(source_core PUBLIC cxx_std_17)

if (MSVC)
  target_compile_options(source_core PRIVATE /W4)
  target_compile_definitions(source_core PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(source_core PRIVATE -Wall -Wextra)
endif()

# The plugin links this into a shared library, so it must be position independent.
set_target_properties(source_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
