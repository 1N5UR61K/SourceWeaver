# Headless test of the plugin classes (Source functions, undo/redo, window drawing).
juce_add_console_app(SourcererPluginTest PRODUCT_NAME "SourcererPluginTest")
target_sources(SourcererPluginTest PRIVATE
  main.cpp
  ../../plugin/PluginProcessor.cpp
  ../../plugin/PluginEditor.cpp
  ../../plugin/GridView.cpp
  ../../plugin/RowList.cpp
  ../../plugin/CellEditor.cpp
  ../../plugin/SoundPanel.cpp ../../plugin/ToolPanels.cpp ../../plugin/PatternStrip.cpp ../../plugin/PluginMidiExport.cpp)
target_include_directories(SourcererPluginTest PRIVATE ../../plugin)
target_compile_definitions(SourcererPluginTest PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1
  JucePlugin_Name="Sourcerer")
target_link_libraries(SourcererPluginTest PRIVATE
  source_core juce::juce_audio_utils juce::juce_recommended_config_flags)
