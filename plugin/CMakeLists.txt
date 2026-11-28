juce_add_plugin(Rokaj
    COMPANY_NAME "VoyagerSquare"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${ROKAJ_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE VsqR
    PLUGIN_CODE Rkaj
    FORMATS VST3 Standalone
    PRODUCT_NAME "Rokaj"
    VST3_CATEGORIES Fx Distortion
)

target_sources(Rokaj
    PRIVATE
        src/PluginProcessor.h
        src/PluginProcessor.cpp
        src/PluginEditor.h
        src/PluginEditor.cpp
)

target_compile_features(Rokaj PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(Rokaj PRIVATE /utf-8 /Zc:__cplusplus)
endif()

target_compile_definitions(Rokaj
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Rokaj
    PRIVATE
        rokaj::dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
