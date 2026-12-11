# Headless test of the plugin classes (Source functions, undo/redo, window drawing).
juce_add_console_app(SourceweaverPluginTest PRODUCT_NAME "SourceweaverPluginTest")
target_sources(SourceweaverPluginTest PRIVATE
  main.cpp
  ../../plugin/PluginProcessor.cpp
  ../../plugin/PluginEditor.cpp
  ../../plugin/GridView.cpp
  ../../plugin/RowList.cpp
  ../../plugin/CellEditor.cpp
  ../../plugin/SoundPanel.cpp ../../plugin/ToolPanels.cpp ../../plugin/PatternStrip.cpp ../../plugin/PluginMidiExport.cpp
  ../../plugin/KeyCommands.cpp ../../plugin/PluginCommands.cpp
  ../../plugin/PluginRecursive.cpp ../../plugin/recursive/RecursiveParams.cpp ../../plugin/recursive/RecursiveUI.cpp
  ../../plugin/recursive/RecursiveMod.cpp ../../plugin/recursive/ModPanel.cpp
  ../../plugin/recursive/Visualizers.cpp)
target_include_directories(SourceweaverPluginTest PRIVATE ../../plugin ../../plugin/recursive)
if (MSVC)
  target_link_options(SourceweaverPluginTest PRIVATE /STACK:8388608)
endif()
target_compile_definitions(SourceweaverPluginTest PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1
  JucePlugin_Name="Sourceweaver" JucePlugin_VersionString="0.0.0")
target_link_libraries(SourceweaverPluginTest PRIVATE
  source_core recursive_core juce::juce_audio_utils juce::juce_recommended_config_flags)
