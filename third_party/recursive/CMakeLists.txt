# Recursive's effect modules (the owner's Strata FX / Recursive plugin), copied from its portable core/:
# Erosion, Magma, Morphic, Plangent and Sediment, and the modulators (v1.0). No JUCE. Includes Mutable Instruments DSP (MIT, see mi/MI_LICENSE.txt).
set(RC ${CMAKE_CURRENT_LIST_DIR}/core)
set(MI ${CMAKE_CURRENT_LIST_DIR}/mi)

add_library(recursive_core STATIC
  ${RC}/chain.cpp
  ${RC}/modules/drive.cpp
  ${RC}/modules/filter.cpp
  ${RC}/modules/warps_module.cpp
  ${RC}/modules/rings_module.cpp
  ${RC}/modules/glitch.cpp
  ${RC}/mod/modulators.cpp
  ${MI}/rings/dsp/fm_voice.cc
  ${MI}/rings/dsp/part.cc
  ${MI}/rings/dsp/resonator.cc
  ${MI}/rings/dsp/string.cc
  ${MI}/rings/dsp/string_synth_part.cc
  ${MI}/rings/resources.cc
  ${MI}/warps/dsp/filter_bank.cc
  ${MI}/warps/dsp/modulator.cc
  ${MI}/warps/dsp/oscillator.cc
  ${MI}/warps/dsp/vocoder.cc
  ${MI}/warps/resources.cc
  ${MI}/stmlib/dsp/units.cc
  ${MI}/stmlib/dsp/atan.cc
  ${MI}/stmlib/utils/random.cc)

target_include_directories(recursive_core PUBLIC ${RC} ${MI})
# TEST = "not running on the STM32": selects the portable code paths.
target_compile_definitions(recursive_core PUBLIC TEST _USE_MATH_DEFINES)
target_compile_features(recursive_core PUBLIC cxx_std_17)
set_target_properties(recursive_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "The Mutable Instruments code uses variable-length arrays: build with ClangCL (cmake -T ClangCL).")
endif()
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(recursive_core PRIVATE -Wno-unused-parameter -Wno-unused-variable
    -Wno-vla-cxx-extension -Wno-unknown-warning-option -Wno-vla-extension)
endif()
