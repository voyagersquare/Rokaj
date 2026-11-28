add_library(rokaj_dsp STATIC
    src/ProcessorDsp.cpp
    include/rokaj/dsp/Parameters.h
    include/rokaj/dsp/SmoothedValue.h
    include/rokaj/dsp/ProcessorDsp.h
)

add_library(rokaj::dsp ALIAS rokaj_dsp)

target_include_directories(rokaj_dsp
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(rokaj_dsp PUBLIC cxx_std_20)

rokaj_set_project_warnings(rokaj_dsp)
