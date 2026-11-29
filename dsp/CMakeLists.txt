add_library(rokaj_dsp STATIC
    src/SamplerEngine.cpp
    src/SampleSlicer.cpp
    src/MixerBus.cpp
    src/PadInsertFx.cpp
    src/PatternSequencer.cpp
    src/PerformFx.cpp
    src/RokajEngine.cpp
    include/rokaj/dsp/Types.h
    include/rokaj/dsp/SpscQueue.h
    include/rokaj/dsp/SmoothedValue.h
    include/rokaj/dsp/SampleSlicer.h
    include/rokaj/dsp/MixerBus.h
    include/rokaj/dsp/PadInsertFx.h
    include/rokaj/dsp/SamplerEngine.h
    include/rokaj/dsp/PatternSequencer.h
    include/rokaj/dsp/PerformFx.h
    include/rokaj/dsp/RokajEngine.h
)

add_library(rokaj::dsp ALIAS rokaj_dsp)

target_include_directories(rokaj_dsp
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(rokaj_dsp PUBLIC cxx_std_20)

rokaj_set_project_warnings(rokaj_dsp)
