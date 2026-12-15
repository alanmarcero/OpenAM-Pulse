# OpenAM-Pulse

A 1:1 hardware-level **VST3i / Standalone (.exe)** emulator of the **1995 Waldorf Pulse & Pulse+** 3-oscillator programmable monophonic analog synthesizer.

Instead of approximating the synth's sound or modulation engine in high-level code, **OpenAM-Pulse** executes the original **Dual Motorola MC68HC11E1** Master (`IC1007`) and Slave (`IC1011`) microcontrollers in cycle-accurate lockstep at **3.000 MHz E-clock (12.000 MHz crystal)** directly from your original 32 KB (`27C256`) EPROM binary—including Master's genuine power-on SCI bootstrap download of Slave's RAM/EEPROM firmware—and feeds live 3.000 MHz hardware timer edges and 12-bit sample-and-hold DAC voltages into a circuit-level replication of the Waldorf Pulse analog voice board and 24 dB/octave Moog-Source transistor ladder filter.

Unofficial: not made, endorsed, or supported by Waldorf Music / Waldorf Electronics GmbH.

![OpenAM-Pulse running Waldorf Pulse OS v2.01 on P41 Analog Bass](docs/screenshots/preview.png)

## Hardware Architecture Emulated

### Digital Control Board (1:1 Emulated Silicon)
- **Dual Motorola MC68HC11E1 Microcontrollers @ 3.000 MHz E-Clock / 12.000 MHz XTAL** (`emu/Cpu68hc11.h/.cpp`, `emu/PulseBoard.h/.cpp`):
  - Full 4-page MC68HC11 instruction set (Base, `0x18` Y-indexed, `0x1A` CPD/LDY/STY/CPY, `0xCD` CPD/CPX/LDX/STX), bit manipulation (`BSET`/`BCLR`/`BRSET`/`BRCLR`), `MUL`/`IDIV`/`FDIV`/`DAA`, dynamic `INIT` (`$103D`) RAM/register remapping, `PPROG` (`$3B`) internal 512-byte EEPROM erase/program state machine, write-1-to-clear `TFLG1`/`TFLG2`, 16-bit free-running timer (`TCNT`), 5 Output Compares (`OC1..OC5`, `TCTL1`, `OC1M`, `OC1D`, `CFORC`), 3 Input Captures (`IC1..IC3`), SPI Master/Slave, SCI UART with authentic `IDLE`-line detection, and 8-channel 8-bit ADC (`ADCTL`/`ADR1..4`).
  - **Master MC68HC11E1 (`IC1007`, Normal Expanded Mode)**: executes the 32 KB `27C256` EPROM (`$8000..$FFFF`) with 512 B internal RAM (`$0000..$01FF`) and 512 B internal EEPROM (`$B600..$B7FF`). At power-on, Master transmits the `$FF` sync byte and three 512-byte firmware stages (`$A99B`, `$A79B`, `$A59B`) over its hardware SCI UART (`BAUD = $A2`, 11,718.75 bps) to bootload the Slave CPU, factory-initializes blank EEPROMs with all 40 user patches, runs the **523.3 Hz (`TOC2 += $1665`)** modulation engine (2× Envelopes, 2× LFOs, 4-slot Modulation Matrix, Glide/Portamento, Arpeggiator, MIDI CC/SysEx/Clock @ 31,250 bps `BAUD = $11`), scans the 6 front-panel potentiometers via ADC (`PE0..PE5`), refreshes the 12-bit S&H DAC, and drives the SPI display/LED shift registers.
  - **Slave MC68HC11E1 (`IC1011`, Special Bootstrap Mode)**: boots from Master's SCI upload into 512 B RAM + 512 B internal EEPROM (`$B600..$B7FF`), remaps registers to `$0000..$003F`, uses RAM pseudo-vectors (`$00C4..$00FF`), exchanges 12-byte SPI packets handshaked with Master `PA0 (IC3)` via Slave `PORTC.5`, scans the 4 active-low front-panel hardware buttons (`PORTC[3:0]`), drives the 6 analog waveshaper switches (`PORTB[5:0]`), and generates cycle-exact **3.000 MHz Output Compare timer edges (`OC1..OC5` on `PA7..PA3`)** for all three oscillators—including real `CFORC` / `OC1M` Hard Sync resets!
- **3 × 93C66 (256 × 16-bit) Microwire Serial EEPROMs** (`emu/Eeprom93C66.h`):
  - Bit-banged live by Slave on `PORTB.7 (CS0)`, `PORTC.7 (CS1)`, `PORTC.4 (CS2)`, `PORTC.6 (SK)`, `PORTB.6 (DI)`, and `PORTA.2 (DO)` to persist all 40 user RAM patches (`P01..P40`). Saved and restored automatically inside DAW plugin state (`2,560 B` full NVRAM: Master EEPROM + Slave EEPROM + 3× 93C66).
- **12-Bit DAC + 16-Channel Sample-and-Hold Bus (`$4000..$40FF`)**:
  - Exact Waldorf bus-encoded 12-bit DAC decoding (`ch = addr & 0x0F`, `val12 = (data << 4) | ((addr >> 4) & 0x0F)`) driving OSC 1/2/3 & Noise levels (`$4000..$4003`), exponential ramp slope CVs (`$4004..$4006`), Pulse+ External Audio In VCA (`$4007`), Moog Ladder Cutoff (`$4008`) & Resonance (`$4009`), Stereo OTA VCA Left/Right (`$400A`/`$400B`), and Pulse+ Gate/CV Out (`$400E`/`$400F`).
- **Live SPI 3-Digit 7-Segment Display (`LTS547AP`) & LED Shift Registers**:
  - Every slanted mitered LED segment and Matrix/MIDI LED is rendered directly from Master's live SPI shift-register output (`PORTA = $E8 -> $70` latch).

### Analog Voice Board (Circuit-Level DSP)
- **3 × Hardware-Timer-Clocked Analog Oscillators (`dsp/PulseAnalogEngine.h/.cpp`)**:
  - Driven directly from Slave's cycle-exact 3.000 MHz `OC5/OC4` (OSC 1 + hardware `PA3 ^ PA4` PWM XOR), `OC3/OC2` (OSC 2 + hardware `PA5 ^ PA6` PWM XOR + live `OC1` Hard Sync resets), and `OC1` (OSC 3 `PA7`), with sub-sample **PolyBLEP2 / PolyBLAMP2** anti-aliasing at exact 333 ns fractional edge timestamps, subtle analog bowed-ramp curvature, OSC 2 × OSC 3 Cross-Modulation (`CrS`), and AC coupling.
- **4-Channel Analog Mixer & Avalanche Noise**:
  - Combines OSC 1/2/3, sample-rate-invariant analog avalanche noise, and Pulse+ External Audio Input (`$4007`) through a warm-saturating pre-filter mixer stage fed by 2-pole S&H RC de-zipper filters.
- **24 dB/Oct Discrete Moog-Source Transistor Ladder VCF (`dsp/MoogLadderFilter.h`)**:
  - Zero-Delay Feedback (TPT) 4-pole nonlinear transistor ladder (`CA3046` + `2N2484` differential pairs) solved with a **3-iteration Newton-Raphson implicit solver** using a closed-form sparse 4×4 Jacobian at adaptive **2× / 4× oversampling**. Features quiescent-zeroed emitter-mismatch 2nd-harmonic warmth, exact `384 DAC counts/octave` 1V/oct tracking, pitch-stable low-THD self-oscillation, and zero-crossing comparator feedback wired back to Master `IC1 (PA2)` for hardware calibration.
- **Dual LM13700 Stereo Output VCA & Panner**:
  - Driven live from Master's `$400A` (Left) and `$400B` (Right) equal-power stereo panner DAC channels.

## Dual Firmware Support: Pulse v2.01 & Pulse+ v2.01

![OpenAM-Pulse running Waldorf Pulse+ OS v2.01 in Shift Page 2 Oscillator PWM mode](docs/screenshots/pulse_plus_shift.png)

- Switch seamlessly between **Waldorf Pulse OS v2.01** and **Waldorf Pulse+ OS v2.01** (adding External Audio In routing into the Moog Ladder Filter via DAW audio input!) directly from the top bar.
- Click the 3-digit 7-segment display or patch banner to open the **100-patch browser** (40 User RAM `P01..P40`, 59 Factory ROM `P41..P99`, and `Prn` — Waldorf's built-in Random Patch Generator).
- Click any cell in the **6×6×2 Silkscreen Matrix** to jump directly to that row and Page 1 / Page 2 (Shift), twist the 6 fluted hardware knobs (mouse drag or scroll wheel, Shift-drag for fine control, double-click to center), or press the sculpted `DOWN`, `UP`, `MODE`, and `SHIFT` hardware switches.
- Includes real-time triggered **Dual-Trace Stereo Oscilloscope**, live **24 dB/oct Moog Ladder Filter frequency response curve**, live `E1/E2/L1/L2` modulation bars, stereo LED output meters, `.syx` SysEx import/export, DAW automation bridged via real Pulse MIDI CCs, and a playable 49-key C2–C6 mouse & QWERTY keyboard with ribbed Pitch/Mod wheels.

## Measured Circuit & Hardware Verification (48 kHz)

| Subsystem / Metric | Measured Result |
|---|---|
| Dual MC68HC11E1 Live OSC 1 Tuning (A4 = 440 Hz) | **440.01 Hz** (Pulse) / **440.30 Hz** (Pulse+) from live 3.000 MHz Slave `OC5` |
| 24 dB/oct Moog Ladder Response (`fc = 1 kHz`) | **-0.19 dB** @ 100 Hz, **-12.06 dB** @ `fc`, **-28.02 dB** @ 2 kHz, **24.13 dB/oct** stopband |
| Moog Ladder Self-Oscillation Tracking (C3–C6) | **-4.02 cents** flat across 4 octaves, **0.00 cents** drift across 44.1 / 48 / 96 kHz |
| Moog Ladder Sub-Oscillation Floor (`DAC = 3000`) | **-131.0 dBFS** (zero false oscillation) |
| Stereo OTA VCA Panner Separation (`CC 10 = 0 / 127`) | Hard-L **(0.535, 0.000)**, Hard-R **(0.055, 0.534)** |
| All 100 Patches Sweep (`P01..P99` + `Prn`) | **99 / 100 audible**, 0 NaN/Inf, 0 clipping (`maxPeak = 0.514`) |
| Full-Load CPU (Dual 68HC11E1 + Analog DSP @ 48 kHz) | **~11.3% single-core** (**8.9× realtime**), warm NVRAM reboot **268 ms** |

## ROM Files

Original Waldorf Electronics EPROM binaries are **not** included in this repository. Place your own 32 KB (`27C256`) EPROM dump(s) in `roms/` (or `<Documents>/OpenAM-Pulse/roms/`):

| File | Description | Size |
|---|---|---|
| `Waldorf Pulse v201.bin` | Waldorf Pulse OS v2.01 EPROM (`IC1008`, 27C256) | 32,768 bytes |
| `Waldorf Pulse Plus v201.bin` | *(Optional)* Waldorf Pulse+ OS v2.01 EPROM (`IC1008`, 27C256) | 32,768 bytes |

You can also load any compatible 32 KB Pulse / Pulse+ ROM at runtime with the **LOAD ROM** button.

## Building from Source

Requires CMake 3.22+ and a C++17 compiler (JUCE 8.0.9 is fetched automatically if `-DPULSE_JUCE_DIR` is not supplied).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

On Windows with LLVM `clang-cl` + Ninja + `xwin`:

```powershell
.\build.ps1
```

Build outputs:
- Standalone Windows executable: `build/OpenAMPulse_artefacts/Release/Standalone/OpenAM-Pulse.exe`
- Windows VST3i synthesizer plugin: `build/OpenAMPulse_artefacts/Release/VST3/OpenAM-Pulse.vst3`

### Running Verification Tests

```powershell
.\build\test_68hc11.exe
.\build\test_pulse_dsp.exe
.\build\test_pulse_hw.exe
```

- `test_68hc11` *(no ROM required)*: verifies the MC68HC11E1 ISA, `MUL`/`IDIV`/`FDIV`, bit ops, write-1-to-clear `TFLG1` (`BCLR`), internal `PPROG` EEPROM programming, and bit-banged 93C66 Microwire EEPROM read/write.
- `test_pulse_dsp` *(no ROM required)*: verifies the 24 dB/oct Moog Ladder frequency response, stopband slope, self-oscillation tracking across C3–C6 and 44.1 / 48 / 96 kHz, and sub-oscillation noise floor.
- `test_pulse_hw` *(uses `roms/`)*: cold-boots both Waldorf Pulse v2.01 and Pulse+ v2.01 Dual-68HC11E1 ROMs, verifies hardware button & ADC pot paths, stereo panner separation, 100-patch audio sweep & realtime CPU speed, and NVRAM warm-reboot persistence.

## License

MIT License — see [LICENSE](LICENSE).
