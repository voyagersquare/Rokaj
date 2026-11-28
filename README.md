# Rokaj

C++20 / JUCE 8 (CMake) audio plugin predložak za **Windows x64 VST3 + Standalone**, s potpuno odvojenom DSP bibliotekom bez JUCE ovisnosti, Catch2 unit testovima i GitHub Actions CI workflowom.

## Struktura projekta

```text
Rokaj/
├── CMakeLists.txt                       # Glavna CMake konfiguracija (C++20, JUCE 8, Catch2)
├── CMakePresets.json                    # Preseti za Windows x64 i brze DSP-only testove
├── cmake/
│   └── CompilerWarnings.cmake           # Stroga upozorenja prevoditelja za projektne targete
├── dsp/                                 # Odvojena čista C++20 DSP biblioteka (rokaj::dsp, bez JUCE-a)
│   ├── CMakeLists.txt
│   ├── include/rokaj/dsp/
│   │   ├── Parameters.h                 # Definicije parametara, rasponi i dB/gain konverzije
│   │   ├── SmoothedValue.h              # Real-time safe linearni smoother
│   │   └── ProcessorDsp.h               # Glavna DSP klasa (Input Gain, Drive, Mix, Output Gain, Bypass)
│   └── src/
│       └── ProcessorDsp.cpp
├── plugin/                              # JUCE 8 sloj (VST3 + Standalone) povezan s rokaj::dsp
│   ├── CMakeLists.txt
│   └── src/
│       ├── PluginProcessor.h/.cpp       # APVTS, host parametri, state recall, audio callback
│       └── PluginEditor.h/.cpp          # Minimalni JUCE 8 GUI s kontrolama i attachmentima
├── tests/                               # Catch2 v3 unit testovi za DSP (CTest integracija)
│   ├── CMakeLists.txt
│   └── src/
│       └── ProcessorDspTests.cpp
└── .github/workflows/
    └── windows-build.yml                # Automatski Windows x64 build, testovi i ZIP artefakti
```

## Lokalni build (Windows x64)

Preduvjeti: **CMake 3.22+**, **Visual Studio 2022+ (MSVC s C++20 podrškom)** i **Git**.

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-release --parallel
ctest --preset windows-x64-release
```

Izlazne binarne datoteke:
- **VST3**: `build/windows-x64/plugin/Rokaj_artefacts/Release/VST3/Rokaj.vst3`
- **Standalone**: `build/windows-x64/plugin/Rokaj_artefacts/Release/Standalone/Rokaj.exe`

## Brzi headless build i testovi samo za DSP (Windows / Linux / macOS)

Pošto je `rokaj_dsp` potpuno odvojen od JUCE-a, DSP i unit testovi se mogu graditi i pokretati bez preuzimanja ili gradnje JUCE-a:

```bash
cmake --preset dsp-tests
cmake --build --preset dsp-tests --parallel
ctest --preset dsp-tests
```

## GitHub Actions (Windows x64 CI i ZIP artefakti)

Na svaki push na `main`, pull request ili ručno pokretanje (`workflow_dispatch`), workflow [`.github/workflows/windows-build.yml`](.github/workflows/windows-build.yml):
1. Preuzima/kešira **JUCE 8** (`8.0.17-security`) i **Catch2 v3** (`v3.16.1`).
2. Gradi **Windows x64 Release** targete (`Rokaj.vst3`, `Rokaj.exe`, `rokaj_dsp_tests`) sa statičkim MSVC runtimeom (`/MT`).
3. Pokreće sve unit testove putem `ctest`.
4. Objavljuje preuzimljive ZIP artefakte:
   - `Rokaj-Windows-x64` (kompletan paket: `VST3/Rokaj.vst3` + `Standalone/Rokaj.exe`)
   - `Rokaj-Windows-x64-VST3` (`Rokaj.vst3`)
   - `Rokaj-Windows-x64-Standalone` (`Rokaj.exe`)