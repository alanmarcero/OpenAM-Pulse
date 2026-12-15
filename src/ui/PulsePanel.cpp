#include "PulsePanel.h"

#include <algorithm>
#include <cmath>

namespace pulseui {

namespace {

// Palette — Authentic 1995 Waldorf Pulse Industrial Charcoal + Signal Vermilion + Studio Slate
namespace pal {
    constexpr uint32_t kBgOuter       = 0xFF0E1014;
    constexpr uint32_t kChassisTop    = 0xFF23262E;
    constexpr uint32_t kChassisMid    = 0xFF1A1D23;
    constexpr uint32_t kChassisBot    = 0xFF14161B;
    constexpr uint32_t kHeaderTop     = 0xFF15181E;
    constexpr uint32_t kHeaderBot     = 0xFF0F1116;
    constexpr uint32_t kRecessDark    = 0xFF0C0E12;
    constexpr uint32_t kRecessMid     = 0xFF13161C;
    constexpr uint32_t kRackEar       = 0xFF16191F;
    constexpr uint32_t kCrimson       = 0xFFE6352B;
    constexpr uint32_t kCrimsonGlow   = 0xFFFF4D3D;
    constexpr uint32_t kCrimsonDeep   = 0xFF7A1915;
    constexpr uint32_t kAmber         = 0xFFFF9838;
    constexpr uint32_t kEmerald       = 0xFF39E87B;
    constexpr uint32_t kCyan          = 0xFF4CC9FF;
    constexpr uint32_t kSilkBright    = 0xFFF0F3F8;
    constexpr uint32_t kSilkMid       = 0xFFA2AAB8;
    constexpr uint32_t kSilkDim       = 0xFF636B78;
    constexpr uint32_t kHairline      = 0xFF2D323C;
    constexpr uint32_t kHairlineLit   = 0xFF434A58;
}

enum class ValFmt : uint8_t {
    Unipolar127,  // 0..127
    Bipolar64,    // -64..+63
    Semi48,       // -48..+48
    Osc1Shape,    // PLS / SAW / TRI
    Osc2Shape,    // PLS / SAW / TRI / CRS
    Osc3Shape,    // PLS / SAW / TRI / OFF
    OnOff,        // OFF / ON
    Lfo1Wave,     // SIN / TRI / SAW / PLS / S&H
    EnvTrig,      // SGL / SGR / MLT / MLR
    GlideMode,    // OFF / ON / FGR
    ModUnit,      // 1..4
    ModSrc,       // Source name
    ModDest,      // Dest name
    ArpMode,      // UP / DWN / ALT / RND
    ArpActive,    // OFF / ON / HLD
    ArpRange,     // 1..10 OCT
    ArpTempo      // BPM
};

struct MatrixCellMeta {
    const char* p1Label;
    const char* p2Label;
    uint8_t p1Ram;
    uint8_t p2Ram;
    uint8_t p1Cc;
    uint8_t p2Cc;
    ValFmt p1Fmt;
    ValFmt p2Fmt;
};

static constexpr MatrixCellMeta kMatrix[6][6] = {
    // Row 0: OSCILLATORS
    {
        { "OSC 1 SEMI",  "OSC 1 FINE",  0x00, 0x01, 32, 33, ValFmt::Semi48,      ValFmt::Bipolar64 },
        { "OSC 1 SHAPE", "OSC 1 PW",    0x02, 0x03, 34, 35, ValFmt::Osc1Shape,   ValFmt::Unipolar127 },
        { "OSC 2 SEMI",  "OSC 2 FINE",  0x04, 0x05, 36, 37, ValFmt::Semi48,      ValFmt::Bipolar64 },
        { "OSC 2 SHAPE", "OSC 2 PW",    0x06, 0x07, 38, 39, ValFmt::Osc2Shape,   ValFmt::Unipolar127 },
        { "OSC 3 SEMI",  "OSC 3 FINE",  0x0A, 0x0B, 42, 43, ValFmt::Semi48,      ValFmt::Bipolar64 },
        { "OSC 3 SHAPE", "OSC 3 SHAPE", 0x0C, 0x0C, 44, 44, ValFmt::Osc3Shape,   ValFmt::Osc3Shape }
    },
    // Row 1: LFO / SYNC / MIXER
    {
        { "LFO 1 SPD",   "LFO 1 WAVE",  0x11, 0x12, 24, 25, ValFmt::Unipolar127, ValFmt::Lfo1Wave },
        { "LFO 2 SPD",   "LFO 2 DELAY", 0x13, 0x14, 26, 27, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "OSC 2 SYNC",  "OSC 2 KEY",   0x08, 0x09, 41, 40, ValFmt::OnOff,       ValFmt::OnOff },
        { "OSC 1 LVL",   "OSC 1 LVL",   0x0D, 0x0D, 45, 45, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "OSC 2 LVL",   "EXT IN LVL",  0x0E, 0x0E, 46, 49, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "OSC 3 LVL",   "NOISE LVL",   0x0F, 0x10, 47, 48, ValFmt::Unipolar127, ValFmt::Unipolar127 }
    },
    // Row 2: ENVELOPES (ENV 1 / ENV 2)
    {
        { "E1 ATTACK",   "E2 ATTACK",   0x15, 0x1B, 14, 18, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "E1 DECAY",    "E2 DECAY",    0x16, 0x1C, 15, 19, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "E1 SUSTAIN",  "E2 SUSTAIN",  0x17, 0x1D, 16, 20, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "E1 RELEASE",  "E2 RELEASE",  0x18, 0x1E, 17, 21, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "E1 KEYTRK",   "E2 KEYTRK",   0x19, 0x1F, 28, 30, ValFmt::Bipolar64,   ValFmt::Bipolar64 },
        { "E1 TRIG",     "E2 TRIG",     0x1A, 0x20, 29, 31, ValFmt::EnvTrig,     ValFmt::EnvTrig }
    },
    // Row 3: PITCH / GLIDE / MOD MATRIX
    {
        { "PITCH MOD",   "PITCH SRC",   0x21, 0x22, 61, 60, ValFmt::Bipolar64,   ValFmt::ModSrc },
        { "GLIDE RATE",  "GLIDE MODE",  0x24, 0x25,  5, 62, ValFmt::Unipolar127, ValFmt::GlideMode },
        { "MOD UNIT",    "MOD UNIT",    0x4E, 0x4E,  0,  0, ValFmt::ModUnit,     ValFmt::ModUnit },
        { "MOD SRC",     "MOD SRC",     0x27, 0x27,108,108, ValFmt::ModSrc,      ValFmt::ModSrc },
        { "MOD AMT",     "MOD AMT",     0x29, 0x29,109,109, ValFmt::Bipolar64,   ValFmt::Bipolar64 },
        { "MOD DEST",    "MOD DEST",    0x2A, 0x2A,110,110, ValFmt::ModDest,     ValFmt::ModDest }
    },
    // Row 4: ARPEGGIATOR / SYSTEM
    {
        { "ARP ACTIVE",  "ARP RANGE",   0x3B, 0x3C,102,103, ValFmt::ArpActive,   ValFmt::ArpRange },
        { "ARP TEMPO",   "ARP CLOCK",   0x3E, 0x3D,105,104, ValFmt::ArpTempo,    ValFmt::Unipolar127 },
        { "ARP MODE",    "ARP MODE",    0x3F, 0x3F,106,106, ValFmt::ArpMode,     ValFmt::ArpMode },
        { "BEND RANGE",  "BEND RANGE",  0x26, 0x26, 63, 63, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "MIDI CH",     "MIDI CTRL",   0xFF, 0xFF,  0,  0, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "MSTR TUNE",   "CV / CAL",    0xFF, 0xFF,  0,  0, ValFmt::Unipolar127, ValFmt::Unipolar127 }
    },
    // Row 5: FILTER / AMPLIFIER / PAN
    {
        { "CUTOFF",      "KEYTRACK",    0x40, 0x41, 50, 51, ValFmt::Unipolar127, ValFmt::Bipolar64 },
        { "ENV 1 AMT",   "CUT VELO",    0x42, 0x43, 52, 53, ValFmt::Bipolar64,   ValFmt::Bipolar64 },
        { "CUT MOD",     "MOD SRC",     0x44, 0x45, 55, 54, ValFmt::Bipolar64,   ValFmt::ModSrc },
        { "RESONANCE",   "RESONANCE",   0x47, 0x47, 56, 56, ValFmt::Unipolar127, ValFmt::Unipolar127 },
        { "VOLUME",      "AMP VELO",    0x48, 0x49, 57, 58, ValFmt::Unipolar127, ValFmt::Bipolar64 },
        { "PANNING",     "PANNING",     0x4A, 0x4A, 10, 10, ValFmt::Bipolar64,   ValFmt::Bipolar64 }
    }
};

static constexpr const char* kRowGroupNames[6] = {
    "OSCILLATORS",
    "LFO / MIXER",
    "ENVELOPES",
    "MOD MATRIX",
    "ARP / SYSTEM",
    "FILTER / AMP"
};

bool isBlackKey(int note) {
    int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

bool isBipolarFmt(ValFmt f) {
    return f == ValFmt::Bipolar64 || f == ValFmt::Semi48;
}

void drawScrew(juce::Graphics& g, juce::Point<float> c, float r, float angle) {
    // Deep recessed hole
    g.setColour(juce::Colour(0xFF08090C));
    g.fillEllipse(c.x - r - 1.5f, c.y - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f);
    // Metallic head gradient
    juce::ColourGradient grad(juce::Colour(0xFF565D6A), c.x - r * 0.6f, c.y - r * 0.6f,
                              juce::Colour(0xFF20242B), c.x + r * 0.7f, c.y + r * 0.7f, false);
    g.setGradientFill(grad);
    g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    g.setColour(juce::Colour(0x60FFFFFF));
    g.drawEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f, 0.7f);
    // Cross / slotted drive
    float dx = std::cos(angle) * (r * 0.62f);
    float dy = std::sin(angle) * (r * 0.62f);
    g.setColour(juce::Colour(0xFF101216));
    g.drawLine(c.x - dx, c.y - dy, c.x + dx, c.y + dy, 1.8f);
    g.drawLine(c.x + dy * 0.7f, c.y - dx * 0.7f, c.x - dy * 0.7f, c.y + dx * 0.7f, 1.5f);
}

} // namespace

PulsePanel::PulsePanel(OpenAmPulseProcessor& proc) : proc_(proc) {
    refreshSnapshot();
    startTimerHz(30);
}

PulsePanel::~PulsePanel() {
    stopTimer();
}

void PulsePanel::refreshSnapshot() {
    snap_ = proc_.getUiSnapshot();
    repaint();
}

void PulsePanel::timerCallback() {
    refreshSnapshot();
}

juce::Point<float> PulsePanel::toLogical(juce::Point<float> p) const {
    float sx = float(kLogicalW) / std::max(1.0f, float(getWidth()));
    float sy = float(kLogicalH) / std::max(1.0f, float(getHeight()));
    return { p.x * sx, p.y * sy };
}

// --- Logical Layout Coordinates (1380 x 800) ---
// Left Rack Ear: 0..34 | Main Panel: 34..1346 | Right Rack Ear: 1346..1380
// Top Utility Header: y = 0..52
// Main Rack Control Faceplate: y = 52..608
//   Left Column (Brand + 7-Seg Display + 4 Buttons + Studio Analyzer): x = 52..346
//   Right Column (Matrix Bay + 6 Knobs Strip): x = 368..1328
// Performance Deck (Pitch/Mod + 49-key Keybed): y = 622..782

juce::Rectangle<float> PulsePanel::getFwPillRect(bool isPlus) const {
    return isPlus ? juce::Rectangle<float>(342.0f, 11.0f, 88.0f, 30.0f)
                  : juce::Rectangle<float>(252.0f, 11.0f, 88.0f, 30.0f);
}

juce::Rectangle<float> PulsePanel::getTopBtnRect(int idx) const {
    // 0=LOAD ROM, 1=LOAD .SYX, 2=SAVE .SYX, 3=RANDOM (Prn), 4=REBOOT
    const float widths[5] = { 90.0f, 88.0f, 88.0f, 108.0f, 74.0f };
    float x = 446.0f;
    for (int i = 0; i < idx; ++i) x += widths[i] + 8.0f;
    return { x, 11.0f, widths[idx], 30.0f };
}

juce::Rectangle<float> PulsePanel::getMasterKnobRect() const {
    return { 1316.0f, 7.0f, 38.0f, 38.0f };
}

juce::Rectangle<float> PulsePanel::getDisplayWindowRect() const {
    return { 54.0f, 128.0f, 224.0f, 104.0f };
}

juce::Rectangle<float> PulsePanel::getPatchBannerRect() const {
    return { 54.0f, 236.0f, 290.0f, 24.0f };
}

juce::Rectangle<float> PulsePanel::getHwButtonRect(int idx) const {
    // 4 buttons in a crisp 2x2 pad grid
    int col = idx % 2;
    int row = idx / 2;
    return { 54.0f + col * 149.0f, 272.0f + row * 58.0f, 141.0f, 48.0f };
}

juce::Rectangle<float> PulsePanel::getAnalyzerRect() const {
    return { 54.0f, 398.0f, 290.0f, 198.0f };
}

juce::Rectangle<float> PulsePanel::getMatrixBayRect() const {
    return { 366.0f, 72.0f, 962.0f, 370.0f };
}

juce::Rectangle<float> PulsePanel::getMatrixCellRect(int row, int col) const {
    auto bay = getMatrixBayRect();
    float x0 = bay.getX() + 124.0f;
    float y0 = bay.getY() + 28.0f;
    float gapX = 7.0f;
    float gapY = 6.0f;
    float cellW = (bay.getRight() - 14.0f - x0 - gapX * 5.0f) / 6.0f;
    float cellH = (bay.getBottom() - 12.0f - y0 - gapY * 5.0f) / 6.0f;
    return { x0 + col * (cellW + gapX), y0 + row * (cellH + gapY), cellW, cellH };
}

juce::Rectangle<float> PulsePanel::getPotRect(int col) const {
    auto cell = getMatrixCellRect(5, col);
    return { cell.getX() - 2.0f, 454.0f, cell.getWidth() + 4.0f, 144.0f };
}

juce::Rectangle<float> PulsePanel::getPitchWheelRect() const {
    return { 54.0f, 626.0f, 58.0f, 152.0f };
}

juce::Rectangle<float> PulsePanel::getModWheelRect() const {
    return { 122.0f, 626.0f, 58.0f, 152.0f };
}

juce::Rectangle<float> PulsePanel::getKeyboardRect() const {
    return { 198.0f, 626.0f, 1130.0f, 152.0f };
}

int PulsePanel::getLiveParamVal(int row, int col, bool page2) const {
    const auto& m = kMatrix[row][col];
    uint8_t off = page2 ? m.p2Ram : m.p1Ram;
    if (off < snap_.hw.patchRam.size()) {
        return int(snap_.hw.patchRam[off]);
    }
    return int(snap_.pots[size_t(col)] >> 1);
}

juce::String PulsePanel::formatParamValue(int row, int col, bool page2, int v) const {
    const auto& m = kMatrix[row][col];
    ValFmt fmt = page2 ? m.p2Fmt : m.p1Fmt;
    switch (fmt) {
        case ValFmt::Unipolar127: return juce::String(v);
        case ValFmt::Bipolar64: {
            int s = v - 64;
            return s > 0 ? ("+" + juce::String(s)) : juce::String(s);
        }
        case ValFmt::Semi48: {
            int s = v - 64;
            return (s > 0 ? "+" : "") + juce::String(s) + " st";
        }
        case ValFmt::Osc1Shape: {
            static constexpr const char* kS[4] = { "PLS", "SAW", "TRI", "TR2" };
            return kS[v & 3];
        }
        case ValFmt::Osc2Shape: {
            static constexpr const char* kS[4] = { "PLS", "SAW", "TRI", "CRS" };
            return kS[v & 3];
        }
        case ValFmt::Osc3Shape: {
            static constexpr const char* kS[4] = { "PLS", "SAW", "TRI", "OFF" };
            return kS[v & 3];
        }
        case ValFmt::OnOff: return v != 0 ? "ON" : "OFF";
        case ValFmt::Lfo1Wave: {
            static constexpr const char* kW[5] = { "SIN", "TRI", "SAW", "PLS", "S&H" };
            return kW[std::clamp(v, 0, 4)];
        }
        case ValFmt::EnvTrig: {
            static constexpr const char* kT[4] = { "SGL", "SGR", "MLT", "MLR" };
            return kT[v & 3];
        }
        case ValFmt::GlideMode: {
            static constexpr const char* kG[3] = { "OFF", "ON", "FGR" };
            return kG[std::clamp(v, 0, 2)];
        }
        case ValFmt::ModUnit: return "M" + juce::String((v & 3) + 1);
        case ValFmt::ModSrc:  return "SRC " + juce::String(v & 15);
        case ValFmt::ModDest: return "DST " + juce::String(v & 15);
        case ValFmt::ArpActive: {
            static constexpr const char* kA[3] = { "OFF", "ON", "HOLD" };
            return kA[std::clamp(v, 0, 2)];
        }
        case ValFmt::ArpMode: {
            static constexpr const char* kM[4] = { "UP", "DOWN", "ALT", "RND" };
            return kM[v & 3];
        }
        case ValFmt::ArpRange: return juce::String(std::clamp(v + 1, 1, 10)) + " OCT";
        case ValFmt::ArpTempo: return juce::String(48 + v * 2) + " BPM";
    }
    return juce::String(v);
}

// --- High-Craft Renderers ---

void PulsePanel::drawBrushedChassis(juce::Graphics& g) const {
    // Deep studio obsidian background
    g.fillAll(juce::Colour(pal::kBgOuter));

    // Main anodized aluminum faceplate (between rack ears)
    juce::Rectangle<float> plate(34.0f, 52.0f, float(kLogicalW) - 68.0f, 560.0f);
    juce::ColourGradient plateGrad(juce::Colour(pal::kChassisTop), 0.0f, plate.getY(),
                                   juce::Colour(pal::kChassisBot), 0.0f, plate.getBottom(), false);
    plateGrad.addColour(0.35, juce::Colour(pal::kChassisMid));
    g.setGradientFill(plateGrad);
    g.fillRect(plate);

    // Subtle overhead studio spotlight vignette across faceplate
    juce::ColourGradient spot(juce::Colour(0x16FFFFFF), float(kLogicalW) * 0.45f, 70.0f,
                              juce::Colour(0x00000000), float(kLogicalW) * 0.45f, 540.0f, true);
    g.setGradientFill(spot);
    g.fillRect(plate);

    // Fine horizontal brushed-anodized grain lines (subtle tactile texture!)
    for (int y = int(plate.getY()) + 2; y < int(plate.getBottom()); y += 3) {
        uint8_t a = ((y * 17) % 5 == 0) ? 7 : 3;
        g.setColour(juce::Colour::fromRGBA(255, 255, 255, a));
        g.drawHorizontalLine(y, plate.getX(), plate.getRight());
    }

    // Iconic Waldorf Signal-Vermilion horizontal racing pin-stripe separating rack from keybed
    g.setColour(juce::Colour(pal::kCrimson));
    g.fillRect(plate.getX(), 610.0f, plate.getWidth(), 2.5f);
    g.setColour(juce::Colour(0x45FF4D3D));
    g.fillRect(plate.getX(), 608.0f, plate.getWidth(), 6.0f);

    // Top beveled edge highlight of chassis
    g.setColour(juce::Colour(0x28FFFFFF));
    g.drawHorizontalLine(53, plate.getX(), plate.getRight());

    // Lower performance deck housing
    juce::Rectangle<float> deck(34.0f, 613.0f, float(kLogicalW) - 68.0f, float(kLogicalH) - 613.0f);
    juce::ColourGradient deckGrad(juce::Colour(0xFF14171D), 0.0f, deck.getY(),
                                  juce::Colour(0xFF0D0F13), 0.0f, deck.getBottom(), false);
    g.setGradientFill(deckGrad);
    g.fillRect(deck);
}

void PulsePanel::drawRackEars(juce::Graphics& g) const {
    auto drawEar = [&](float x, bool isLeft) {
        juce::Rectangle<float> ear(x, 52.0f, 34.0f, float(kLogicalH) - 52.0f);
        juce::ColourGradient grad(juce::Colour(0xFF1C1F26), x, 52.0f,
                                  juce::Colour(0xFF121419), x + 34.0f, 52.0f, false);
        g.setGradientFill(grad);
        g.fillRect(ear);

        // Beveled seam between rack ear and faceplate
        float seamX = isLeft ? ear.getRight() : ear.getX();
        g.setColour(juce::Colour(0xFF090A0D));
        g.drawVerticalLine(int(seamX), 52.0f, float(kLogicalH));
        g.setColour(juce::Colour(0x22FFFFFF));
        g.drawVerticalLine(int(seamX + (isLeft ? 1.0f : -1.0f)), 52.0f, float(kLogicalH));

        // 2U EIA rack mounting slots (top & bottom) + recessed hex bolts
        float slotYs[4] = { 96.0f, 168.0f, 494.0f, 566.0f };
        for (int i = 0; i < 4; ++i) {
            juce::Rectangle<float> slot(x + 8.0f, slotYs[i] - 7.0f, 18.0f, 14.0f);
            g.setColour(juce::Colour(0xFF08090C));
            g.fillRoundedRectangle(slot, 7.0f);
            g.setColour(juce::Colour(0x28FFFFFF));
            g.drawRoundedRectangle(slot, 7.0f, 1.0f);
        }
        drawScrew(g, { x + 17.0f, 256.0f }, 5.5f, isLeft ? 0.45f : 1.1f);
        drawScrew(g, { x + 17.0f, 404.0f }, 5.5f, isLeft ? 1.25f : 0.3f);
        drawScrew(g, { x + 17.0f, 704.0f }, 5.5f, isLeft ? 0.7f : 0.95f);
    };
    drawEar(0.0f, true);
    drawEar(float(kLogicalW) - 34.0f, false);
}

void PulsePanel::drawTopHeaderBar(juce::Graphics& g) const {
    juce::Rectangle<float> bar(0.0f, 0.0f, float(kLogicalW), 52.0f);
    juce::ColourGradient barGrad(juce::Colour(pal::kHeaderTop), 0.0f, 0.0f,
                                 juce::Colour(pal::kHeaderBot), 0.0f, 52.0f, false);
    g.setGradientFill(barGrad);
    g.fillRect(bar);
    g.setColour(juce::Colour(0xFF060709));
    g.drawHorizontalLine(51, 0.0f, float(kLogicalW));

    // Geometric Pulse-Wave Logo Emblem
    juce::Rectangle<float> emblem(14.0f, 11.0f, 30.0f, 30.0f);
    juce::ColourGradient embGrad(juce::Colour(pal::kCrimsonGlow), emblem.getX(), emblem.getY(),
                                 juce::Colour(0xFF9C1814), emblem.getRight(), emblem.getBottom(), false);
    g.setGradientFill(embGrad);
    g.fillRoundedRectangle(emblem, 6.0f);
    g.setColour(juce::Colour(0x40FFFFFF));
    g.drawRoundedRectangle(emblem, 6.0f, 1.0f);
    juce::Path pulseWave;
    pulseWave.startNewSubPath(19.0f, 29.0f);
    pulseWave.lineTo(24.0f, 29.0f);
    pulseWave.lineTo(24.0f, 19.0f);
    pulseWave.lineTo(31.0f, 19.0f);
    pulseWave.lineTo(31.0f, 32.0f);
    pulseWave.lineTo(35.0f, 32.0f);
    pulseWave.lineTo(35.0f, 25.0f);
    pulseWave.lineTo(39.0f, 25.0f);
    g.setColour(juce::Colours::white);
    g.strokePath(pulseWave, juce::PathStrokeType(2.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

    // Brand Title + Subtitle
    g.setColour(juce::Colour(pal::kSilkBright));
    g.setFont(juce::FontOptions(15.5f, juce::Font::bold));
    g.drawText("OPENAM-PULSE", 52, 8, 175, 20, juce::Justification::centredLeft);
    g.setColour(juce::Colour(pal::kSilkDim));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText("HARDWARE-LEVEL EMULATOR", 52, 28, 185, 14, juce::Justification::centredLeft);

    // Segmented Firmware Switcher Pill (PULSE v2.01 | PULSE+ v2.01)
    auto rStd  = getFwPillRect(false);
    auto rPlus = getFwPillRect(true);
    juce::Rectangle<float> pillBg(rStd.getX() - 2.0f, rStd.getY() - 2.0f,
                                  rPlus.getRight() - rStd.getX() + 4.0f, rStd.getHeight() + 4.0f);
    g.setColour(juce::Colour(0xFF0A0B0F));
    g.fillRoundedRectangle(pillBg, 7.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(pillBg, 7.0f, 1.0f);

    auto drawFwSeg = [&](juce::Rectangle<float> r, const char* txt, bool active, bool available, bool hov) {
        if (active) {
            juce::ColourGradient ag(juce::Colour(pal::kCrimson), r.getX(), r.getY(),
                                    juce::Colour(0xFFB51F19), r.getX(), r.getBottom(), false);
            g.setGradientFill(ag);
            g.fillRoundedRectangle(r, 5.0f);
        } else if (hov && available) {
            g.setColour(juce::Colour(0xFF232731));
            g.fillRoundedRectangle(r, 5.0f);
        }
        g.setColour(active ? juce::Colours::white : (available ? juce::Colour(pal::kSilkMid) : juce::Colour(0xFF454B56)));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(txt, r, juce::Justification::centred);
    };
    drawFwSeg(rStd,  "PULSE 2.01",  !snap_.usingPulsePlus, snap_.hasPulseRom,     hoverFwPill_ == 0);
    drawFwSeg(rPlus, "PULSE+ 2.01",  snap_.usingPulsePlus, snap_.hasPulsePlusRom, hoverFwPill_ == 1);

    // Utility Action Buttons
    const char* btnLabels[5] = { "LOAD ROM", "LOAD .SYX", "SAVE .SYX", "RANDOM (Prn)", "REBOOT" };
    for (int i = 0; i < 5; ++i) {
        auto r = getTopBtnRect(i);
        bool isRnd = (i == 3);
        bool hov = (hoverTopBtn_ == i);
        if (isRnd) {
            juce::ColourGradient rg(juce::Colour(hov ? 0xFF7B2320 : 0xFF5A1A18), r.getX(), r.getY(),
                                    juce::Colour(0xFF3A1010), r.getX(), r.getBottom(), false);
            g.setGradientFill(rg);
        } else {
            juce::ColourGradient bg(juce::Colour(hov ? 0xFF2C313D : 0xFF20242D), r.getX(), r.getY(),
                                    juce::Colour(0xFF161920), r.getX(), r.getBottom(), false);
            g.setGradientFill(bg);
        }
        g.fillRoundedRectangle(r, 5.5f);
        g.setColour(isRnd ? juce::Colour(pal::kCrimson) : juce::Colour(hov ? pal::kHairlineLit : pal::kHairline));
        g.drawRoundedRectangle(r, 5.5f, 1.0f);
        g.setColour(isRnd ? juce::Colour(0xFFFFD8D4) : juce::Colour(pal::kSilkBright));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(btnLabels[i], r, juce::Justification::centred);
    }

    // Live Hardware Status Pill
    juce::Rectangle<float> statPill(936.0f, 12.0f, 204.0f, 28.0f);
    g.setColour(juce::Colour(0xFF0A0C10));
    g.fillRoundedRectangle(statPill, 14.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(statPill, 14.0f, 1.0f);
    drawJewelLed(g, { statPill.getX() + 14.0f, statPill.getCentreY() }, 4.2f,
                 snap_.hw.bootComplete, juce::Colour(pal::kEmerald), juce::Colour(0xFF2A1818));
    g.setColour(snap_.hw.bootComplete ? juce::Colour(0xFFC8F5D8) : juce::Colour(pal::kAmber));
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText(snap_.romStatus, statPill.withTrimmedLeft(24.0f), juce::Justification::centredLeft);

    // Stereo Output LED Meters + Master Knob
    drawStereoMeters(g, { 1154.0f, 13.0f, 114.0f, 26.0f });

    g.setColour(juce::Colour(pal::kSilkDim));
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.drawText("OUT", 1272, 16, 40, 20, juce::Justification::centredRight);

    auto mr = getMasterKnobRect();
    float cx = mr.getCentreX(), cy = mr.getCentreY(), rad = 14.5f;
    float norm = std::clamp(snap_.masterGain / 1.5f, 0.0f, 1.0f);
    float a = -2.356f + norm * 4.712f;
    juce::Path arcBg, arcVal;
    arcBg.addCentredArc(cx, cy, rad + 3.5f, rad + 3.5f, 0.0f, -2.356f, 2.356f, true);
    g.setColour(juce::Colour(0xFF2B303A));
    g.strokePath(arcBg, juce::PathStrokeType(2.2f));
    arcVal.addCentredArc(cx, cy, rad + 3.5f, rad + 3.5f, 0.0f, -2.356f, a, true);
    g.setColour(juce::Colour(pal::kCrimsonGlow));
    g.strokePath(arcVal, juce::PathStrokeType(2.4f));

    juce::ColourGradient kg(juce::Colour(0xFF3A404D), cx - 7.0f, cy - 7.0f,
                            juce::Colour(0xFF15181E), cx + 8.0f, cy + 8.0f, false);
    g.setGradientFill(kg);
    g.fillEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    g.setColour(juce::Colour(0xFF565E6E));
    g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 1.0f);
    g.setColour(juce::Colours::white);
    g.drawLine(cx + std::sin(a) * 4.0f, cy - std::cos(a) * 4.0f,
               cx + std::sin(a) * (rad - 2.5f), cy - std::cos(a) * (rad - 2.5f), 2.0f);
}

void PulsePanel::drawStereoMeters(juce::Graphics& g, juce::Rectangle<float> r) const {
    g.setColour(juce::Colour(0xFF0A0B0F));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 4.0f, 1.0f);

    float levels[2] = { std::clamp(snap_.peakL * snap_.masterGain * 1.35f, 0.0f, 1.0f),
                        std::clamp(snap_.peakR * snap_.masterGain * 1.35f, 0.0f, 1.0f) };
    const char* chLbl[2] = { "L", "R" };
    constexpr int kSegs = 12;
    float barX = r.getX() + 18.0f;
    float barW = r.getWidth() - 24.0f;
    float segW = (barW - float(kSegs - 1) * 2.0f) / float(kSegs);

    for (int ch = 0; ch < 2; ++ch) {
        float y = r.getY() + 4.5f + ch * 10.5f;
        g.setColour(juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText(chLbl[ch], int(r.getX() + 4), int(y - 1), 12, 9, juce::Justification::centred);
        for (int s = 0; s < kSegs; ++s) {
            float thresh = float(s + 1) / float(kSegs);
            bool lit = levels[ch] >= (thresh - 0.04f);
            juce::Colour col = (s >= 10) ? juce::Colour(pal::kCrimsonGlow)
                             : (s >= 8)  ? juce::Colour(pal::kAmber)
                                         : juce::Colour(pal::kEmerald);
            g.setColour(lit ? col : col.withAlpha(0.13f));
            g.fillRoundedRectangle(barX + s * (segW + 2.0f), y, segW, 6.5f, 1.2f);
        }
    }
}

void PulsePanel::drawBrandHeader(juce::Graphics& g) const {
    // Classic Waldorf silkscreen badge on upper-left of rack faceplate
    g.setColour(juce::Colour(pal::kCrimson));
    g.fillRect(54.0f, 70.0f, 4.0f, 44.0f);

    g.setColour(juce::Colour(pal::kSilkDim));
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText("W A L D O R F", 68, 68, 220, 14, juce::Justification::centredLeft);

    g.setColour(juce::Colour(pal::kSilkBright));
    g.setFont(juce::FontOptions(29.0f, juce::Font::bold));
    g.drawText(snap_.usingPulsePlus ? "PULSE+" : "PULSE", 66, 80, 185, 30, juce::Justification::centredLeft);

    g.setColour(juce::Colour(pal::kCrimsonGlow));
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.drawText("ANALOG MONOPHONIC SYNTHESIZER", 68, 108, 270, 12, juce::Justification::centredLeft);
}

void PulsePanel::drawMitered7SegDigit(juce::Graphics& g, juce::Rectangle<float> r, uint8_t seg) const {
    // Authentic slanted (6 deg) beveled hexagonal LED bars matching LTS547AP common-cathode display!
    auto b = r.reduced(r.getWidth() * 0.13f, r.getHeight() * 0.11f);
    float w = b.getWidth();
    float h = b.getHeight();
    float t = std::max(4.5f, w * 0.155f);
    float halfT = t * 0.5f;
    float gap = 1.6f;
    float x = b.getX();
    float y = b.getY();
    float ym = y + h * 0.5f;

    auto makeHBar = [&](float bx, float by, float len) {
        juce::Path p;
        p.startNewSubPath(bx, by);
        p.lineTo(bx + halfT, by - halfT);
        p.lineTo(bx + len - halfT, by - halfT);
        p.lineTo(bx + len, by);
        p.lineTo(bx + len - halfT, by + halfT);
        p.lineTo(bx + halfT, by + halfT);
        p.closeSubPath();
        return p;
    };
    auto makeVBar = [&](float bx, float by, float len) {
        juce::Path p;
        p.startNewSubPath(bx, by);
        p.lineTo(bx + halfT, by + halfT);
        p.lineTo(bx + halfT, by + len - halfT);
        p.lineTo(bx, by + len);
        p.lineTo(bx - halfT, by + len - halfT);
        p.lineTo(bx - halfT, by + halfT);
        p.closeSubPath();
        return p;
    };

    float hLen = w - t - gap * 2.0f;
    float vLen = h * 0.5f - t * 0.5f - gap * 2.0f;

    juce::Path segs[7] = {
        makeHBar(x + halfT + gap, y + halfT, hLen),                       // a (0)
        makeVBar(x + w - halfT,   y + halfT + gap, vLen),                 // b (1)
        makeVBar(x + w - halfT,   ym + gap, vLen),                        // c (2)
        makeHBar(x + halfT + gap, y + h - halfT, hLen),                   // d (3)
        makeVBar(x + halfT,       ym + gap, vLen),                        // e (4)
        makeVBar(x + halfT,       y + halfT + gap, vLen),                 // f (5)
        makeHBar(x + halfT + gap, ym, hLen)                               // g (6)
    };

    // Authentic 6-degree right italic shear around digit center
    float shear = -0.105f;
    auto xform = juce::AffineTransform::translation(-b.getCentreX(), -b.getCentreY())
                     .sheared(shear, 0.0f)
                     .translated(b.getCentreX(), b.getCentreY());

    for (int i = 0; i < 7; ++i) {
        segs[i].applyTransform(xform);
        bool on = (seg & (1u << i)) != 0;
        if (on) {
            // Outer warm crimson LED phosphor bloom
            g.setColour(juce::Colour(0x28FF2214));
            g.strokePath(segs[i], juce::PathStrokeType(7.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(juce::Colour(0x55FF3320));
            g.strokePath(segs[i], juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            // Saturated crimson LED body + hot bright core
            g.setColour(juce::Colour(0xFFFF3626));
            g.fillPath(segs[i]);
            g.setColour(juce::Colour(0x70FFD0B8));
            g.strokePath(segs[i], juce::PathStrokeType(0.9f));
        } else {
            // Subtle dark ruby ghost segment behind smoked acrylic
            g.setColour(juce::Colour(0xFF281212));
            g.fillPath(segs[i]);
        }
    }

    // Decimal point (bit 7)
    juce::Point<float> dpC(b.getRight() + 3.5f, b.getBottom() - halfT);
    dpC.applyTransform(xform);
    bool dpOn = (seg & 0x80) != 0;
    if (dpOn) {
        g.setColour(juce::Colour(0x50FF2818));
        g.fillEllipse(dpC.x - 6.5f, dpC.y - 6.5f, 13.0f, 13.0f);
        g.setColour(juce::Colour(0xFFFF3D2B));
        g.fillEllipse(dpC.x - 3.2f, dpC.y - 3.2f, 6.4f, 6.4f);
    } else {
        g.setColour(juce::Colour(0xFF281212));
        g.fillEllipse(dpC.x - 2.8f, dpC.y - 2.8f, 5.6f, 5.6f);
    }
}

void PulsePanel::draw7SegDisplayWindow(juce::Graphics& g) const {
    auto dr = getDisplayWindowRect();

    // Recessed brushed metal bezel housing around display + MIDI/GATE LED side pod
    juce::Rectangle<float> bezel(dr.getX() - 4.0f, dr.getY() - 4.0f, 298.0f, dr.getHeight() + 8.0f);
    g.setColour(juce::Colour(0xFF0B0C10));
    g.fillRoundedRectangle(bezel, 9.0f);
    g.setColour(juce::Colour(0x24FFFFFF));
    g.drawRoundedRectangle(bezel, 9.0f, 1.0f);

    // Deep smoked-ruby acrylic display window
    juce::ColourGradient winGrad(juce::Colour(0xFF140708), dr.getX(), dr.getY(),
                                 juce::Colour(0xFF0A0405), dr.getX(), dr.getBottom(), false);
    g.setGradientFill(winGrad);
    g.fillRoundedRectangle(dr, 6.0f);

    // 3 mitered 7-segment digits driven directly from Master SPI display bus!
    float padX = 12.0f;
    float dw = (dr.getWidth() - padX * 2.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        drawMitered7SegDigit(g, { dr.getX() + padX + i * dw, dr.getY() + 6.0f, dw, dr.getHeight() - 12.0f },
                             snap_.hw.segDigits[size_t(i)]);
    }

    // Smoked acrylic curved glass reflection sheen across top third
    juce::ColourGradient sheen(juce::Colour(0x18FFFFFF), dr.getX(), dr.getY(),
                               juce::Colour(0x00FFFFFF), dr.getX(), dr.getY() + dr.getHeight() * 0.42f, false);
    g.setGradientFill(sheen);
    g.fillRoundedRectangle(dr.reduced(1.5f).withHeight(dr.getHeight() * 0.42f), 5.0f);

    g.setColour(hoverDisplay_ ? juce::Colour(pal::kCrimson) : juce::Colour(0xFF421C1C));
    g.drawRoundedRectangle(dr, 6.0f, hoverDisplay_ ? 1.8f : 1.4f);

    // Side LED Indicator Pod (MIDI, GATE, SYNC — cleanly separated inside display bezel!)
    float podX = dr.getRight() + 34.0f;
    drawJewelLed(g, { podX, dr.getY() + 20.0f }, 5.5f, snap_.hw.midiLed,
                 juce::Colour(pal::kCrimsonGlow), juce::Colour(0xFF281414));
    g.setColour(juce::Colour(pal::kSilkMid));
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.drawText("MIDI", int(podX - 24), int(dr.getY() + 28), 48, 12, juce::Justification::centred);

    drawJewelLed(g, { podX, dr.getY() + 55.0f }, 5.5f, snap_.hw.gateActive,
                 juce::Colour(pal::kAmber), juce::Colour(0xFF281F12));
    g.setColour(juce::Colour(pal::kSilkMid));
    g.drawText("GATE", int(podX - 24), int(dr.getY() + 63), 48, 12, juce::Justification::centred);

    drawJewelLed(g, { podX, dr.getY() + 88.0f }, 4.5f, snap_.hw.hardSync,
                 juce::Colour(pal::kCyan), juce::Colour(0xFF132028));
    g.setColour(juce::Colour(pal::kSilkDim));
    g.drawText("SYNC", int(podX - 24), int(dr.getY() + 94), 48, 10, juce::Justification::centred);

    // Clickable Patch Name Banner right under display
    auto pr = getPatchBannerRect();
    g.setColour(hoverDisplay_ ? juce::Colour(0xFF26181A) : juce::Colour(0xFF12141A));
    g.fillRoundedRectangle(pr, 4.5f);
    g.setColour(hoverDisplay_ ? juce::Colour(pal::kCrimson) : juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(pr, 4.5f, 1.0f);

    juce::String patchName = proc_.getProgramName(snap_.hw.program);
    g.setColour(juce::Colour(pal::kSilkBright));
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText(patchName, pr.reduced(8.0f, 0.0f).withTrimmedRight(88.0f), juce::Justification::centredLeft);
    g.setColour(juce::Colour(pal::kSilkDim));
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.drawText("100 PATCHES", pr.reduced(8.0f, 0.0f).withTrimmedRight(14.0f), juce::Justification::centredRight);
    // Crisp vector dropdown chevron (zero Unicode font dependency!)
    juce::Path chev;
    float cx = pr.getRight() - 12.0f;
    float cy = pr.getCentreY() - 1.5f;
    chev.startNewSubPath(cx - 3.5f, cy);
    chev.lineTo(cx + 3.5f, cy);
    chev.lineTo(cx, cy + 4.5f);
    chev.closeSubPath();
    g.setColour(juce::Colour(hoverDisplay_ ? pal::kCrimsonGlow : pal::kSilkMid));
    g.fillPath(chev);
}

void PulsePanel::drawHardwareButtons(juce::Graphics& g) const {
    const char* primary[4]   = { "DOWN",  "UP",      "MODE",    "SHIFT" };
    const char* secondary[4] = { "STORE", "COMPARE", "UTILITY", "PAGE 2" };

    for (int i = 0; i < 4; ++i) {
        auto r = getHwButtonRect(i);
        bool isShiftLit = (i == 3 && snap_.hw.shiftPage2);
        bool pressed = (heldHwBtn_ == i);
        bool hov = (hoverHwBtn_ == i);

        // Recessed button bezel cavity
        g.setColour(juce::Colour(0xFF0A0B0E));
        g.fillRoundedRectangle(r.expanded(2.0f), 7.5f);

        // Tactile sculpted keycap
        auto cap = pressed ? r.translated(0.0f, 1.5f) : r;
        juce::Colour topC = isShiftLit ? juce::Colour(0xFF7D201D)
                          : (hov ? juce::Colour(0xFF333844) : juce::Colour(0xFF282C36));
        juce::Colour botC = isShiftLit ? juce::Colour(0xFF471210)
                          : (pressed ? juce::Colour(0xFF1A1D24) : juce::Colour(0xFF191C22));
        juce::ColourGradient capGrad(topC, cap.getX(), cap.getY(), botC, cap.getX(), cap.getBottom(), false);
        g.setGradientFill(capGrad);
        g.fillRoundedRectangle(cap, 6.0f);

        // Top chamfer sheen
        g.setColour(juce::Colour(pressed ? 0x10FFFFFF : 0x26FFFFFF));
        g.drawHorizontalLine(int(cap.getY() + 1.0f), cap.getX() + 6.0f, cap.getRight() - 6.0f);
        g.setColour(isShiftLit ? juce::Colour(pal::kCrimsonGlow)
                               : juce::Colour(hov ? pal::kHairlineLit : 0xFF3A404D));
        g.drawRoundedRectangle(cap, 6.0f, 1.2f);

        // Embedded LED slit on SHIFT (and subtle red bar on DOWN/UP/MODE)
        juce::Rectangle<float> slit(cap.getX() + 12.0f, cap.getY() + 6.0f, 22.0f, 3.2f);
        if (isShiftLit || pressed) {
            g.setColour(juce::Colour(0x55FF3B28));
            g.fillRoundedRectangle(slit.expanded(2.5f, 2.0f), 3.0f);
            g.setColour(juce::Colour(pal::kCrimsonGlow));
        } else {
            g.setColour(juce::Colour(i == 3 ? 0xFF3D1A1A : 0xFF14171D));
        }
        g.fillRoundedRectangle(slit, 1.6f);

        // Crisp silkscreen legends
        g.setColour(juce::Colour(pal::kSilkBright));
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(primary[i], cap.withTrimmedTop(8.0f).withHeight(20.0f), juce::Justification::centred);

        g.setColour(isShiftLit ? juce::Colour(0xFFFFB0A6) : juce::Colour(0xFFD65B4F));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(secondary[i], cap.withTop(cap.getBottom() - 18.0f), juce::Justification::centred);
    }
}

void PulsePanel::drawStudioAnalyzer(juce::Graphics& g) const {
    auto r = getAnalyzerRect();

    // Recessed OLED/CRT bezel
    g.setColour(juce::Colour(0xFF090B0E));
    g.fillRoundedRectangle(r.expanded(2.0f), 9.0f);
    g.setColour(juce::Colour(0x20FFFFFF));
    g.drawRoundedRectangle(r.expanded(2.0f), 9.0f, 1.0f);

    juce::ColourGradient bg(juce::Colour(0xFF0E1218), r.getX(), r.getY(),
                            juce::Colour(0xFF080A0E), r.getX(), r.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(r, 7.0f);

    // Header strip inside analyzer: Live OSC 1/2/3 waveform pills + Mode badge
    auto hdr = r.withHeight(24.0f).reduced(8.0f, 3.0f);
    uint8_t pb = snap_.hw.slavePortB;
    auto oscWaveName = [&](int idx) -> const char* {
        if (idx == 0) {
            static constexpr const char* k1[4] = { "PLS", "TR2", "SAW", "TRI" };
            return k1[pb & 3];
        }
        if (idx == 1) {
            static constexpr const char* k2[4] = { "PLS", "TRI", "SAW", "CRS" };
            return k2[(pb >> 2) & 3];
        }
        static constexpr const char* k3[4] = { "OFF", "TRI", "PLS", "SAW" };
        return k3[(pb >> 4) & 3];
    };

    float pillW = 64.0f;
    for (int k = 0; k < 3; ++k) {
        juce::Rectangle<float> pr(hdr.getX() + k * (pillW + 5.0f), hdr.getY(), pillW, hdr.getHeight());
        bool active = snap_.hw.dac12[size_t(k)] > 40;
        g.setColour(active ? juce::Colour(0xFF241618) : juce::Colour(0xFF12161E));
        g.fillRoundedRectangle(pr, 3.5f);
        g.setColour(active ? juce::Colour(0xFFA8322B) : juce::Colour(0xFF262C36));
        g.drawRoundedRectangle(pr, 3.5f, 0.9f);
        g.setColour(active ? juce::Colour(pal::kSilkBright) : juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText("O" + juce::String(k + 1) + " " + oscWaveName(k), pr, juce::Justification::centred);
    }
    // Noise pill
    {
        juce::Rectangle<float> nr(hdr.getX() + 3 * (pillW + 5.0f), hdr.getY(), hdr.getRight() - (hdr.getX() + 3 * (pillW + 5.0f)), hdr.getHeight());
        bool nOn = snap_.hw.dac12[3] > 40;
        g.setColour(nOn ? juce::Colour(0xFF1F242E) : juce::Colour(0xFF12161E));
        g.fillRoundedRectangle(nr, 3.5f);
        g.setColour(nOn ? juce::Colour(pal::kAmber) : juce::Colour(0xFF262C36));
        g.drawRoundedRectangle(nr, 3.5f, 0.9f);
        g.setColour(nOn ? juce::Colour(pal::kAmber) : juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText("NOISE", nr, juce::Justification::centred);
    }

    // Scope + 24 dB/oct Moog Ladder Filter Response Area
    auto scopeBox = r.withTrimmedTop(28.0f).withTrimmedBottom(44.0f).reduced(8.0f, 2.0f);
    // Subtle CRT graticule
    g.setColour(juce::Colour(0x14A0B8D8));
    for (int i = 1; i < 4; ++i) {
        float gy = scopeBox.getY() + scopeBox.getHeight() * (float(i) / 4.0f);
        g.drawHorizontalLine(int(gy), scopeBox.getX(), scopeBox.getRight());
    }
    for (int i = 1; i < 6; ++i) {
        float gx = scopeBox.getX() + scopeBox.getWidth() * (float(i) / 6.0f);
        g.drawVerticalLine(int(gx), scopeBox.getY(), scopeBox.getBottom());
    }

    // Background 24 dB/oct Moog Ladder Filter Magnitude Curve (subtle glowing cyan silhouette!)
    {
        juce::Path filtPath, filtFill;
        double fc = std::clamp(snap_.cutoffHz, 20.0, 20000.0);
        double kRes = std::clamp(snap_.resonanceK, 0.0, 4.2);
        const int nPts = 72;
        for (int i = 0; i < nPts; ++i) {
            double normX = double(i) / double(nPts - 1);
            double freq = 20.0 * std::pow(1000.0, normX); // 20 Hz .. 20 kHz log
            double w = freq / fc;
            // Exact 4-pole ladder closed-loop transfer magnitude: |1 / ((1 + jw)^4 + k)|
            // (1 + jw)^4 = (1 - 6w^2 + w^4) + j*(4w - 4w^3)
            double re = 1.0 - 6.0 * w * w + w * w * w * w + kRes * 0.92;
            double im = 4.0 * w - 4.0 * w * w * w;
            double mag = (1.0 + kRes * 0.25) / std::sqrt(re * re + im * im + 1.0e-5);
            double db = std::clamp(20.0 * std::log10(std::max(1.0e-4, mag)), -36.0, 14.0);
            float x = scopeBox.getX() + float(normX) * scopeBox.getWidth();
            float y = scopeBox.getBottom() - float((db + 36.0) / 52.0) * scopeBox.getHeight();
            if (i == 0) {
                filtPath.startNewSubPath(x, y);
                filtFill.startNewSubPath(x, scopeBox.getBottom());
                filtFill.lineTo(x, y);
            } else {
                filtPath.lineTo(x, y);
                filtFill.lineTo(x, y);
            }
        }
        filtFill.lineTo(scopeBox.getRight(), scopeBox.getBottom());
        filtFill.closeSubPath();
        g.setColour(juce::Colour(0x144CC9FF));
        g.fillPath(filtFill);
        g.setColour(juce::Colour(0x664CC9FF));
        g.strokePath(filtPath, juce::PathStrokeType(1.3f));
    }

    // Live Dual-Trace Stereo Oscilloscope (Left = Luminous Vermilion, Right = Soft Amber/White)
    {
        juce::Path pL, pR;
        // Find rising zero-crossing in first half for rock-steady triggered multi-cycle oscilloscope!
        int trig = 0;
        for (int i = 1; i < pulse::PulseAnalogEngine::kScopeSize / 2; ++i) {
            if (snap_.scopeL[size_t(i - 1)] <= 0.0f && snap_.scopeL[size_t(i)] > 0.0f) {
                trig = i;
                break;
            }
        }
        int drawLen = 512; // ~10.7 ms @ 48 kHz -> 2-4 crisp full cycles on bass/lead notes!
        for (int i = 0; i < drawLen; ++i) {
            int idx = (trig + i) & (pulse::PulseAnalogEngine::kScopeSize - 1);
            float x = scopeBox.getX() + (float(i) / float(drawLen - 1)) * scopeBox.getWidth();
            float sL = std::clamp(snap_.scopeL[size_t(idx)] * 1.75f, -0.92f, 0.92f);
            float sR = std::clamp(snap_.scopeR[size_t(idx)] * 1.75f, -0.92f, 0.92f);
            float yL = scopeBox.getCentreY() - sL * (scopeBox.getHeight() * 0.44f);
            float yR = scopeBox.getCentreY() - sR * (scopeBox.getHeight() * 0.44f);
            if (i == 0) { pL.startNewSubPath(x, yL); pR.startNewSubPath(x, yR); }
            else        { pL.lineTo(x, yL); pR.lineTo(x, yR); }
        }
        // Subtle phosphor glow + crisp trace
        g.setColour(juce::Colour(0x35FF4230));
        g.strokePath(pL, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xAAFFB260));
        g.strokePath(pR, juce::PathStrokeType(1.25f));
        g.setColour(juce::Colour(0xFFFF5240));
        g.strokePath(pL, juce::PathStrokeType(1.85f));
    }

    // Bottom Live Modulation Bars (ENV1, ENV2, LFO1, LFO2) + Filter Cutoff/Q Telemetry
    auto ftr = r.withTop(r.getBottom() - 42.0f).reduced(8.0f, 3.0f);
    // Telemetry text line
    juce::String cutStr = (snap_.cutoffHz >= 1000.0)
        ? juce::String::formatted("%.2f kHz", snap_.cutoffHz / 1000.0)
        : juce::String::formatted("%.0f Hz", snap_.cutoffHz);
    g.setColour(juce::Colour(pal::kCyan));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText("24dB LADDER  " + cutStr, ftr.withHeight(14.0f), juce::Justification::centredLeft);
    g.setColour(juce::Colour(pal::kSilkMid));
    g.drawText(juce::String::formatted("Q %.2f", snap_.resonanceK), ftr.withHeight(14.0f), juce::Justification::centredRight);

    // 4 mini live modulation bars driven straight from Master RAM!
    auto barsRow = ftr.withTrimmedTop(17.0f);
    float bw = (barsRow.getWidth() - 18.0f) / 4.0f;
    struct ModBar { const char* name; float v; bool bipolar; juce::Colour col; };
    ModBar bars[4] = {
        { "E1", float(snap_.hw.env1Val) / 127.0f, false, juce::Colour(pal::kCrimsonGlow) },
        { "E2", float(snap_.hw.env2Val) / 127.0f, false, juce::Colour(pal::kAmber) },
        { "L1", float(snap_.hw.lfo1Val) / 127.0f, true,  juce::Colour(pal::kEmerald) },
        { "L2", float(snap_.hw.lfo2Val) / 127.0f, true,  juce::Colour(pal::kCyan) }
    };
    for (int i = 0; i < 4; ++i) {
        juce::Rectangle<float> br(barsRow.getX() + i * (bw + 6.0f), barsRow.getY(), bw, barsRow.getHeight());
        g.setColour(juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText(bars[i].name, br.withWidth(16.0f), juce::Justification::centredLeft);
        auto tr = br.withTrimmedLeft(18.0f).reduced(0.0f, 4.0f);
        g.setColour(juce::Colour(0xFF1A1F28));
        g.fillRoundedRectangle(tr, 2.0f);
        if (!bars[i].bipolar) {
            float fw = std::clamp(bars[i].v, 0.0f, 1.0f) * tr.getWidth();
            g.setColour(bars[i].col);
            g.fillRoundedRectangle(tr.withWidth(fw), 2.0f);
        } else {
            float mid = tr.getCentreX();
            float delta = std::clamp(bars[i].v, -1.0f, 1.0f) * (tr.getWidth() * 0.5f);
            float x0 = std::min(mid, mid + delta);
            g.setColour(bars[i].col);
            g.fillRoundedRectangle(x0, tr.getY(), std::max(2.0f, std::abs(delta)), tr.getHeight(), 1.5f);
        }
    }

    // Subtle glass rim
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 7.0f, 1.1f);
}

void PulsePanel::drawJewelLed(juce::Graphics& g, juce::Point<float> c, float r,
                              bool on, juce::Colour litCol, juce::Colour offCol) const {
    // Machined chrome/dark-nickel LED bezel ring
    g.setColour(juce::Colour(0xFF0A0B0F));
    g.fillEllipse(c.x - r - 2.0f, c.y - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
    g.setColour(juce::Colour(0xFF434A56));
    g.drawEllipse(c.x - r - 1.2f, c.y - r - 1.2f, (r + 1.2f) * 2.0f, (r + 1.2f) * 2.0f, 1.0f);

    if (on) {
        // Refined studio-grade radial bloom (crisp bezel containment!)
        juce::ColourGradient glow(litCol.withAlpha(0.40f), c.x, c.y,
                                  litCol.withAlpha(0.0f), c.x + r * 2.25f, c.y + r * 2.25f, true);
        g.setGradientFill(glow);
        g.fillEllipse(c.x - r * 2.25f, c.y - r * 2.25f, r * 4.5f, r * 4.5f);

        juce::ColourGradient dome(juce::Colours::white.interpolatedWith(litCol, 0.35f), c.x - r * 0.3f, c.y - r * 0.3f,
                                  litCol.darker(0.35f), c.x + r * 0.8f, c.y + r * 0.8f, true);
        g.setGradientFill(dome);
        g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    } else {
        juce::ColourGradient dome(offCol.brighter(0.25f), c.x - r * 0.3f, c.y - r * 0.3f,
                                  offCol.darker(0.4f), c.x + r * 0.8f, c.y + r * 0.8f, true);
        g.setGradientFill(dome);
        g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    }
    // Crisp glass specular dot
    g.setColour(juce::Colour(on ? 0xC0FFFFFF : 0x38FFFFFF));
    g.fillEllipse(c.x - r * 0.45f, c.y - r * 0.50f, r * 0.48f, r * 0.38f);
}

void PulsePanel::drawMatrixBay(juce::Graphics& g) const {
    auto bay = getMatrixBayRect();

    // Recessed brushed-slate Matrix Panel with chamfered frame
    g.setColour(juce::Colour(0xFF0B0D11));
    g.fillRoundedRectangle(bay.expanded(2.0f), 10.0f);
    juce::ColourGradient bayGrad(juce::Colour(0xFF171A21), bay.getX(), bay.getY(),
                                 juce::Colour(0xFF12151B), bay.getX(), bay.getBottom(), false);
    g.setGradientFill(bayGrad);
    g.fillRoundedRectangle(bay, 8.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(bay, 8.0f, 1.2f);

    // Header row inside Matrix Bay: "PARAMETER MATRIX" + Column numbers 1..6 + Page indicator
    g.setColour(juce::Colour(pal::kSilkDim));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText("MATRIX SELECT", int(bay.getX() + 14), int(bay.getY() + 7), 108, 15, juce::Justification::centredLeft);

    for (int col = 0; col < 6; ++col) {
        auto topCell = getMatrixCellRect(0, col);
        g.setColour(juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText("KNOB " + juce::String(col + 1), topCell.getX(), bay.getY() + 6.0f,
                   topCell.getWidth(), 16.0f, juce::Justification::centred);

        // Subtle vertical silkscreen guide line connecting matrix column down to the physical knob!
        float cx = topCell.getCentreX();
        g.setColour(juce::Colour(0x24FFFFFF));
        g.drawVerticalLine(int(cx), bay.getBottom(), 462.0f);
        g.setColour(juce::Colour(pal::kCrimson).withAlpha(0.55f));
        g.fillEllipse(cx - 2.0f, bay.getBottom() - 2.0f, 4.0f, 4.0f);
    }

    // Active-row subtle horizontal highlight band across the entire matrix row
    int activeRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    bool page2 = snap_.hw.shiftPage2;

    for (int row = 0; row < 6; ++row) {
        auto firstCell = getMatrixCellRect(row, 0);
        auto lastCell = getMatrixCellRect(row, 5);
        bool isAct = (row == activeRow);

        if (isAct) {
            juce::Rectangle<float> band(bay.getX() + 6.0f, firstCell.getY() - 2.5f,
                                        lastCell.getRight() - bay.getX() - 2.0f, firstCell.getHeight() + 5.0f);
            g.setColour(page2 ? juce::Colour(0x20FF4535) : juce::Colour(0x16FFFFFF));
            g.fillRoundedRectangle(band, 5.5f);
        }

        // Dedicated Row LED + Group Label (generous clearance, zero overlap!)
        bool ledLit = snap_.hw.rowLeds[row];
        drawJewelLed(g, { bay.getX() + 20.0f, firstCell.getCentreY() }, 5.5f, ledLit,
                     page2 && isAct ? juce::Colour(pal::kCrimsonGlow) : juce::Colour(pal::kEmerald),
                     juce::Colour(0xFF1A2820));

        g.setColour(isAct ? juce::Colour(pal::kSilkBright) : juce::Colour(pal::kSilkMid));
        g.setFont(juce::FontOptions(10.0f, isAct ? juce::Font::bold : juce::Font::plain));
        g.drawText(kRowGroupNames[row], int(bay.getX() + 34), int(firstCell.getY()),
                   84, int(firstCell.getHeight()), juce::Justification::centredLeft);

        // 6 Cells in this row
        for (int col = 0; col < 6; ++col) {
            auto cr = getMatrixCellRect(row, col);
            const auto& meta = kMatrix[row][col];
            bool hov = (hoverMatrixRow_ == row && hoverMatrixCol_ == col);

            // Cell fill & border
            if (isAct) {
                juce::ColourGradient cg(juce::Colour(page2 ? 0xFF321B1E : 0xFF282228), cr.getX(), cr.getY(),
                                        juce::Colour(0xFF1B191F), cr.getX(), cr.getBottom(), false);
                g.setGradientFill(cg);
                g.fillRoundedRectangle(cr, 4.5f);
                g.setColour(juce::Colour(page2 ? pal::kCrimsonGlow : pal::kCrimson));
                g.drawRoundedRectangle(cr, 4.5f, 1.4f);
            } else {
                g.setColour(hov ? juce::Colour(0xFF222630) : juce::Colour(0xFF1A1E26));
                g.fillRoundedRectangle(cr, 4.5f);
                g.setColour(hov ? juce::Colour(pal::kHairlineLit) : juce::Colour(0xFF292E38));
                g.drawRoundedRectangle(cr, 4.5f, 1.0f);
            }

            // Hairline divider between Page 1 (top half) and Page 2 Shift (bottom half)
            g.setColour(juce::Colour(isAct ? 0x30FFFFFF : 0x16FFFFFF));
            g.drawHorizontalLine(int(cr.getCentreY()), cr.getX() + 6.0f, cr.getRight() - 6.0f);

            // Page 1 Label (upper half)
            auto topHalf = cr.withHeight(cr.getHeight() * 0.5f).reduced(5.0f, 0.0f);
            auto botHalf = cr.withTop(cr.getCentreY()).reduced(5.0f, 0.0f);

            bool p1Hi = isAct && !page2;
            bool p2Hi = isAct && page2;

            if (p1Hi) {
                g.setColour(juce::Colour(pal::kSilkBright));
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText(meta.p1Label, topHalf, juce::Justification::centredLeft);
                int v = getLiveParamVal(row, col, false);
                g.setColour(juce::Colour(pal::kAmber));
                g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                g.drawText(formatParamValue(row, col, false, v), topHalf, juce::Justification::centredRight);
            } else {
                g.setColour(isAct ? juce::Colour(0xFF9EA6B4) : juce::Colour(0xFFB5BDCB));
                g.setFont(juce::FontOptions(9.8f, juce::Font::plain));
                g.drawText(meta.p1Label, topHalf, juce::Justification::centred);
            }

            // Page 2 (Shift) Label (lower half)
            if (p2Hi) {
                g.setColour(juce::Colour(0xFFFF7A6A));
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText(meta.p2Label, botHalf, juce::Justification::centredLeft);
                int v = getLiveParamVal(row, col, true);
                g.setColour(juce::Colour(pal::kSilkBright));
                g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                g.drawText(formatParamValue(row, col, true, v), botHalf, juce::Justification::centredRight);
            } else {
                g.setColour(isAct ? juce::Colour(0xFFC45C54) : juce::Colour(0xFF7B8392));
                g.setFont(juce::FontOptions(9.2f, juce::Font::plain));
                g.drawText(meta.p2Label, botHalf, juce::Justification::centred);
            }
        }
    }
}

void PulsePanel::drawHardwareKnob(juce::Graphics& g, juce::Rectangle<float> r, float liveNorm01,
                                  const juce::String& label, const juce::String& valueStr,
                                  bool bipolar, bool hovered, bool dragging, bool page2Accent) const {
    float cx = r.getCentreX();
    float cy = r.getY() + 56.0f;
    float outerR = 36.0f;
    float capR   = 27.5f;
    float startA = -2.356f; // -135 deg
    float endA   =  2.356f; // +135 deg
    float norm   = std::clamp(liveNorm01, 0.0f, 1.0f);
    float curA   = startA + norm * (endA - startA);

    // 1. Printed silkscreen radial dial tick marks around the knob skirt (11 classic ticks)
    for (int i = 0; i <= 10; ++i) {
        float t = float(i) / 10.0f;
        float a = startA + t * (endA - startA);
        bool major = (i == 0 || i == 5 || i == 10);
        float r0 = outerR + 6.5f;
        float r1 = outerR + (major ? 12.0f : 9.5f);
        g.setColour(major ? juce::Colour(pal::kSilkMid) : juce::Colour(0xFF4D5462));
        g.drawLine(cx + std::sin(a) * r0, cy - std::cos(a) * r0,
                   cx + std::sin(a) * r1, cy - std::cos(a) * r1, major ? 1.5f : 1.0f);
    }

    // 2. Luminous outer LED value arc (bipolar sweeps from 12 o'clock, unipolar from 7 o'clock!)
    juce::Path trackArc;
    trackArc.addCentredArc(cx, cy, outerR + 3.5f, outerR + 3.5f, 0.0f, startA, endA, true);
    g.setColour(juce::Colour(0xFF282D37));
    g.strokePath(trackArc, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    float aFrom = bipolar ? 0.0f : startA;
    float aLow = std::min(aFrom, curA);
    float aHigh = std::max(aFrom, curA);
    if (aHigh - aLow > 0.01f) {
        valArc.addCentredArc(cx, cy, outerR + 3.5f, outerR + 3.5f, 0.0f, aLow, aHigh, true);
        juce::Colour arcCol = page2Accent ? juce::Colour(pal::kAmber) : juce::Colour(pal::kCrimsonGlow);
        g.setColour(arcCol.withAlpha(0.32f));
        g.strokePath(valArc, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(arcCol);
        g.strokePath(valArc, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 3. Soft directional cast drop shadow beneath the knob
    g.setColour(juce::Colour(0x70000000));
    g.fillEllipse(cx - outerR + 2.0f, cy - outerR + 6.0f, outerR * 2.0f, outerR * 2.0f);

    // 4. Outer fluted / knurled skirt body (dark anodized aluminum with radial ribs!)
    juce::ColourGradient skirtGrad(juce::Colour(0xFF343944), cx - outerR * 0.6f, cy - outerR * 0.7f,
                                   juce::Colour(0xFF101217), cx + outerR * 0.7f, cy + outerR * 0.8f, false);
    g.setGradientFill(skirtGrad);
    g.fillEllipse(cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);

    // Tactile radial knurl flutes around the outer ring (rotates with knob!)
    constexpr int kFlutes = 24;
    for (int f = 0; f < kFlutes; ++f) {
        float fa = curA + float(f) * (2.0f * juce::MathConstants<float>::pi / float(kFlutes));
        float x0 = cx + std::sin(fa) * (capR + 1.5f);
        float y0 = cy - std::cos(fa) * (capR + 1.5f);
        float x1 = cx + std::sin(fa) * (outerR - 1.2f);
        float y1 = cy - std::cos(fa) * (outerR - 1.2f);
        g.setColour(juce::Colour(0x28FFFFFF));
        g.drawLine(x0, y0, x1, y1, 1.2f);
    }

    g.setColour(dragging ? juce::Colour(pal::kCrimsonGlow)
                         : (hovered ? juce::Colour(0xFF7B8496) : juce::Colour(0xFF424854)));
    g.drawEllipse(cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f, 1.3f);

    // 5. Machined metallic top cap with conical sheen
    juce::ColourGradient capGrad(juce::Colour(0xFF3D4350), cx - capR * 0.55f, cy - capR * 0.65f,
                                 juce::Colour(0xFF181B22), cx + capR * 0.65f, cy + capR * 0.75f, false);
    g.setGradientFill(capGrad);
    g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

    // Brushed metallic specular rim on cap
    g.setColour(juce::Colour(0x30FFFFFF));
    g.drawEllipse(cx - capR + 0.5f, cy - capR + 0.5f, (capR - 0.5f) * 2.0f, (capR - 0.5f) * 2.0f, 1.0f);

    // 6. Precision recessed indicator groove (bright crisp Waldorf white/crimson needle!)
    float ix0 = cx + std::sin(curA) * 7.5f;
    float iy0 = cy - std::cos(curA) * 7.5f;
    float ix1 = cx + std::sin(curA) * (capR - 2.0f);
    float iy1 = cy - std::cos(curA) * (capR - 2.0f);
    g.setColour(juce::Colour(0x80000000));
    g.drawLine(ix0 + 1.0f, iy0 + 1.0f, ix1 + 1.0f, iy1 + 1.0f, 3.6f);
    g.setColour(page2Accent ? juce::Colour(pal::kAmber) : juce::Colours::white);
    g.drawLine(ix0, iy0, ix1, iy1, 2.8f);

    // 7. Parameter label & sleek recessed numeric value pill underneath
    g.setColour(page2Accent ? juce::Colour(0xFFFF8676) : juce::Colour(pal::kSilkBright));
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText(label, r.withTop(cy + outerR + 10.0f).withHeight(16.0f), juce::Justification::centred);

    juce::Rectangle<float> valPill(cx - 34.0f, cy + outerR + 28.0f, 68.0f, 18.0f);
    g.setColour(juce::Colour(0xFF0E1015));
    g.fillRoundedRectangle(valPill, 4.0f);
    g.setColour(dragging ? juce::Colour(pal::kCrimson) : juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(valPill, 4.0f, 1.0f);
    g.setColour(juce::Colour(pal::kSilkBright));
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText(valueStr, valPill, juce::Justification::centred);
}

void PulsePanel::drawKnobsStrip(juce::Graphics& g) const {
    int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    bool page2 = snap_.hw.shiftPage2;

    for (int col = 0; col < 6; ++col) {
        const auto& meta = kMatrix[actRow][col];
        const char* lbl = page2 ? meta.p2Label : meta.p1Label;
        ValFmt fmt = page2 ? meta.p2Fmt : meta.p1Fmt;
        int rawVal = getLiveParamVal(actRow, col, page2);

        // Compute clean normalized 0..1 position reflecting the live hardware parameter value!
        float norm01 = float(rawVal) / 127.0f;
        if (fmt == ValFmt::Osc1Shape)      norm01 = float(std::clamp(rawVal, 0, 2)) / 2.0f;
        else if (fmt == ValFmt::Osc2Shape) norm01 = float(std::clamp(rawVal, 0, 3)) / 3.0f;
        else if (fmt == ValFmt::Osc3Shape) norm01 = float(std::clamp(rawVal, 0, 3)) / 3.0f;
        else if (fmt == ValFmt::OnOff)     norm01 = (rawVal != 0) ? 1.0f : 0.0f;
        else if (fmt == ValFmt::Lfo1Wave)  norm01 = float(std::clamp(rawVal, 0, 4)) / 4.0f;
        else if (fmt == ValFmt::EnvTrig)   norm01 = float(std::clamp(rawVal, 0, 3)) / 3.0f;
        else if (fmt == ValFmt::GlideMode) norm01 = float(std::clamp(rawVal, 0, 2)) / 2.0f;
        else if (fmt == ValFmt::ModUnit)   norm01 = float(rawVal & 3) / 3.0f;
        else if (fmt == ValFmt::ArpActive) norm01 = float(std::clamp(rawVal, 0, 2)) / 2.0f;
        else if (fmt == ValFmt::ArpMode)   norm01 = float(rawVal & 3) / 3.0f;
        else if (fmt == ValFmt::ArpRange)  norm01 = float(std::clamp(rawVal, 0, 9)) / 9.0f;
        else if (meta.p1Ram == 0xFF)       norm01 = float(snap_.pots[size_t(col)]) / 255.0f;

        // While actively dragging a pot, smoothly follow the live drag position!
        if (dragPotIdx_ == col) {
            norm01 = float(snap_.pots[size_t(col)]) / 255.0f;
        }

        drawHardwareKnob(g, getPotRect(col), norm01, lbl, formatParamValue(actRow, col, page2, rawVal),
                         isBipolarFmt(fmt), hoverPot_ == col, dragPotIdx_ == col, page2);
    }
}

void PulsePanel::drawModWheel(juce::Graphics& g, juce::Rectangle<float> r, float norm01,
                              const char* label, bool centerNotch) const {
    // Deep wheel housing bezel
    g.setColour(juce::Colour(0xFF07080B));
    g.fillRoundedRectangle(r, 7.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 7.0f, 1.1f);

    // Recessed dark wheel slot
    auto well = r.reduced(10.0f, 10.0f).withTrimmedBottom(20.0f);
    juce::ColourGradient cylGrad(juce::Colour(0xFF101218), well.getX(), well.getY(),
                                 juce::Colour(0xFF0C0E13), well.getX(), well.getBottom(), false);
    cylGrad.addColour(0.5, juce::Colour(0xFF282D37));
    g.setGradientFill(cylGrad);
    g.fillRoundedRectangle(well, 4.0f);

    // Horizontal rubberized grip ribs across the cylindrical wheel
    for (float y = well.getY() + 5.0f; y < well.getBottom() - 4.0f; y += 6.0f) {
        g.setColour(juce::Colour(0x40000000));
        g.drawHorizontalLine(int(y), well.getX() + 2.0f, well.getRight() - 2.0f);
        g.setColour(juce::Colour(0x16FFFFFF));
        g.drawHorizontalLine(int(y + 1.0f), well.getX() + 2.0f, well.getRight() - 2.0f);
    }

    // Center detent tick on Pitch Bend
    if (centerNotch) {
        g.setColour(juce::Colour(pal::kSilkDim));
        g.drawLine(r.getX() + 3.0f, well.getCentreY(), well.getX() - 2.0f, well.getCentreY(), 1.5f);
        g.drawLine(well.getRight() + 2.0f, well.getCentreY(), r.getRight() - 3.0f, well.getCentreY(), 1.5f);
    }

    // Glowing vermilion thumb notch
    float yThumb = well.getBottom() - 8.0f - std::clamp(norm01, 0.0f, 1.0f) * (well.getHeight() - 16.0f);
    juce::Rectangle<float> notch(well.getX() + 2.0f, yThumb - 5.0f, well.getWidth() - 4.0f, 10.0f);
    g.setColour(juce::Colour(0x50FF3828));
    g.fillRoundedRectangle(notch.expanded(2.0f), 3.0f);
    g.setColour(juce::Colour(pal::kCrimsonGlow));
    g.fillRoundedRectangle(notch, 2.5f);
    g.setColour(juce::Colour(0x90FFFFFF));
    g.drawHorizontalLine(int(notch.getCentreY()), notch.getX() + 4.0f, notch.getRight() - 4.0f);

    g.setColour(juce::Colour(pal::kSilkMid));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText(label, r.withTop(r.getBottom() - 22.0f), juce::Justification::centred);
}

void PulsePanel::drawKeybed(juce::Graphics& g, juce::Rectangle<float> r) const {
    // Keybed frame cavity + authentic Waldorf crimson red felt strip along the top!
    g.setColour(juce::Colour(0xFF07080B));
    g.fillRoundedRectangle(r.expanded(3.0f), 6.0f);
    g.setColour(juce::Colour(0xFF7D1614));
    g.fillRect(r.getX(), r.getY(), r.getWidth(), 4.5f);

    auto keys = r.withTrimmedTop(4.0f);
    constexpr int kStartNote = 36; // C2
    constexpr int kEndNote   = 84; // C6 (49 keys = 29 white keys)
    int whiteCount = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) if (!isBlackKey(n)) ++whiteCount;
    float kw = keys.getWidth() / float(whiteCount);

    // 1. Ivory White Keys with subtle vertical gradient + pressed crimson illumination
    int wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (isBlackKey(n)) continue;
        juce::Rectangle<float> kr(keys.getX() + wi * kw, keys.getY(), kw - 1.2f, keys.getHeight());
        bool held = snap_.heldNotes[size_t(n)];
        if (held) {
            juce::ColourGradient kg(juce::Colour(0xFFD9362C), kr.getX(), kr.getY(),
                                    juce::Colour(0xFFFF6858), kr.getX(), kr.getBottom(), false);
            g.setGradientFill(kg);
        } else {
            juce::ColourGradient kg(juce::Colour(0xFFE4E7EE), kr.getX(), kr.getY(),
                                    juce::Colour(0xFFF6F7FA), kr.getX(), kr.getBottom(), false);
            kg.addColour(0.88, juce::Colour(0xFFE2E5EC));
            g.setGradientFill(kg);
        }
        g.fillRoundedRectangle(kr, 2.5f);

        // Front lip highlight & separation edge
        g.setColour(held ? juce::Colour(0xFF991B14) : juce::Colour(0xFFBCBFCA));
        g.fillRect(kr.getX() + 1.0f, kr.getBottom() - 4.0f, kr.getWidth() - 2.0f, 3.5f);
        g.setColour(juce::Colour(0xFF1A1D24));
        g.drawRoundedRectangle(kr, 2.5f, 0.8f);

        if (n % 12 == 0) {
            g.setColour(held ? juce::Colours::white : juce::Colour(0xFF707784));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("C" + juce::String(n / 12 - 1), kr.withTop(kr.getBottom() - 20.0f).withHeight(14.0f),
                       juce::Justification::centred);
        }
        ++wi;
    }

    // 2. Overhead keybed shadow cast across top of white keys
    juce::ColourGradient topShadow(juce::Colour(0x55000000), keys.getX(), keys.getY(),
                                   juce::Colour(0x00000000), keys.getX(), keys.getY() + 12.0f, false);
    g.setGradientFill(topShadow);
    g.fillRect(keys.withHeight(12.0f));

    // 3. Sculpted Ebony Black Keys with beveled top face & drop shadows
    wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) { ++wi; continue; }
        float bx = keys.getX() + wi * kw - kw * 0.34f;
        juce::Rectangle<float> kr(bx, keys.getY(), kw * 0.68f, keys.getHeight() * 0.61f);
        bool held = snap_.heldNotes[size_t(n)];

        // Cast drop shadow onto neighboring white keys
        g.setColour(juce::Colour(0x4A000000));
        g.fillRoundedRectangle(kr.translated(2.5f, 3.0f), 2.5f);

        // Main black key body
        juce::ColourGradient bg(held ? juce::Colour(0xFFFF4E3D) : juce::Colour(0xFF2B303A), kr.getX(), kr.getY(),
                                held ? juce::Colour(0xFFB5221A) : juce::Colour(0xFF111318), kr.getX(), kr.getBottom(), false);
        g.setGradientFill(bg);
        g.fillRoundedRectangle(kr, 2.2f);

        // Top glossy beveled face
        auto face = kr.reduced(2.5f, 0.0f).withTrimmedBottom(8.0f);
        juce::ColourGradient fg(held ? juce::Colour(0xFFFF7264) : juce::Colour(0xFF393F4D), face.getX(), face.getY(),
                                held ? juce::Colour(0xFFD93228) : juce::Colour(0xFF1A1D24), face.getX(), face.getBottom(), false);
        g.setGradientFill(fg);
        g.fillRoundedRectangle(face, 1.6f);

        // Bottom chamfer sheen
        g.setColour(juce::Colour(held ? 0x60FFFFFF : 0x26FFFFFF));
        g.drawHorizontalLine(int(face.getBottom()), face.getX() + 1.0f, face.getRight() - 1.0f);
        g.setColour(juce::Colour(0xFF0A0B0F));
        g.drawRoundedRectangle(kr, 2.2f, 1.0f);
    }
}

void PulsePanel::paint(juce::Graphics& g) {
    float sx = float(getWidth()) / float(kLogicalW);
    float sy = float(getHeight()) / float(kLogicalH);
    g.addTransform(juce::AffineTransform::scale(sx, sy));

    drawBrushedChassis(g);
    drawRackEars(g);
    drawTopHeaderBar(g);
    drawBrandHeader(g);
    draw7SegDisplayWindow(g);
    drawHardwareButtons(g);
    drawStudioAnalyzer(g);
    drawMatrixBay(g);
    drawKnobsStrip(g);
    drawModWheel(g, getPitchWheelRect(), snap_.pitchBend * 0.5f + 0.5f, "PITCH", true);
    drawModWheel(g, getModWheelRect(), snap_.modWheel, "MOD", false);
    drawKeybed(g, getKeyboardRect());
}

// --- Hit-Testing & Interaction ---

int PulsePanel::hitTestKeyboard(juce::Point<float> lp) const {
    auto r = getKeyboardRect().withTrimmedTop(4.0f);
    if (!r.contains(lp)) return -1;
    constexpr int kStartNote = 36;
    constexpr int kEndNote   = 84;
    int whiteCount = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) if (!isBlackKey(n)) ++whiteCount;
    float kw = r.getWidth() / float(whiteCount);

    int wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) { ++wi; continue; }
        juce::Rectangle<float> kr(r.getX() + wi * kw - kw * 0.34f, r.getY(), kw * 0.68f, r.getHeight() * 0.61f);
        if (kr.contains(lp)) return n;
    }
    wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (isBlackKey(n)) continue;
        juce::Rectangle<float> kr(r.getX() + wi * kw, r.getY(), kw, r.getHeight());
        if (kr.contains(lp)) return n;
        ++wi;
    }
    return -1;
}

void PulsePanel::showPatchBrowserMenu() {
    juce::PopupMenu menu;
    juce::PopupMenu userSub, romSub1, romSub2;
    for (int i = 0; i < 40; ++i)  userSub.addItem(i + 1, proc_.getProgramName(i), true, snap_.hw.program == i);
    for (int i = 40; i < 70; ++i) romSub1.addItem(i + 1, proc_.getProgramName(i), true, snap_.hw.program == i);
    for (int i = 70; i < 99; ++i) romSub2.addItem(i + 1, proc_.getProgramName(i), true, snap_.hw.program == i);
    menu.addSubMenu("User RAM (P01 - P40)", userSub);
    menu.addSubMenu("Factory ROM (P41 - P70)", romSub1);
    menu.addSubMenu("Factory ROM (P71 - P99)", romSub2);
    menu.addSeparator();
    menu.addItem(100, "Prn - Waldorf Random Patch Generator", true, snap_.hw.program == 99);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                       [this](int res) {
                           if (res >= 1 && res <= 100) proc_.uiSelectProgram(res - 1);
                       });
}

void PulsePanel::openRomChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select Waldorf Pulse / Pulse+ 32 KB EPROM (.bin)", juce::File(), "*.bin;*.rom");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  auto f = fc.getResult();
                                  if (f.existsAsFile()) proc_.uiLoadRomFile(f);
                              });
}

void PulsePanel::openSysexLoadChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Waldorf Pulse SysEx (.syx)", juce::File(), "*.syx");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  auto f = fc.getResult();
                                  if (f.existsAsFile()) proc_.uiLoadSysexFile(f);
                              });
}

void PulsePanel::openSysexSaveChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save Waldorf Pulse SysEx Dump (.syx)", juce::File("pulse_patch.syx"), "*.syx");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  auto f = fc.getResult();
                                  if (f != juce::File()) proc_.uiSaveSysexDump(f);
                              });
}

void PulsePanel::mouseMove(const juce::MouseEvent& e) {
    auto lp = toLogical(e.position);
    hoverTopBtn_ = -1;
    hoverFwPill_ = -1;
    hoverHwBtn_ = -1;
    hoverPot_ = -1;
    hoverMatrixRow_ = -1;
    hoverMatrixCol_ = -1;
    hoverDisplay_ = getDisplayWindowRect().contains(lp) || getPatchBannerRect().contains(lp);

    if (getFwPillRect(false).contains(lp)) hoverFwPill_ = 0;
    else if (getFwPillRect(true).contains(lp)) hoverFwPill_ = 1;

    for (int i = 0; i < 5; ++i) if (getTopBtnRect(i).contains(lp)) hoverTopBtn_ = i;
    for (int i = 0; i < 4; ++i) if (getHwButtonRect(i).contains(lp)) hoverHwBtn_ = i;
    for (int i = 0; i < 6; ++i) if (getPotRect(i).contains(lp)) hoverPot_ = i;
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (getMatrixCellRect(r, c).contains(lp)) {
                hoverMatrixRow_ = r;
                hoverMatrixCol_ = c;
            }
        }
    }
}

void PulsePanel::mouseExit(const juce::MouseEvent&) {
    hoverTopBtn_ = -1;
    hoverFwPill_ = -1;
    hoverHwBtn_ = -1;
    hoverPot_ = -1;
    hoverMatrixRow_ = -1;
    hoverMatrixCol_ = -1;
    hoverDisplay_ = false;
}

void PulsePanel::mouseDown(const juce::MouseEvent& e) {
    auto lp = toLogical(e.position);

    // Firmware Switcher Pills
    if (getFwPillRect(false).contains(lp) && snap_.hasPulseRom && snap_.usingPulsePlus) {
        proc_.uiSwitchFirmware(false);
        return;
    }
    if (getFwPillRect(true).contains(lp) && snap_.hasPulsePlusRom && !snap_.usingPulsePlus) {
        proc_.uiSwitchFirmware(true);
        return;
    }

    // Top Utility Buttons
    for (int i = 0; i < 5; ++i) {
        if (getTopBtnRect(i).contains(lp)) {
            if (i == 0) openRomChooser();
            else if (i == 1) openSysexLoadChooser();
            else if (i == 2) openSysexSaveChooser();
            else if (i == 3) proc_.uiSelectProgram(99); // Prn Random Generator!
            else if (i == 4) proc_.uiReboot(false);
            return;
        }
    }

    // Master Knob
    if (getMasterKnobRect().expanded(5.0f).contains(lp)) {
        dragMaster_ = true;
        dragStartY_ = lp.y;
        dragStartVal_ = snap_.masterGain;
        return;
    }

    // 7-Segment Display or Patch Banner -> 100-patch browser!
    if (getDisplayWindowRect().contains(lp) || getPatchBannerRect().contains(lp)) {
        showPatchBrowserMenu();
        return;
    }

    // 4 Hardware Buttons
    for (int i = 0; i < 4; ++i) {
        if (getHwButtonRect(i).contains(lp)) {
            heldHwBtn_ = i;
            proc_.uiSetButton(static_cast<pulse::PulseBoard::Button>(i), true);
            return;
        }
    }

    // Matrix Cells -> jump straight to row + page!
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 6; ++col) {
            auto cr = getMatrixCellRect(row, col);
            if (cr.contains(lp)) {
                bool wantPage2 = (lp.y > cr.getCentreY());
                proc_.uiSelectMatrixRow(uint8_t(row), wantPage2);
                return;
            }
        }
    }

    // 6 Physical Pots (seamlessly aligned to live parameter value on grab -> feeds Master ADC!)
    int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    bool page2 = snap_.hw.shiftPage2;
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            dragPotIdx_ = col;
            dragStartY_ = lp.y;
            int raw = getLiveParamVal(actRow, col, page2);
            dragStartVal_ = float(std::clamp(raw * 2, 0, 255));
            return;
        }
    }

    // Pitch & Mod Wheels
    if (getPitchWheelRect().contains(lp)) {
        dragPitch_ = true;
        dragStartY_ = lp.y;
        dragStartVal_ = snap_.pitchBend;
        return;
    }
    if (getModWheelRect().contains(lp)) {
        dragMod_ = true;
        dragStartY_ = lp.y;
        dragStartVal_ = snap_.modWheel;
        return;
    }

    // Keybed
    int note = hitTestKeyboard(lp);
    if (note >= 0) {
        mouseMidiNote_ = note;
        proc_.uiNoteOn(note, 112);
    }
}

void PulsePanel::mouseDoubleClick(const juce::MouseEvent& e) {
    auto lp = toLogical(e.position);
    if (getMasterKnobRect().expanded(5.0f).contains(lp)) {
        proc_.uiSetMasterGain(0.90f);
        return;
    }
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            proc_.uiSetPot(uint8_t(col), 128);
            return;
        }
    }
}

void PulsePanel::mouseDrag(const juce::MouseEvent& e) {
    auto lp = toLogical(e.position);
    float dy = dragStartY_ - lp.y;

    if (dragPotIdx_ >= 0) {
        float sens = e.mods.isShiftDown() ? 0.5f : 1.55f;
        int v = std::clamp(int(std::round(dragStartVal_ + dy * sens)), 0, 255);
        proc_.uiSetPot(uint8_t(dragPotIdx_), uint8_t(v));
        return;
    }
    if (dragMaster_) {
        proc_.uiSetMasterGain(std::clamp(dragStartVal_ + dy * 0.008f, 0.0f, 1.5f));
        return;
    }
    if (dragPitch_) {
        proc_.uiSetPitchBend(std::clamp(dragStartVal_ + dy * 0.015f, -1.0f, 1.0f));
        return;
    }
    if (dragMod_) {
        proc_.uiSetModWheel(std::clamp(dragStartVal_ + dy * 0.008f, 0.0f, 1.0f));
        return;
    }
    if (mouseMidiNote_ >= 0) {
        int n = hitTestKeyboard(lp);
        if (n >= 0 && n != mouseMidiNote_) {
            proc_.uiNoteOff(mouseMidiNote_);
            mouseMidiNote_ = n;
            proc_.uiNoteOn(n, 112);
        }
    }
}

void PulsePanel::mouseUp(const juce::MouseEvent&) {
    if (heldHwBtn_ >= 0) {
        proc_.uiSetButton(static_cast<pulse::PulseBoard::Button>(heldHwBtn_), false);
        heldHwBtn_ = -1;
    }
    if (dragPitch_) {
        dragPitch_ = false;
        proc_.uiSetPitchBend(0.0f);
    }
    dragPotIdx_ = -1;
    dragMaster_ = false;
    dragMod_ = false;
    if (mouseMidiNote_ >= 0) {
        proc_.uiNoteOff(mouseMidiNote_);
        mouseMidiNote_ = -1;
    }
}

void PulsePanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    auto lp = toLogical(e.position);
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            int cur = int(snap_.pots[size_t(col)]);
            int next = std::clamp(cur + (wheel.deltaY > 0 ? 8 : -8), 0, 255);
            proc_.uiSetPot(uint8_t(col), uint8_t(next));
            return;
        }
    }
    if (getDisplayWindowRect().contains(lp) || getPatchBannerRect().contains(lp)) {
        int next = (int(snap_.hw.program) + (wheel.deltaY > 0 ? 1 : 99)) % 100;
        proc_.uiSelectProgram(next);
    }
}

} // namespace pulseui
