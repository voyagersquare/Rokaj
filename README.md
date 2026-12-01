# Rokaj Sampler

Samostalni **Windows 11** audio sampler (plus VST3) inspiriran programom **Koala Sampler (+ Samurai)**, izrađen u **C++20 / JUCE 8 / CMake** s potpuno odvojenim DSP engineom (`rokaj::dsp`), Catch2 unit testovima i automatskim GitHub Actions Windows x64 buildom.

## Funkcionalnosti

- **4 banke × 16 padova (64 pada — Banke A, B, C, D)**
  - Drag-and-drop učitavanje `WAV`, `MP3`, `FLAC`, `AIFF`, `OGG` i Windows Media datoteka (podržava ubacivanje više datoteka odjednom).
  - **Drag-to-Swap** zamjena padova (`SWAP` mod ili `Shift + povlačenje`) i **prilagođene boje padova** (10 paleta putem desnog klika ili gumba za boju u editoru).
  - Okidanje mišem (velocity-osjetljivo), tipkovnicom (`1–4`, `Q–R`, `A–F`, `Z–V`) i **MIDI** kontrolerom.
  - Ugrađeni **Demo Kit** (Kick 808, Snare, Closed/Open Hat, Clap, Rimshot, Sub Bass, Lo-Fi Chord + dva demo patterna i Song Chain).
- **SAMPLE — Waveform Editor, Auto-Chop, Time-Stretch & Snimanje**
  - Interaktivni waveform s **zoomom** (`- / Fit / +` i kotačić miša), horizontalnim pomicanjem (`Shift/desni klik + povlačenje`), povlačenjem **S / E** trim ručica i playheadom uživo.
  - **Auto-Chop / Slicing**: automatska detekcija tranzijenata s podešavanjem osjetljivosti (`Auto-Chop`) ili jednaka podjela na `2 / 4 / 8 / 16` dijelova (`Slice...`), prikaz linija rezova na waveformu i raspoređivanje na padove (`To Pads`) s automatskom choke grupom.
  - **Time-Stretch / BPM Sync**: WSOLA pitch-neovisni time-stretch (`STRETCH` + `1 / 2 / 4 / 8 / 16 Beats`) za usklađivanje tempa loopa bez promjene visine tona.
  - Snimanje s **mikrofona / audio ulaza** direktno na pad + **Resample** master izlaza, te **2-oktavni kromatski mod (`KEYS`)**.
- **SEQUENCE — Napredni Pattern & Song Sekvencer**
  - **8 pattern slotova (`P1`–`P8`)** duljine `1–8` taktova, BPM (`40–240`), kvantizacija (`Off, 1/4–1/32`), swing (`0–50%`), metronom i **Bounce to Pad**.
  - **Uređivanje velocityja po koraku**: povucite vertikalno po aktivnom koraku u mreži za dinamiku (`10%–100%`).
  - **Undo / Redo** (`Undo` / `Redo` gumbi ili `Ctrl+Z` / `Ctrl+Y`).
  - **Automatski 4-beat Count-In** (`COUNT-IN`) prije live snimanja s prikazom odbrojavanja.
  - **Song Mode** (lančano puštanje patterna npr. `P1 → P1 → P2`) s vizualnom trakom i offline exportom cijele pjesme u WAV.
- **MIXER — Per-Pad FX & Send Busovi**
  - 64 kanala (po 8 preglednih kanala po stranici: `Pads 1–8` / `Pads 9–16` za svaku banku `A–D`): **3-band EQ** (`Low / Mid / High`), **1-knob Kompresor**, **Delay Send**, **Reverb Send**, **Pan**, **Volume fader**, **Mute (`M`)** i **Solo (`S`)**.
  - Master **Ping-Pong Delay Bus** (BPM sync `1/4, 1/8D, 1/8, 1/16`, Feedback, Return) i **Stereo Reverb Bus** (Decay, Return).
- **PERFORM — Live Performance FX**
  - 5 vertikalnih fadera s **`HOLD`** / **`LATCH`** načinom: **DJ Filter** (LPF ↔ HPF + Res), **Stutter / Beat Repeat**, **Lo-Fi Crush**, **Reverb** i **Tape Stop** (Vinyl Brake) + **Resample Live**.
- **ARPEX — Ugrađeni Arpeggio Lead Synth (Nexus-Style)**
  - Ugrađeni polifoni/mono sintisajzer koji se učitava direktno u **Slot 1 (`INST`)** bilo kojeg pada (putem `VST / FX` browsera, desnog klika na pad ili iz Piano Rolla — bez potrebe za vanjskim VST3 pluginom).
  - Pokreće se sa čistim **`Default Sawtooth`** presetom za izradu vlastitih zvukova + **64 dodatna Factory preseta** (ukupno **65 Factory preseta**: EDM/Trance, Trap/Hip-Hop, Synthwave/80s, House/Techno, Cinematic/Ambient, DnB/Bass, Pop/Club) + **10 gotovih Arp patterna**.
  - **User Presets & Floppy Disk Save**: spremanje vlastitih preseta klikom na ikonu diskete i pregled kroz padajući izbornik podijeljen na **`Factory Presets`** i **`User Presets`**.
  - **Napredni 16/32-step Arpeggiator**: `Up / Down / Up-Down / Down-Up / As Played / Random / Chord Gate`, BPM sync (`1/4`–`1/32` + dotted/triplets), `1–4` oktave, `Swing`, `Latch/Hold`, `Retrigger` te per-step uređivanje: **Active**, **Velocity**, **Gate**, **Octave (`-2..+2`)**, **Semitone (`-12..+12`)**, **Tie (Legato)** i **Slide (Glide)**.
  - **Piano Roll Typing Keyboard (Ableton Live raspored)**: automatski se uključuje pri otvaranju Piano Rolla (`A S D F G H J K L ; '` bijele tipke, `W E T Z U O P` crne tipke, `Y / X` oktave `C1–C6`, `C / V` velocity) uz automatsko sviranje putem vanjskog MIDI kontrolera.
- **Projekti i Export**
  - Samostalni `.rokaj` projekti (ZIP s `project.json` v2 + ugrađenim 24-bit WAV samplovima i spremljenim **Arpex** synth presetima).
  - 24-bit WAV / MP3 export aktivnog patterna, cijelog **Song Chaina** ili odabranog pada.

- **Prečaci na tipkovnici**

- `1 2 3 4` / `Q W E R` / `A S D F` / `Z X C V` — okidanje 16 padova aktivne banke
- `Space` — Play / Stop sekvencera
- `Ctrl + Desni klik + povlačenje` (u `SEQUENCE` tabu) — odabir više nota odjednom, zatim `Delete` / `Backspace` za brisanje (`Esc` poništava odabir, `Ctrl+A` odabire sve vidljive note)
- `Ctrl+Z` / `Ctrl+Y` — Undo / Redo izmjena sekvencera
- `F1` / `F2` / `F3` / `F4` — prebacivanje tabova `SAMPLE` / `SEQUENCE` / `MIXER` / `PERFORM`
- `Shift + povlačenje pada` — brza zamjena dva pada (Swap)

## Audio driveri (Windows 11)

- Podržani su **svi ASIO driveri** (`JUCE_ASIO=1`: npr. UMC ASIO, Focusrite, Steinberg, RME, ASIO4ALL, FL Studio ASIO, FlexASIO...), kao i **Windows Audio (WASAPI / Exclusive / Low Latency)** i **DirectSound** putem **Options → Audio/MIDI Settings**.

## Build & testiranje

```powershell
# Windows 11 x64 (Standalone + VST3 + testovi)
cmake --preset windows-x64
cmake --build --preset windows-x64-release --parallel
ctest --preset windows-x64-release

# Brzi headless DSP testovi (Windows / Linux / macOS)
cmake --preset dsp-tests
cmake --build --preset dsp-tests --parallel
ctest --preset dsp-tests
```