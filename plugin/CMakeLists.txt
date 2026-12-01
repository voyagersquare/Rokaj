set(ROKAJ_PLUGIN_FORMATS Standalone)
if(ROKAJ_BUILD_VST3)
    list(APPEND ROKAJ_PLUGIN_FORMATS VST3)
endif()

juce_add_plugin(Rokaj
    COMPANY_NAME "VoyagerSquare"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${ROKAJ_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE VsqR
    PLUGIN_CODE Rkaj
    FORMATS ${ROKAJ_PLUGIN_FORMATS}
    PRODUCT_NAME "Rokaj"
    VST3_CATEGORIES Instrument Sampler
    ICON_BIG "${CMAKE_SOURCE_DIR}/assets/rokaj_icon.png"
    ICON_SMALL "${CMAKE_SOURCE_DIR}/assets/rokaj_icon.png"
)

juce_add_binary_data(RokajAssets
    SOURCES
        "${CMAKE_SOURCE_DIR}/assets/rokaj_icon.png"
        "${CMAKE_SOURCE_DIR}/assets/rokaj_wordmark.png"
)

target_sources(Rokaj
    PRIVATE
        src/AudioFileIO.h
        src/AudioFileIO.cpp
        src/ArpexAudioPlugin.h
        src/ArpexAudioPlugin.cpp
        src/FavoritesManager.h
        src/FavoritesManager.cpp
        src/PadPluginHost.h
        src/PadPluginHost.cpp
        src/PluginProcessor.h
        src/PluginProcessor.cpp
        src/PluginEditor.h
        src/PluginEditor.cpp
        src/ui/RokajLookAndFeel.h
        src/ui/ArpexEditorComponent.h
        src/ui/ArpexEditorComponent.cpp
        src/ui/ExportDialogComponent.h
        src/ui/ExportDialogComponent.cpp
        src/ui/FilePluginBrowserComponent.h
        src/ui/FilePluginBrowserComponent.cpp
        src/ui/PadGridComponent.h
        src/ui/PadGridComponent.cpp
        src/ui/WaveformEditorComponent.h
        src/ui/WaveformEditorComponent.cpp
        src/ui/ChromaticKeyboardComponent.h
        src/ui/ChromaticKeyboardComponent.cpp
        src/ui/SequencerViewComponent.h
        src/ui/SequencerViewComponent.cpp
        src/ui/PianoRollViewComponent.h
        src/ui/PianoRollViewComponent.cpp
        src/ui/MixerViewComponent.h
        src/ui/MixerViewComponent.cpp
        src/ui/PerformViewComponent.h
        src/ui/PerformViewComponent.cpp
)

if(TARGET Rokaj_Standalone)
    target_sources(Rokaj_Standalone PRIVATE src/StandaloneMain.cpp)
endif()

target_compile_features(Rokaj PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(Rokaj PRIVATE /utf-8 /Zc:__cplusplus)
endif()

target_compile_definitions(Rokaj
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
)

if(WIN32)
    target_compile_definitions(Rokaj PUBLIC JUCE_ASIO=1)
endif()

target_link_libraries(Rokaj
    PRIVATE
        rokaj::dsp
        shine_mp3
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        RokajAssets
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# Isolated out-of-process VST3 scanner worker (prevents buggy third-party VST3s from crashing Rokaj.exe)
juce_add_gui_app(RokajScanner
    COMPANY_NAME "VoyagerSquare"
    PRODUCT_NAME "RokajScanner"
)

target_sources(RokajScanner
    PRIVATE
        src/PluginScannerMain.cpp
)

target_compile_features(RokajScanner PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(RokajScanner PRIVATE /utf-8 /Zc:__cplusplus)
endif()

target_compile_definitions(RokajScanner
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_PLUGINHOST_VST3=1
)

target_link_libraries(RokajScanner
    PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
