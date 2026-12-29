# OpenAM-Pulse

Hardware-level emulator of the 1995 Pulse and Pulse+ 3-oscillator programmable analog synthesizer expanded into a 24-voice polyphonic multi-board rack, packaged as a VST3, AU, CLAP, LV2, and Standalone instrument. Each voice runs the original dual Motorola MC68HC11E1 Master (`IC1007`) and Slave (`IC1011`) microcontrollers in cycle-accurate lockstep at 3.000 MHz E-clock (12.000 MHz crystal) directly from a 32 KB (`27C256`) EPROM binary, including Master's power-on SCI bootstrap upload of Slave's firmware, feeding 3.000 MHz hardware timer edges and 12-bit DAC voltages into a circuit-level model of the analog voice board and 24 dB/oct discrete transistor ladder filter. Secondary voice boards sleep when idle and wake lazily on chords, keeping single-note playback at 1-board CPU cost while scaling up to 24 full voices on demand.

Unofficial hardware preservation project; independent software instrument.

![OpenAM-Pulse running Pulse OS v2.01 on P41 Analog Bass](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Bring your own ROM

No proprietary EPROM binaries are included in this repository. Supply your own legally dumped 32 KB (`27C256`) Pulse and/or Pulse+ EPROM image(s):

| File | Description | Size |
|---|---|---|
| `pulse_v201.bin` (also accepts `pulse.bin`) | Pulse OS v2.01 EPROM (`IC1008`, 27C256) | 32,768 bytes (32 KB) |
| `pulse_plus_v201.bin` (optional; also accepts `pulse_plus.bin`) | Pulse+ OS v2.01 EPROM (`IC1008`, 27C256) | 32,768 bytes (32 KB) |

On startup, OpenAM-Pulse automatically searches:

1. `<cwd>/roms/`
2. `<plugin_or_executable>/roms/` and `<plugin_or_executable>/`
3. `<Documents>/OpenAM-Pulse/roms/`

You can also load any compatible 32 KB Pulse or Pulse+ EPROM at runtime using the **LOAD ROM** button in the top bar.

## Bundled presets

OpenAM-Pulse includes **Alan M Bank A** (`presets/Alan_M_Pulse_Bank_A.syx` and `presets/Alan_M_Pulse_Bank_A_names.txt`), 40 original monophonic patches (20 Bass, 18 Lead, 2 Pluck) authored by Alan Marcero and curated from 50 4-pole ladder patches. It is the primary startup bank (loading `P01 - BA AlwaysMono` on fresh launch when no prior session or DAW state is restored), maps to host program slots `0..39` while keeping User RAM `P01..P40` and Factory ROM `P41..P99` + `Prn` intact, appears as a read-only bank at the top of the Patch & Bank Browser with full patch names (raw Pulse 77-byte SysEx stores no name field), and loads a single raw 77-byte `SNDP` frame into the edit buffer per selection without overwriting User RAM. See [presets/README.md](presets/README.md) for SHA-256 checksums and hardware import notes.

## Emulated hardware architecture

| Subsystem | Emulated hardware | Implementation details |
|---|---|---|
| Master MCU | Motorola MC68HC11E1 (`IC1007`, Normal Expanded Mode) @ 3.000 MHz E-clock (`emu/Cpu68hc11.h/.cpp`, `emu/PulseBoard.h/.cpp`) | Executes 32 KB EPROM (`$8000..$FFFF`) with 512 B RAM (`$0000..$01FF`) and 512 B internal EEPROM (`$B600..$B7FF`). Uploads three 512-byte Slave firmware stages over SCI (`11,718.75 bps`) at power-on, initializes blank EEPROMs with 40 user patches, runs the 523.3 Hz (`TOC2 += $1665`) modulation engine (2 envelopes, 2 LFOs, 4-slot mod matrix, glide, arpeggiator, MIDI CC/SysEx/Clock @ 31,250 bps), scans 6 pots via ADC (`PE0..PE5`), refreshes the 12-bit S&H DAC, and drives the SPI display/LED shift registers. |
| Slave MCU | Motorola MC68HC11E1 (`IC1011`, Special Bootstrap Mode) @ 3.000 MHz E-clock | Boots from Master's SCI upload into 512 B RAM + 512 B EEPROM, exchanges 12-byte SPI packets handshaked with Master `PA0` via `PORTC.5`, scans 4 active-low panel switches (`PORTC[3:0]`), drives 6 analog waveshaper switches (`PORTB[5:0]`), and generates cycle-exact 3.000 MHz Output Compare timer edges (`OC1..OC5` on `PA7..PA3`) for all three oscillators, including `CFORC`/`OC1M` Hard Sync resets. |
| Non-volatile memory | 3x 93C66 (256 x 16-bit) Microwire serial EEPROMs (`emu/Eeprom93C66.h`) | Bit-banged by Slave on `PORTB`/`PORTC`/`PORTA` to store all 40 user RAM patches (`P01..P40`). Full 2,560-byte NVRAM (Master EEPROM + Slave EEPROM + 3x 93C66) persists automatically in DAW plugin state. |
| DAC and display bus | 12-bit DAC + 16-ch S&H (`$4000..$40FF`), SPI 3-digit `LTS547AP` 7-seg & LEDs | Exact bus-encoded 12-bit DAC decoding (`ch = addr & 0x0F`, `val12 = (data << 4) | ((addr >> 4) & 0x0F)`) for OSC 1/2/3 & Noise levels, ramp slope CVs, Pulse+ External Audio In VCA (`$4007`), Ladder Cutoff/Resonance, Stereo OTA VCA L/R, and Gate/CV Out. All display segments and Matrix/MIDI LEDs draw directly from Master's live SPI shift-register output. |
| Analog oscillators and mixer | 3x timer-clocked oscillators + 4-ch mixer + avalanche noise (`dsp/PulseAnalogEngine.h/.cpp`) | Driven from Slave's 3.000 MHz `OC5/OC4` (OSC 1 + `PA3 ^ PA4` PWM XOR), `OC3/OC2` (OSC 2 + `PA5 ^ PA6` PWM XOR + `OC1` Hard Sync), and `OC1` (OSC 3), with PolyBLEP2/PolyBLAMP2 anti-aliasing at 333 ns edge timestamps, bowed-ramp curvature, OSC 2 x OSC 3 Cross-Mod (`CrS`), avalanche noise, and Pulse+ External Audio Input. |
| Analog filter and VCA | 24 dB/oct discrete transistor ladder VCF + Dual LM13700 stereo VCA | ZDF/TPT 4-pole nonlinear transistor ladder (`CA3046` + `2N2484` differential pairs) solved via 3-iteration Newton-Raphson with sparse 4x4 Jacobian at adaptive 2x/4x oversampling, 384 DAC counts/octave tracking, self-oscillation, comparator feedback wired to Master `IC1 (PA2)` for calibration, and equal-power stereo panning from `$400A`/`$400B`. |
| Polyphonic voice rack | 24-voice multi-board rack (`src/PulseRack.h`) | Stacks 24 independent Pulse / Pulse+ boards by default. Board 0 owns the 3-digit display, LEDs, front panel, NVRAM, SysEx readback, and arpeggiator sync; boards 1..23 clone the post-boot state and patch lazily, step only while held or decaying above -80 dBFS, and mirror live CCs, SysEx, pitch bend, mod wheel, aftertouch, and sustain pedal across active voices. |

## Dual firmware support and front panel

![OpenAM-Pulse running Pulse+ OS v2.01 in Shift Page 2 Oscillator PWM mode](docs/screenshots/pulse_plus_shift.png)

- Faithful 1995 Pulse / Pulse+ 2U matte slate-navy Nextel faceplate with the coral-orange double-ellipse `MOD SOURCES` / `DESTINATIONS` chart, mitered 3-digit red 7-segment display and `MIDI` LED, coral pulse-spike `Pulse` / `Pulse+` and `OPENAM` badges, front-panel `UNISON` module (`UNISON`, `ANALOG` mode switch with right-click Model/Body/Vintage calibration, `VOICES`, `DETUNE`, `SPREAD`), round `Store`/`Compare` buttons, tall capsule `Mode / Dump` button, cyan-blue `Shift` button, and 6 vertical matrix row LEDs.
- Switch live between **Pulse OS v2.01** and **Pulse+ OS v2.01** (routing DAW audio input through the Pulse+ External Audio In VCA into the 24 dB Transistor Ladder Filter) from the top utility bar.
- Click the 3-digit 7-segment display or top patch bar (`<` / `>`) to browse **Alan M Bank A** (`P01..P40`, primary startup bank) along with all 100 hardware slots (40 User RAM `P01..P40`, 59 Factory ROM `P41..P99`, and `Prn` random patch generator).
- Click any cell in the authentic 6-row silkscreen matrix (`OSC1`, L-shaped `OSC2`, `OSC3`, `MIX`, `ENV1/2`, `MOD`, `ARP`, `GLB`, `VCF`, `VCA`) to jump directly to that row and Page 1 / Page 2 (Shift); control the iconic signal-red Knob 1 and 5 matte slate-grey knobs via mouse drag or scroll wheel (Shift-drag for fine adjustment, double-click to reset to the default).
- Recessed smoked-glass telemetry strip with live dual-trace analog oscilloscope, 24 dB/oct cyan transistor ladder filter response curve, live `O1..O3`/`NOISE`/`GATE`/`SYNC`/`EXT IN` indicators, and `E1/E2/L1/L2` segmented LED meters, paired with a Pulse-styled coral-arc Pitch/Mod wheel bay and playable 49-key `C2-C6` mouse and QWERTY keybed.
- Additive collapsible **Full Parameter Editor** panel (`EDITOR` toggle in the top header bar, expanded by default) exposing all 72 Pulse / Pulse+ parameters directly on one screen — `OSC 1/2/3`, `Analog Mixer` (including Pulse+ `EXT IN`), `24 dB Ladder VCF`, `Stereo VCA`, `ENV 1/2`, `LFO 1/2`, `Pitch & Portamento`, `Arpeggiator`, `Global` SysEx settings (`Master Tune`, `Control X`, `MIDI Channel`, `Device ID`), and all 4 `Mod Matrix` slots plus Pulse+ `CV 2 Out` — wired directly to the Dual-68HC11E1 MIDI CC / SysEx engine and full DAW automation.

## Hardware verification

Measured at 48 kHz unless noted:

| Subsystem / metric | Measured result |
|---|---|
| Dual MC68HC11E1 live OSC 1 tuning (A4 = 440 Hz) | 440.01 Hz (Pulse) / 440.30 Hz (Pulse+) from live 3.000 MHz Slave `OC5` |
| 24 dB/oct Transistor Ladder response (`fc = 1 kHz`) | -0.19 dB @ 100 Hz, -12.06 dB @ `fc`, -28.02 dB @ 2 kHz, 24.13 dB/oct stopband |
| 24 dB/oct Transistor Ladder self-oscillation tracking (C3-C6) | -4.02 cents across 4 octaves, 0.00 cents drift across 44.1 / 48 / 96 kHz |
| 24 dB/oct Transistor Ladder sub-oscillation floor (`DAC = 3000`) | -131.0 dBFS (no false oscillation) |
| Stereo OTA VCA panner separation (`CC 10 = 0 / 127`) | Hard-L `(0.535, 0.000)`, Hard-R `(0.055, 0.534)` |
| 100-patch sweep (`P01..P99` + `Prn`) | 99 / 100 audible, 0 NaN/Inf, 0 clipping (`maxPeak = 0.514`) |
| Full-load CPU (Dual 68HC11E1 + Analog DSP @ 48 kHz) | ~11.3% single-core (`8.9x` realtime), warm NVRAM reboot `268 ms` |

## Building from source

Requires CMake 3.22+ and a C11/C++17 compiler. Formats default to VST3 and Standalone, plus AU on macOS and LV2 on Linux (override via `-DPULSE_FORMATS=...`). CLAP builds on every platform (`-DOPENAM_BUILD_CLAP=OFF` turns it off). JUCE 8.0.9 is fetched from GitHub unless `-DPULSE_JUCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

On Windows with LLVM `clang-cl`, Ninja, and `xwin`:

```powershell
.\build.ps1
```

Outputs are written under `build/OpenAMPulse_artefacts/Release/` (`VST3/OpenAM-Pulse.vst3`, `AU/OpenAM-Pulse.component` on macOS, `LV2/OpenAM-Pulse.lv2` on Linux, `CLAP/OpenAM-Pulse.clap`, and `Standalone/OpenAM-Pulse`).

### Running tests

```bash
./build/test_68hc11
./build/test_pulse_dsp
./build/test_pulse_params
./build/test_pulse_rack
./build/test_pulse_hw
```

- `test_68hc11` (no ROM required): checks MC68HC11E1 ISA, `MUL`/`IDIV`/`FDIV`, bit ops, write-1-to-clear `TFLG1`, internal `PPROG` EEPROM programming, and bit-banged 93C66 Microwire EEPROM I/O.
- `test_pulse_dsp` (no ROM required): checks 24 dB/oct Transistor Ladder frequency response, stopband slope, self-oscillation tracking across C3-C6 and 44.1/48/96 kHz, and noise floor.
- `test_pulse_params` (no ROM required): checks all 72 Pulse / Pulse+ parameter specifications, MIDI CC uniqueness, value clamping/formatting, 77-byte Program Dump SysEx parsing, 12-byte Global Parameter Dump SysEx round-trip, and the bundled `Alan M Bank A` `.syx` framing, checksums, and companion names file.
- `test_pulse_rack` (no ROM required; extends with live audio checks when `roms/` is present): checks 24-voice polyphonic board allocation, board 0 mono preference, `note -> board` release routing, sustain pedal, oldest-releasing and oldest-held voice stealing, and lazy patch sync and sleeping.
- `test_pulse_hw` (uses `roms/`): cold-boots both Pulse v2.01 and Pulse+ v2.01 ROMs, verifies panel buttons, ADC pots, stereo panning, 100-patch audio sweep, realtime speed, and NVRAM warm-reboot persistence.

## License

Distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
