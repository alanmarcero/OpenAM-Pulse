#include "Cpu68hc11.h"

#include <algorithm>
#include <cstring>

namespace pulse {

Cpu68hc11::Cpu68hc11() {
    eeprom_.fill(0xFF);
}

void Cpu68hc11::copyStateFrom(const Cpu68hc11& src) noexcept {
    // Copy architectural and peripheral state while keeping cb_, fastRom_, and fastDac_ bound to *this.
    a_ = src.a_;
    b_ = src.b_;
    ix_ = src.ix_;
    iy_ = src.iy_;
    sp_ = src.sp_;
    pc_ = src.pc_;
    ccr_ = src.ccr_;
    stopped_ = src.stopped_;
    waiting_ = src.waiting_;
    mode_ = src.mode_;
    bootPhase_ = src.bootPhase_;
    bootCount_ = src.bootCount_;
    totalCycles_ = src.totalCycles_;
    irqLine_ = src.irqLine_;
    xirqLine_ = src.xirqLine_;
    ram_ = src.ram_;
    eeprom_ = src.eeprom_;
    initReg_ = src.initReg_;
    regBase_ = src.regBase_;
    ramBase_ = src.ramBase_;
    standardMap_ = src.standardMap_;
    portA_ = src.portA_;
    pioc_ = src.pioc_;
    portC_ = src.portC_;
    portB_ = src.portB_;
    portCL_ = src.portCL_;
    ddrC_ = src.ddrC_;
    portD_ = src.portD_;
    ddrD_ = src.ddrD_;
    tcnt_ = src.tcnt_;
    tcntPrescaleAccum_ = src.tcntPrescaleAccum_;
    std::memcpy(tic_, src.tic_, sizeof(tic_));
    std::memcpy(toc_, src.toc_, sizeof(toc_));
    oc1m_ = src.oc1m_;
    oc1d_ = src.oc1d_;
    tctl1_ = src.tctl1_;
    tctl2_ = src.tctl2_;
    tmsk1_ = src.tmsk1_;
    tflg1_ = src.tflg1_;
    tmsk2_ = src.tmsk2_;
    tflg2_ = src.tflg2_;
    pactl_ = src.pactl_;
    pacnt_ = src.pacnt_;
    rtiAccum_ = src.rtiAccum_;
    rtiPeriod_ = src.rtiPeriod_;
    ticksUntilTimer_ = 0;
    spcr_ = src.spcr_;
    spsr_ = src.spsr_;
    spdrIn_ = src.spdrIn_;
    spdrOut_ = src.spdrOut_;
    spsrReadWhileSpif_ = src.spsrReadWhileSpif_;
    baud_ = src.baud_;
    sccr1_ = src.sccr1_;
    sccr2_ = src.sccr2_;
    scsr_ = src.scsr_;
    scdrRx_ = src.scdrRx_;
    scdrTxPending_ = src.scdrTxPending_;
    scdrTxActive_ = src.scdrTxActive_;
    sciTxCountdown_ = src.sciTxCountdown_;
    scsrReadWhileRdrf_ = src.scsrReadWhileRdrf_;
    scsrReadWhileTdre_ = src.scsrReadWhileTdre_;
    refreshSciIrq();
    adctl_ = src.adctl_;
    std::memcpy(adr_, src.adr_, sizeof(adr_));
    bprot_ = src.bprot_;
    option_ = src.option_;
    pprog_ = src.pprog_;
    eeLatchAddr_ = src.eeLatchAddr_;
    eeLatchData_ = src.eeLatchData_;
    eeLatched_ = src.eeLatched_;
    hprio_ = src.hprio_;
    config_ = src.config_;
}

void Cpu68hc11::reset(bool preserveEeprom) {
    a_ = 0;
    b_ = 0;
    ix_ = 0;
    iy_ = 0;
    sp_ = 0x00FF;
    ccr_ = 0xD0; // S=1, X=1, I=1
    stopped_ = false;
    waiting_ = false;

    ram_.fill(0x00);
    if (!preserveEeprom) {
        eeprom_.fill(0xFF);
    }

    initReg_ = 0x01;
    regBase_ = 0x1000;
    ramBase_ = 0x0000;
    standardMap_ = true;

    portA_ = 0;
    pioc_ = 0;
    portC_ = 0;
    portB_ = 0;
    portCL_ = 0;
    ddrC_ = 0;
    portD_ = 0;
    ddrD_ = 0;

    tcnt_ = 0;
    tcntPrescaleAccum_ = 0;
    for (auto& v : tic_) v = 0;
    for (auto& v : toc_) v = 0;
    oc1m_ = 0;
    oc1d_ = 0;
    tctl1_ = 0;
    tctl2_ = 0;
    tmsk1_ = 0;
    tflg1_ = 0;
    tmsk2_ = 0;
    tflg2_ = 0;
    pactl_ = 0;
    pacnt_ = 0;
    rtiAccum_ = 0;
    rtiPeriod_ = 8192;
    ticksUntilTimer_ = 0;

    spcr_ = 0;
    spsr_ = 0;
    spdrIn_ = 0;
    spdrOut_ = 0;
    spsrReadWhileSpif_ = false;

    baud_ = 0x33;
    sccr1_ = 0;
    sccr2_ = 0;
    scsr_ = 0xC0; // TDRE=1, TC=1
    scdrRx_ = 0;
    scdrTxPending_ = 0;
    scdrTxActive_ = false;
    sciTxCountdown_ = 0;
    scsrReadWhileRdrf_ = false;
    scsrReadWhileTdre_ = false;
    sciIrqPending_ = false;

    adctl_ = 0;
    for (auto& v : adr_) v = 0;

    bprot_ = 0x1F;
    option_ = 0x10;
    pprog_ = 0;
    eeLatchAddr_ = 0;
    eeLatchData_ = 0;
    eeLatched_ = false;
    hprio_ = 0x05;
    config_ = 0x0F;

    if (mode_ == Mode::SpecialBootstrap) {
        // MC68HC11E1 Special Bootstrap Mode: waits for $FF then 512 bytes over SCI into $0000..$01FF.
        // Internal bootloader leaves SCI enabled (RE=1, TE=1, BAUD=$A2 -> E/256 when $FF is received).
        bootPhase_ = BootPhase::WaitSync;
        bootCount_ = 0;
        sccr2_ = 0x0C;
        baud_ = 0xA2;
        pc_ = 0x0000;
    } else {
        bootPhase_ = BootPhase::Done;
        pc_ = fetchVector(20); // RESET ($FFFE)
    }
}

uint32_t Cpu68hc11::timerPrescaler() const {
    switch (tmsk2_ & 0x03) {
        case 0: return 1;
        case 1: return 4;
        case 2: return 8;
        case 3: return 16;
    }
    return 1;
}

uint32_t Cpu68hc11::sciBitCycles() const {
    static constexpr uint32_t kScp[4] = { 1, 3, 4, 13 };
    uint32_t scp = kScp[(baud_ >> 4) & 0x03];
    uint32_t scr = 1u << (baud_ & 0x07);
    return 16u * scp * scr;
}

uint8_t Cpu68hc11::peek8(uint16_t addr) const {
    // Priority: Registers > Internal RAM > Internal EEPROM > External Bus
    if (addr >= regBase_ && addr < uint32_t(regBase_) + 0x40) {
        return 0; // side-effect-free peek not used for I/O
    }
    if (addr >= ramBase_ && addr < uint32_t(ramBase_) + 512) {
        return ram_[addr - ramBase_];
    }
    if ((config_ & 0x01) && addr >= 0xB600 && addr <= 0xB7FF) {
        return eeprom_[addr - 0xB600];
    }
    const uint32_t extRamOff = static_cast<uint32_t>(addr) - fastRamBase_;
    if (extRamOff < fastRamSize_) {
        return fastRam_[extRamOff];
    }
    if (fastRom_ && addr >= 0x8000u) {
        return fastRom_[addr - 0x8000u];
    }
    if (cb_.extRead) {
        return cb_.extRead(addr);
    }
    return 0xFF;
}

void Cpu68hc11::refreshSciIrq() noexcept {
    const bool tx = ((sccr2_ & 0x80u) != 0u && (scsr_ & 0x80u) != 0u)
                 || ((sccr2_ & 0x40u) != 0u && (scsr_ & 0x40u) != 0u);
    const bool rx = ((sccr2_ & 0x20u) != 0u && (scsr_ & 0x28u) != 0u)
                 || ((sccr2_ & 0x10u) != 0u && (scsr_ & 0x10u) != 0u);
    sciIrqPending_ = tx || rx;
}

void Cpu68hc11::recomputeTimerHorizon() noexcept {
    uint32_t minTicks = 0x10000u - uint32_t(tcnt_);
    const uint32_t d0 = uint32_t(uint16_t(toc_[0] - tcnt_ - 1u)) + 1u;
    const uint32_t d1 = uint32_t(uint16_t(toc_[1] - tcnt_ - 1u)) + 1u;
    const uint32_t d2 = uint32_t(uint16_t(toc_[2] - tcnt_ - 1u)) + 1u;
    const uint32_t d3 = uint32_t(uint16_t(toc_[3] - tcnt_ - 1u)) + 1u;
    const uint32_t d4 = uint32_t(uint16_t(toc_[4] - tcnt_ - 1u)) + 1u;
    minTicks = std::min(minTicks, std::min(d0, std::min(d1, std::min(d2, std::min(d3, d4)))));
    ticksUntilTimer_ = minTicks;
}

uint8_t Cpu68hc11::read8(uint16_t addr) {
    if (ramBase_ == 0u) {
        if (standardMap_) {
            if (addr < 512u) return ram_[addr];
            if ((config_ & 0x01u) != 0u && uint32_t(addr - 0xB600u) < 512u) return eeprom_[addr - 0xB600u];
            if (fastRom_ != nullptr && addr >= 0x8000u) return fastRom_[addr - 0x8000u];
            if (uint32_t(addr - 0x1000u) < 0x40u) return readReg(uint8_t(addr - 0x1000u));
        }
        if (regBase_ == 0u && addr < 512u) {
            if (addr >= 0x40u) return ram_[addr];
            return readReg(uint8_t(addr));
        }
    }
    if (uint32_t(addr - ramBase_) < 512u && uint32_t(addr - regBase_) >= 0x40u) {
        return ram_[addr - ramBase_];
    }
    if (uint32_t(addr - regBase_) < 0x40u) {
        return readReg(uint8_t(addr - regBase_));
    }
    if ((config_ & 0x01) && uint32_t(addr - 0xB600u) < 512u) {
        return eeprom_[addr - 0xB600u];
    }
    const uint32_t extRamOff = static_cast<uint32_t>(addr) - fastRamBase_;
    if (extRamOff < fastRamSize_) {
        return fastRam_[extRamOff];
    }
    if (fastRom_) {
        return (addr >= 0x8000u) ? fastRom_[addr - 0x8000u] : 0xFFu;
    }
    if (cb_.extRead) {
        return cb_.extRead(addr);
    }
    return 0xFF;
}

void Cpu68hc11::write8(uint16_t addr, uint8_t val) {
    if (ramBase_ == 0u) {
        if (standardMap_) {
            if (addr < 512u) {
                ram_[addr] = val;
                return;
            }
            if (fastDac_ != nullptr && (addr & 0xFF00u) == 0x4000u) {
                fastDac_[addr & 0x0Fu] = uint16_t((uint16_t(val) << 4) | ((addr >> 4) & 0x0Fu));
                return;
            }
            if (uint32_t(addr - 0x1000u) < 0x40u) {
                writeReg(uint8_t(addr - 0x1000u), val);
                return;
            }
        }
        if (regBase_ == 0u && addr < 512u) {
            if (addr >= 0x40u) {
                ram_[addr] = val;
                return;
            }
            writeReg(uint8_t(addr), val);
            return;
        }
    }
    if (uint32_t(addr - regBase_) < 0x40u) {
        writeReg(uint8_t(addr - regBase_), val);
        return;
    }
    if (uint32_t(addr - ramBase_) < 512u) {
        ram_[addr - ramBase_] = val;
        return;
    }
    if ((config_ & 0x01) && uint32_t(addr - 0xB600u) < 512u) {
        // EEPROM programming latch (when PPROG EELAT=1 and EEPGM=0)
        if ((pprog_ & 0x02) && !(pprog_ & 0x01)) {
            eeLatchAddr_ = addr - 0xB600u;
            eeLatchData_ = val;
            eeLatched_ = true;
        }
        return;
    }
    const uint32_t extRamOff = static_cast<uint32_t>(addr) - fastRamBase_;
    if (extRamOff < fastRamSize_) {
        fastRam_[extRamOff] = val;
        return;
    }
    if (fastDac_) {
        if ((addr & 0xFF00u) == 0x4000u) {
            fastDac_[addr & 0x0Fu] = uint16_t((uint16_t(val) << 4) | ((addr >> 4) & 0x0Fu));
        }
        return;
    }
    if (cb_.extWrite) {
        cb_.extWrite(addr, val);
    }
}

uint16_t Cpu68hc11::read16(uint16_t addr) {
    if (ramBase_ == 0u) {
        if ((standardMap_ && addr < 511u) || (regBase_ == 0u && uint32_t(addr - 0x40u) < 447u)) {
            return static_cast<uint16_t>((uint16_t(ram_[addr]) << 8) | ram_[addr + 1u]);
        }
        if (standardMap_) {
            if ((config_ & 0x01u) != 0u && uint32_t(addr - 0xB600u) < 511u) {
                const uint16_t off = uint16_t(addr - 0xB600u);
                return static_cast<uint16_t>((uint16_t(eeprom_[off]) << 8) | eeprom_[off + 1u]);
            }
            if (fastRom_ != nullptr && addr >= 0x8000u && addr < 0xFFFFu && uint32_t(addr - 0xB5FFu) >= 513u) {
                const uint16_t off = uint16_t(addr - 0x8000u);
                return static_cast<uint16_t>((uint16_t(fastRom_[off]) << 8) | fastRom_[off + 1u]);
            }
        }
    }
    uint8_t hi = read8(addr);
    uint8_t lo = read8(uint16_t(addr + 1));
    return static_cast<uint16_t>((uint16_t(hi) << 8) | lo);
}

void Cpu68hc11::write16(uint16_t addr, uint16_t val) {
    if (ramBase_ == 0u && ((standardMap_ && addr < 511u) || (regBase_ == 0u && uint32_t(addr - 0x40u) < 447u))) {
        ram_[addr] = uint8_t(val >> 8);
        ram_[addr + 1u] = uint8_t(val & 0xFF);
        return;
    }
    write8(addr, uint8_t(val >> 8));
    write8(uint16_t(addr + 1), uint8_t(val & 0xFF));
}

uint8_t Cpu68hc11::readReg(uint8_t off) {
    switch (off) {
        case 0x00: { // PORTA
            uint8_t ext = cb_.readPortA ? cb_.readPortA() : 0;
            // PA7..PA3 are output-driven (PA7 bidir via DDRA7 in PACTL bit 7; PA6..PA3 output),
            // PA2..PA0 are input pins (IC1..IC3)
            uint8_t outMask = uint8_t(0x78 | (pactl_ & 0x80));
            return uint8_t((portA_ & outMask) | (ext & ~outMask));
        }
        case 0x02: return pioc_;
        case 0x03: { // PORTC
            uint8_t ext = cb_.readPortC ? cb_.readPortC() : 0xFF;
            return uint8_t((portC_ & ddrC_) | (ext & ~ddrC_));
        }
        case 0x04: return portB_;
        case 0x05: return portCL_;
        case 0x07: return ddrC_;
        case 0x08: { // PORTD
            uint8_t ext = cb_.readPortD ? cb_.readPortD() : 0xFF;
            return uint8_t((portD_ & ddrD_) | (ext & ~ddrD_));
        }
        case 0x09: return ddrD_;
        case 0x0A: return cb_.readPortE ? cb_.readPortE() : 0;
        case 0x0B: return 0; // CFORC always reads 0
        case 0x0C: return oc1m_;
        case 0x0D: return oc1d_;
        case 0x0E: return uint8_t(tcnt_ >> 8);
        case 0x0F: return uint8_t(tcnt_ & 0xFF);
        case 0x10: return uint8_t(tic_[0] >> 8);
        case 0x11: return uint8_t(tic_[0] & 0xFF);
        case 0x12: return uint8_t(tic_[1] >> 8);
        case 0x13: return uint8_t(tic_[1] & 0xFF);
        case 0x14: return uint8_t(tic_[2] >> 8);
        case 0x15: return uint8_t(tic_[2] & 0xFF);
        case 0x16: return uint8_t(toc_[0] >> 8);
        case 0x17: return uint8_t(toc_[0] & 0xFF);
        case 0x18: return uint8_t(toc_[1] >> 8);
        case 0x19: return uint8_t(toc_[1] & 0xFF);
        case 0x1A: return uint8_t(toc_[2] >> 8);
        case 0x1B: return uint8_t(toc_[2] & 0xFF);
        case 0x1C: return uint8_t(toc_[3] >> 8);
        case 0x1D: return uint8_t(toc_[3] & 0xFF);
        case 0x1E: return uint8_t(toc_[4] >> 8);
        case 0x1F: return uint8_t(toc_[4] & 0xFF);
        case 0x20: return tctl1_;
        case 0x21: return tctl2_;
        case 0x22: return tmsk1_;
        case 0x23: return tflg1_;
        case 0x24: return tmsk2_;
        case 0x25: return tflg2_;
        case 0x26: return pactl_;
        case 0x27: return pacnt_;
        case 0x28: return spcr_;
        case 0x29: { // SPSR
            if (spsr_ & 0x80) spsrReadWhileSpif_ = true;
            return spsr_;
        }
        case 0x2A: { // SPDR read
            if (spsrReadWhileSpif_) {
                spsr_ &= uint8_t(~0x80);
                spsrReadWhileSpif_ = false;
            }
            return spdrIn_;
        }
        case 0x2B: return baud_;
        case 0x2C: return sccr1_;
        case 0x2D: return sccr2_;
        case 0x2E: { // SCSR
            if (scsr_ & 0x3E) scsrReadWhileRdrf_ = true; // RDRF, IDLE, OR, NF, FE
            if (scsr_ & 0xC0) scsrReadWhileTdre_ = true; // TDRE, TC
            return scsr_;
        }
        case 0x2F: { // SCDR read
            if (scsrReadWhileRdrf_) {
                scsr_ &= uint8_t(~0x3E); // Clear RDRF, IDLE, OR, NF, FE
                scsrReadWhileRdrf_ = false;
                refreshSciIrq();
            }
            return scdrRx_;
        }
        case 0x30: return uint8_t(adctl_ | 0x80); // CCF always complete
        case 0x31: return adr_[0];
        case 0x32: return adr_[1];
        case 0x33: return adr_[2];
        case 0x34: return adr_[3];
        case 0x35: return bprot_;
        case 0x39: return option_;
        case 0x3B: return pprog_;
        case 0x3C: return hprio_;
        case 0x3D: return initReg_;
        case 0x3F: return config_;
        default: return 0;
    }
}

void Cpu68hc11::writeReg(uint8_t off, uint8_t val) {
    switch (off) {
        case 0x00: { // PORTA
            uint8_t old = portA_;
            portA_ = val;
            if (cb_.writePortA) cb_.writePortA(old, portA_);
            break;
        }
        case 0x02: pioc_ = val; break;
        case 0x03: { // PORTC
            uint8_t old = portC_;
            portC_ = val;
            if (cb_.writePortC) cb_.writePortC(old, portC_);
            break;
        }
        case 0x04: { // PORTB
            uint8_t old = portB_;
            portB_ = val;
            if (cb_.writePortB) cb_.writePortB(old, portB_);
            break;
        }
        case 0x05: portCL_ = val; break;
        case 0x07: ddrC_ = val; break;
        case 0x08: { // PORTD
            uint8_t old = portD_;
            portD_ = val;
            if (cb_.writePortD) cb_.writePortD(old, portD_);
            break;
        }
        case 0x09: ddrD_ = val; break;
        case 0x0B: applyCforc(val); break;
        case 0x0C: oc1m_ = val; break;
        case 0x0D: oc1d_ = val; break;
        case 0x16: toc_[0] = uint16_t((uint16_t(val) << 8) | (toc_[0] & 0xFF)); ticksUntilTimer_ = 0; break;
        case 0x17: toc_[0] = uint16_t((toc_[0] & 0xFF00) | val); ticksUntilTimer_ = 0; break;
        case 0x18: toc_[1] = uint16_t((uint16_t(val) << 8) | (toc_[1] & 0xFF)); ticksUntilTimer_ = 0; break;
        case 0x19: toc_[1] = uint16_t((toc_[1] & 0xFF00) | val); ticksUntilTimer_ = 0; break;
        case 0x1A: toc_[2] = uint16_t((uint16_t(val) << 8) | (toc_[2] & 0xFF)); ticksUntilTimer_ = 0; break;
        case 0x1B: toc_[2] = uint16_t((toc_[2] & 0xFF00) | val); ticksUntilTimer_ = 0; break;
        case 0x1C: toc_[3] = uint16_t((uint16_t(val) << 8) | (toc_[3] & 0xFF)); ticksUntilTimer_ = 0; break;
        case 0x1D: toc_[3] = uint16_t((toc_[3] & 0xFF00) | val); ticksUntilTimer_ = 0; break;
        case 0x1E: toc_[4] = uint16_t((uint16_t(val) << 8) | (toc_[4] & 0xFF)); ticksUntilTimer_ = 0; break;
        case 0x1F: toc_[4] = uint16_t((toc_[4] & 0xFF00) | val); ticksUntilTimer_ = 0; break;
        case 0x20: tctl1_ = val; break;
        case 0x21: tctl2_ = val; break;
        case 0x22: tmsk1_ = val; break;
        case 0x23: tflg1_ &= uint8_t(~val); break; // Write-1-to-clear!
        case 0x24: tmsk2_ = val; ticksUntilTimer_ = 0; break;
        case 0x25: tflg2_ &= uint8_t(~val); break; // Write-1-to-clear!
        case 0x26: {
            pactl_ = val;
            static constexpr uint32_t kRtiPeriods[4] = { 8192, 16384, 32768, 65536 };
            rtiPeriod_ = kRtiPeriods[pactl_ & 0x03u];
            break;
        }
        case 0x27: pacnt_ = val; break;
        case 0x28: spcr_ = val; break;
        case 0x29: break; // SPSR read-only
        case 0x2A: { // SPDR write
            if (spsrReadWhileSpif_) {
                spsr_ &= uint8_t(~0x80);
                spsrReadWhileSpif_ = false;
            }
            spdrOut_ = val;
            if ((spcr_ & 0x50) == 0x50) { // SPE=1 and MSTR=1 (Master mode)
                if (cb_.spiMasterTransfer) {
                    spdrIn_ = cb_.spiMasterTransfer(val);
                } else {
                    spdrIn_ = 0xFF;
                }
                spsr_ |= 0x80; // SPIF
                spsrReadWhileSpif_ = false;
            }
            break;
        }
        case 0x2B: baud_ = val; break;
        case 0x2C: sccr1_ = val; break;
        case 0x2D: sccr2_ = val; refreshSciIrq(); break;
        case 0x2F: { // SCDR write (TX)
            scsrReadWhileTdre_ = false;
            scsr_ &= uint8_t(~0xC0);
            refreshSciIrq();
            scdrTxPending_ = val;
            scdrTxActive_ = true;
            // 10 bit-times per byte (1 start + 8 data + 1 stop)
            // Keep TX timing authentic to hardware baud rate!
            sciTxCountdown_ = int32_t(sciBitCycles() * 10u);
            break;
        }
        case 0x30: { // ADCTL write starts 4 conversions
            adctl_ = uint8_t(val & 0x7F);
            bool mult = (val & 0x10) != 0;
            uint8_t ch = uint8_t(val & 0x07);
            for (int i = 0; i < 4; ++i) {
                uint8_t c = mult ? uint8_t((ch & 0x04) | i) : ch;
                adr_[i] = cb_.readAdc ? cb_.readAdc(c) : 0x80;
            }
            adctl_ |= 0x80; // CCF complete
            break;
        }
        case 0x35: bprot_ = val; break;
        case 0x39: option_ = val; break;
        case 0x3A: break; // COPRST
        case 0x3B: { // PPROG EEPROM programming state machine
            uint8_t prev = pprog_;
            pprog_ = val;
            if (!(prev & 0x01) && (val & 0x01) && (val & 0x02)) {
                // Rising edge of EEPGM while EELAT=1
                bool erase = (val & 0x10) != 0;
                bool byteMode = (val & 0x04) != 0;
                bool rowMode = (val & 0x08) != 0;
                if (erase) {
                    if (byteMode && eeLatched_) {
                        eeprom_[eeLatchAddr_] = 0xFF;
                    } else if (rowMode && eeLatched_) {
                        uint16_t base = uint16_t(eeLatchAddr_ & 0xFFF0);
                        for (uint16_t i = 0; i < 16; ++i) eeprom_[base + i] = 0xFF;
                    } else {
                        eeprom_.fill(0xFF);
                    }
                } else if (eeLatched_) {
                    // Program (clears 0 bits in EEPROM)
                    eeprom_[eeLatchAddr_] &= eeLatchData_;
                }
            }
            if (!(val & 0x02)) {
                eeLatched_ = false;
            }
            break;
        }
        case 0x3C: hprio_ = val; break;
        case 0x3D: { // INIT: RAM3:0 in high nibble, REG3:0 in low nibble
            initReg_ = val;
            ramBase_ = uint16_t(uint16_t(val & 0xF0) << 8);
            regBase_ = uint16_t(uint16_t(val & 0x0F) << 12);
            standardMap_ = (ramBase_ == 0x0000u && regBase_ == 0x1000u);
            break;
        }
        case 0x3F: config_ = val; break;
        default: break;
    }
}

void Cpu68hc11::applyOutputComparePin(uint8_t firedMask, uint64_t eventCycle, bool forced) {
    uint8_t oldPa = portA_;
    uint8_t newPa = portA_;

    // Apply OC2..OC5 first (OC1 has priority on same cycle)
    // TCTL1: bits 7:6=OC2(PA6), 5:4=OC3(PA5), 3:2=OC4(PA4), 1:0=OC5(PA3)
    const uint8_t ocBits[4] = { 0x40, 0x20, 0x10, 0x08 }; // OC2..OC5 in firedMask and PA6..PA3
    const int shifts[4]     = { 6, 4, 2, 0 };
    for (int i = 0; i < 4; ++i) {
        if (firedMask & ocBits[i]) {
            uint8_t mode = uint8_t((tctl1_ >> shifts[i]) & 0x03);
            uint8_t pin = ocBits[i];
            if (mode == 1)      newPa ^= pin;            // Toggle
            else if (mode == 2) newPa &= uint8_t(~pin);  // Clear
            else if (mode == 3) newPa |= pin;            // Set
        }
    }

    // Apply OC1 (overrides OC2..OC5 for pins enabled in OC1M)
    if (firedMask & 0x80) {
        uint8_t m = uint8_t(oc1m_ & 0xF8); // PA7..PA3
        newPa = uint8_t((newPa & ~m) | (oc1d_ & m));
    }

    portA_ = newPa;
    if (cb_.onTimerPinEvent && (firedMask != 0)) {
        cb_.onTimerPinEvent(eventCycle, oldPa, newPa, firedMask, forced, oc1m_);
    }
}

void Cpu68hc11::applyCforc(uint8_t mask) {
    uint8_t forced = uint8_t(mask & 0xF8);
    if (forced) {
        applyOutputComparePin(forced, totalCycles_, true);
    }
}

void Cpu68hc11::sciReceiveByte(uint8_t byte) {
    if (mode_ == Mode::SpecialBootstrap && bootPhase_ != BootPhase::Done) {
        if (bootPhase_ == BootPhase::WaitSync) {
            if (byte == 0xFF) {
                bootPhase_ = BootPhase::ReceiveRam;
                bootCount_ = 0;
            }
            return;
        }
        if (bootPhase_ == BootPhase::ReceiveRam) {
            ram_[bootCount_++] = byte;
            if (bootCount_ >= 512) {
                bootPhase_ = BootPhase::Done;
                pc_ = 0x0000;
                ccr_ = 0xD0;
                sp_ = 0x00FF;
            }
            return;
        }
    }

    if (!(sccr2_ & 0x04)) return; // Receiver not enabled (RE=0)
    if (scsr_ & 0x20) {
        scsr_ |= 0x08; // OR (Overrun)
    }
    scdrRx_ = byte;
    // Set RDRF (0x20) and also IDLE (0x10) after stop-bit / idle period.
    // Note: Slave EEPROM loader ($B609) polls BRCLR $2E #$14 due to a decimal #20 vs hex #$20
    // quirk in the original 1995 firmware, relying on hardware IDLE (bit 4 = $10) asserting
    // right after each received byte when RXD returns to idle!
    scsr_ |= 0x30; // RDRF (0x20) | IDLE (0x10)
    scsrReadWhileRdrf_ = false;
    refreshSciIrq();
    waiting_ = false;
}

void Cpu68hc11::spiSlaveExchange(uint8_t mosiByte, uint8_t& misoOut) {
    misoOut = spdrOut_;
    if (spcr_ & 0x40) { // SPE=1
        spdrIn_ = mosiByte;
        spsr_ |= 0x80; // SPIF
        spsrReadWhileSpif_ = false;
        waiting_ = false;
    }
}

void Cpu68hc11::triggerInputCapture(uint8_t icNum, bool risingEdge) {
    // icNum: 1=IC1(PA2), 2=IC2(PA1), 3=IC3(PA0)
    if (icNum < 1 || icNum > 3) return;
    int shift = (3 - icNum) * 2; // IC1=bits 5:4, IC2=bits 3:2, IC3=bits 1:0
    uint8_t edgeMode = uint8_t((tctl2_ >> shift) & 0x03);
    bool match = false;
    if (edgeMode == 1 && risingEdge) match = true;
    else if (edgeMode == 2 && !risingEdge) match = true;
    else if (edgeMode == 3) match = true; // Any edge!

    if (match) {
        tic_[icNum - 1] = tcnt_;
        static constexpr uint8_t kIcFlag[3] = { 0x04, 0x02, 0x01 };
        tflg1_ |= kIcFlag[icNum - 1];
        waiting_ = false;
    }
}

void Cpu68hc11::advancePeripherals(uint32_t cycles) {
    const uint8_t prBits = tmsk2_ & 0x03u;
    if (prBits == 0u && cycles < ticksUntilTimer_ && !scdrTxActive_ && rtiAccum_ + cycles < rtiPeriod_) {
        totalCycles_ += cycles;
        tcnt_ = uint16_t(tcnt_ + cycles);
        ticksUntilTimer_ -= cycles;
        rtiAccum_ += cycles;
        return;
    }

    uint64_t startCycle = totalCycles_;
    totalCycles_ += cycles;

    // 1. Timer TCNT + Output Compare OC1..OC5 + TOI
    static constexpr uint8_t kPrShift[4] = { 0, 2, 3, 4 };
    const uint8_t prShift = kPrShift[prBits];
    const uint32_t prescale = 1u << prShift;
    uint32_t ticks = cycles;
    if (prBits != 0u) {
        tcntPrescaleAccum_ += cycles;
        ticks = tcntPrescaleAccum_ >> prShift;
        tcntPrescaleAccum_ &= (prescale - 1u);
    }

    if (ticks > 0) {
        uint16_t oldTcnt = tcnt_;
        uint32_t sum = uint32_t(oldTcnt) + ticks;
        tcnt_ = uint16_t(sum & 0xFFFF);
        if (sum >= 0x10000u) {
            tflg2_ |= 0x80; // TOF
        }

        // Fast check if any OC1..OC5 matched in (oldTcnt, oldTcnt + ticks]
        const bool m0 = uint32_t(uint16_t(toc_[0] - oldTcnt) - 1u) < ticks;
        const bool m1 = uint32_t(uint16_t(toc_[1] - oldTcnt) - 1u) < ticks;
        const bool m2 = uint32_t(uint16_t(toc_[2] - oldTcnt) - 1u) < ticks;
        const bool m3 = uint32_t(uint16_t(toc_[3] - oldTcnt) - 1u) < ticks;
        const bool m4 = uint32_t(uint16_t(toc_[4] - oldTcnt) - 1u) < ticks;
        if (m0 || m1 || m2 || m3 || m4) {
            uint32_t deltas[5] = {
                m0 ? uint32_t(uint16_t(toc_[0] - oldTcnt)) : 0u,
                m1 ? uint32_t(uint16_t(toc_[1] - oldTcnt)) : 0u,
                m2 ? uint32_t(uint16_t(toc_[2] - oldTcnt)) : 0u,
                m3 ? uint32_t(uint16_t(toc_[3] - oldTcnt)) : 0u,
                m4 ? uint32_t(uint16_t(toc_[4] - oldTcnt)) : 0u
            };
            // Dispatch compare matches in chronological order of delta
            static constexpr uint8_t kOcFlag[5] = { 0x80, 0x40, 0x20, 0x10, 0x08 };
            uint8_t handled = 0;
            while (handled != 0x1F) {
                uint32_t minD = 0xFFFFFFFFu;
                for (int i = 0; i < 5; ++i) {
                    if (!(handled & (1u << i)) && deltas[i] != 0 && deltas[i] < minD) {
                        minD = deltas[i];
                    }
                }
                if (minD == 0xFFFFFFFFu) break;

                uint8_t firedMask = 0;
                for (int i = 0; i < 5; ++i) {
                    if (deltas[i] == minD) {
                        firedMask |= kOcFlag[i];
                        handled |= uint8_t(1u << i);
                    }
                }
                tflg1_ |= firedMask;
                uint64_t evCycle = startCycle + (uint64_t(minD) << prShift);
                applyOutputComparePin(firedMask, evCycle, false);
            }
        }
        recomputeTimerHorizon();
    }

    // 2. Real-Time Interrupt (RTI)
    rtiAccum_ += cycles;
    if (rtiAccum_ >= rtiPeriod_) {
        rtiAccum_ %= rtiPeriod_;
        tflg2_ |= 0x40; // RTIF
    }

    // 3. SCI TX countdown
    if (scdrTxActive_) {
        sciTxCountdown_ -= int32_t(cycles);
        if (sciTxCountdown_ <= 0) {
            scdrTxActive_ = false;
            scsr_ |= 0xC0; // TDRE=1, TC=1
            scsrReadWhileTdre_ = false;
            refreshSciIrq();
            uint8_t txByte = scdrTxPending_;
            if (cb_.sciTxByte) {
                cb_.sciTxByte(txByte);
            }
        }
    }
}

uint16_t Cpu68hc11::fetchVector(uint8_t vecIndex) {
    // vecIndex: 0=SCI($FFD6) .. 20=RESET($FFFE)
    if (mode_ == Mode::SpecialBootstrap) {
        // Special Bootstrap Mode pseudo-vectors at $00C4 + 3*idx (for 0..15)
        if (vecIndex <= 15) {
            return uint16_t(0x00C4 + vecIndex * 3);
        }
        return 0x0000;
    }
    uint16_t addr = uint16_t(0xFFD6 + vecIndex * 2);
    return read16(addr);
}

void Cpu68hc11::enterInterrupt(uint8_t vecIndex) {
    waiting_ = false;
    push16(pc_);
    push16(iy_);
    push16(ix_);
    push8(a_);
    push8(b_);
    push8(ccr_);
    ccr_ |= CCR_I;
    if (vecIndex == 15) ccr_ |= CCR_X; // XIRQ
    pc_ = fetchVector(vecIndex);
}

bool Cpu68hc11::servicePendingInterrupt() {
    // Non-maskable XIRQ (when X=0)
    if (xirqLine_ && !(ccr_ & CCR_X)) {
        enterInterrupt(15);
        advancePeripherals(14);
        return true;
    }
    if (ccr_ & CCR_I) return false;
    const uint8_t maskedFlags = uint8_t((tmsk1_ & tflg1_) | ((tmsk2_ & tflg2_) & 0xF0u) | ((spcr_ & spsr_) & 0x80u));
    if (maskedFlags == 0u && !sciIrqPending_ && !irqLine_) {
        return false;
    }

    // Maskable interrupt sources (indices 0..14 correspond to $FFD6..$FFF2)
    // Priority order (highest first): IRQ(14), RTI(13), IC1(12), IC2(11), IC3(10),
    // OC1(9), OC2(8), OC3(7), OC4(6), OC5(5), TOI(4), PAOV(3), PAI(2), SPI(1), SCI(0)
    auto isPending = [&](int idx) -> bool {
        switch (idx) {
            case 14: return irqLine_;
            case 13: return (tmsk2_ & tflg2_ & 0x40) != 0; // RTI
            case 12: return (tmsk1_ & tflg1_ & 0x04) != 0; // IC1
            case 11: return (tmsk1_ & tflg1_ & 0x02) != 0; // IC2
            case 10: return (tmsk1_ & tflg1_ & 0x01) != 0; // IC3
            case 9:  return (tmsk1_ & tflg1_ & 0x80) != 0; // OC1
            case 8:  return (tmsk1_ & tflg1_ & 0x40) != 0; // OC2
            case 7:  return (tmsk1_ & tflg1_ & 0x20) != 0; // OC3
            case 6:  return (tmsk1_ & tflg1_ & 0x10) != 0; // OC4
            case 5:  return (tmsk1_ & tflg1_ & 0x08) != 0; // OC5
            case 4:  return (tmsk2_ & tflg2_ & 0x80) != 0; // TOI
            case 3:  return (tmsk2_ & tflg2_ & 0x20) != 0; // PAOV
            case 2:  return (tmsk2_ & tflg2_ & 0x10) != 0; // PAI
            case 1:  return ((spcr_ & 0x80) != 0) && ((spsr_ & 0x80) != 0); // SPI
            case 0: { // SCI: TIE&TDRE, TCIE&TC, RIE&(RDRF|OR), ILIE&IDLE
                bool tx = ((sccr2_ & 0x80) && (scsr_ & 0x80)) || ((sccr2_ & 0x40) && (scsr_ & 0x40));
                bool rx = ((sccr2_ & 0x20) && (scsr_ & 0x28)) || ((sccr2_ & 0x10) && (scsr_ & 0x10));
                return tx || rx;
            }
            default: return false;
        }
    };

    // HPRIO PSEL3:0 elevates one source to highest priority (M68HC11RM/AD $103C)
    static constexpr int kHprioToVec[16] = {
         4,  3,  2,  1,  0, 14, 14, 13,
        12, 11, 10,  9,  8,  7,  6,  5
    };
    int promoted = kHprioToVec[hprio_ & 0x0F];
    if (isPending(promoted)) {
        enterInterrupt(uint8_t(promoted));
        advancePeripherals(14);
        return true;
    }

    for (int idx = 14; idx >= 0; --idx) {
        if (isPending(idx)) {
            enterInterrupt(uint8_t(idx));
            advancePeripherals(14);
            return true;
        }
    }
    return false;
}

uint32_t Cpu68hc11::step() {
    if (mode_ == Mode::SpecialBootstrap && bootPhase_ != BootPhase::Done) {
        // Waiting in on-chip bootstrap ROM for SCI bytes from Master
        advancePeripherals(4);
        return 4;
    }

    const bool hasUnmaskedIrq = xirqLine_
        || ((ccr_ & CCR_I) == 0u
            && ((((tmsk1_ & tflg1_) | ((tmsk2_ & tflg2_) & 0xF0u) | ((spcr_ & spsr_) & 0x80u)) != 0u)
                || sciIrqPending_ || irqLine_));
    if (hasUnmaskedIrq && servicePendingInterrupt()) {
        return 14;
    }

    if (stopped_ || waiting_) {
        advancePeripherals(2);
        return 2;
    }

    uint8_t op = fetch8();
    uint32_t cyc = 2;
    if (op == 0x18) {
        cyc = execPage18(fetch8());
    } else if (op == 0x1A) {
        cyc = execPage1A(fetch8());
    } else if (op == 0xCD) {
        cyc = execPageCD(fetch8());
    } else {
        cyc = execBase(op);
    }

    if ((tmsk2_ & 0x03u) == 0u && cyc < ticksUntilTimer_ && !scdrTxActive_ && rtiAccum_ + cyc < rtiPeriod_) {
        totalCycles_ += cyc;
        tcnt_ = uint16_t(tcnt_ + cyc);
        ticksUntilTimer_ -= cyc;
        rtiAccum_ += cyc;
        return cyc;
    }
    advancePeripherals(cyc);
    return cyc;
}

void Cpu68hc11::catchUpIdle(Cpu68hc11& slave, uint64_t targetCycles) {
    while (slave.totalCycles_ < targetCycles) {
        const bool canFastSpin = (slave.pc_ == 0xB61Fu)
            && ((slave.config_ & 0x01u) != 0u)
            && (slave.regBase_ == 0u)
            && ((slave.spsr_ & 0x80u) == 0u)
            && ((slave.tmsk2_ & 0x03u) == 0u)
            && !slave.scdrTxActive_
            && !slave.stopped_
            && !slave.waiting_
            && !slave.xirqLine_
            && (((slave.ccr_ & CCR_I) != 0u)
                || ((((slave.tmsk1_ & slave.tflg1_) | ((slave.tmsk2_ & slave.tflg2_) & 0xF0u)
                    | ((slave.spcr_ & slave.spsr_) & 0x80u)) == 0u)
                    && !slave.sciIrqPending_ && !slave.irqLine_))
            && (slave.eeprom_[0x1Fu] == 0x7Du)
            && (slave.eeprom_[0x20u] == 0x00u)
            && (slave.eeprom_[0x21u] == 0x29u)
            && (slave.eeprom_[0x22u] == 0x2Au)
            && (slave.eeprom_[0x23u] == 0xFBu);
        if (canFastSpin && slave.ticksUntilTimer_ > 9u && slave.rtiAccum_ + 9u < slave.rtiPeriod_) {
            const uint32_t remTarget = static_cast<uint32_t>(
                std::min<uint64_t>(targetCycles - slave.totalCycles_, 0xFFFFFFFFull));
            const uint32_t maxTimer = slave.ticksUntilTimer_ - 1u;
            const uint32_t maxRti = slave.rtiPeriod_ - slave.rtiAccum_ - 1u;
            const uint32_t loops = std::min(remTarget, std::min(maxTimer, maxRti)) / 9u;
            if (loops > 0u) {
                const uint32_t adv = loops * 9u;
                const uint8_t zBit = (slave.spsr_ == 0u) ? CCR_Z : 0u;
                slave.ccr_ = uint8_t((slave.ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V | CCR_C))) | zBit);
                slave.totalCycles_ += adv;
                slave.tcnt_ = uint16_t(slave.tcnt_ + adv);
                slave.ticksUntilTimer_ -= adv;
                slave.rtiAccum_ += adv;
                if (slave.totalCycles_ >= targetCycles) {
                    return;
                }
            }
        }
        slave.step();
    }
}

void Cpu68hc11::runLockstep(Cpu68hc11& master, Cpu68hc11& slave, uint64_t targetMaster) {
    while (master.totalCycles_ < targetMaster) {
        master.step();
        if ((slave.spsr_ & 0x80u) != 0u || (slave.pc_ != 0xB61Fu && slave.pc_ != 0xB622u)) {
            catchUpIdle(slave, master.totalCycles_);
        }
    }
    catchUpIdle(slave, master.totalCycles_);
}

uint8_t Cpu68hc11::fetch8() {
    if ((config_ & 0x01u) != 0u && uint32_t(pc_ - 0xB600u) < 512u) {
        return eeprom_[pc_++ - 0xB600u];
    }
    if (fastRom_ != nullptr && pc_ >= 0x8000u) {
        return fastRom_[pc_++ - 0x8000u];
    }
    if (ramBase_ == 0u && ((standardMap_ && pc_ < 512u) || (regBase_ == 0u && uint32_t(pc_ - 0x40u) < 448u))) {
        return ram_[pc_++];
    }
    uint8_t v = read8(pc_);
    ++pc_;
    return v;
}

uint16_t Cpu68hc11::fetch16() {
    if ((config_ & 0x01u) != 0u && uint32_t(pc_ - 0xB600u) < 511u) {
        const uint16_t off = uint16_t(pc_ - 0xB600u);
        pc_ = uint16_t(pc_ + 2u);
        return static_cast<uint16_t>((uint16_t(eeprom_[off]) << 8) | eeprom_[off + 1u]);
    }
    if (fastRom_ != nullptr && pc_ >= 0x8000u && pc_ < 0xFFFFu && uint32_t(pc_ - 0xB5FFu) >= 513u) {
        const uint16_t off = uint16_t(pc_ - 0x8000u);
        pc_ = uint16_t(pc_ + 2u);
        return static_cast<uint16_t>((uint16_t(fastRom_[off]) << 8) | fastRom_[off + 1u]);
    }
    if (ramBase_ == 0u && ((standardMap_ && pc_ < 511u) || (regBase_ == 0u && uint32_t(pc_ - 0x40u) < 447u))) {
        const uint16_t off = pc_;
        pc_ = uint16_t(pc_ + 2u);
        return static_cast<uint16_t>((uint16_t(ram_[off]) << 8) | ram_[off + 1u]);
    }
    uint8_t hi = fetch8();
    uint8_t lo = fetch8();
    return static_cast<uint16_t>((uint16_t(hi) << 8) | lo);
}

void Cpu68hc11::push8(uint8_t v) {
    if (ramBase_ == 0u && ((standardMap_ && sp_ < 512u) || (regBase_ == 0u && uint32_t(sp_ - 0x40u) < 448u))) {
        ram_[sp_--] = v;
        return;
    }
    write8(sp_, v);
    --sp_;
}

uint8_t Cpu68hc11::pull8() {
    ++sp_;
    if (ramBase_ == 0u && ((standardMap_ && sp_ < 512u) || (regBase_ == 0u && uint32_t(sp_ - 0x40u) < 448u))) {
        return ram_[sp_];
    }
    return read8(sp_);
}

void Cpu68hc11::push16(uint16_t v) {
    push8(uint8_t(v & 0xFF));
    push8(uint8_t(v >> 8));
}

uint16_t Cpu68hc11::pull16() {
    uint8_t hi = pull8();
    uint8_t lo = pull8();
    return static_cast<uint16_t>((uint16_t(hi) << 8) | lo);
}

void Cpu68hc11::setFlag(uint8_t mask, bool cond) {
    const uint8_t bit = cond ? mask : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~mask)) | bit);
}

void Cpu68hc11::setNZ8(uint8_t v) {
    const uint8_t nBit = (v & 0x80u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (v == 0u) ? CCR_Z : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z))) | nBit | zBit);
}

void Cpu68hc11::setNZ16(uint16_t v) {
    const uint8_t nBit = (v & 0x8000u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (v == 0u) ? CCR_Z : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z))) | nBit | zBit);
}

void Cpu68hc11::setNZV0_8(uint8_t v) {
    const uint8_t nBit = (v & 0x80u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (v == 0u) ? CCR_Z : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V))) | nBit | zBit);
}

void Cpu68hc11::setNZV0_16(uint16_t v) {
    const uint8_t nBit = (v & 0x8000u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (v == 0u) ? CCR_Z : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V))) | nBit | zBit);
}

uint8_t Cpu68hc11::aluAdd8(uint8_t a, uint8_t b, uint8_t c) {
    const uint16_t r = uint16_t(a) + uint16_t(b) + uint16_t(c);
    const uint8_t res = uint8_t(r & 0xFFu);
    const uint8_t hBit = (((a & 0x0Fu) + (b & 0x0Fu) + c) & 0x10u) != 0u ? CCR_H : 0u;
    const uint8_t nBit = (res & 0x80u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (res == 0u) ? CCR_Z : 0u;
    const uint8_t vBit = ((~(a ^ b) & (a ^ res)) & 0x80u) != 0u ? CCR_V : 0u;
    const uint8_t cBit = (r & 0x100u) != 0u ? CCR_C : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_H | CCR_N | CCR_Z | CCR_V | CCR_C))) | hBit | nBit | zBit | vBit | cBit);
    return res;
}

uint8_t Cpu68hc11::aluSub8(uint8_t a, uint8_t b, uint8_t c) {
    const uint16_t r = uint16_t(a) - uint16_t(b) - uint16_t(c);
    const uint8_t res = uint8_t(r & 0xFFu);
    const uint8_t nBit = (res & 0x80u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (res == 0u) ? CCR_Z : 0u;
    const uint8_t vBit = (((a ^ b) & (a ^ res)) & 0x80u) != 0u ? CCR_V : 0u;
    const uint8_t cBit = (r & 0x100u) != 0u ? CCR_C : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V | CCR_C))) | nBit | zBit | vBit | cBit);
    return res;
}

uint16_t Cpu68hc11::aluAdd16(uint16_t a, uint16_t b) {
    const uint32_t r = uint32_t(a) + uint32_t(b);
    const uint16_t res = uint16_t(r & 0xFFFFu);
    const uint8_t nBit = (res & 0x8000u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (res == 0u) ? CCR_Z : 0u;
    const uint8_t vBit = ((~(a ^ b) & (a ^ res)) & 0x8000u) != 0u ? CCR_V : 0u;
    const uint8_t cBit = (r & 0x10000u) != 0u ? CCR_C : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V | CCR_C))) | nBit | zBit | vBit | cBit);
    return res;
}

uint16_t Cpu68hc11::aluSub16(uint16_t a, uint16_t b) {
    const uint32_t r = uint32_t(a) - uint32_t(b);
    const uint16_t res = uint16_t(r & 0xFFFFu);
    const uint8_t nBit = (res & 0x8000u) != 0u ? CCR_N : 0u;
    const uint8_t zBit = (res == 0u) ? CCR_Z : 0u;
    const uint8_t vBit = (((a ^ b) & (a ^ res)) & 0x8000u) != 0u ? CCR_V : 0u;
    const uint8_t cBit = (r & 0x10000u) != 0u ? CCR_C : 0u;
    ccr_ = uint8_t((ccr_ & uint8_t(~(CCR_N | CCR_Z | CCR_V | CCR_C))) | nBit | zBit | vBit | cBit);
    return res;
}

void Cpu68hc11::branchIf(bool cond) {
    int8_t rel = static_cast<int8_t>(fetch8());
    if (cond) {
        pc_ = uint16_t(int32_t(pc_) + rel);
    }
}

void Cpu68hc11::execBset(uint16_t addr, uint8_t mask) {
    uint8_t v = uint8_t(read8(addr) | mask);
    write8(addr, v);
    setNZV0_8(v);
}

void Cpu68hc11::execBclr(uint16_t addr, uint8_t mask) {
    uint8_t v = uint8_t(read8(addr) & uint8_t(~mask));
    write8(addr, v);
    setNZV0_8(v);
}

void Cpu68hc11::execBrset(uint16_t addr, uint8_t mask, int8_t rel) {
    uint8_t v = read8(addr);
    if ((uint8_t(~v) & mask) == 0) {
        pc_ = uint16_t(int32_t(pc_) + rel);
    }
}

void Cpu68hc11::execBrclr(uint16_t addr, uint8_t mask, int8_t rel) {
    uint8_t v = read8(addr);
    if ((v & mask) == 0) {
        pc_ = uint16_t(int32_t(pc_) + rel);
    }
}

uint8_t Cpu68hc11::aluShiftMem(uint8_t opLow, uint8_t v) {
    switch (opLow) {
        case 0x0: { // NEG
            uint8_t r = uint8_t(0u - v);
            setFlag(CCR_N, (r & 0x80) != 0);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_V, r == 0x80);
            setFlag(CCR_C, r != 0);
            return r;
        }
        case 0x3: { // COM
            uint8_t r = uint8_t(~v);
            setNZV0_8(r);
            setFlag(CCR_C, true);
            return r;
        }
        case 0x4: { // LSR
            bool c = (v & 0x01) != 0;
            uint8_t r = uint8_t(v >> 1);
            setFlag(CCR_N, false);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_C, c);
            setFlag(CCR_V, c); // N ^ C = 0 ^ C
            return r;
        }
        case 0x6: { // ROR
            bool oldC = getFlag(CCR_C);
            bool newC = (v & 0x01) != 0;
            uint8_t r = uint8_t((v >> 1) | (oldC ? 0x80 : 0));
            bool n = (r & 0x80) != 0;
            setFlag(CCR_N, n);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_C, newC);
            setFlag(CCR_V, n != newC);
            return r;
        }
        case 0x7: { // ASR
            bool c = (v & 0x01) != 0;
            uint8_t r = uint8_t((v >> 1) | (v & 0x80));
            bool n = (r & 0x80) != 0;
            setFlag(CCR_N, n);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_C, c);
            setFlag(CCR_V, n != c);
            return r;
        }
        case 0x8: { // ASL / LSL
            bool c = (v & 0x80) != 0;
            uint8_t r = uint8_t(v << 1);
            bool n = (r & 0x80) != 0;
            setFlag(CCR_N, n);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_C, c);
            setFlag(CCR_V, n != c);
            return r;
        }
        case 0x9: { // ROL
            bool oldC = getFlag(CCR_C);
            bool newC = (v & 0x80) != 0;
            uint8_t r = uint8_t((v << 1) | (oldC ? 1 : 0));
            bool n = (r & 0x80) != 0;
            setFlag(CCR_N, n);
            setFlag(CCR_Z, r == 0);
            setFlag(CCR_C, newC);
            setFlag(CCR_V, n != newC);
            return r;
        }
        case 0xA: { // DEC
            uint8_t r = uint8_t(v - 1);
            setNZ8(r);
            setFlag(CCR_V, v == 0x80);
            return r;
        }
        case 0xC: { // INC
            uint8_t r = uint8_t(v + 1);
            setNZ8(r);
            setFlag(CCR_V, v == 0x7F);
            return r;
        }
        case 0xD: { // TST
            setNZV0_8(v);
            setFlag(CCR_C, false);
            return v;
        }
        case 0xF: { // CLR
            setFlag(CCR_N, false);
            setFlag(CCR_Z, true);
            setFlag(CCR_V, false);
            setFlag(CCR_C, false);
            return 0;
        }
        default: return v;
    }
}

uint32_t Cpu68hc11::execIndexedOp(uint8_t op, uint16_t idxReg, bool isY) {
    uint8_t off = fetch8();
    uint16_t ea = uint16_t(idxReg + off);
    uint32_t bonus = isY ? 1u : 0u;

    uint8_t hi = uint8_t(op & 0xF0);
    uint8_t lo = uint8_t(op & 0x0F);

    if (hi == 0x60) {
        if (lo == 0xE) { // JMP idx
            pc_ = ea;
            return 3 + bonus;
        }
        if (lo == 0xD) { // TST idx
            aluShiftMem(lo, read8(ea));
            return 6 + bonus;
        }
        if (lo == 0xF) { // CLR idx
            write8(ea, aluShiftMem(lo, 0));
            return 6 + bonus;
        }
        uint8_t v = read8(ea);
        write8(ea, aluShiftMem(lo, v));
        return 6 + bonus;
    }

    if (hi == 0xA0) {
        switch (lo) {
            case 0x0: a_ = aluSub8(a_, read8(ea), 0); return 4 + bonus;
            case 0x1: (void)aluSub8(a_, read8(ea), 0); return 4 + bonus;
            case 0x2: a_ = aluSub8(a_, read8(ea), getFlag(CCR_C) ? 1 : 0); return 4 + bonus;
            case 0x3: setD(aluSub16(d(), read16(ea))); return 6 + bonus;
            case 0x4: a_ &= read8(ea); setNZV0_8(a_); return 4 + bonus;
            case 0x5: setNZV0_8(uint8_t(a_ & read8(ea))); return 4 + bonus;
            case 0x6: a_ = read8(ea); setNZV0_8(a_); return 4 + bonus;
            case 0x7: write8(ea, a_); setNZV0_8(a_); return 4 + bonus;
            case 0x8: a_ ^= read8(ea); setNZV0_8(a_); return 4 + bonus;
            case 0x9: a_ = aluAdd8(a_, read8(ea), getFlag(CCR_C) ? 1 : 0); return 4 + bonus;
            case 0xA: a_ |= read8(ea); setNZV0_8(a_); return 4 + bonus;
            case 0xB: a_ = aluAdd8(a_, read8(ea), 0); return 4 + bonus;
            case 0xC: (void)aluSub16(isY ? iy_ : ix_, read16(ea)); return 6 + bonus; // CPX / CPY
            case 0xD: push16(pc_); pc_ = ea; return 6 + bonus; // JSR idx
            case 0xE: sp_ = read16(ea); setNZV0_16(sp_); return 5 + bonus;
            case 0xF: write16(ea, sp_); setNZV0_16(sp_); return 5 + bonus;
        }
    }

    if (hi == 0xE0) {
        switch (lo) {
            case 0x0: b_ = aluSub8(b_, read8(ea), 0); return 4 + bonus;
            case 0x1: (void)aluSub8(b_, read8(ea), 0); return 4 + bonus;
            case 0x2: b_ = aluSub8(b_, read8(ea), getFlag(CCR_C) ? 1 : 0); return 4 + bonus;
            case 0x3: setD(aluAdd16(d(), read16(ea))); return 6 + bonus;
            case 0x4: b_ &= read8(ea); setNZV0_8(b_); return 4 + bonus;
            case 0x5: setNZV0_8(uint8_t(b_ & read8(ea))); return 4 + bonus;
            case 0x6: b_ = read8(ea); setNZV0_8(b_); return 4 + bonus;
            case 0x7: write8(ea, b_); setNZV0_8(b_); return 4 + bonus;
            case 0x8: b_ ^= read8(ea); setNZV0_8(b_); return 4 + bonus;
            case 0x9: b_ = aluAdd8(b_, read8(ea), getFlag(CCR_C) ? 1 : 0); return 4 + bonus;
            case 0xA: b_ |= read8(ea); setNZV0_8(b_); return 4 + bonus;
            case 0xB: b_ = aluAdd8(b_, read8(ea), 0); return 4 + bonus;
            case 0xC: { uint16_t v = read16(ea); setD(v); setNZV0_16(v); return 5 + bonus; }
            case 0xD: { uint16_t v = d(); write16(ea, v); setNZV0_16(v); return 5 + bonus; }
            case 0xE: {
                uint16_t v = read16(ea);
                if (isY) iy_ = v; else ix_ = v;
                setNZV0_16(v);
                return 5 + bonus;
            }
            case 0xF: {
                uint16_t v = isY ? iy_ : ix_;
                write16(ea, v);
                setNZV0_16(v);
                return 5 + bonus;
            }
        }
    }
    return 4;
}

uint32_t Cpu68hc11::execPage18(uint8_t op) {
    switch (op) {
        case 0x08: ++iy_; setFlag(CCR_Z, iy_ == 0); return 4; // INY
        case 0x09: --iy_; setFlag(CCR_Z, iy_ == 0); return 4; // DEY
        case 0x1C: { uint8_t o = fetch8(); uint8_t m = fetch8(); execBset(uint16_t(iy_ + o), m); return 8; }
        case 0x1D: { uint8_t o = fetch8(); uint8_t m = fetch8(); execBclr(uint16_t(iy_ + o), m); return 8; }
        case 0x1E: { uint8_t o = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrset(uint16_t(iy_ + o), m, r); return 8; }
        case 0x1F: { uint8_t o = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrclr(uint16_t(iy_ + o), m, r); return 8; }
        case 0x30: iy_ = uint16_t(sp_ + 1); return 4; // TSY
        case 0x35: sp_ = uint16_t(iy_ - 1); return 4; // TYS
        case 0x38: iy_ = pull16(); return 6; // PULY
        case 0x3A: iy_ = uint16_t(iy_ + b_); return 4; // ABY
        case 0x3C: push16(iy_); return 5; // PSHY
        case 0x8C: (void)aluSub16(iy_, fetch16()); return 5; // CPY imm
        case 0x8F: { uint16_t t = d(); setD(iy_); iy_ = t; return 4; } // XGDY
        case 0x9C: (void)aluSub16(iy_, read16(fetch8())); return 6; // CPY dir
        case 0xBC: (void)aluSub16(iy_, read16(fetch16())); return 7; // CPY ext
        case 0xCE: iy_ = fetch16(); setNZV0_16(iy_); return 4; // LDY imm
        case 0xDE: iy_ = read16(fetch8()); setNZV0_16(iy_); return 5; // LDY dir
        case 0xDF: write16(fetch8(), iy_); setNZV0_16(iy_); return 5; // STY dir
        case 0xFE: iy_ = read16(fetch16()); setNZV0_16(iy_); return 6; // LDY ext
        case 0xFF: write16(fetch16(), iy_); setNZV0_16(iy_); return 6; // STY ext
        default: {
            uint8_t hi = uint8_t(op & 0xF0);
            if (hi == 0x60 || hi == 0xA0 || hi == 0xE0) {
                return execIndexedOp(op, iy_, true);
            }
            return 4;
        }
    }
}

uint32_t Cpu68hc11::execPage1A(uint8_t op) {
    switch (op) {
        case 0x83: (void)aluSub16(d(), fetch16()); return 5; // CPD imm
        case 0x93: (void)aluSub16(d(), read16(fetch8())); return 6; // CPD dir
        case 0xA3: (void)aluSub16(d(), read16(uint16_t(ix_ + fetch8()))); return 7; // CPD indX
        case 0xAC: (void)aluSub16(iy_, read16(uint16_t(ix_ + fetch8()))); return 7; // CPY indX
        case 0xB3: (void)aluSub16(d(), read16(fetch16())); return 7; // CPD ext
        case 0xEE: iy_ = read16(uint16_t(ix_ + fetch8())); setNZV0_16(iy_); return 6; // LDY indX
        case 0xEF: write16(uint16_t(ix_ + fetch8()), iy_); setNZV0_16(iy_); return 6; // STY indX
        default: return 4;
    }
}

uint32_t Cpu68hc11::execPageCD(uint8_t op) {
    switch (op) {
        case 0xA3: (void)aluSub16(d(), read16(uint16_t(iy_ + fetch8()))); return 7; // CPD indY
        case 0xAC: (void)aluSub16(ix_, read16(uint16_t(iy_ + fetch8()))); return 7; // CPX indY
        case 0xEE: ix_ = read16(uint16_t(iy_ + fetch8())); setNZV0_16(ix_); return 6; // LDX indY
        case 0xEF: write16(uint16_t(iy_ + fetch8()), ix_); setNZV0_16(ix_); return 6; // STX indY
        default: return 4;
    }
}

uint32_t Cpu68hc11::execBase(uint8_t op) {
    uint8_t hi = uint8_t(op & 0xF0);
    uint8_t lo = uint8_t(op & 0x0F);

    if (hi == 0x40) { // Accumulator A shift/inc/dec/clr/tst/neg/com
        if (lo == 0xD) { aluShiftMem(lo, a_); return 2; }
        a_ = aluShiftMem(lo, a_);
        return 2;
    }
    if (hi == 0x50) { // Accumulator B shift/inc/dec/clr/tst/neg/com
        if (lo == 0xD) { aluShiftMem(lo, b_); return 2; }
        b_ = aluShiftMem(lo, b_);
        return 2;
    }
    if (hi == 0x60 || hi == 0xA0 || hi == 0xE0) {
        return execIndexedOp(op, ix_, false);
    }
    if (hi == 0x70) { // Extended shift/inc/dec/clr/tst/neg/com/jmp
        uint16_t ea = fetch16();
        if (lo == 0xE) { pc_ = ea; return 3; } // JMP ext
        if (lo == 0xD) { aluShiftMem(lo, read8(ea)); return 6; }
        if (lo == 0xF) { write8(ea, aluShiftMem(lo, 0)); return 6; }
        write8(ea, aluShiftMem(lo, read8(ea)));
        return 6;
    }

    switch (op) {
        case 0x00: return 2; // TEST
        case 0x01: return 2; // NOP
        case 0x02: { // IDIV: D / X -> X=quot, D=rem
            if (ix_ == 0) {
                ix_ = 0xFFFF;
                setFlag(CCR_C, true);
                setFlag(CCR_V, false);
                setFlag(CCR_Z, false);
            } else {
                uint16_t num = d();
                uint16_t q = uint16_t(num / ix_);
                uint16_t r = uint16_t(num % ix_);
                ix_ = q;
                setD(r);
                setFlag(CCR_C, false);
                setFlag(CCR_V, false);
                setFlag(CCR_Z, q == 0);
            }
            return 41;
        }
        case 0x03: { // FDIV: (D * 65536) / X -> X=quot, D=rem
            if (ix_ == 0) {
                ix_ = 0xFFFF;
                setFlag(CCR_C, true);
                setFlag(CCR_V, true);
                setFlag(CCR_Z, false);
            } else {
                uint32_t num = uint32_t(d()) << 16;
                if (ix_ <= d()) {
                    const uint16_t den = ix_;
                    setFlag(CCR_V, true);
                    setFlag(CCR_C, false);
                    ix_ = uint16_t((num / den) & 0xFFFF);
                    setD(uint16_t(num % den));
                    setFlag(CCR_Z, ix_ == 0);
                } else {
                    uint16_t q = uint16_t(num / ix_);
                    uint16_t r = uint16_t(num % ix_);
                    ix_ = q;
                    setD(r);
                    setFlag(CCR_C, false);
                    setFlag(CCR_V, false);
                    setFlag(CCR_Z, q == 0);
                }
            }
            return 41;
        }
        case 0x04: { // LSRD
            uint16_t v = d();
            bool c = (v & 0x0001) != 0;
            v >>= 1;
            setD(v);
            setFlag(CCR_N, false);
            setFlag(CCR_Z, v == 0);
            setFlag(CCR_C, c);
            setFlag(CCR_V, c);
            return 3;
        }
        case 0x05: { // ASLD
            uint16_t v = d();
            bool c = (v & 0x8000) != 0;
            v <<= 1;
            setD(v);
            bool n = (v & 0x8000) != 0;
            setFlag(CCR_N, n);
            setFlag(CCR_Z, v == 0);
            setFlag(CCR_C, c);
            setFlag(CCR_V, n != c);
            return 3;
        }
        case 0x06: { // TAP (X bit cannot be set from 0 to 1)
            uint8_t xMask = (ccr_ & CCR_X) ? 0xFF : uint8_t(~CCR_X);
            ccr_ = uint8_t(a_ & xMask);
            return 2;
        }
        case 0x07: a_ = ccr_; return 2; // TPA
        case 0x08: ++ix_; setFlag(CCR_Z, ix_ == 0); return 3; // INX
        case 0x09: --ix_; setFlag(CCR_Z, ix_ == 0); return 3; // DEX
        case 0x0A: setFlag(CCR_V, false); return 2; // CLV
        case 0x0B: setFlag(CCR_V, true); return 2; // SEV
        case 0x0C: setFlag(CCR_C, false); return 2; // CLC
        case 0x0D: setFlag(CCR_C, true); return 2; // SEC
        case 0x0E: setFlag(CCR_I, false); return 2; // CLI
        case 0x0F: setFlag(CCR_I, true); return 2; // SEI
        case 0x10: a_ = aluSub8(a_, b_, 0); return 2; // SBA
        case 0x11: (void)aluSub8(a_, b_, 0); return 2; // CBA
        case 0x12: { uint8_t a = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrset(a, m, r); return 6; }
        case 0x13: { uint8_t a = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrclr(a, m, r); return 6; }
        case 0x14: { uint8_t a = fetch8(); uint8_t m = fetch8(); execBset(a, m); return 6; }
        case 0x15: { uint8_t a = fetch8(); uint8_t m = fetch8(); execBclr(a, m); return 6; }
        case 0x16: b_ = a_; setNZV0_8(b_); return 2; // TAB
        case 0x17: a_ = b_; setNZV0_8(a_); return 2; // TBA
        case 0x19: { // DAA
            uint8_t cf = 0;
            uint8_t loN = uint8_t(a_ & 0x0F);
            uint8_t hiN = uint8_t(a_ >> 4);
            if (getFlag(CCR_H) || loN > 9) cf |= 0x06;
            if (getFlag(CCR_C) || hiN > 9 || (hiN > 8 && loN > 9)) {
                cf |= 0x60;
                setFlag(CCR_C, true);
            }
            uint16_t r = uint16_t(a_) + cf;
            if (r & 0x100) setFlag(CCR_C, true);
            a_ = uint8_t(r & 0xFF);
            setNZ8(a_);
            return 2;
        }
        case 0x1B: a_ = aluAdd8(a_, b_, 0); return 2; // ABA
        case 0x1C: { uint8_t o = fetch8(); uint8_t m = fetch8(); execBset(uint16_t(ix_ + o), m); return 7; }
        case 0x1D: { uint8_t o = fetch8(); uint8_t m = fetch8(); execBclr(uint16_t(ix_ + o), m); return 7; }
        case 0x1E: { uint8_t o = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrset(uint16_t(ix_ + o), m, r); return 7; }
        case 0x1F: { uint8_t o = fetch8(); uint8_t m = fetch8(); int8_t r = static_cast<int8_t>(fetch8()); execBrclr(uint16_t(ix_ + o), m, r); return 7; }

        // Branches
        case 0x20: branchIf(true); return 3; // BRA
        case 0x21: branchIf(false); return 3; // BRN
        case 0x22: branchIf(!getFlag(CCR_C) && !getFlag(CCR_Z)); return 3; // BHI
        case 0x23: branchIf(getFlag(CCR_C) || getFlag(CCR_Z)); return 3; // BLS
        case 0x24: branchIf(!getFlag(CCR_C)); return 3; // BCC
        case 0x25: branchIf(getFlag(CCR_C)); return 3; // BCS
        case 0x26: branchIf(!getFlag(CCR_Z)); return 3; // BNE
        case 0x27: branchIf(getFlag(CCR_Z)); return 3; // BEQ
        case 0x28: branchIf(!getFlag(CCR_V)); return 3; // BVC
        case 0x29: branchIf(getFlag(CCR_V)); return 3; // BVS
        case 0x2A: branchIf(!getFlag(CCR_N)); return 3; // BPL
        case 0x2B: branchIf(getFlag(CCR_N)); return 3; // BMI
        case 0x2C: branchIf(getFlag(CCR_N) == getFlag(CCR_V)); return 3; // BGE
        case 0x2D: branchIf(getFlag(CCR_N) != getFlag(CCR_V)); return 3; // BLT
        case 0x2E: branchIf(!getFlag(CCR_Z) && (getFlag(CCR_N) == getFlag(CCR_V))); return 3; // BGT
        case 0x2F: branchIf(getFlag(CCR_Z) || (getFlag(CCR_N) != getFlag(CCR_V))); return 3; // BLE

        // Stack & misc
        case 0x30: ix_ = uint16_t(sp_ + 1); return 3; // TSX
        case 0x31: ++sp_; return 3; // INS
        case 0x32: a_ = pull8(); return 4; // PULA
        case 0x33: b_ = pull8(); return 4; // PULB
        case 0x34: --sp_; return 3; // DES
        case 0x35: sp_ = uint16_t(ix_ - 1); return 3; // TXS
        case 0x36: push8(a_); return 3; // PSHA
        case 0x37: push8(b_); return 3; // PSHB
        case 0x38: ix_ = pull16(); return 5; // PULX
        case 0x39: pc_ = pull16(); return 5; // RTS
        case 0x3A: ix_ = uint16_t(ix_ + b_); return 3; // ABX
        case 0x3B: { // RTI
            uint8_t newCcr = pull8();
            uint8_t xMask = (ccr_ & CCR_X) ? 0xFF : uint8_t(~CCR_X);
            ccr_ = uint8_t(newCcr & xMask);
            b_ = pull8();
            a_ = pull8();
            ix_ = pull16();
            iy_ = pull16();
            pc_ = pull16();
            return 12;
        }
        case 0x3C: push16(ix_); return 4; // PSHX
        case 0x3D: { // MUL
            uint16_t r = uint16_t(a_) * uint16_t(b_);
            setD(r);
            setFlag(CCR_C, (b_ & 0x80) != 0);
            return 10;
        }
        case 0x3E: waiting_ = true; return 14; // WAI
        case 0x3F: enterInterrupt(16); return 14; // SWI

        // 0x80..0x8F: Immediate A / D / X / S / BSR / XGDX
        case 0x80: a_ = aluSub8(a_, fetch8(), 0); return 2;
        case 0x81: (void)aluSub8(a_, fetch8(), 0); return 2;
        case 0x82: a_ = aluSub8(a_, fetch8(), getFlag(CCR_C) ? 1 : 0); return 2;
        case 0x83: setD(aluSub16(d(), fetch16())); return 4;
        case 0x84: a_ &= fetch8(); setNZV0_8(a_); return 2;
        case 0x85: setNZV0_8(uint8_t(a_ & fetch8())); return 2;
        case 0x86: a_ = fetch8(); setNZV0_8(a_); return 2;
        case 0x88: a_ ^= fetch8(); setNZV0_8(a_); return 2;
        case 0x89: a_ = aluAdd8(a_, fetch8(), getFlag(CCR_C) ? 1 : 0); return 2;
        case 0x8A: a_ |= fetch8(); setNZV0_8(a_); return 2;
        case 0x8B: a_ = aluAdd8(a_, fetch8(), 0); return 2;
        case 0x8C: (void)aluSub16(ix_, fetch16()); return 4;
        case 0x8D: { int8_t r = static_cast<int8_t>(fetch8()); push16(pc_); pc_ = uint16_t(int32_t(pc_) + r); return 6; } // BSR
        case 0x8E: sp_ = fetch16(); setNZV0_16(sp_); return 3;
        case 0x8F: { uint16_t t = d(); setD(ix_); ix_ = t; return 3; } // XGDX

        // 0x90..0x9F: Direct A / D / X / JSR / S
        case 0x90: a_ = aluSub8(a_, read8(fetch8()), 0); return 3;
        case 0x91: (void)aluSub8(a_, read8(fetch8()), 0); return 3;
        case 0x92: a_ = aluSub8(a_, read8(fetch8()), getFlag(CCR_C) ? 1 : 0); return 3;
        case 0x93: setD(aluSub16(d(), read16(fetch8()))); return 5;
        case 0x94: a_ &= read8(fetch8()); setNZV0_8(a_); return 3;
        case 0x95: setNZV0_8(uint8_t(a_ & read8(fetch8()))); return 3;
        case 0x96: a_ = read8(fetch8()); setNZV0_8(a_); return 3;
        case 0x97: write8(fetch8(), a_); setNZV0_8(a_); return 3;
        case 0x98: a_ ^= read8(fetch8()); setNZV0_8(a_); return 3;
        case 0x99: a_ = aluAdd8(a_, read8(fetch8()), getFlag(CCR_C) ? 1 : 0); return 3;
        case 0x9A: a_ |= read8(fetch8()); setNZV0_8(a_); return 3;
        case 0x9B: a_ = aluAdd8(a_, read8(fetch8()), 0); return 3;
        case 0x9C: (void)aluSub16(ix_, read16(fetch8())); return 5;
        case 0x9D: { uint16_t ea = fetch8(); push16(pc_); pc_ = ea; return 5; } // JSR dir
        case 0x9E: sp_ = read16(fetch8()); setNZV0_16(sp_); return 4;
        case 0x9F: write16(fetch8(), sp_); setNZV0_16(sp_); return 4;

        // 0xB0..0xBF: Extended A / D / X / JSR / S
        case 0xB0: a_ = aluSub8(a_, read8(fetch16()), 0); return 4;
        case 0xB1: (void)aluSub8(a_, read8(fetch16()), 0); return 4;
        case 0xB2: a_ = aluSub8(a_, read8(fetch16()), getFlag(CCR_C) ? 1 : 0); return 4;
        case 0xB3: setD(aluSub16(d(), read16(fetch16()))); return 6;
        case 0xB4: a_ &= read8(fetch16()); setNZV0_8(a_); return 4;
        case 0xB5: setNZV0_8(uint8_t(a_ & read8(fetch16()))); return 4;
        case 0xB6: a_ = read8(fetch16()); setNZV0_8(a_); return 4;
        case 0xB7: write8(fetch16(), a_); setNZV0_8(a_); return 4;
        case 0xB8: a_ ^= read8(fetch16()); setNZV0_8(a_); return 4;
        case 0xB9: a_ = aluAdd8(a_, read8(fetch16()), getFlag(CCR_C) ? 1 : 0); return 4;
        case 0xBA: a_ |= read8(fetch16()); setNZV0_8(a_); return 4;
        case 0xBB: a_ = aluAdd8(a_, read8(fetch16()), 0); return 4;
        case 0xBC: (void)aluSub16(ix_, read16(fetch16())); return 6;
        case 0xBD: { uint16_t ea = fetch16(); push16(pc_); pc_ = ea; return 6; } // JSR ext
        case 0xBE: sp_ = read16(fetch16()); setNZV0_16(sp_); return 5;
        case 0xBF: write16(fetch16(), sp_); setNZV0_16(sp_); return 5;

        // 0xC0..0xCF: Immediate B / D / X / STOP
        case 0xC0: b_ = aluSub8(b_, fetch8(), 0); return 2;
        case 0xC1: (void)aluSub8(b_, fetch8(), 0); return 2;
        case 0xC2: b_ = aluSub8(b_, fetch8(), getFlag(CCR_C) ? 1 : 0); return 2;
        case 0xC3: setD(aluAdd16(d(), fetch16())); return 4;
        case 0xC4: b_ &= fetch8(); setNZV0_8(b_); return 2;
        case 0xC5: setNZV0_8(uint8_t(b_ & fetch8())); return 2;
        case 0xC6: b_ = fetch8(); setNZV0_8(b_); return 2;
        case 0xC8: b_ ^= fetch8(); setNZV0_8(b_); return 2;
        case 0xC9: b_ = aluAdd8(b_, fetch8(), getFlag(CCR_C) ? 1 : 0); return 2;
        case 0xCA: b_ |= fetch8(); setNZV0_8(b_); return 2;
        case 0xCB: b_ = aluAdd8(b_, fetch8(), 0); return 2;
        case 0xCC: { uint16_t v = fetch16(); setD(v); setNZV0_16(v); return 3; }
        case 0xCE: ix_ = fetch16(); setNZV0_16(ix_); return 3;
        case 0xCF: if (!getFlag(CCR_S)) stopped_ = true; return 2; // STOP

        // 0xD0..0xDF: Direct B / D / X
        case 0xD0: b_ = aluSub8(b_, read8(fetch8()), 0); return 3;
        case 0xD1: (void)aluSub8(b_, read8(fetch8()), 0); return 3;
        case 0xD2: b_ = aluSub8(b_, read8(fetch8()), getFlag(CCR_C) ? 1 : 0); return 3;
        case 0xD3: setD(aluAdd16(d(), read16(fetch8()))); return 5;
        case 0xD4: b_ &= read8(fetch8()); setNZV0_8(b_); return 3;
        case 0xD5: setNZV0_8(uint8_t(b_ & read8(fetch8()))); return 3;
        case 0xD6: b_ = read8(fetch8()); setNZV0_8(b_); return 3;
        case 0xD7: write8(fetch8(), b_); setNZV0_8(b_); return 3;
        case 0xD8: b_ ^= read8(fetch8()); setNZV0_8(b_); return 3;
        case 0xD9: b_ = aluAdd8(b_, read8(fetch8()), getFlag(CCR_C) ? 1 : 0); return 3;
        case 0xDA: b_ |= read8(fetch8()); setNZV0_8(b_); return 3;
        case 0xDB: b_ = aluAdd8(b_, read8(fetch8()), 0); return 3;
        case 0xDC: { uint16_t v = read16(fetch8()); setD(v); setNZV0_16(v); return 4; }
        case 0xDD: { uint16_t v = d(); write16(fetch8(), v); setNZV0_16(v); return 4; }
        case 0xDE: ix_ = read16(fetch8()); setNZV0_16(ix_); return 4;
        case 0xDF: write16(fetch8(), ix_); setNZV0_16(ix_); return 4;

        // 0xF0..0xFF: Extended B / D / X
        case 0xF0: b_ = aluSub8(b_, read8(fetch16()), 0); return 4;
        case 0xF1: (void)aluSub8(b_, read8(fetch16()), 0); return 4;
        case 0xF2: b_ = aluSub8(b_, read8(fetch16()), getFlag(CCR_C) ? 1 : 0); return 4;
        case 0xF3: setD(aluAdd16(d(), read16(fetch16()))); return 6;
        case 0xF4: b_ &= read8(fetch16()); setNZV0_8(b_); return 4;
        case 0xF5: setNZV0_8(uint8_t(b_ & read8(fetch16()))); return 4;
        case 0xF6: b_ = read8(fetch16()); setNZV0_8(b_); return 4;
        case 0xF7: write8(fetch16(), b_); setNZV0_8(b_); return 4;
        case 0xF8: b_ ^= read8(fetch16()); setNZV0_8(b_); return 4;
        case 0xF9: b_ = aluAdd8(b_, read8(fetch16()), getFlag(CCR_C) ? 1 : 0); return 4;
        case 0xFA: b_ |= read8(fetch16()); setNZV0_8(b_); return 4;
        case 0xFB: b_ = aluAdd8(b_, read8(fetch16()), 0); return 4;
        case 0xFC: { uint16_t v = read16(fetch16()); setD(v); setNZV0_16(v); return 5; }
        case 0xFD: { uint16_t v = d(); write16(fetch16(), v); setNZV0_16(v); return 5; }
        case 0xFE: ix_ = read16(fetch16()); setNZV0_16(ix_); return 5;
        case 0xFF: write16(fetch16(), ix_); setNZV0_16(ix_); return 5;

        default: return 2;
    }
}

} // namespace pulse
