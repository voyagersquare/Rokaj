# Rokaj Sampler

Samostalni **Windows 11** audio sampler (plus VST3) inspiriran programom **Koala Sampler**, izrađen u **C++20 / JUCE 8 / CMake** s potpuno odvojenim DSP engineom (`rokaj::dsp`), Catch2 unit testovima i automatskim GitHub Actions Windows x64 buildom.

## Funkcionalnosti

- **4 banke × 16 padova (64 pada — Banke A, B, C, D)**
  - Drag-and-drop učitavanje `WAV`, `MP3`, `FLAC`, `AIFF`, `OGG` i Windows Media datoteka direktno na padove (podržava i ubacivanje više datoteka odjednom).
  - Okidanje mišem (osjetljivo na poziciju/velocity), tipkovnicom (`1–4`, `Q–R`, `A–F`, `Z–V`) i **MIDI** kontrolerom (MPC note `36–51` za aktivnu banku, ili kromatski mod).
  - Ugrađeni **Demo Kit** (Kick 808, Snare, Closed/Open Hat, Clap, Rimshot, Sub Bass, Lo-Fi Chord + demo pattern) za trenutni rad po pokretanju.
- **SAMPLE — Uređivač sampla & snimanje**
  - Interaktivni waveform prikaz s povlačenjem **Start / End** trim ručica i playhead kursorom uživo.
  - Kontrole po padu: `Volume (dB)`, `Pitch (±24 st)`, `Pan`, `Attack`, `Release`, `1-Shot / Hold`, `Loop`, `Reverse`, `Choke Group (Off, 1–4)`, `Crop`, `Normalize`, `Clear`.
  - **Snimanje zvuka uživo** s mikrofona / audio ulaza direktno na odabrani pad + **Resample** (snimanje master izlaza uključujući sekvencer i Perform FX direktno na pad).
  - **Kromatski mod (`KEYS`)**: 2-oktavna klavijatura (`-12` do `+12` polutonova) za melodično sviranje odabranog sampla.
- **SEQUENCE — Pattern Loop Sekvencer**
  - **8 pattern slotova (`P1`–`P8`)** duljine `1`, `2`, `4` ili `8` taktova.
  - Interaktivna step mreža (16 koraka po taktu s prebacivanjem taktova i playhead linijom), **live overdub snimanje** (`REC SEQ`), **BPM** (`40–240`), **metronom**, **kvantizacija** (`Off, 1/4, 1/8, 1/16, 1/32`), **swing** (`0–50%`), `Clear`, `Copy -> Next` i **Bounce to Pad**.
- **PERFORM — Efekti za sviranje uživo**
  - 5 vertikalnih performance fadera s **`HOLD`** (vraća se na neutralno pri puštanju) i **`LATCH`** modom:
    1. **DJ Filter** (bipolarni Low-Pass ↔ High-Pass + rezonanca)
    2. **Stutter / Beat Repeat** (sinkronizirano na BPM: `1/4`, `1/8`, `1/16`, `1/32`)
    3. **Lo-Fi Crush** (bitcrush + smanjenje sample ratea + toplina)
    4. **Reverb** (stereo prostor)
    5. **Tape Stop** (vinyl brake usporavanje do zaustavljanja)
  - Brzo prebacivanje patterna (`P1`–`P8`) i **Resample Live** direktno iz Perform pogleda.
- **Projekti i Export**
  - Spremanje i učitavanje samostalnih `.rokaj` projekata (ZIP arhiva s `project.json` + ugrađenim 24-bit WAV samplovima).
  - Export aktivnog pattern loopa ili odabranog (trimanog) pada u **24-bit WAV**.

## Prečaci na tipkovnici

- `1 2 3 4` / `Q W E R` / `A S D F` / `Z X C V` — okidanje 16 padova aktivne banke
- `Space` — Play / Stop sekvencera
- `F1` / `F2` / `F3` — prebacivanje tabova `SAMPLE` / `SEQUENCE` / `PERFORM`

## Struktura projekta

```text
Rokaj/
├── CMakeLists.txt
├── CMakePresets.json
├── dsp/                                 # Odvojena čista C++20 DSP biblioteka (rokaj::dsp, bez JUCE-a)
│   └── include/rokaj/dsp/
│       ├── Types.h                      # 64-pad tipovi, SampleBuffer, PadSettings
│       ├── SpscQueue.h                  # Lock-free SPSC red za audio thread
│       ├── SmoothedValue.h              # Real-time safe smoothing
│       ├── SamplerEngine.h              # 32-glasovni polifoni sampler (pitch, reverse, loop, choke)
│       ├── PatternSequencer.h           # 8-pattern loop sekvencer, swing, quantize, metronom
│       ├── PerformFx.h                  # DJ Filter, Stutter, Lo-Fi Crush, Reverb, Tape Stop
│       └── RokajEngine.h                # Glavni DSP koordinator + lock-free snimanje/resample
├── plugin/                              # JUCE 8 Windows 11 Standalone (.exe) + VST3 aplikacija
│   └── src/
│       ├── AudioFileIO.h/.cpp           # WAV/MP3/FLAC/OGG loader, WAV export, .rokaj save/load, Demo Kit
│       ├── PluginProcessor.h/.cpp       # Audio/MIDI bridge, lock-free swap, recording
│       ├── PluginEditor.h/.cpp          # Glavno 3-tab sučelje, transport, prečaci
│       └── ui/                          # LookAndFeel, PadGrid, WaveformEditor, ChromaticKeyboard, Sequencer, Perform
├── tests/                               # Catch2 v3 unit testovi (CTest)
└── .github/workflows/windows-build.yml  # Automatski Windows x64 Release build i ZIP artefakti
```

## Build & testiranje

### Windows 11 x64 (Standalone + VST3 + testovi)

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-release --parallel
ctest --preset windows-x64-release
```

### Brzi headless DSP testovi (Windows / Linux / macOS)

```bash
cmake --preset dsp-tests
cmake --build --preset dsp-tests --parallel
ctest --preset dsp-tests
```

### Preuzimanje gotovog Windows 11 `.exe` i `.vst3` iz GitHub Actions

Svaki push na `main` automatski gradi Windows x64 Release verziju i generira ZIP artefakte u kartici **Actions**:
- `Rokaj-Windows-x64` (`Standalone/Rokaj.exe` + `VST3/Rokaj.vst3`)
- `Rokaj-Windows-x64-Standalone` (`Rokaj.exe`)
- `Rokaj-Windows-x64-VST3` (`Rokaj.vst3`)