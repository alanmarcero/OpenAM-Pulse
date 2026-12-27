#pragma once

#include "Cpu68hc11.h"
#include "Eeprom93C66.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace pulse {

// Cycle-exact hardware timer event emitted by Slave 68HC11E1 (IC1011) OC1..OC5
struct OscTimerEvent {
    uint64_t cycle = 0;      // 3.000 MHz E-clock timestamp
    uint8_t oldPa = 0;       // Slave PORTA before event
    uint8_t newPa = 0;       // Slave PORTA after event
    uint8_t firedMask = 0;   // TFLG1 bits: 0x80=OC1(OSC3), 0x40=OC2(OSC2 PW), 0x20=OC3(OSC2), 0x10=OC4(OSC1 PW), 0x08=OC5(OSC1)
    uint8_t portB = 0;       // Slave PORTB waveform select bits [5:0]
    uint8_t oc1m = 0;        // Slave OC1M mask active during the event (0xE0 = OC1 hard sync override)
    bool forced = false;     // CFORC hard-sync force
};

// Complete Pulse / Pulse+ digital hardware board:
//  - Master MC68HC11E1 (IC1007) @ 3.000 MHz E-clock (12.000 MHz crystal) + 32 KB EPROM (27C256)
//  - Slave  MC68HC11E1 (IC1011) @ 3.000 MHz E-clock in Special Bootstrap Mode (bootloaded by Master!)
//  - 3 x 93C66 (256x16-bit) Microwire Serial EEPROMs on Slave for 40 User RAM patches
//  - 12-bit DAC + 16-channel Sample-and-Hold ($4000..$40FF)
//  - SPI-multiplexed 3-digit 7-segment LED display + 6 Matrix Row LEDs + MIDI LED
//  - 4 Front-panel hardware buttons (Slave PORTC[3:0], active-low)
//  - 6 Front-panel rotary potentiometers (Master ADC PE0..PE5) + Pulse+ CV In (PE6..PE7)
//  - Hardware MIDI In/Out UART @ 31,250 bps (Master SCI)
//  - Analog filter self-oscillation zero-crossing feedback -> Master IC1 (PA2)
class PulseBoard {
public:
    static constexpr double kEClockHz = 3000000.0; // 12.000 MHz XTAL / 4
    static constexpr size_t kRomSize = 32768;

    // Front-panel hardware buttons (Slave PORTC bits 0..3, active-low)
    enum Button : uint8_t {
        BtnDown  = 0, // Bit 0: Program Down / Store (shifted)
        BtnUp    = 1, // Bit 1: Program Up / Compare (shifted)
        BtnMode  = 2, // Bit 2: Matrix Row Select / Utility (shifted)
        BtnShift = 3  // Bit 3: Page 2 Shift toggle
    };

    // 16-channel 12-bit Sample-and-Hold DAC ($4000..$400F)
    enum DacChannel : uint8_t {
        DacOsc1Level  = 0,  // $4000
        DacOsc2Level  = 1,  // $4001
        DacOsc3Level  = 2,  // $4002
        DacNoiseLevel = 3,  // $4003
        DacOsc1Slope  = 4,  // $4004 (exponential ramp current CV)
        DacOsc2Slope  = 5,  // $4005
        DacOsc3Slope  = 6,  // $4006
        DacExtInLevel = 7,  // $4007 (Pulse Plus External Audio In VCA)
        DacCutoff     = 8,  // $4008 (24 dB/oct Transistor Ladder Cutoff CV)
        DacResonance  = 9,  // $4009 (24 dB/oct Transistor Ladder Resonance CV)
        DacVcaLeft    = 10, // $400A (Stereo OTA VCA Left)
        DacVcaRight   = 11, // $400B (Stereo OTA VCA Right)
        DacGateOut    = 14, // $400E (Pulse Plus Gate Out)
        DacCvOut      = 15  // $400F (CV Out / Aux)
    };

    struct HardwareState {
        // 3-digit 7-segment display bitmasks (bit0=a..bit6=g, bit7=dp)
        std::array<uint8_t, 3> segDigits{ 0, 0, 0 };
        std::string displayText; // Decoded 3-char ASCII approximation
        uint8_t ledByte = 0;     // Raw $AC LED register (bits 0..5 = rows, bit 6 = MIDI)
        bool rowLeds[6]{};       // Live lit state of rows 0..5 (from real SPI display bus!)
        bool midiLed = false;
        bool shiftPage2 = false; // Master $97 bit 0 (also reflected by blinking row LED!)
        uint8_t activeRow = 0;   // 0..5
        uint8_t program = 0;     // 0..99 (displayed as 01..99, 00=100)
        bool isPulsePlus = false;
        bool bootComplete = false;
        bool romLoaded = false;

        // Live 12-bit DAC channels ($4000..$400F)
        std::array<uint16_t, 16> dac12{};
        uint8_t slavePortB = 0;  // Live waveform mux switches
        bool hardSync = false;

        // Live Master RAM parameter mirror (read-only snapshot for UI meters/tooltips)
        std::array<uint8_t, 0x50> patchRam{};
        uint8_t env1Val = 0;
        uint8_t env2Val = 0;
        int8_t lfo1Val = 0;
        int8_t lfo2Val = 0;
        uint8_t currentNote = 60;
        bool gateActive = false;
    };

    PulseBoard();

    // Load 32 KB EPROM binary (Pulse v201 or Pulse Plus v201)
    bool loadRom(const uint8_t* data, size_t size);
    bool loadRomFile(const std::string& path);
    bool isRomLoaded() const { return romLoaded_; }
    bool isPulsePlus() const { return isPulsePlus_; }

    // Hard reset both 68HC11E1 CPUs (preserveEeprom=true keeps saved 40 user patches & settings)
    void reset(bool preserveEeprom = true);
    void copyStateFrom(const PulseBoard& src, bool copyRom = true);
    void setMidiOutEnabled(bool enabled) noexcept { midiOutEnabled_ = enabled; }

    // Run both CPUs cleanly through the complete power-on boot sequence (~1.8s of emulated time,
    // executes in ~15 ms wall-clock!). Automatically initializes blank EEPROM with factory patches.
    bool bootToReady(uint64_t maxCycles = 9000000);

    // Step Master and Slave CPUs in cycle-accurate lockstep for `cycles` E-clock ticks (3.000 MHz).
    void runCycles(uint32_t cycles);

    // Hardware inputs
    void setButton(Button btn, bool pressed);
    void setPot(uint8_t potIdx, uint8_t value0to255); // potIdx = 0..5
    uint8_t getPot(uint8_t potIdx) const { return potIdx < 6 ? pots_[potIdx] : 128; }
    void setCvIn(uint8_t ch, uint8_t value0to255); // Pulse+ PE6..PE7

    // MIDI In / Out (31,250 bps hardware UART)
    void queueMidiInByte(uint8_t byte);
    void queueMidiMessage(const uint8_t* data, size_t len);
    bool popMidiOutByte(uint8_t& out);

    // Analog filter zero-crossing comparator -> Master PA2 (IC1) for hardware calibration
    void feedFilterZeroCrossing(bool fallingEdge);

    // Drain Slave OC1..OC5 timer events accumulated during runCycles()
    const std::vector<OscTimerEvent>& timerEvents() const { return timerEvents_; }
    void clearTimerEvents() { timerEvents_.clear(); }

    // Direct hardware inspection
    const std::array<uint16_t, 16>& dac12() const { return dac12_; }
    uint8_t slavePortB() const { return slave_.portB(); }
    bool slaveHardSyncEnabled() const { return (slave_.ram()[0x43] & 0x80) != 0; }
    bool slaveOscDisabled() const { return (slave_.ram()[0x43] & 0x40) != 0; }
    bool hasPendingMidiIn() const noexcept { return !midiInFifo_.empty() || midiInCooldown_ > 0; }
    bool isGateActive() const noexcept { return master_.ram()[0x78] != 2; }
    bool isVcaSilent() const noexcept { return dac12_[DacVcaLeft] <= 352 && dac12_[DacVcaRight] <= 352; }
    uint64_t masterCycles() const { return master_.totalCycles(); }
    uint64_t slaveCycles() const { return slave_.totalCycles(); }

    HardwareState getState() const;

    // NVRAM persistence: Master 512B EEPROM + Slave 512B EEPROM + 3x 512B 93C66 = 2560 bytes total
    static constexpr size_t kNvramSize = 512 + 512 + 3 * 512;
    void saveNvram(uint8_t out[kNvramSize]) const;
    void loadNvram(const uint8_t in[kNvramSize]);

    // Decode 7-segment byte to ASCII char
    static char decode7Seg(uint8_t seg);

    // Direct CPU access for unit tests / diagnostics
    Cpu68hc11& masterCpu() { return master_; }
    Cpu68hc11& slaveCpu() { return slave_; }
    const Cpu68hc11& masterCpu() const { return master_; }
    const Cpu68hc11& slaveCpu() const { return slave_; }

private:
    void wireCallbacks();
    void updateSlaveMicrowire();
    void processMidiInPacing(uint32_t cycles);

    std::array<uint8_t, kRomSize> rom_{};
    bool romLoaded_ = false;
    bool isPulsePlus_ = false;

    Cpu68hc11 master_;
    Cpu68hc11 slave_;
    std::array<Eeprom93C66, 3> extEeprom_{};

    // 16-channel 12-bit DAC + S&H latches ($4000..$400F)
    std::array<uint16_t, 16> dac12_{};

    // Display SPI shift registers (2 bytes shifted while Master PORTA=$E8, latched on $70)
    uint8_t dispShift_[2]{ 0xFF, 0x00 };
    std::array<uint8_t, 3> segDigits_{ 0, 0, 0 };
    uint8_t ledByte_ = 0;

    // Front panel physical controls (pots 0..5 centered at 128, Pulse+ CV In 6..7 idle at 0)
    uint8_t buttonsPressedMask_ = 0; // bit0..3 = 1 when pressed (inverted to active-low on Slave PORTC[3:0])
    std::array<uint8_t, 8> pots_{ 128, 128, 128, 128, 128, 128, 0, 0 };

    // Inter-CPU lines
    bool slavePc5_ = false; // Wired to Master PA0 (IC3)
    bool masterBootPhase_ = true; // True until Master configures MIDI baud ($11)

    // MIDI In/Out FIFOs (paced at 31,250 bps = 960 E-cycles per byte)
    std::deque<uint8_t> midiInFifo_;
    std::deque<uint8_t> midiOutFifo_;
    int32_t midiInCooldown_ = 0;
    bool midiOutEnabled_ = true;

    // Cycle-exact Slave OC1..OC5 timer edge event queue
    std::vector<OscTimerEvent> timerEvents_;
};

} // namespace pulse
