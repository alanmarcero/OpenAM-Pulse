#include "PulseBoard.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace pulse {

PulseBoard::PulseBoard() {
    rom_.fill(0xFF);
    timerEvents_.reserve(64);
    master_.setMode(Cpu68hc11::Mode::NormalExpanded);
    slave_.setMode(Cpu68hc11::Mode::SpecialBootstrap);
    wireCallbacks();
}

void PulseBoard::copyStateFrom(const PulseBoard& src, bool copyRom) {
    if (copyRom) {
        rom_ = src.rom_;
    }
    romLoaded_ = src.romLoaded_;
    isPulsePlus_ = src.isPulsePlus_;
    master_.copyStateFrom(src.master_);
    slave_.copyStateFrom(src.slave_);
    extEeprom_ = src.extEeprom_;
    dac12_ = src.dac12_;
    dispShift_[0] = src.dispShift_[0];
    dispShift_[1] = src.dispShift_[1];
    segDigits_ = src.segDigits_;
    ledByte_ = src.ledByte_;
    buttonsPressedMask_ = src.buttonsPressedMask_;
    pots_ = src.pots_;
    slavePc5_ = src.slavePc5_;
    masterBootPhase_ = src.masterBootPhase_;
    midiInFifo_.clear();
    midiOutFifo_.clear();
    midiInCooldown_ = 0;
    timerEvents_.clear();
}

bool PulseBoard::loadRom(const uint8_t* data, size_t size) {
    if (!data || size != kRomSize) return false;
    std::memcpy(rom_.data(), data, kRomSize);
    romLoaded_ = true;

    // Detect Pulse vs Pulse Plus from boot display bytes / reset vector ($800C vs $8010)
    uint16_t resetVec = uint16_t((uint16_t(rom_[kRomSize - 2]) << 8) | rom_[kRomSize - 1]);
    isPulsePlus_ = (resetVec == 0x8010) ||
                   (rom_[7] == 0x40 && rom_[8] == 0x73 && rom_[9] == 0x38); // "-PLU"
    return true;
}

bool PulseBoard::loadRomFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
    return loadRom(buf.data(), buf.size());
}

void PulseBoard::wireCallbacks() {
    // --- MASTER MC68HC11E1 (IC1007) ---
    Cpu68hc11::BusCallbacks mcb;

    mcb.extRead = [this](uint16_t addr) -> uint8_t {
        if (addr >= 0x8000) {
            return rom_[addr - 0x8000];
        }
        return 0xFF;
    };

    mcb.extWrite = [this](uint16_t addr, uint8_t val) {
        // $4000..$40FF: 12-bit DAC + 16-channel Sample-and-Hold!
        // A3..A0 = channel (0..15)
        // A7..A4 = DAC bits 3..0 (LSB nibble)
        // D7..D0 = DAC bits 11..4 (MSB byte)
        if ((addr & 0xFF00) == 0x4000) {
            uint8_t ch = uint8_t(addr & 0x0F);
            uint16_t val12 = uint16_t((uint16_t(val) << 4) | ((addr >> 4) & 0x0F));
            dac12_[ch] = val12;
        }
    };

    mcb.readPortA = [this]() -> uint8_t {
        if (!masterBootPhase_) {
            Cpu68hc11::catchUpIdle(slave_, master_.totalCycles());
        }
        // PA0 = Slave PORTC.5 handshake / IC3!
        return slavePc5_ ? 0x01 : 0x00;
    };

    mcb.writePortA = [this](uint8_t oldVal, uint8_t newVal) {
        // Look at Master $9648..$967E:
        //   STAA #$E8 -> selects Display/LED shift registers on SPI
        //   sends 2 bytes: [digitMux, segmentData]
        //   STAB #$70 -> latches Display/LED shift register (PA7 falling edge 1->0)!
        if ((oldVal & 0x80) && !(newVal & 0x80)) {
            uint8_t mux = dispShift_[0];
            uint8_t seg = dispShift_[1];
            if      (mux == 0xFE) segDigits_[0] = seg;
            else if (mux == 0xFD) segDigits_[1] = seg;
            else if (mux == 0xFB) segDigits_[2] = seg;
            else if (mux == 0xF7) ledByte_ = seg;
        }
    };

    mcb.readAdc = [this](uint8_t ch) -> uint8_t {
        return pots_[ch & 0x07];
    };

    mcb.spiMasterTransfer = [this](uint8_t mosiByte) -> uint8_t {
        // Master PORTA bit 7 (0x80) selects Display shift registers ($E8) vs Slave 68HC11E1 ($70/$30/$50)
        if (master_.portA() & 0x80) {
            dispShift_[0] = dispShift_[1];
            dispShift_[1] = mosiByte;
            return 0xFF;
        } else {
            if (!masterBootPhase_) {
                Cpu68hc11::catchUpIdle(slave_, master_.totalCycles());
            }
            uint8_t miso = 0xFF;
            slave_.spiSlaveExchange(mosiByte, miso);
            return miso;
        }
    };

    mcb.sciTxByte = [this](uint8_t txByte) {
        // During boot (BAUD=$A2, before Master executes $8829 MIDI init setting BAUD=$11),
        // Master's SCI TX feeds directly into Slave's SCI RX to bootload Slave's RAM + EEPROM + Runtime!
        // Once Master sets BAUD=$11 (31,250 bps), SCI TX is external MIDI Out!
        if (master_.baud() != 0x11) {
            slave_.sciReceiveByte(txByte);
        } else {
            masterBootPhase_ = false;
            if (midiOutEnabled_ && midiOutFifo_.size() < 4096) {
                midiOutFifo_.push_back(txByte);
            }
        }
    };

    master_.setCallbacks(std::move(mcb));
    master_.setFastRom(rom_.data());
    master_.setFastDac(dac12_.data());
    // Both 68HC11E1 MCUs use on-chip 512B SRAM ($0000..$01FF); no external SRAM chip exists on the board.
    master_.setFastRam(nullptr, 0, 0);

    // --- SLAVE MC68HC11E1 (IC1011) ---
    Cpu68hc11::BusCallbacks scb;

    scb.readPortA = [this]() -> uint8_t {
        // PA2 (bit 2 = 0x04): Microwire 93C66 shared DO pin!
        bool doHigh = true;
        for (int i = 0; i < 3; ++i) {
            if (extEeprom_[i].isSelected()) {
                doHigh = extEeprom_[i].dataOut();
                break;
            }
        }
        return doHigh ? 0x04 : 0x00;
    };

    scb.writePortB = [this](uint8_t /*oldVal*/, uint8_t /*newVal*/) {
        updateSlaveMicrowire();
    };

    scb.readPortC = [this]() -> uint8_t {
        // Bits 3:0 = 4 Front-Panel Hardware Buttons, ACTIVE-LOW (1 = released, 0 = pressed)
        return uint8_t((~buttonsPressedMask_) & 0x0F);
    };

    scb.writePortC = [this](uint8_t /*oldVal*/, uint8_t newVal) {
        updateSlaveMicrowire();
        // Slave PORTC bit 5 (0x20) is wired directly to Master PA0 (IC3)!
        bool newPc5 = (newVal & 0x20) != 0;
        if (newPc5 != slavePc5_) {
            slavePc5_ = newPc5;
            master_.triggerInputCapture(3, newPc5); // IC3 = any edge (TCTL2 bits 1:0 = 11)
        }
    };

    scb.onTimerPinEvent = [this](uint64_t cycle, uint8_t oldPa, uint8_t newPa, uint8_t firedMask, bool forced, uint8_t oc1m) {
        OscTimerEvent ev;
        ev.cycle = cycle;
        ev.oldPa = oldPa;
        ev.newPa = newPa;
        ev.firedMask = firedMask;
        ev.portB = slave_.portB();
        ev.oc1m = oc1m;
        ev.forced = forced;
        timerEvents_.push_back(ev);
    };

    slave_.setCallbacks(std::move(scb));
    slave_.setFastRam(nullptr, 0, 0);
}

void PulseBoard::updateSlaveMicrowire() {
    uint8_t pb = slave_.portB();
    uint8_t pc = slave_.portC();
    bool sk = (pc & 0x40) != 0; // PORTC.6
    bool di = (pb & 0x40) != 0; // PORTB.6
    bool cs0 = (pb & 0x80) != 0; // PORTB.7 -> Chip 0
    bool cs1 = (pc & 0x80) != 0; // PORTC.7 -> Chip 1
    bool cs2 = (pc & 0x10) != 0; // PORTC.4 -> Chip 2
    extEeprom_[0].updatePins(cs0, sk, di);
    extEeprom_[1].updatePins(cs1, sk, di);
    extEeprom_[2].updatePins(cs2, sk, di);
}

void PulseBoard::reset(bool preserveEeprom) {
    dac12_.fill(0);
    dispShift_[0] = 0xFF;
    dispShift_[1] = 0x00;
    segDigits_ = { 0, 0, 0 };
    ledByte_ = 0;
    slavePc5_ = false;
    masterBootPhase_ = true;
    midiInFifo_.clear();
    midiOutFifo_.clear();
    midiInCooldown_ = 0;
    timerEvents_.clear();

    for (auto& ee : extEeprom_) {
        ee.reset(preserveEeprom);
    }
    slave_.reset(preserveEeprom);
    master_.reset(preserveEeprom);
}

void PulseBoard::processMidiInPacing(uint32_t cycles) {
    if (masterBootPhase_ && master_.baud() == 0x11) {
        masterBootPhase_ = false;
    }
    if (midiInCooldown_ > 0) {
        midiInCooldown_ -= int32_t(cycles);
    }
    if (midiInCooldown_ <= 0 && !midiInFifo_.empty() && !masterBootPhase_) {
        uint8_t b = midiInFifo_.front();
        midiInFifo_.pop_front();
        master_.sciReceiveByte(b);
        midiInCooldown_ = 960; // Exact 31,250 bps @ 3.000 MHz E-clock (10 bits = 320 us)
    }
}

void PulseBoard::runCycles(uint32_t cycles) {
    if (!romLoaded_) return;

    uint64_t targetMaster = master_.totalCycles() + cycles;
    if (!masterBootPhase_ && midiInCooldown_ <= 0 && midiInFifo_.empty()) {
        Cpu68hc11::runLockstep(master_, slave_, targetMaster);
        return;
    }
    while (master_.totalCycles() < targetMaster) {
        uint32_t mc = master_.step();
        Cpu68hc11::catchUpIdle(slave_, master_.totalCycles());
        if (midiInCooldown_ > 0 || !midiInFifo_.empty() || masterBootPhase_) {
            processMidiInPacing(mc);
        }
    }
}

bool PulseBoard::bootToReady(uint64_t maxCycles) {
    if (!romLoaded_) return false;

    // Run in 5,000-cycle slices until Slave is executing main SPI loop AND Master has finished
    // factory EEPROM init ($CA00) + initial patch load ($C761) and entered main loop!
    uint64_t ran = 0;
    uint64_t readySince = 0;
    while (ran < maxCycles) {
        runCycles(5000);
        ran += 5000;
        clearTimerEvents();

        // Master finishes factory EEPROM init ($CA00 -> $4A $43), scrolls "PULSE 2.01" ($9A9A),
        // loads globals + initial patch ($C761), enters the main loop, and latches initial button state $C0=$0F.
        bool eeReady = (master_.eeprom()[0] == 0x4A && master_.eeprom()[1] == 0x43);
        bool slaveReady = slave_.isBootstrapped() && (slave_.pc() >= 0xB61C || slave_.pc() < 0x0200);
        bool inMainLoop = (master_.pc() >= 0x80B2 && master_.pc() <= 0x81C0);
        bool buttonsSettled = (master_.ram()[0xC0] == 0x0F);
        if (eeReady && slaveReady && inMainLoop && buttonsSettled && !masterBootPhase_) {
            if (readySince == 0) readySince = ran;
            // Let display & first few OC2 ticks settle (~60k cycles = 20 ms)
            if (ran - readySince >= 60000) {
                return true;
            }
        }
    }
    return false;
}

void PulseBoard::setButton(Button btn, bool pressed) {
    uint8_t bit = uint8_t(1u << uint8_t(btn));
    if (pressed) buttonsPressedMask_ |= bit;
    else         buttonsPressedMask_ &= uint8_t(~bit);
}

void PulseBoard::setPot(uint8_t potIdx, uint8_t value0to255) {
    if (potIdx < 6) {
        pots_[potIdx] = value0to255;
    }
}

void PulseBoard::setCvIn(uint8_t ch, uint8_t value0to255) {
    if (ch < 2) {
        pots_[6 + ch] = value0to255;
    }
}

void PulseBoard::queueMidiInByte(uint8_t byte) {
    if (midiInFifo_.size() < 8192) {
        midiInFifo_.push_back(byte);
    }
}

void PulseBoard::queueMidiMessage(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        queueMidiInByte(data[i]);
    }
}

bool PulseBoard::popMidiOutByte(uint8_t& out) {
    if (midiOutFifo_.empty()) return false;
    out = midiOutFifo_.front();
    midiOutFifo_.pop_front();
    return true;
}

void PulseBoard::feedFilterZeroCrossing(bool fallingEdge) {
    // Master IC1 (PA2) is configured for falling edge (TCTL2 bits 5:4 = 10)
    master_.triggerInputCapture(1, !fallingEdge);
}

void PulseBoard::saveNvram(uint8_t out[kNvramSize]) const {
    std::memcpy(out, master_.eeprom().data(), 512);
    std::memcpy(out + 512, slave_.eeprom().data(), 512);
    extEeprom_[0].copyToBytes(out + 1024);
    extEeprom_[1].copyToBytes(out + 1536);
    extEeprom_[2].copyToBytes(out + 2048);
}

void PulseBoard::loadNvram(const uint8_t in[kNvramSize]) {
    std::memcpy(master_.eeprom().data(), in, 512);
    std::memcpy(slave_.eeprom().data(), in + 512, 512);
    extEeprom_[0].loadFromBytes(in + 1024);
    extEeprom_[1].loadFromBytes(in + 1536);
    extEeprom_[2].loadFromBytes(in + 2048);
}

char PulseBoard::decode7Seg(uint8_t seg) {
    switch (seg & 0x7F) {
        case 0x00: return ' ';
        case 0x3F: return '0';
        case 0x06: return '1';
        case 0x5B: return '2';
        case 0x4F: return '3';
        case 0x66: return '4';
        case 0x6D: return '5';
        case 0x7D: return '6';
        case 0x07: return '7';
        case 0x7F: return '8';
        case 0x6F: return '9';
        case 0x77: return 'A';
        case 0x7C: return 'b';
        case 0x39: return 'C';
        case 0x58: return 'c';
        case 0x5E: return 'd';
        case 0x79: return 'E';
        case 0x71: return 'F';
        case 0x3D: return 'G';
        case 0x76: return 'H';
        case 0x74: return 'h';
        case 0x04: return 'i';
        case 0x1E: return 'J';
        case 0x38: return 'L';
        case 0x54: return 'n';
        case 0x5C: return 'o';
        case 0x73: return 'P';
        case 0x67: return 'q';
        case 0x50: return 'r';
        case 0x78: return 't';
        case 0x3E: return 'U';
        case 0x1C: return 'u';
        case 0x6E: return 'y';
        case 0x40: return '-';
        case 0x08: return '_';
        default:   return '?';
    }
}

PulseBoard::HardwareState PulseBoard::getState() const {
    HardwareState st;
    st.segDigits = segDigits_;
    st.displayText.resize(3);
    for (int i = 0; i < 3; ++i) {
        st.displayText[i] = decode7Seg(segDigits_[i]);
    }
    st.ledByte = ledByte_;

    // Row LED mapping from ROM table $8653: [0x08, 0x10, 0x20, 0x04, 0x02, 0x01]
    static constexpr uint8_t kRowLedBit[6] = { 0x08, 0x10, 0x20, 0x04, 0x02, 0x01 };
    for (int r = 0; r < 6; ++r) {
        st.rowLeds[r] = (ledByte_ & kRowLedBit[r]) != 0;
    }
    st.midiLed = (ledByte_ & 0x40) != 0;

    const auto& mram = master_.ram();
    st.shiftPage2 = (mram[0x97] & 0x01) != 0;
    st.activeRow = uint8_t(mram[0x0103] & 0x07);
    if (st.activeRow > 5) st.activeRow = 0;
    st.program = mram[0x7E];
    st.isPulsePlus = isPulsePlus_;
    st.romLoaded = romLoaded_;
    st.bootComplete = romLoaded_ && !masterBootPhase_ && (master_.eeprom()[0] == 0x4A);
    st.dac12 = dac12_;
    st.slavePortB = slave_.portB();
    st.hardSync = slaveHardSyncEnabled();

    std::memcpy(st.patchRam.data(), mram.data(), st.patchRam.size());
    st.env1Val = mram[0xC5];
    st.env2Val = mram[0xC7];
    st.lfo1Val = static_cast<int8_t>(mram[0xCD]);
    st.lfo2Val = static_cast<int8_t>(mram[0xD1]);
    st.currentNote = uint8_t((mram[0x5A] >> 1) & 0x7F);
    st.gateActive = (mram[0x78] != 2); // Env2 state: 0=A, 1=D/S, 2=R
    return st;
}

} // namespace pulse
