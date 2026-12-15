#pragma once

#include <array>
#include <cstdint>

namespace pulse {

// Bit-banged 93C66 (256 x 16-bit = 512 bytes) Microwire Serial EEPROM.
// Three 93C66 chips are wired to the Waldorf Pulse Slave 68HC11E1:
//   CS0 = PORTB.7, CS1 = PORTC.7, CS2 = PORTC.4
//   SK  = PORTC.6 (rising edge clocks DI in / shifts DO out)
//   DI  = PORTB.6
//   DO  = PORTA.2 (shared tri-state output when CS high)
//
// Exact bit protocol used by Waldorf Slave firmware ($00A9, $B7A1, $B7CE):
//   EWEN : 4 bits 0100 ($40>>4) + 16 bits $F0 $F0 -> write enable
//   READ : 4 bits 0110 ($60>>4) + 8-bit addr -> shifts out 16-bit word MSB-first on DO
//   WRITE: 4 bits 0101 ($50>>4) + 8-bit addr + 16-bit data -> writes word at addr
class Eeprom93C66 {
public:
    Eeprom93C66() {
        words_.fill(0xFFFF);
    }

    void reset(bool preserveData = true) {
        if (!preserveData) words_.fill(0xFFFF);
        cs_ = false;
        sk_ = false;
        doPin_ = true;
        ewen_ = false;
        state_ = State::Idle;
        shiftIn_ = 0;
        bitCount_ = 0;
        addr_ = 0;
        shiftOut_ = 0;
    }

    // Update CS, SK, DI pins; returns DO pin state (valid when CS is high)
    bool updatePins(bool cs, bool sk, bool di) {
        if (!cs) {
            cs_ = false;
            sk_ = sk;
            state_ = State::Idle;
            shiftIn_ = 0;
            bitCount_ = 0;
            doPin_ = true; // Ready / Hi-Z pulled high
            return doPin_;
        }

        if (!cs_) {
            // CS rising edge starts a new command
            cs_ = true;
            state_ = State::WaitStartBit;
            shiftIn_ = 0;
            bitCount_ = 0;
            doPin_ = true;
        }

        bool skRise = (!sk_ && sk);
        sk_ = sk;

        if (!skRise) {
            return doPin_;
        }

        switch (state_) {
            case State::WaitStartBit:
                if (di) {
                    // Start bit '1' detected! Collect 2 opcode bits + 8 address bits = 10 bits.
                    // Note: Slave sends 4-bit header:
                    //   $60 = 0110 -> 0 (ignored), 1 (start), 10 (READ)
                    //   $50 = 0101 -> 0 (ignored), 1 (start), 01 (WRITE)
                    //   $40 = 0100 -> 0 (ignored), 1 (start), 00 (EWEN/EWDS/ERAL)
                    state_ = State::OpcodeAndAddr;
                    shiftIn_ = 0;
                    bitCount_ = 0;
                }
                break;

            case State::OpcodeAndAddr:
                shiftIn_ = (shiftIn_ << 1) | (di ? 1u : 0u);
                ++bitCount_;
                if (bitCount_ == 10) {
                    uint8_t opcode = uint8_t((shiftIn_ >> 8) & 0x03);
                    addr_ = uint8_t(shiftIn_ & 0xFF);
                    if (opcode == 0x02) { // READ (10)
                        shiftOut_ = words_[addr_];
                        bitCount_ = 0;
                        state_ = State::ReadData;
                        // Output dummy 0 bit or MSB? Check Slave $B7B7:
                        // Slave pulses SK high, shifts D left, reads PORTA.2, pulses SK low, 16 times!
                        // That means on the FIRST SK rising edge of the 16-bit read loop,
                        // DO must already present bit 15 (MSB)!
                        doPin_ = (shiftOut_ & 0x8000) != 0;
                    } else if (opcode == 0x01) { // WRITE (01)
                        shiftIn_ = 0;
                        bitCount_ = 0;
                        state_ = State::WriteData;
                    } else if (opcode == 0x00) { // EWEN / EWDS / ERAL (00)
                        uint8_t sub = uint8_t((addr_ >> 6) & 0x03);
                        if (sub == 0x03) ewen_ = true;
                        else if (sub == 0x00) ewen_ = false;
                        state_ = State::Done;
                    } else { // ERASE (11)
                        if (ewen_) words_[addr_] = 0xFFFF;
                        state_ = State::Done;
                    }
                }
                break;

            case State::ReadData:
                // Bit `bitCount_` (0..15) was just sampled by Slave on this SK rising edge!
                // Wait: in Slave $B7B7:
                //   BSET $03 #$40  (SK goes HIGH -> updatePins runs BEFORE Slave tests PORTA.2!)
                //   ASLD
                //   BRCLR $00 #$04 -> tests PORTA.2!
                //   BCLR $03 #$40  (SK goes LOW)
                // So on THIS SK rising edge, doPin_ MUST become bit (15 - bitCount_)!
                doPin_ = ((shiftOut_ >> (15 - bitCount_)) & 1u) != 0;
                ++bitCount_;
                if (bitCount_ >= 16) {
                    state_ = State::Done;
                }
                break;

            case State::WriteData:
                shiftIn_ = (shiftIn_ << 1) | (di ? 1u : 0u);
                ++bitCount_;
                if (bitCount_ == 16) {
                    if (ewen_) {
                        words_[addr_] = uint16_t(shiftIn_ & 0xFFFF);
                    }
                    state_ = State::Done;
                }
                break;

            case State::Done:
            case State::Idle:
                doPin_ = true;
                break;
        }
        return doPin_;
    }

    bool isSelected() const { return cs_; }
    bool dataOut() const { return doPin_; }

    std::array<uint16_t, 256>& words() { return words_; }
    const std::array<uint16_t, 256>& words() const { return words_; }

    // Byte serialization (big-endian, 512 bytes)
    void copyToBytes(uint8_t* dst) const {
        for (int i = 0; i < 256; ++i) {
            dst[i * 2]     = uint8_t(words_[i] >> 8);
            dst[i * 2 + 1] = uint8_t(words_[i] & 0xFF);
        }
    }

    void loadFromBytes(const uint8_t* src) {
        for (int i = 0; i < 256; ++i) {
            words_[i] = uint16_t((uint16_t(src[i * 2]) << 8) | src[i * 2 + 1]);
        }
    }

private:
    enum class State : uint8_t {
        Idle,
        WaitStartBit,
        OpcodeAndAddr,
        ReadData,
        WriteData,
        Done
    };

    std::array<uint16_t, 256> words_{};
    bool cs_ = false;
    bool sk_ = false;
    bool doPin_ = true;
    bool ewen_ = false;
    State state_ = State::Idle;
    uint32_t shiftIn_ = 0;
    uint16_t shiftOut_ = 0;
    uint8_t bitCount_ = 0;
    uint8_t addr_ = 0;
};

} // namespace pulse
