add_executable(rokaj_dsp_tests
    src/SamplerDspTests.cpp
    src/ArpexDspTests.cpp
)

target_link_libraries(rokaj_dsp_tests
    PRIVATE
        rokaj::dsp
        shine_mp3
        Catch2::Catch2WithMain
)

target_compile_features(rokaj_dsp_tests PRIVATE cxx_std_20)
rokaj_set_project_warnings(rokaj_dsp_tests)

list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
catch_discover_tests(rokaj_dsp_tests)
