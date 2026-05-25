cmake_minimum_required(VERSION 3.22)
project(SPCPlayPlugin VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)

add_subdirectory(JUCE)

juce_add_plugin(SPCPlayPlugin
    COMPANY_NAME "mtakamoto"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Mtkt
    PLUGIN_CODE Spcp
    FORMATS VST3 Standalone
    PRODUCT_NAME "SPCPlay"
)

juce_generate_juce_header(SPCPlayPlugin)

target_sources(SPCPlayPlugin
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/SerialPort.cpp
        Source/VoiceManager.cpp
        Source/SPCLoader.cpp
        Source/Spc700Loader.cpp
        Source/SnesApuLoader.cpp
)

target_compile_options(SPCPlayPlugin PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/utf-8>
)

target_compile_definitions(SPCPlayPlugin
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(SPCPlayPlugin
    PRIVATE
        juce::juce_audio_utils
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
