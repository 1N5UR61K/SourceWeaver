include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.17-security
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# VST3 + Standalone everywhere; Audio Unit on Mac too. (No AAX.)
set(SW_FORMATS VST3 Standalone)
if (APPLE)
  list(APPEND SW_FORMATS AU)
endif()

juce_add_plugin(Sourceweaver
  COMPANY_NAME "Strata Audio"
  BUNDLE_ID com.strata-audio.sourceweaver
  PLUGIN_MANUFACTURER_CODE Strt
  PLUGIN_CODE Swvr
  FORMATS ${SW_FORMATS}
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  HARDENED_RUNTIME_ENABLED TRUE
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "Sourceweaver records your audio input into rows."
  PRODUCT_NAME "Sourceweaver"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"      # the Recursive / Sourceweaver mark (LogoPath.h), in brass; rendered by the plugin test
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon_small.png"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Sampler Generator)

target_sources(Sourceweaver PRIVATE
  PluginProcessor.cpp
  PluginEditor.cpp
  GridView.cpp
  RowList.cpp
  CellEditor.cpp
  SoundPanel.cpp ToolPanels.cpp PatternStrip.cpp PluginMidiExport.cpp KeyCommands.cpp PluginCommands.cpp
  StandaloneApp.cpp PluginRecursive.cpp
  recursive/RecursiveParams.cpp recursive/RecursiveUI.cpp recursive/Visualizers.cpp
  recursive/RecursiveMod.cpp recursive/ModPanel.cpp)
target_include_directories(Sourceweaver PRIVATE ${CMAKE_CURRENT_LIST_DIR}/recursive)

target_compile_definitions(Sourceweaver PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  # ASIO (Windows standalone): uses the ASIO SDK files that come with JUCE (Steinberg, GPLv3).
  JUCE_ASIO=1
  # Our own standalone window (StandaloneApp.cpp): maximise + full-screen buttons, input always open.
  JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

target_link_libraries(Sourceweaver
  PRIVATE
    source_core
    recursive_core
    juce::juce_audio_utils
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)

option(SRC_BUILD_PLUGIN_TEST "Headless test app for the plugin classes" ON)
if (SRC_BUILD_PLUGIN_TEST)
  add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../tools/plugin_test ${CMAKE_BINARY_DIR}/plugin_test)
endif()
