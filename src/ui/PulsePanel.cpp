#include "PulsePanel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace pulseui {

namespace {

// 1995 Pulse / Pulse+ Nextel Palette
namespace pal {
    constexpr uint32_t kBgOuter       = 0xFF0E131B;
    constexpr uint32_t kHeaderTop     = 0xFF1A222E;
    constexpr uint32_t kHeaderBot     = 0xFF111720;
    constexpr uint32_t kNextelTop     = 0xFF242F40;
    constexpr uint32_t kNextelMid     = 0xFF1D2634;
    constexpr uint32_t kNextelBot     = 0xFF161E2A;
    constexpr uint32_t kRackEarLight  = 0xFF202937;
    constexpr uint32_t kRackEarDark   = 0xFF131922;
    constexpr uint32_t kDeckTop       = 0xFF1B2432;
    constexpr uint32_t kDeckBot       = 0xFF131A25;
    constexpr uint32_t kCoral         = 0xFFE6704B;
    constexpr uint32_t kCoralBright   = 0xFFFF8860;
    constexpr uint32_t kRedKnobMid    = 0xFFDC221A;
    constexpr uint32_t kShiftBlueTop  = 0xFF22B2E8;
    constexpr uint32_t kShiftBlueMid  = 0xFF0D8EC2;
    constexpr uint32_t kShiftBlueBot  = 0xFF085D82;
    constexpr uint32_t kCyanGlow      = 0xFF28C6F5;
    constexpr uint32_t kEmerald       = 0xFF39E87B;
    constexpr uint32_t kAmber         = 0xFFFF9F3D;
    constexpr uint32_t kLedRed        = 0xFFFF3626;
    constexpr uint32_t kSilkWhite     = 0xFFEDF1F7;
    constexpr uint32_t kSilkMid       = 0xFFA4B0C2;
    constexpr uint32_t kSilkDim       = 0xFF6B778A;
    constexpr uint32_t kHairline      = 0xFF313D4F;
    constexpr uint32_t kHairlineLit   = 0xFF4B5B73;
}

struct MatrixCellMeta {
    const char* p1Short;
    const char* p2Short;
    const char* p1Silk;
    const char* p2Silk;
};

static constexpr MatrixCellMeta kMatrix[6][6] = {
    // Row 0: OSC1 / OSC2 / OSC3
    {
        { "O1 SEMI",  "O1 TUNE",  "Semitone", "Tune" },
        { "O1 SHAPE", "O1 PW",    "Shape",    "PW" },
        { "O2 SEMI",  "O2 TUNE",  "Semitone", "Tune" },
        { "O2 SHAPE", "O2 PW",    "Shape",    "PW" },
        { "O3 SEMI",  "O3 TUNE",  "Semitone", "Tune" },
        { "O3 SHAPE", "O3 SHAPE", "Shape",    nullptr }
    },
    // Row 1: LFO / SYNC / MIX
    {
        { "LFO1 SPD", "LFO1 SHP", "LFO1 Speed", "Shape" },
        { "LFO2 SPD", "LFO2 DLY", "LFO2 Speed", "Delay" },
        { "O2 SYNC",  "O2 KEY",   "Sync",       "Keytrack" },
        { "OSC 1",    "OSC 1",    "Osc 1",      nullptr },
        { "OSC 2",    "EXT IN",   "Osc 2",      "External" },
        { "OSC 3",    "NOISE",    "Osc 3",      "Noise" }
    },
    // Row 2: ENV1 / ENV2
    {
        { "E1 ATK",   "E2 ATK",   "Attack",   nullptr },
        { "E1 DEC",   "E2 DEC",   "Decay",    nullptr },
        { "E1 SUS",   "E2 SUS",   "Sustain",  nullptr },
        { "E1 REL",   "E2 REL",   "Release",  nullptr },
        { "E1 KEY",   "E2 KEY",   "Keytrack", nullptr },
        { "E1 TRG",   "E2 TRG",   "Trigger",  nullptr }
    },
    // Row 3: PITCH / PORTA / MOD
    {
        { "P MOD",    "P SRC",    "Pitch Mod",   "Source" },
        { "PORTA",    "P MODE",   "Portamento",  "Mode" },
        { "MOD UNIT", "MOD UNIT", "Select",      nullptr },
        { "MOD SRC",  "MOD SRC",  "Source",      nullptr },
        { "MOD AMT",  "MOD AMT",  "Amount",      nullptr },
        { "MOD DEST", "MOD DEST", "Destination", nullptr }
    },
    // Row 4: ARP / PITCHBEND / GLB
    {
        { "ARP ACT",  "ARP RNG",  "Active",          "Range" },
        { "ARP TMP",  "ARP CLK",  "Tempo",           "Clock" },
        { "ARP MODE", "ARP MODE", "Mode",            nullptr },
        { "PBEND",    "PBEND",    "Pitchbend Scale", nullptr },
        { "GLB TUNE", "CTRL X",   "Mastertune",      "Ctrl X" },
        { "MIDI CH",  "DEV ID",   "MIDI Channel",    "ID" }
    },
    // Row 5: VCF / VCA
    {
        { "CUTOFF",   "KEYTRK",   "Cutoff",     "Keytrack" },
        { "ENV1",     "VELO",     "Env1 Sens",  "Velo Sens" },
        { "CUT MOD",  "MOD SRC",  "Cutoff Mod", "Source" },
        { "RESO",     "RESO",     "Resonance",  nullptr },
        { "VOLUME",   "AMP VEL",  "Volume",     "Velo Sens" },
        { "PAN",      "PAN",      "Panning",    nullptr }
    }
};

// The Pulse+ firmware turns GLB knobs 5 and 6 into Select and Value (manual p.48).
static constexpr MatrixCellMeta kPlusGlobalCells[2] = {
    { "GLB SEL", "GLB SEL", "Select", nullptr },
    { "GLB VAL", "GLB VAL", "Value",  nullptr }
};

const MatrixCellMeta& matrixCellMeta(int row, int col, bool usingPulsePlus) {
    return (usingPulsePlus && row == 4 && col >= 4) ? kPlusGlobalCells[col - 4] : kMatrix[row][col];
}

static constexpr const char* kModSourcesLeft[7] = {
    "0 off",
    "1 LFO1",
    "2 LFO1 * Modw.",
    "3 LFO1 * Aftert.",
    "4 LFO2",
    "5 LFO2 * Env1",
    "6 Envelope 1"
};

static constexpr const char* kModSourcesRight[9] = {
    "7 Envelope 2",
    "8 Velocity",
    "9 Keytrack",
    "10 Pitch Follow",
    "11 Pitchbend",
    "12 Modwheel",
    "13 Aftertouch",
    "14 Breath Ctr.",
    "15 Control X"
};

static constexpr const char* kModDestsLeft[9] = {
    "0 Pitch",
    "1 Osc1 Pitch",
    "2 Osc2 Pitch",
    "3 Osc3 Pitch",
    "4 Pulsewidth1",
    "5 Pulsewidth2",
    "6 Osc1 Level",
    "7 Osc2 Level",
    "8 Osc3 Level"
};

static constexpr const char* kModDestsRight[7] = {
    "9 Noise Level",
    "10 Cutoff",
    "11 Resonance",
    "12 Volume",
    "13 Panning",
    "14 LFO1 Speed",
    "15 Mod1 Amount"
};

bool isBlackKey(int note) {
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

// Draws a crisp horizontal silkscreen dual-page label ("Page1 / Page2")
void drawSilkLabel(juce::Graphics& g, juce::Rectangle<float> r,
                   const char* p1, const char* p2,
                   bool rowActive, bool page2Active,
                   juce::Justification just = juce::Justification::centredLeft) {
    const juce::Font fPlain(juce::FontOptions(10.0f, juce::Font::plain));
    const juce::Font fBold(juce::FontOptions(10.0f, juce::Font::bold));

    const bool p1Hot = rowActive && !page2Active;
    const bool p2Hot = rowActive && page2Active;
    const juce::Colour colP1 = p1Hot ? juce::Colours::white
                             : (rowActive ? juce::Colour(0xFFC2CCD9) : juce::Colour(pal::kSilkWhite));
    const juce::Colour colP2 = p2Hot ? juce::Colour(pal::kCoralBright)
                             : (rowActive ? juce::Colour(0xFFE07D5C) : juce::Colour(pal::kCoral));

    if (p2 == nullptr) {
        g.setFont(rowActive ? fBold : fPlain);
        g.setColour(rowActive ? juce::Colours::white : juce::Colour(pal::kSilkWhite));
        g.drawText(p1, r, just, false);
        return;
    }

    const juce::String s1(p1);
    const juce::String slash("/");
    const juce::String s2(p2);

    const float w1 = juce::GlyphArrangement::getStringWidth(p1Hot ? fBold : fPlain, s1);
    const float ws = juce::GlyphArrangement::getStringWidth(fPlain, slash);
    const float w2 = juce::GlyphArrangement::getStringWidth(p2Hot ? fBold : fPlain, s2);
    const float pad = 1.8f;
    const float totalW = w1 + ws + w2 + pad * 2.0f;

    float x = r.getX();
    if (just.testFlags(juce::Justification::horizontallyCentred)) {
        x = r.getCentreX() - totalW * 0.5f;
    }

    g.setFont(p1Hot ? fBold : fPlain);
    g.setColour(colP1);
    g.drawText(s1, x, r.getY(), w1 + 2.0f, r.getHeight(), juce::Justification::centredLeft, false);

    g.setFont(fPlain);
    g.setColour(juce::Colour(0xAAFFFFFF));
    g.drawText(slash, x + w1 + pad, r.getY(), ws + 2.0f, r.getHeight(), juce::Justification::centredLeft, false);

    g.setFont(p2Hot ? fBold : fPlain);
    g.setColour(colP2);
    g.drawText(s2, x + w1 + ws + pad * 2.0f, r.getY(), w2 + 4.0f, r.getHeight(), juce::Justification::centredLeft, false);
}

// Draws the iconic right-slanted inverted category pill tag inside a matrix box
void drawSlantedTag(juce::Graphics& g, juce::Rectangle<float> box, float tagW,
                    const char* label, juce::Colour fillCol, juce::Colour textCol,
                    const char* coralSuffix = nullptr) {
    const float slant = 5.0f;
    const float xRight = box.getRight();
    const float xLeftTop = xRight - tagW + slant;
    const float xLeftBot = xRight - tagW;

    juce::Path p;
    p.startNewSubPath(xLeftTop, box.getY());
    p.lineTo(xRight, box.getY());
    p.lineTo(xRight, box.getBottom());
    p.lineTo(xLeftBot, box.getBottom());
    p.closeSubPath();

    g.setColour(fillCol);
    g.fillPath(p);

    const juce::Font tagFont(juce::FontOptions(11.0f, juce::Font::bold | juce::Font::italic));
    g.setFont(tagFont);
    juce::Rectangle<float> tr(xLeftBot + slant * 0.65f, box.getY(), tagW - slant * 0.65f, box.getHeight());

    if (coralSuffix == nullptr) {
        g.setColour(textCol);
        g.drawText(label, tr, juce::Justification::centred, false);
        return;
    }

    const juce::String sMain(label);
    const juce::String sSuf(coralSuffix);
    const float wMain = juce::GlyphArrangement::getStringWidth(tagFont, sMain);
    const float wSuf = juce::GlyphArrangement::getStringWidth(tagFont, sSuf);
    const float sx = tr.getCentreX() - (wMain + wSuf) * 0.5f;
    g.setColour(textCol);
    g.drawText(sMain, sx, tr.getY(), wMain + 2.0f, tr.getHeight(), juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(pal::kCoral));
    g.drawText(sSuf, sx + wMain, tr.getY(), wSuf + 3.0f, tr.getHeight(), juce::Justification::centredLeft, false);
}

suite::AnalogUnisonStrip::Theme makePulseUnisonTheme() {
    suite::AnalogUnisonStrip::Theme t;
    t.layout = suite::AnalogUnisonStrip::LayoutKind::CompactBox;
    t.controlKind = suite::AnalogUnisonStrip::ControlKind::RotaryKnob;
    t.drawWell = true;
    t.roundLed = true;
    t.cornerRadius = 4.0f;

    t.wellTop = juce::Colour(0xFF17202D);
    t.wellBot = juce::Colour(0xFF101722);
    t.wellBorder = juce::Colour(0xCC4B5B73);
    t.ruleCol = juce::Colour(pal::kCoral);
    t.headerInk = juce::Colour(pal::kSilkWhite);
    t.labelInk = juce::Colour(pal::kSilkMid);
    t.valueInk = juce::Colour(pal::kSilkWhite);

    t.btnOffTop = juce::Colour(0xFF394456);
    t.btnOffBot = juce::Colour(0xFF232B38);
    t.btnOnTop = juce::Colour(0xFFE6704B);
    t.btnOnBot = juce::Colour(0xFFB54829);
    t.analogOnTop = juce::Colour(pal::kShiftBlueTop);
    t.analogOnBot = juce::Colour(pal::kShiftBlueBot);
    t.btnInkDark = juce::Colour(0xFF0E141D);
    t.btnInkLight = juce::Colour(0xFFF3F6FA);

    t.ledOff = juce::Colour(0xFF32181A);
    t.ledOn = juce::Colour(pal::kLedRed);
    t.ledCore = juce::Colour(0xFFFFE5DC);

    t.slotBg = juce::Colour(0xFF1D2634);
    t.trackFill = juce::Colour(pal::kCyanGlow);
    t.capTop = juce::Colour(0xFF7B8798);
    t.capBot = juce::Colour(0xFF303846);
    t.capAccent = juce::Colour(0xFFF5F8FC);
    return t;
}

} // namespace

PulsePanel::PulsePanel(OpenAmPulseProcessor& proc)
    : proc_(proc), editorExpanded_(proc.isEditorExpanded()),
      unisonStrip_(proc.apvts(), makePulseUnisonTheme())
{
    setOpaque(true);
    unisonStrip_.setMidiCcMapping(&proc.midiCc());
    unisonStrip_.onParamContextMenu = [this](const juce::String& pid, juce::Component& anchor, const juce::MouseEvent&) {
        proc_.midiCc().showMenu(pid, anchor);
    };
    unisonStrip_.onAnalogMidiMenu = [this](juce::Component& anchor) {
        proc_.midiCc().showMenu({ suite::kParamUnisonModel, suite::kParamUnisonBody, suite::kParamUnisonVintage }, anchor);
    };
    unisonStrip_.onUndoCheckpoint = [this](const char* lbl) {
        proc_.pushUndoSnapshot(lbl);
    };
    addAndMakeVisible(unisonStrip_);
    buildNextelTexture();
    layoutUnisonStrip();
    refreshSnapshot();
    startTimerHz(30);
}

PulsePanel::~PulsePanel() {
    isDestroying_ = true;
    stopTimer();
    if (openMenuCount_ > 0) {
        openMenuCount_ = 0;
        juce::PopupMenu::dismissAllActiveMenus();
    }
    fileChooser_.reset();
    releaseActiveMouseInteractions();
}

void PulsePanel::releaseActiveMouseInteractions() {
    endActiveParamGesture();
    if (heldHwBtn_ >= 0) {
        proc_.uiSetButton(static_cast<pulse::PulseBoard::Button>(heldHwBtn_), false);
        heldHwBtn_ = -1;
    }
    if (dragPitch_) {
        dragPitch_ = false;
        proc_.uiSetPitchBend(0.0f);
    }
    dragPotIdx_ = -1;
    dragPotParam_ = pulseparams::ParamId::Count;
    dragEditorSlot_ = -1;
    dragMaster_ = false;
    dragMod_ = false;
    if (mouseMidiNote_ >= 0) {
        proc_.uiNoteOff(mouseMidiNote_);
        mouseMidiNote_ = -1;
    }
}

void PulsePanel::setEditorExpanded(bool expanded) {
    if (editorExpanded_ == expanded) return;
    editorExpanded_ = expanded;
    proc_.setEditorExpanded(expanded);
    if (dragEditorSlot_ >= 0) {
        endActiveParamGesture();
        dragEditorSlot_ = -1;
    }
    hoverEditorSlot_ = -1;
    layoutUnisonStrip();
    repaint();
}

void PulsePanel::layoutUnisonStrip() {
    const auto ur = getUnisonRect();
    unisonStrip_.setBounds(0, 0, juce::roundToInt(ur.getWidth()), juce::roundToInt(ur.getHeight()));
    const float sx = float(std::max(1, getWidth())) / float(kLogicalW);
    const float sy = float(std::max(1, getHeight())) / float(std::max(1, currentLogicalH()));
    unisonStrip_.setTransform(juce::AffineTransform::translation(ur.getX(), ur.getY()).scaled(sx, sy));
}

void PulsePanel::resized() {
    layoutUnisonStrip();
}

void PulsePanel::buildNextelTexture() {
    // Deterministic subtle matte Nextel powder-coat micro-grain tile (zero runtime allocations in paint)
    constexpr int kTile = 192;
    nextelTile_ = juce::Image(juce::Image::ARGB, kTile, kTile, true);
    juce::Image::BitmapData bd(nextelTile_, juce::Image::BitmapData::writeOnly);

    uint32_t seed = 0x57414C44u; // 'WALD'
    for (int y = 0; y < kTile; ++y) {
        for (int x = 0; x < kTile; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const uint32_t r = (seed >> 24) & 0xFFu;
            const bool lightFlecks = (r < 34);
            const bool darkFlecks = (r > 215);
            const uint8_t lum = lightFlecks ? 225u : (darkFlecks ? 8u : 0u);
            const uint8_t alpha = lightFlecks ? static_cast<uint8_t>(5u + (r & 7u))
                                : (darkFlecks ? static_cast<uint8_t>(7u + (r & 7u)) : 0u);
            bd.setPixelColour(x, y, juce::Colour::fromRGBA(lum, lum, static_cast<uint8_t>(std::min(255, int(lum) + 12)), alpha));
        }
    }
}

void PulsePanel::refreshSnapshot() {
    const auto next = proc_.getUiSnapshot();
    const bool procExpanded = proc_.isEditorExpanded();
    const int bundledSlot = proc_.activeBundledSlot();
    if (procExpanded != editorExpanded_) {
        snap_ = next;
        lastBundledSlot_ = bundledSlot;
        setEditorExpanded(procExpanded);
        if (onEditorExpandedChanged) onEditorExpandedChanged(procExpanded);
        return;
    }

    const bool hasAudioNow = next.hw.gateActive || next.peakL > 0.002f || next.peakR > 0.002f;
    const bool changed = !hasPaintedOnce_
                      || hasAudioNow
                      || prevHadAudio_
                      || bundledSlot != lastBundledSlot_
                      || next.hw.romLoaded != snap_.hw.romLoaded
                      || next.hw.bootComplete != snap_.hw.bootComplete
                      || next.hw.isPulsePlus != snap_.hw.isPulsePlus
                      || next.hw.midiLed != snap_.hw.midiLed
                      || next.hw.hardSync != snap_.hw.hardSync
                      || next.hw.program != snap_.hw.program
                      || next.hw.activeRow != snap_.hw.activeRow
                      || next.hw.shiftPage2 != snap_.hw.shiftPage2
                      || std::memcmp(next.hw.rowLeds, snap_.hw.rowLeds, sizeof(next.hw.rowLeds)) != 0
                      || next.hw.segDigits != snap_.hw.segDigits
                      || next.hw.displayText != snap_.hw.displayText
                      || next.hw.patchRam != snap_.hw.patchRam
                      || next.pots != snap_.pots
                      || next.ccValues != snap_.ccValues
                      || std::memcmp(&next.globals, &snap_.globals, sizeof(next.globals)) != 0
                      || std::abs(next.masterGain - snap_.masterGain) > 0.002f
                      || std::abs(next.pitchBend - snap_.pitchBend) > 0.002f
                      || std::abs(next.modWheel - snap_.modWheel) > 0.002f
                      || std::abs(next.cutoffHz - snap_.cutoffHz) > 0.5
                      || std::abs(next.resonanceK - snap_.resonanceK) > 0.005
                      || next.hasPulseRom != snap_.hasPulseRom
                      || next.hasPulsePlusRom != snap_.hasPulsePlusRom
                      || next.usingPulsePlus != snap_.usingPulsePlus
                      || next.romStatus != snap_.romStatus
                      || next.heldNotes != snap_.heldNotes;

    snap_ = next;
    prevHadAudio_ = hasAudioNow;
    lastBundledSlot_ = bundledSlot;
    unisonStrip_.syncFromProcessor();
    if (changed)
        repaint();
}

void PulsePanel::setSnapshotOverride(const OpenAmPulseProcessor::UiSnapshot& snap) {
    snap_ = snap;
    hasPaintedOnce_ = false;
    repaint();
}

void PulsePanel::timerCallback() {
    refreshSnapshot();
}

juce::Point<float> PulsePanel::toLogical(juce::Point<float> p) const {
    const float sx = float(kLogicalW) / std::max(1.0f, float(getWidth()));
    const float sy = float(currentLogicalH()) / std::max(1.0f, float(getHeight()));
    return { p.x * sx, p.y * sy };
}

juce::Rectangle<int> PulsePanel::logicalToScreenRect(juce::Rectangle<float> lr) const {
    const float sx = float(getWidth()) / float(kLogicalW);
    const float sy = float(getHeight()) / float(currentLogicalH());
    const juce::Rectangle<int> local(
        int(std::floor(lr.getX() * sx)),
        int(std::floor(lr.getY() * sy)),
        std::max(1, int(std::ceil(lr.getWidth() * sx))),
        std::max(1, int(std::ceil(lr.getHeight() * sy))));
    return localAreaToGlobal(local);
}

// --- Logical Layout Geometry (1440 x 810 compact / 1440 x 1260 expanded) ---

juce::Rectangle<float> PulsePanel::getFwPillRect(bool isPlus) const {
    return isPlus ? juce::Rectangle<float>(298.0f, 8.0f, 86.0f, 30.0f)
                  : juce::Rectangle<float>(216.0f, 8.0f, 82.0f, 30.0f);
}

juce::Rectangle<float> PulsePanel::getPatchBannerRect() const {
    return { 398.0f, 8.0f, 200.0f, 30.0f };
}

juce::Rectangle<float> PulsePanel::getPatchStepRect(bool next) const {
    return next ? juce::Rectangle<float>(620.0f, 8.0f, 22.0f, 30.0f)
                : juce::Rectangle<float>(598.0f, 8.0f, 22.0f, 30.0f);
}

juce::Rectangle<float> PulsePanel::getEditorToggleRect() const {
    return { 654.0f, 8.0f, 78.0f, 30.0f };
}

juce::Rectangle<float> PulsePanel::getTopBtnRect(int idx) const {
    static constexpr float kWidths[5] = { 72.0f, 72.0f, 72.0f, 40.0f, 58.0f };
    float x = 740.0f;
    for (int i = 0; i < idx; ++i) x += kWidths[i] + 6.0f;
    return { x, 8.0f, kWidths[idx], 30.0f };
}

juce::Rectangle<float> PulsePanel::getMasterKnobRect() const {
    return { 1336.0f, 8.0f, 30.0f, 30.0f };
}

juce::Rectangle<float> PulsePanel::getDisplayWindowRect() const {
    return { 268.0f, 156.0f, 142.0f, 82.0f };
}

juce::Rectangle<float> PulsePanel::getHwButtonRect(int idx) const {
    switch (idx) {
        case 0: return { 268.0f, 352.0f, 48.0f, 48.0f };  // Round DOWN / Store
        case 1: return { 340.0f, 352.0f, 48.0f, 48.0f };  // Round UP / Compare
        case 2: return { 620.0f, 146.0f, 44.0f, 114.0f }; // Tall capsule MODE / Dump
        default: return { 618.0f, 352.0f, 48.0f, 48.0f }; // Cyan round SHIFT
    }
}

juce::Rectangle<float> PulsePanel::getMatrixRowRect(int row) const {
    return { 716.0f, 72.0f + float(row) * 43.0f, 666.0f, 34.0f };
}

juce::Point<float> PulsePanel::getRowLedCenter(int row) const {
    return { 696.0f, getMatrixRowRect(row).getCentreY() };
}

juce::Rectangle<float> PulsePanel::getMatrixCellRect(int row, int col) const {
    const auto rr = getMatrixRowRect(row);
    const float colW = rr.getWidth() / 6.0f;
    return { rr.getX() + float(col) * colW, rr.getY(), colW, rr.getHeight() };
}

juce::Rectangle<float> PulsePanel::getPotRect(int col) const {
    const auto cell = getMatrixCellRect(5, col);
    return { cell.getX(), 340.0f, cell.getWidth(), 136.0f };
}

juce::Rectangle<float> PulsePanel::getTelemetryRect() const {
    return { 56.0f, 494.0f, 1328.0f, 60.0f };
}

juce::Rectangle<float> PulsePanel::getPitchWheelRect() const {
    return { 82.0f, 608.0f, 54.0f, 152.0f };
}

juce::Rectangle<float> PulsePanel::getModWheelRect() const {
    return { 164.0f, 608.0f, 54.0f, 152.0f };
}

juce::Rectangle<float> PulsePanel::getKeyboardRect() const {
    return { 262.0f, 578.0f, 1122.0f, 218.0f };
}

bool PulsePanel::cellHasPage2(int row, int col) const {
    const auto& m = matrixCellMeta(row, col, snap_.usingPulsePlus);
    if (row == 1 && col == 4) return snap_.usingPulsePlus;
    if (row == 2) return true; // ENV1 / ENV2
    return m.p2Silk != nullptr;
}

PulsePanel::UpperKnobInfo PulsePanel::getUpperKnobInfo(int row, int col, bool page2) const {
    UpperKnobInfo info;
    const int r = std::clamp(row, 0, 5);
    const int c = std::clamp(col, 0, 5);
    const auto& meta = matrixCellMeta(r, c, snap_.usingPulsePlus);
    const bool hideExt = (r == 1 && c == 4 && page2 && !snap_.usingPulsePlus);
    info.label = (page2 && !hideExt) ? meta.p2Short : meta.p1Short;

    const int maxModSlot = snap_.usingPulsePlus ? 4 : 3;
    const int modSlot = std::min(int(snap_.hw.patchRam[0x4E]), maxModSlot);
    info.paramId = pulseparams::matrixCellParam(r, c, page2, snap_.usingPulsePlus, modSlot);
    if (info.paramId != pulseparams::ParamId::Count) {
        const auto& s = pulseparams::spec(info.paramId);
        info.rawVal = snap_.getParamValue(info.paramId);
        info.norm01 = pulseparams::paramToNorm(s, info.rawVal);
        info.bipolar = s.bipolar;
        info.valueStr = pulseparams::formatValue(s, info.rawVal);
        return info;
    }

    if (r == 3 && c == 2) {
        info.rawVal = modSlot;
        info.norm01 = float(modSlot) / float(maxModSlot);
        info.valueStr = modSlot == 4 ? juce::String("CV2") : "M" + juce::String(modSlot + 1);
        return info;
    }

    info.rawVal = int(snap_.pots[size_t(c)] >> 1);
    info.norm01 = float(snap_.pots[size_t(c)]) / 255.0f;
    info.valueStr = (r == 3 && c == 5 && modSlot == 4) ? juce::String("CV2") : juce::String(info.rawVal);
    return info;
}

// --- Chassis, Rack Ears, and Lower Keyboard Cheeks ---

void PulsePanel::drawChassisAndEars(juce::Graphics& g) const {
    g.fillAll(juce::Colour(pal::kBgOuter));

    // Upper 2U Nextel slate-navy rack faceplate
    const juce::Rectangle<float> plate(44.0f, 46.0f, float(kLogicalW) - 88.0f, 438.0f);
    juce::ColourGradient plateGrad(juce::Colour(pal::kNextelTop), 0.0f, plate.getY(),
                                   juce::Colour(pal::kNextelBot), 0.0f, plate.getBottom(), false);
    plateGrad.addColour(0.45, juce::Colour(pal::kNextelMid));
    g.setGradientFill(plateGrad);
    g.fillRect(plate);

    // Overhead studio softlight sheen across Nextel panel
    juce::ColourGradient spot(juce::Colour(0x16B8D4F8), float(kLogicalW) * 0.42f, 80.0f,
                              juce::Colour(0x00000000), float(kLogicalW) * 0.42f, 520.0f, true);
    g.setGradientFill(spot);
    g.fillRect(plate);

    // Lower telemetry + keyboard Nextel housing
    const juce::Rectangle<float> deck(44.0f, 484.0f, float(kLogicalW) - 88.0f, float(kCompactH) - 484.0f);
    juce::ColourGradient deckGrad(juce::Colour(pal::kDeckTop), 0.0f, deck.getY(),
                                  juce::Colour(pal::kDeckBot), 0.0f, deck.getBottom(), false);
    g.setGradientFill(deckGrad);
    g.fillRect(deck);

    // Cached fine Nextel powder-coat grain tiled over faceplate & performance deck
    if (nextelTile_.isValid()) {
        g.setTiledImageFill(nextelTile_, 0, 0, 1.0f);
        g.fillRect(44.0f, 46.0f, float(kLogicalW) - 88.0f, float(kCompactH) - 46.0f);
    }

    // Crisp horizontal machined seam between 2U rack faceplate and lower keyboard unit
    g.setColour(juce::Colour(0xFF090C11));
    g.fillRect(0.0f, 483.0f, float(kLogicalW), 3.0f);
    g.setColour(juce::Colour(0x24FFFFFF));
    g.drawHorizontalLine(486, 44.0f, float(kLogicalW) - 44.0f);
    g.setColour(juce::Colour(0x26FFFFFF));
    g.drawHorizontalLine(47, 44.0f, float(kLogicalW) - 44.0f);

    // Subtle transition divider between telemetry strip and keyboard deck
    g.setColour(juce::Colour(0xFF0A0E14));
    g.drawHorizontalLine(564, 44.0f, float(kLogicalW) - 44.0f);
    g.setColour(juce::Colour(0x18FFFFFF));
    g.drawHorizontalLine(565, 44.0f, float(kLogicalW) - 44.0f);

    // Left & right 2U rack ears (upper) + smooth beveled side cheeks (lower)
    auto drawSideRails = [&](float x, bool isLeft) {
        // Upper 2U rack ear
        const juce::Rectangle<float> ear(x, 46.0f, 44.0f, 437.0f);
        juce::ColourGradient earGrad(juce::Colour(pal::kRackEarLight), x, 46.0f,
                                     juce::Colour(pal::kRackEarDark), x + 44.0f, 46.0f, false);
        g.setGradientFill(earGrad);
        g.fillRect(ear);

        // 2 authentic EIA 2U slotted rack mounting holes (top & bottom)
        const float slotYs[2] = { 74.0f, 456.0f };
        for (float sy : slotYs) {
            const juce::Rectangle<float> slot(x + 11.0f, sy - 6.5f, 22.0f, 13.0f);
            g.setColour(juce::Colour(0xFF07090D));
            g.fillRoundedRectangle(slot, 6.5f);
            g.setColour(juce::Colour(0x2CFFFFFF));
            g.drawRoundedRectangle(slot, 6.5f, 1.0f);
            // Machined inner rim shadow
            g.setColour(juce::Colour(0x55000000));
            g.drawRoundedRectangle(slot.reduced(1.0f), 5.5f, 1.0f);
        }

        // Lower beveled keyboard end cheek (smooth industrial gunmetal-slate)
        const juce::Rectangle<float> cheek(x, 486.0f, 44.0f, float(kCompactH) - 486.0f);
        juce::ColourGradient cheekGrad(juce::Colour(isLeft ? 0xFF232C3B : 0xFF141B25), x, 486.0f,
                                       juce::Colour(isLeft ? 0xFF141B25 : 0xFF232C3B), x + 44.0f, 486.0f, false);
        g.setGradientFill(cheekGrad);
        g.fillRect(cheek);
        g.setColour(juce::Colour(0x22FFFFFF));
        g.drawHorizontalLine(487, x + 1.0f, x + 43.0f);

        // Recessed inner seam separating side rails from main faceplate
        const float seamX = isLeft ? 44.0f : float(kLogicalW) - 44.0f;
        g.setColour(juce::Colour(0xFF080B10));
        g.drawVerticalLine(int(seamX), 46.0f, float(kCompactH));
        g.setColour(juce::Colour(0x20FFFFFF));
        g.drawVerticalLine(int(seamX + (isLeft ? 1.0f : -1.0f)), 46.0f, float(kCompactH));
    };
    drawSideRails(0.0f, true);
    drawSideRails(float(kLogicalW) - 44.0f, false);
}

// --- Top VSTi Utility Header Bar ---

void PulsePanel::drawTopHeaderBar(juce::Graphics& g) const {
    const juce::Rectangle<float> bar(0.0f, 0.0f, float(kLogicalW), 46.0f);
    juce::ColourGradient barGrad(juce::Colour(pal::kHeaderTop), 0.0f, 0.0f,
                                 juce::Colour(pal::kHeaderBot), 0.0f, 46.0f, false);
    g.setGradientFill(barGrad);
    g.fillRect(bar);
    g.setColour(juce::Colour(0xFF06080C));
    g.drawHorizontalLine(45, 0.0f, float(kLogicalW));

    // Geometric "OPENAM-PULSE" title with signature coral "AM" accent
    const juce::Font titleFont(juce::FontOptions(17.5f, juce::Font::bold));
    g.setFont(titleFont);
    const juce::String sOpen("OPEN");
    const juce::String sAm("AM");
    const juce::String sPulse("-PULSE");
    const float wOpen = juce::GlyphArrangement::getStringWidth(titleFont, sOpen);
    const float wAm = juce::GlyphArrangement::getStringWidth(titleFont, sAm);
    const float tx = 20.0f;
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.drawText(sOpen, tx, 10.0f, wOpen + 4.0f, 26.0f, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(pal::kCoral));
    g.drawText(sAm, tx + wOpen, 10.0f, wAm + 4.0f, 26.0f, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.drawText(sPulse, tx + wOpen + wAm, 10.0f, 110.0f, 26.0f, juce::Justification::centredLeft, false);

    // Segmented Firmware Switcher (PULSE 2.01 | PULSE+ 2.01)
    const auto rStd = getFwPillRect(false);
    const auto rPlus = getFwPillRect(true);
    const juce::Rectangle<float> pillBg(rStd.getX() - 2.0f, rStd.getY() - 2.0f,
                                        rPlus.getRight() - rStd.getX() + 4.0f, rStd.getHeight() + 4.0f);
    g.setColour(juce::Colour(0xFF0B0F16));
    g.fillRoundedRectangle(pillBg, 6.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(pillBg, 6.0f, 1.0f);

    auto drawFwSeg = [&](juce::Rectangle<float> r, const char* txt, bool active, bool available, bool hov) {
        if (active) {
            juce::ColourGradient ag(juce::Colour(0xFF3E292A), r.getX(), r.getY(),
                                    juce::Colour(0xFF251B21), r.getX(), r.getBottom(), false);
            g.setGradientFill(ag);
            g.fillRoundedRectangle(r, 4.5f);
            g.setColour(juce::Colour(pal::kCoral));
            g.drawRoundedRectangle(r, 4.5f, 1.15f);
        }
        if (!active && hov && available) {
            g.setColour(juce::Colour(0xFF1F2836));
            g.fillRoundedRectangle(r, 4.5f);
        }
        g.setColour(active ? juce::Colours::white
                           : (available ? juce::Colour(pal::kSilkMid) : juce::Colour(0xFF475264)));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(txt, r, juce::Justification::centred, false);
    };
    drawFwSeg(rStd,  "PULSE 2.01",  !snap_.usingPulsePlus, snap_.hasPulseRom,     hoverFwPill_ == 0);
    drawFwSeg(rPlus, "PULSE+ 2.01",  snap_.usingPulsePlus, snap_.hasPulsePlusRom, hoverFwPill_ == 1);

    // Centered Patch Browser Bar ("P41 · Factory ROM  < >")
    const auto pr = getPatchBannerRect();
    const auto prevR = getPatchStepRect(false);
    const auto nextR = getPatchStepRect(true);
    const juce::Rectangle<float> fullPatch(pr.getX(), pr.getY(), nextR.getRight() - pr.getX(), pr.getHeight());
    g.setColour(juce::Colour(0xFF0B0F16));
    g.fillRoundedRectangle(fullPatch, 5.0f);
    g.setColour(juce::Colour(hoverPatchBanner_ ? pal::kCoral : pal::kHairline));
    g.drawRoundedRectangle(fullPatch, 5.0f, 1.0f);

    if (hoverPatchStep_ == 0) {
        g.setColour(juce::Colour(0xFF222D3D));
        g.fillRect(prevR.reduced(1.0f));
    }
    if (hoverPatchStep_ == 1) {
        g.setColour(juce::Colour(0xFF222D3D));
        g.fillRoundedRectangle(nextR.reduced(1.0f), 4.0f);
    }
    g.setColour(juce::Colour(pal::kHairline));
    g.drawVerticalLine(int(prevR.getX()), pr.getY() + 4.0f, pr.getBottom() - 4.0f);
    g.drawVerticalLine(int(nextR.getX()), pr.getY() + 4.0f, pr.getBottom() - 4.0f);

    const juce::String patchName = proc_.getActivePatchDisplayName()
        .replace(" - ", juce::String(juce::CharPointer_UTF8("  \xC2\xB7  ")));
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText(patchName, pr.reduced(10.0f, 0.0f), juce::Justification::centredLeft, true);

    // Crisp vector < and > chevrons
    auto drawStepArrow = [&](juce::Rectangle<float> sr, bool right, bool hov) {
        juce::Path p;
        const float cx = sr.getCentreX();
        const float cy = sr.getCentreY();
        const float dir = right ? 1.0f : -1.0f;
        p.startNewSubPath(cx - dir * 2.5f, cy - 4.0f);
        p.lineTo(cx + dir * 2.5f, cy);
        p.lineTo(cx - dir * 2.5f, cy + 4.0f);
        g.setColour(juce::Colour(hov ? pal::kSilkWhite : pal::kSilkMid));
        g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    };
    drawStepArrow(prevR, false, hoverPatchStep_ == 0);
    drawStepArrow(nextR, true,  hoverPatchStep_ == 1);

    // Additive Full Parameter Editor Toggle Button
    {
        const auto er = getEditorToggleRect();
        const bool active = editorExpanded_;
        const bool hov = hoverEditorToggle_;
        uint32_t topHex = hov ? 0xFF2B3647 : 0xFF1D2532;
        if (active) topHex = hov ? 0xFF4C3031 : 0xFF3E292A;
        juce::ColourGradient eg(
            juce::Colour(topHex),
            er.getX(), er.getY(),
            juce::Colour(active ? 0xFF241920 : 0xFF131922),
            er.getX(), er.getBottom(), false);
        g.setGradientFill(eg);
        g.fillRoundedRectangle(er, 4.5f);
        uint32_t borderHex = hov ? pal::kHairlineLit : pal::kHairline;
        if (active) borderHex = pal::kCoral;
        g.setColour(juce::Colour(borderHex));
        g.drawRoundedRectangle(er, 4.5f, active ? 1.15f : 1.0f);

        g.setColour(juce::Colour(active ? pal::kCoralBright : pal::kSilkWhite));
        g.setFont(juce::FontOptions(9.8f, juce::Font::bold));
        g.drawText("EDITOR", er.withTrimmedRight(15.0f).withTrimmedLeft(4.0f),
                   juce::Justification::centred, false);

        // Crisp vector expand/collapse chevron
        const float cx = er.getRight() - 11.0f;
        const float cy = er.getCentreY();
        const float dir = active ? -1.0f : 1.0f;
        juce::Path chev;
        chev.startNewSubPath(cx - 3.5f, cy - dir * 1.8f);
        chev.lineTo(cx, cy + dir * 2.2f);
        chev.lineTo(cx + 3.5f, cy - dir * 1.8f);
        g.strokePath(chev, juce::PathStrokeType(1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }

    // Utility Action Buttons
    static constexpr const char* kBtnLabels[5] = { "LOAD ROM", "LOAD .SYX", "SAVE .SYX", "P.rn", "REBOOT" };
    for (int i = 0; i < 5; ++i) {
        const auto r = getTopBtnRect(i);
        const bool isRnd = (i == 3);
        const bool hov = (hoverTopBtn_ == i);
        juce::ColourGradient bg(juce::Colour(hov ? 0xFF2B3647 : 0xFF1D2532), r.getX(), r.getY(),
                                juce::Colour(0xFF131922), r.getX(), r.getBottom(), false);
        g.setGradientFill(bg);
        g.fillRoundedRectangle(r, 4.5f);
        g.setColour(juce::Colour(isRnd ? pal::kCoral : (hov ? pal::kHairlineLit : pal::kHairline)));
        g.drawRoundedRectangle(r, 4.5f, 1.0f);
        g.setColour(juce::Colour(isRnd ? pal::kCoralBright : pal::kSilkWhite));
        g.setFont(juce::FontOptions(9.6f, juce::Font::bold));
        g.drawText(kBtnLabels[i], r, juce::Justification::centred, false);
    }

    // Live Hardware Status Indicator (68HC11E1)
    drawJewelLed(g, { 1094.0f, 23.0f }, 4.2f, snap_.hw.bootComplete,
                 juce::Colour(pal::kEmerald), juce::Colour(0xFF3A2416));
    g.setColour(snap_.hw.bootComplete ? juce::Colour(pal::kSilkMid) : juce::Colour(pal::kAmber));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText(snap_.hw.bootComplete ? "68HC11E1" : "NO ROM", 1105, 14, 72, 18,
               juce::Justification::centredLeft, false);

    // Stereo LED Level Meter
    drawStereoMeters(g, { 1184.0f, 11.0f, 112.0f, 24.0f });

    // Master Output Knob + Live dB Telemetry
    g.setColour(juce::Colour(pal::kSilkMid));
    g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
    g.drawText("OUT", 1302, 14, 28, 18, juce::Justification::centredRight, false);

    const auto mr = getMasterKnobRect();
    const float cx = mr.getCentreX();
    const float cy = mr.getCentreY();
    const float rad = 11.5f;
    const float norm = std::clamp(snap_.masterGain / 1.5f, 0.0f, 1.0f);
    const float ang = -2.356f + norm * 4.712f;

    juce::Path arcBg, arcVal;
    arcBg.addCentredArc(cx, cy, rad + 3.2f, rad + 3.2f, 0.0f, -2.356f, 2.356f, true);
    g.setColour(juce::Colour(0xFF2A3444));
    g.strokePath(arcBg, juce::PathStrokeType(1.8f));
    arcVal.addCentredArc(cx, cy, rad + 3.2f, rad + 3.2f, 0.0f, -2.356f, ang, true);
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.strokePath(arcVal, juce::PathStrokeType(1.8f));

    juce::ColourGradient kg(juce::Colour(0xFF566274), cx - 5.0f, cy - 6.0f,
                            juce::Colour(0xFF202733), cx + 6.0f, cy + 7.0f, false);
    g.setGradientFill(kg);
    g.fillEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    g.setColour(juce::Colour(0xFF6A778C));
    g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 0.9f);
    g.setColour(juce::Colours::white);
    g.drawLine(cx + std::sin(ang) * 3.0f, cy - std::cos(ang) * 3.0f,
               cx + std::sin(ang) * (rad - 1.8f), cy - std::cos(ang) * (rad - 1.8f), 1.8f);

    const float db = (snap_.masterGain > 0.001f) ? (20.0f * std::log10(snap_.masterGain)) : -60.0f;
    const juce::String dbStr = (db <= -59.0f) ? "-inf dB" : juce::String::formatted("%.1f dB", db);
    g.setColour(juce::Colour(pal::kSilkMid));
    g.setFont(juce::FontOptions(9.5f, juce::Font::plain));
    g.drawText(dbStr, 1372, 14, 54, 18, juce::Justification::centredLeft, false);
}

void PulsePanel::drawStereoMeters(juce::Graphics& g, juce::Rectangle<float> r) const {
    g.setColour(juce::Colour(0xFF0A0E14));
    g.fillRoundedRectangle(r, 3.5f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 3.5f, 0.9f);

    const float levels[2] = {
        std::clamp(snap_.peakL * snap_.masterGain * 1.45f, 0.0f, 1.0f),
        std::clamp(snap_.peakR * snap_.masterGain * 1.45f, 0.0f, 1.0f)
    };
    static constexpr const char* kCh[2] = { "L", "R" };
    constexpr int kSegs = 14;
    const float barX = r.getX() + 16.0f;
    const float barW = r.getWidth() - 21.0f;
    const float segW = (barW - float(kSegs - 1) * 1.8f) / float(kSegs);

    for (int ch = 0; ch < 2; ++ch) {
        const float y = r.getY() + 4.0f + float(ch) * 9.5f;
        g.setColour(juce::Colour(pal::kSilkDim));
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText(kCh[ch], int(r.getX() + 3), int(y - 1), 11, 8, juce::Justification::centred, false);
        for (int s = 0; s < kSegs; ++s) {
            const float thresh = float(s + 1) / float(kSegs);
            const bool lit = levels[ch] >= (thresh - 0.04f);
            const juce::Colour col = (s >= 12) ? juce::Colour(pal::kLedRed)
                                   : (s >= 9)  ? juce::Colour(pal::kAmber)
                                               : juce::Colour(pal::kEmerald);
            g.setColour(lit ? col : col.withAlpha(0.14f));
            g.fillRoundedRectangle(barX + float(s) * (segW + 1.8f), y, segW, 6.0f, 1.0f);
        }
    }
}

// --- Iconic 1995 Pulse Coral Double-Ellipse MOD SOURCES / DESTINATIONS Chart ---

void PulsePanel::drawModChartOval(juce::Graphics& g) const {
    // Proportions matched tightly to the 1995 Pulse faceplate oval (sleek top arch, generous wings)
    const float cx = 328.0f;
    const float cy = 198.0f;
    const float outerRx = 274.0f;
    const float outerRy = 112.0f;
    const float innerRx = 102.0f;
    const float innerRy = 98.0f;
    const float ribbonBottomY = 134.0f;

    // 1. Curved coral-orange header banners clipped strictly to the upper annulus between ellipses
    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path outerClip;
        outerClip.addEllipse(cx - outerRx, cy - outerRy, outerRx * 2.0f, outerRy * 2.0f);
        g.reduceClipRegion(outerClip);
        g.reduceClipRegion(juce::Rectangle<int>(int(cx - outerRx), int(cy - outerRy),
                                                int(outerRx * 2.0f), int(ribbonBottomY - (cy - outerRy))));

        g.setColour(juce::Colour(pal::kCoral));
        g.fillRect(cx - outerRx, cy - outerRy, outerRx * 2.0f, ribbonBottomY - (cy - outerRy));

        juce::ColourGradient innerBg(juce::Colour(pal::kNextelTop), 0.0f, 46.0f,
                                     juce::Colour(pal::kNextelBot), 0.0f, 484.0f, false);
        innerBg.addColour(0.45, juce::Colour(pal::kNextelMid));
        g.setGradientFill(innerBg);
        g.fillEllipse(cx - innerRx, cy - innerRy, innerRx * 2.0f, innerRy * 2.0f);

        if (nextelTile_.isValid()) {
            juce::Path innerP;
            innerP.addEllipse(cx - innerRx, cy - innerRy, innerRx * 2.0f, innerRy * 2.0f);
            g.reduceClipRegion(innerP);
            g.setTiledImageFill(nextelTile_, 0, 0, 1.0f);
            g.fillEllipse(cx - innerRx, cy - innerRy, innerRx * 2.0f, innerRy * 2.0f);
        }
    }

    // 2. Crisp coral-orange double concentric ellipse strokes
    g.setColour(juce::Colour(pal::kCoral));
    g.drawEllipse(cx - outerRx, cy - outerRy, outerRx * 2.0f, outerRy * 2.0f, 2.2f);
    g.drawEllipse(cx - innerRx, cy - innerRy, innerRx * 2.0f, innerRy * 2.0f, 2.0f);

    // 3. Dark italic-bold banner titles seated cleanly inside the coral crescent wings
    g.setColour(juce::Colour(0xFF151C26));
    g.setFont(juce::FontOptions(12.6f, juce::Font::bold | juce::Font::italic));
    g.drawText("MOD SOURCES",  120, 112, 134, 18, juce::Justification::centred, false);
    g.drawText("DESTINATIONS", 404, 112, 134, 18, juce::Justification::centred, false);

    // 4. Razor-sharp MOD SOURCES & DESTINATIONS reference tables with zero ellipse collisions
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.setFont(juce::FontOptions(8.9f, juce::Font::plain));
    const float yStart = 148.0f;
    const float lineH = 11.6f;

    for (int i = 0; i < 7; ++i) {
        g.drawText(kModSourcesLeft[i], 90, int(yStart + float(i) * lineH), 70, 12,
                   juce::Justification::centredLeft, false);
    }
    for (int i = 0; i < 9; ++i) {
        g.drawText(kModSourcesRight[i], 155, int(yStart + float(i) * lineH), 68, 12,
                   juce::Justification::centredLeft, false);
    }
    for (int i = 0; i < 9; ++i) {
        g.drawText(kModDestsLeft[i], 442, int(yStart + float(i) * lineH), 72, 12,
                   juce::Justification::centredLeft, false);
    }
    for (int i = 0; i < 7; ++i) {
        g.drawText(kModDestsRight[i], 510, int(yStart + float(i) * lineH), 74, 12,
                   juce::Justification::centredLeft, false);
    }
}

void PulsePanel::drawMitered7SegDigit(juce::Graphics& g, juce::Rectangle<float> r, uint8_t seg) const {
    const auto b = r.reduced(r.getWidth() * 0.14f, r.getHeight() * 0.12f);
    const float w = b.getWidth();
    const float h = b.getHeight();
    const float t = std::max(4.0f, w * 0.16f);
    const float halfT = t * 0.5f;
    const float gap = 1.4f;
    const float x = b.getX();
    const float y = b.getY();
    const float ym = y + h * 0.5f;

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

    const float hLen = w - t - gap * 2.0f;
    const float vLen = h * 0.5f - t * 0.5f - gap * 2.0f;

    juce::Path segs[7] = {
        makeHBar(x + halfT + gap, y + halfT, hLen),
        makeVBar(x + w - halfT,   y + halfT + gap, vLen),
        makeVBar(x + w - halfT,   ym + gap, vLen),
        makeHBar(x + halfT + gap, y + h - halfT, hLen),
        makeVBar(x + halfT,       ym + gap, vLen),
        makeVBar(x + halfT,       y + halfT + gap, vLen),
        makeHBar(x + halfT + gap, ym, hLen)
    };

    const auto xform = juce::AffineTransform::translation(-b.getCentreX(), -b.getCentreY())
                           .sheared(-0.11f, 0.0f)
                           .translated(b.getCentreX(), b.getCentreY());

    for (int i = 0; i < 7; ++i) {
        segs[i].applyTransform(xform);
        const bool on = (seg & (1u << i)) != 0;
        if (on) {
            g.setColour(juce::Colour(0x28FF2214));
            g.strokePath(segs[i], juce::PathStrokeType(6.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(juce::Colour(0x55FF3320));
            g.strokePath(segs[i], juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(juce::Colour(0xFFFF3626));
            g.fillPath(segs[i]);
            g.setColour(juce::Colour(0x66FFD4BE));
            g.strokePath(segs[i], juce::PathStrokeType(0.8f));
            continue;
        }
        g.setColour(juce::Colour(0xFF281316));
        g.fillPath(segs[i]);
    }

    juce::Point<float> dpC(b.getRight() + 3.0f, b.getBottom() - halfT);
    dpC.applyTransform(xform);
    const bool dpOn = (seg & 0x80) != 0;
    if (dpOn) {
        g.setColour(juce::Colour(0x50FF2818));
        g.fillEllipse(dpC.x - 5.5f, dpC.y - 5.5f, 11.0f, 11.0f);
        g.setColour(juce::Colour(0xFFFF3D2B));
        g.fillEllipse(dpC.x - 2.6f, dpC.y - 2.6f, 5.2f, 5.2f);
        return;
    }
    g.setColour(juce::Colour(0xFF281316));
    g.fillEllipse(dpC.x - 2.2f, dpC.y - 2.2f, 4.4f, 4.4f);
}

void PulsePanel::draw7SegDisplay(juce::Graphics& g) const {
    const auto dr = getDisplayWindowRect();

    // Recessed smoked acrylic bezel inside inner oval
    g.setColour(juce::Colour(0xFF0A0D12));
    g.fillRoundedRectangle(dr.expanded(3.0f), 6.0f);
    juce::ColourGradient winGrad(juce::Colour(0xFF190A0D), dr.getX(), dr.getY(),
                                 juce::Colour(0xFF0C0507), dr.getX(), dr.getBottom(), false);
    g.setGradientFill(winGrad);
    g.fillRoundedRectangle(dr, 4.0f);

    const float padX = 8.0f;
    const float dw = (dr.getWidth() - padX * 2.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        drawMitered7SegDigit(g, { dr.getX() + padX + float(i) * dw, dr.getY() + 6.0f, dw, dr.getHeight() - 12.0f },
                             snap_.hw.segDigits[size_t(i)]);
    }

    // Subtle smoked acrylic diagonal glass reflection
    juce::Path gloss;
    gloss.startNewSubPath(dr.getX(), dr.getY());
    gloss.lineTo(dr.getRight(), dr.getY());
    gloss.lineTo(dr.getX() + dr.getWidth() * 0.58f, dr.getY() + dr.getHeight() * 0.48f);
    gloss.lineTo(dr.getX(), dr.getY() + dr.getHeight() * 0.48f);
    gloss.closeSubPath();
    juce::ColourGradient sheen(juce::Colour(0x16FFFFFF), dr.getX(), dr.getY(),
                               juce::Colour(0x00FFFFFF), dr.getX(), dr.getY() + dr.getHeight() * 0.48f, false);
    g.setGradientFill(sheen);
    g.fillPath(gloss);

    g.setColour(hoverDisplay_ ? juce::Colour(pal::kCoralBright) : juce::Colour(0xFF3E495A));
    g.drawRoundedRectangle(dr, 4.0f, hoverDisplay_ ? 1.6f : 1.0f);

    // Authentic MIDI LED right to the left of the 3-digit readout inside the inner oval
    drawJewelLed(g, { 244.0f, 193.0f }, 4.6f, snap_.hw.midiLed,
                 juce::Colour(pal::kLedRed), juce::Colour(0xFF2E1618));
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.drawText("MIDI", 226, 204, 36, 12, juce::Justification::centred, false);
}

// --- Authentic Vector Pulse / Pulse+ Spike Logo & OPENAM Brand Badge ---

void PulsePanel::drawPulseLogo(juce::Graphics& g) const {
    // Iconic coral-orange vertical pulse-spike waveform rising through stylized "Pulse" / "Pulse+"
    juce::Path spike;
    spike.startNewSubPath(92.0f, 430.0f);
    spike.lineTo(116.0f, 430.0f);
    spike.lineTo(123.5f, 342.0f);
    spike.lineTo(130.5f, 426.0f);
    spike.lineTo(136.5f, 415.0f);
    spike.lineTo(142.0f, 429.0f);
    spike.lineTo(194.0f, 429.0f);

    g.setColour(juce::Colour(0x30FF6D42));
    g.strokePath(spike, juce::PathStrokeType(5.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(pal::kCoral));
    g.strokePath(spike, juce::PathStrokeType(2.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

    // Flowing italic "Pulse" aligned tightly with the spike stem
    g.setColour(juce::Colour(pal::kSilkWhite));
    g.setFont(juce::FontOptions(juce::Font::getDefaultSerifFontName(), 34.0f, juce::Font::bold | juce::Font::italic));
    g.drawText("Pulse", 123, 391, 114, 38, juce::Justification::centredLeft, false);

    // Sweeping white underline stroke matching the hardware silkscreen
    juce::Path swoosh;
    swoosh.startNewSubPath(118.0f, 427.0f);
    swoosh.quadraticTo(164.0f, 422.5f, 206.0f, 427.5f);
    g.setColour(juce::Colour(0xCCEDF1F7));
    g.strokePath(swoosh, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Sleek authentic white oval "+" emblem when Pulse+ firmware is active
    if (snap_.usingPulsePlus) {
        const juce::Rectangle<float> plusOval(189.0f, 391.0f, 22.0f, 10.0f);
        g.setColour(juce::Colour(pal::kSilkWhite));
        g.fillEllipse(plusOval);
        g.setColour(juce::Colour(pal::kNextelMid));
        g.drawLine(plusOval.getCentreX() - 3.6f, plusOval.getCentreY(),
                   plusOval.getCentreX() + 3.6f, plusOval.getCentreY(), 1.7f);
        g.drawLine(plusOval.getCentreX(), plusOval.getCentreY() - 3.0f,
                   plusOval.getCentreX(), plusOval.getCentreY() + 3.0f, 1.7f);
    }

    g.setColour(juce::Colour(pal::kSilkWhite));
    g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
    g.drawText("S Y N T H E S I Z E R", 92, 439, 134, 14, juce::Justification::centredLeft, false);
}

void PulsePanel::drawBrandLogo(juce::Graphics& g) const {
    const juce::Rectangle<float> r(401.0f, 444.0f, 202.0f, 22.0f);
    const juce::Font f(juce::FontOptions(14.0f, juce::Font::bold));
    g.setFont(f);
    const juce::String sOpen("OPEN");
    const juce::String sAm("AM");
    const float wOpen = juce::GlyphArrangement::getStringWidth(f, sOpen);
    const float wAm = juce::GlyphArrangement::getStringWidth(f, sAm);
    const float sx = r.getCentreX() - (wOpen + wAm) * 0.5f;
    g.setColour(juce::Colour(0xFFE6ECF4));
    g.drawText(sOpen, sx, r.getY(), wOpen + 2.0f, r.getHeight(), juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(pal::kCoral));
    g.drawText(sAm, sx + wOpen, r.getY(), wAm + 2.0f, r.getHeight(), juce::Justification::centredLeft, false);
}

// --- Iconic Sculpted Hardware Buttons (Round Store/Compare, Tall Mode Capsule, Cyan Shift) ---

void PulsePanel::drawHardwareButtons(juce::Graphics& g) const {
    auto drawRoundMetalBtn = [&](int idx, bool isDownArrow, const char* coralSub) {
        const auto r = getHwButtonRect(idx);
        const bool pressed = (heldHwBtn_ == idx);
        const bool hov = (hoverHwBtn_ == idx);
        const auto cap = pressed ? r.translated(0.0f, 1.5f) : r;

        // Cast shadow & recessed bezel collar
        g.setColour(juce::Colour(0x8805080D));
        g.fillEllipse(r.expanded(2.0f).translated(0.0f, 3.0f));
        g.setColour(juce::Colour(0xFF0A0E14));
        g.fillEllipse(r.expanded(2.5f));

        // Tactile satin slate-grey circular cap with smooth soft-molded dome bevel
        juce::ColourGradient outerG(juce::Colour(hov ? 0xFFA4AEBC : 0xFF919BA9), cap.getX() + 6.0f, cap.getY() + 2.0f,
                                    juce::Colour(0xFF363E4A), cap.getRight() - 4.0f, cap.getBottom(), false);
        g.setGradientFill(outerG);
        g.fillEllipse(cap);

        const auto dish = cap.reduced(3.5f);
        juce::ColourGradient dishG(juce::Colour(pressed ? 0xFF4D5766 : 0xFF7B8595), dish.getCentreX() - 8.0f, dish.getY() + 3.0f,
                                   juce::Colour(hov ? 0xFF6B7586 : 0xFF545E6E), dish.getRight(), dish.getBottom(), true);
        g.setGradientFill(dishG);
        g.fillEllipse(dish);

        juce::ColourGradient rimG(juce::Colour(0x55FFFFFF), cap.getX(), cap.getY(),
                                  juce::Colour(0x00FFFFFF), cap.getX(), cap.getCentreY() + 4.0f, false);
        g.setGradientFill(rimG);
        g.drawEllipse(cap.reduced(0.8f), 1.0f);

        // Crisp white ▲ / ▼ triangle + coral Store / Compare legend underneath
        const float cx = r.getCentreX();
        const float ty = r.getBottom() + 10.0f;
        const float baseY = isDownArrow ? (ty - 3.5f) : (ty + 4.5f);
        const float tipY = isDownArrow ? (ty + 4.5f) : (ty - 3.5f);
        juce::Path tri;
        tri.startNewSubPath(cx - 5.5f, baseY);
        tri.lineTo(cx + 5.5f, baseY);
        tri.lineTo(cx, tipY);
        tri.closeSubPath();
        g.setColour(juce::Colour(pal::kSilkWhite));
        g.fillPath(tri);

        g.setColour(juce::Colour(pal::kCoral));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(coralSub, int(cx - 32.0f), int(r.getBottom() + 19.0f), 64, 14,
                   juce::Justification::centred, false);
    };

    drawRoundMetalBtn(0, true,  "Store");
    drawRoundMetalBtn(1, false, "Compare");

    // Tall vertical stadium/capsule MODE / Dump button
    {
        const auto r = getHwButtonRect(2);
        const bool pressed = (heldHwBtn_ == 2);
        const bool hov = (hoverHwBtn_ == 2);
        const auto cap = pressed ? r.translated(0.0f, 1.5f) : r;
        const float rad = r.getWidth() * 0.5f;

        g.setColour(juce::Colour(0x8805080D));
        g.fillRoundedRectangle(r.expanded(2.0f).translated(0.0f, 3.0f), rad + 2.0f);
        g.setColour(juce::Colour(0xFF0A0E14));
        g.fillRoundedRectangle(r.expanded(2.5f), rad + 2.5f);

        juce::ColourGradient outerG(juce::Colour(hov ? 0xFFA5AFBD : 0xFF919BAA), cap.getX(), cap.getY(),
                                    juce::Colour(0xFF353E4B), cap.getRight(), cap.getBottom(), false);
        g.setGradientFill(outerG);
        g.fillRoundedRectangle(cap, rad);

        const auto inner = cap.reduced(3.5f);
        juce::ColourGradient innerG(juce::Colour(pressed ? 0xFF4F5968 : 0xFF7F8999), inner.getX(), inner.getY(),
                                    juce::Colour(hov ? 0xFF697383 : 0xFF566070), inner.getRight(), inner.getBottom(), false);
        g.setGradientFill(innerG);
        g.fillRoundedRectangle(inner, inner.getWidth() * 0.5f);

        juce::ColourGradient rimG(juce::Colour(0x52FFFFFF), cap.getX(), cap.getY(),
                                  juce::Colour(0x00FFFFFF), cap.getX(), cap.getCentreY(), false);
        g.setGradientFill(rimG);
        g.drawRoundedRectangle(cap.reduced(0.8f), rad - 0.8f, 1.0f);

        g.setColour(juce::Colour(pal::kSilkWhite));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("Mode", int(r.getCentreX() - 28.0f), int(r.getBottom() + 8.0f), 56, 14,
                   juce::Justification::centred, false);
        g.setColour(juce::Colour(pal::kCoral));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("Dump", int(r.getCentreX() - 28.0f), int(r.getBottom() + 22.0f), 56, 14,
                   juce::Justification::centred, false);
    }

    // Iconic round vibrant CYAN-BLUE SHIFT button!
    {
        const auto r = getHwButtonRect(3);
        const bool lit = snap_.hw.shiftPage2;
        const bool pressed = (heldHwBtn_ == 3);
        const bool hov = (hoverHwBtn_ == 3);
        const auto cap = pressed ? r.translated(0.0f, 1.5f) : r;

        if (lit) {
            juce::ColourGradient aura(juce::Colour(0x5522C4F6), r.getCentreX(), r.getCentreY(),
                                      juce::Colour(0x0022C4F6), r.getCentreX() + 38.0f, r.getCentreY() + 38.0f, true);
            g.setGradientFill(aura);
            g.fillEllipse(r.expanded(14.0f));
        }

        g.setColour(juce::Colour(0x8805080D));
        g.fillEllipse(r.expanded(2.0f).translated(0.0f, 3.0f));
        g.setColour(juce::Colour(0xFF080D14));
        g.fillEllipse(r.expanded(2.5f));

        const juce::Colour topC = lit ? juce::Colour(0xFF3CD4FF)
                                : (hov ? juce::Colour(0xFF2EC0F5) : juce::Colour(pal::kShiftBlueTop));
        const juce::Colour botC = lit ? juce::Colour(0xFF0A7DB0) : juce::Colour(pal::kShiftBlueBot);
        juce::ColourGradient gBlue(topC, cap.getX() + 6.0f, cap.getY() + 4.0f,
                                   botC, cap.getRight() - 4.0f, cap.getBottom(), false);
        g.setGradientFill(gBlue);
        g.fillEllipse(cap);

        const auto dish = cap.reduced(3.5f);
        juce::ColourGradient dishG(juce::Colour(lit ? 0xFF46D9FF : pal::kShiftBlueTop), dish.getCentreX() - 8.0f, dish.getY() + 3.0f,
                                   juce::Colour(lit ? 0xFF0E88BD : pal::kShiftBlueMid), dish.getRight(), dish.getBottom(), true);
        g.setGradientFill(dishG);
        g.fillEllipse(dish);

        juce::ColourGradient rimG(juce::Colour(lit ? 0x90FFFFFF : 0x55FFFFFF), cap.getX(), cap.getY(),
                                  juce::Colour(0x00FFFFFF), cap.getX(), cap.getCentreY() + 6.0f, false);
        g.setGradientFill(rimG);
        g.drawEllipse(cap.reduced(0.8f), lit ? 1.3f : 1.0f);

        g.setColour(juce::Colour(lit ? pal::kCoralBright : pal::kCoral));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("Shift", int(r.getCentreX() - 28.0f), int(r.getBottom() + 10.0f), 56, 14,
                   juce::Justification::centred, false);
    }
}

// --- Authentic 1995 6-Row Parameter Matrix + Vertical Row LEDs ---

void PulsePanel::drawParameterMatrix(juce::Graphics& g) const {
    const int activeRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    const bool page2 = snap_.hw.shiftPage2;

    // 1. Six Vertical Row Jewel LEDs directly left of the matrix rows
    for (int row = 0; row < 6; ++row) {
        const bool isAct = (row == activeRow);
        const bool lit = snap_.hw.rowLeds[row] || isAct;
        const juce::Colour litCol = (isAct && page2) ? juce::Colour(pal::kLedRed) : juce::Colour(pal::kEmerald);
        drawJewelLed(g, getRowLedCenter(row), 5.0f, lit, litCol, juce::Colour(0xFF1A252E));
    }

    // Helper for drawing a framed hardware group box with an inverted slanted tag on its right edge
    auto drawGroupBox = [&](juce::Rectangle<float> box, float tagW, const char* tag,
                            bool active, bool isGlobal, const char* coralSuffix = nullptr) {
        const juce::Colour baseStroke = isGlobal ? juce::Colour(pal::kCoral) : juce::Colour(0xD8E8EEF6);
        const juce::Colour strokeCol = active ? juce::Colour(page2 ? pal::kCoralBright : pal::kCoral) : baseStroke;
        const juce::Colour tagFill = active ? juce::Colour(page2 ? pal::kCoralBright : pal::kCoral)
                                   : (isGlobal ? juce::Colour(pal::kCoral) : juce::Colour(pal::kSilkWhite));
        const juce::Colour tagText = juce::Colour(0xFF151C26);

        if (active) {
            g.setColour(juce::Colour(page2 ? 0x26FF7A52 : 0x1CE6704B));
            g.fillRect(box);
        }
        g.setColour(strokeCol);
        g.drawRect(box, active ? 1.8f : 1.35f);
        drawSlantedTag(g, box, tagW, tag, tagFill, tagText, active ? nullptr : coralSuffix);
    };

    const auto r0 = getMatrixRowRect(0);
    const auto r1 = getMatrixRowRect(1);
    const auto r2 = getMatrixRowRect(2);
    const auto r3 = getMatrixRowRect(3);
    const auto r4 = getMatrixRowRect(4);
    const auto r5 = getMatrixRowRect(5);
    const float colW = r0.getWidth() / 6.0f;
    const float x0 = r0.getX();

    // Subtle full-row ambient tint on active unboxed cells + hover outline
    if (activeRow == 1 || activeRow == 3 || activeRow == 4) {
        const auto ar = getMatrixRowRect(activeRow);
        g.setColour(juce::Colour(page2 ? 0x18FF7A52 : 0x10E6704B));
        g.fillRoundedRectangle(ar.expanded(2.0f, 1.0f), 3.0f);
    }

    // Row 0: [OSC1] (cols 0-1) | L-shaped [OSC2] (cols 2-3 + row1 col2!) | [OSC3] (cols 4-5)
    drawGroupBox({ x0, r0.getY(), colW * 2.0f - 5.0f, r0.getHeight() }, 44.0f, "OSC1", activeRow == 0, false);

    // Iconic L-shaped OSC2 enclosure wrapping Row 0 Cols 2-3 AND dropping down into Row 1 Col 2!
    {
        const float lx = x0 + colW * 2.0f;
        const float rx = x0 + colW * 4.0f - 5.0f;
        const float midX = x0 + colW * 3.0f - 4.0f;
        const float topY = r0.getY();
        const float midY = r0.getBottom();
        const float botY = r1.getBottom();

        juce::Path osc2Box;
        osc2Box.startNewSubPath(lx, topY);
        osc2Box.lineTo(rx, topY);
        osc2Box.lineTo(rx, midY);
        osc2Box.lineTo(midX, midY);
        osc2Box.lineTo(midX, botY);
        osc2Box.lineTo(lx, botY);
        osc2Box.closeSubPath();

        const bool osc2Act = (activeRow == 0);
        if (osc2Act || activeRow == 1) {
            g.setColour(juce::Colour(page2 ? 0x24FF7A52 : 0x1AE6704B));
            const auto hlRect = osc2Act ? juce::Rectangle<float>(lx, topY, rx - lx, r0.getHeight())
                                        : juce::Rectangle<float>(lx, r1.getY(), midX - lx, r1.getHeight());
            g.fillRect(hlRect);
        }
        g.setColour((osc2Act || activeRow == 1) ? juce::Colour(pal::kCoral) : juce::Colour(0xD8E8EEF6));
        g.strokePath(osc2Box, juce::PathStrokeType(osc2Act ? 1.8f : 1.35f));

        drawSlantedTag(g, { lx, topY, rx - lx, r0.getHeight() }, 44.0f, "OSC2",
                       osc2Act ? juce::Colour(pal::kCoral) : juce::Colour(pal::kSilkWhite),
                       juce::Colour(0xFF151C26));
    }

    drawGroupBox({ x0 + colW * 4.0f, r0.getY(), colW * 2.0f, r0.getHeight() }, 44.0f, "OSC3", activeRow == 0, false);

    // Row 1: [MIX] (cols 3-5)
    drawGroupBox({ x0 + colW * 3.0f + 2.0f, r1.getY(), colW * 3.0f - 2.0f, r1.getHeight() }, 40.0f, "MIX", activeRow == 1, false);

    // Row 2: [ENV1/2] (full width cols 0-5)
    drawGroupBox(r2, 56.0f, "ENV1", activeRow == 2, false, "/2");

    // Row 3: [MOD] (cols 2-5)
    drawGroupBox({ x0 + colW * 2.0f, r3.getY(), colW * 4.0f, r3.getHeight() }, 44.0f, "MOD", activeRow == 3, false);

    // Row 4: [ARP] (cols 0-2) | [GLB] in coral-orange (cols 4-5)
    drawGroupBox({ x0, r4.getY(), colW * 3.0f - 6.0f, r4.getHeight() }, 42.0f, "ARP", activeRow == 4, false);
    drawGroupBox({ x0 + colW * 4.0f, r4.getY(), colW * 2.0f, r4.getHeight() }, 42.0f, "GLB", activeRow == 4, true);

    // Row 5: [VCF] (cols 0-3) | [VCA] (cols 4-5)
    drawGroupBox({ x0, r5.getY(), colW * 4.0f - 6.0f, r5.getHeight() }, 42.0f, "VCF", activeRow == 5, false);
    drawGroupBox({ x0 + colW * 4.0f, r5.getY(), colW * 2.0f, r5.getHeight() }, 42.0f, "VCA", activeRow == 5, false);

    // Subtle cell hover affordance so clicking any matrix cell feels crisp & responsive
    if (hoverMatrixRow_ >= 0 && hoverMatrixCol_ >= 0) {
        const auto hr = getMatrixCellRect(hoverMatrixRow_, hoverMatrixCol_).reduced(2.0f, 3.0f);
        g.setColour(juce::Colour(0x20FFFFFF));
        g.fillRoundedRectangle(hr, 2.5f);
    }

    // 2. Crisp Silkscreen Labels positioned harmoniously inside every hardware group box
    auto drawSpanCells = [&](int row, int cStart, int cCount, float spanX, float spanW) {
        const auto rr = getMatrixRowRect(row);
        const float cellW = spanW / float(cCount);
        const bool isAct = (row == activeRow);
        for (int i = 0; i < cCount; ++i) {
            const int col = cStart + i;
            const auto& m = matrixCellMeta(row, col, snap_.usingPulsePlus);
            const char* p2 = m.p2Silk;
            if (row == 1 && col == 4 && !snap_.usingPulsePlus) p2 = nullptr;
            const juce::Rectangle<float> lr(spanX + float(i) * cellW + 5.0f, rr.getY(), cellW - 6.0f, rr.getHeight());
            drawSilkLabel(g, lr, m.p1Silk, p2, isAct, page2);
        }
    };

    // Row 0
    drawSpanCells(0, 0, 2, x0 + 2.0f,                colW * 2.0f - 51.0f);
    drawSpanCells(0, 2, 2, x0 + colW * 2.0f + 2.0f,  colW * 2.0f - 51.0f);
    drawSpanCells(0, 4, 2, x0 + colW * 4.0f + 2.0f,  colW * 2.0f - 46.0f);

    // Row 1
    drawSpanCells(1, 0, 2, x0 + 2.0f,                colW * 2.0f - 4.0f);
    drawSpanCells(1, 2, 1, x0 + colW * 2.0f + 2.0f,  colW - 8.0f);
    drawSpanCells(1, 3, 3, x0 + colW * 3.0f + 4.0f,  colW * 3.0f - 48.0f);

    // Row 2
    drawSpanCells(2, 0, 6, x0 + 2.0f,                r2.getWidth() - 60.0f);

    // Row 3
    drawSpanCells(3, 0, 2, x0 + 2.0f,                colW * 2.0f - 4.0f);
    drawSpanCells(3, 2, 4, x0 + colW * 2.0f + 2.0f,  colW * 4.0f - 48.0f);

    // Row 4
    drawSpanCells(4, 0, 3, x0 + 2.0f,                colW * 3.0f - 50.0f);
    drawSpanCells(4, 3, 1, x0 + colW * 3.0f + 1.0f,  colW - 2.0f);
    drawSpanCells(4, 4, 2, x0 + colW * 4.0f + 2.0f,  colW * 2.0f - 46.0f);

    // Row 5 (weighted VCF columns so Env1 Sens/Velo Sens & Cutoff Mod/Source have generous air!)
    {
        const float vcfX = x0 + 2.0f;
        const float vcfW = colW * 4.0f - 50.0f;
        const float fracs[4] = { 0.235f, 0.295f, 0.275f, 0.195f };
        float cx = vcfX;
        for (int i = 0; i < 4; ++i) {
            const float w = vcfW * fracs[i];
            const auto& m = kMatrix[5][i];
            drawSilkLabel(g, { cx + 4.0f, r5.getY(), w - 4.0f, r5.getHeight() },
                          m.p1Silk, m.p2Silk, activeRow == 5, page2);
            cx += w;
        }
    }
    drawSpanCells(5, 4, 2, x0 + colW * 4.0f + 2.0f,  colW * 2.0f - 46.0f);
}

// --- Iconic Pulse Knobs (1 Signal-Red + 5 Matte Slate-Grey) ---

void PulsePanel::drawPulseKnob(juce::Graphics& g, juce::Rectangle<float> r, float liveNorm01,
                                 const juce::String& shortLabel, const juce::String& valueStr,
                                 bool isRedKnob, bool bipolar, bool hovered, bool dragging,
                                 bool page2Accent) const {
    const float cx = r.getCentreX();
    const float cy = r.getY() + 56.0f;
    const float skirtR = 29.0f;
    const float capR = 22.0f;
    const float startA = -2.356f;
    const float endA = 2.356f;
    const float norm = std::clamp(liveNorm01, 0.0f, 1.0f);
    const float curA = startA + norm * (endA - startA);

    // 1. Delicate radial dial dots around knob (11 clean silkscreen pips)
    for (int i = 0; i <= 10; ++i) {
        const float a = startA + (float(i) / 10.0f) * (endA - startA);
        const bool major = (i == 0 || i == 5 || i == 10);
        const float rad = skirtR + 10.5f;
        const float dotR = major ? 1.7f : 1.1f;
        g.setColour(major ? juce::Colour(pal::kSilkMid) : juce::Colour(0xFF4B576A));
        g.fillEllipse(cx + std::sin(a) * rad - dotR, cy - std::cos(a) * rad - dotR, dotR * 2.0f, dotR * 2.0f);
    }

    // Authentic white min/max reference dots beneath the knob skirt
    for (float ea : { startA, endA }) {
        const float dr = skirtR + 7.5f;
        const float dx = cx + std::sin(ea) * dr;
        const float dy = cy - std::cos(ea) * dr;
        g.setColour(juce::Colour(pal::kSilkWhite));
        g.fillEllipse(dx - 1.9f, dy - 1.9f, 3.8f, 3.8f);
    }

    // 2. Subtle luminous VSTi value arc hugging the knob perimeter
    juce::Path bgArc;
    bgArc.addCentredArc(cx, cy, skirtR + 4.2f, skirtR + 4.2f, 0.0f, startA, endA, true);
    g.setColour(juce::Colour(0xFF283344));
    g.strokePath(bgArc, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float aFrom = bipolar ? 0.0f : startA;
    const float aLow = std::min(aFrom, curA);
    const float aHigh = std::max(aFrom, curA);
    if (aHigh - aLow > 0.01f) {
        juce::Path valArc;
        valArc.addCentredArc(cx, cy, skirtR + 4.2f, skirtR + 4.2f, 0.0f, aLow, aHigh, true);
        const juce::Colour arcCol = isRedKnob ? juce::Colour(0xFFFF4634)
                                  : (page2Accent ? juce::Colour(pal::kCoralBright) : juce::Colour(0xFFD0DEEE));
        g.setColour(arcCol.withAlpha(0.24f));
        g.strokePath(valArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(arcCol);
        g.strokePath(valArc, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 3. Soft directional studio drop shadow cast onto Nextel panel
    g.setColour(juce::Colour(0x9003060A));
    g.fillEllipse(cx - skirtR + 3.0f, cy - skirtR + 7.0f, skirtR * 2.0f, skirtR * 2.0f);

    // 4. Tapered cylindrical knob body (Signal Red for Knob 1, Matte Slate Grey for Knobs 2-6)
    const juce::Colour skirtTop = isRedKnob ? juce::Colour(0xFFD8281D) : juce::Colour(0xFF495464);
    const juce::Colour skirtBot = isRedKnob ? juce::Colour(0xFF6B0D0A) : juce::Colour(0xFF1A202B);
    juce::ColourGradient skirtGrad(skirtTop, cx - skirtR * 0.65f, cy - skirtR * 0.75f,
                                   skirtBot, cx + skirtR * 0.7f, cy + skirtR * 0.85f, false);
    g.setGradientFill(skirtGrad);
    g.fillEllipse(cx - skirtR, cy - skirtR, skirtR * 2.0f, skirtR * 2.0f);

    g.setColour(dragging ? juce::Colour(pal::kCoralBright)
                         : (hovered ? juce::Colour(0x88FFFFFF) : juce::Colour(0x6606090E)));
    g.drawEllipse(cx - skirtR, cy - skirtR, skirtR * 2.0f, skirtR * 2.0f, dragging ? 1.4f : 1.0f);

    // 5. Molded matte top cap with directional top-left studio catchlight (no flat white outline)
    const juce::Colour capTop = isRedKnob ? juce::Colour(0xFFF63D2D) : juce::Colour(0xFF7B8798);
    const juce::Colour capMid = isRedKnob ? juce::Colour(pal::kRedKnobMid) : juce::Colour(0xFF566172);
    const juce::Colour capBot = isRedKnob ? juce::Colour(0xFF9F1611) : juce::Colour(0xFF37404E);
    juce::ColourGradient capGrad(capTop, cx - capR * 0.6f, cy - capR * 0.7f,
                                 capBot, cx + capR * 0.65f, cy + capR * 0.75f, false);
    capGrad.addColour(0.52, capMid);
    g.setGradientFill(capGrad);
    g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

    // Subtle directional rim bevel (bright top-left, fading to transparent bottom-right)
    juce::ColourGradient capRim(juce::Colour(isRedKnob ? 0x55FFFFFF : 0x48FFFFFF), cx - capR, cy - capR,
                                juce::Colour(0x00FFFFFF), cx + capR * 0.3f, cy + capR * 0.3f, false);
    g.setGradientFill(capRim);
    g.drawEllipse(cx - capR + 0.6f, cy - capR + 0.6f, (capR - 0.6f) * 2.0f, (capR - 0.6f) * 2.0f, 1.0f);

    // 6. Crisp white top indicator notch
    const float ix0 = cx + std::sin(curA) * 5.0f;
    const float iy0 = cy - std::cos(curA) * 5.0f;
    const float ix1 = cx + std::sin(curA) * (capR - 1.5f);
    const float iy1 = cy - std::cos(curA) * (capR - 1.5f);
    g.setColour(juce::Colour(0x70000000));
    g.drawLine(ix0 + 1.0f, iy0 + 1.0f, ix1 + 1.0f, iy1 + 1.0f, 3.2f);
    g.setColour(juce::Colours::white);
    g.drawLine(ix0, iy0, ix1, iy1, 2.5f);

    // 7. Ultra-legible inline active parameter + live value readout underneath
    const juce::Rectangle<float> lblRect(r.getX() + 2.0f, cy + skirtR + 15.0f, r.getWidth() - 4.0f, 18.0f);
    const juce::Font fLbl(juce::FontOptions(9.5f, juce::Font::bold));
    const juce::Font fVal(juce::FontOptions(10.0f, juce::Font::bold));
    const juce::String sLbl = shortLabel + " ";
    const float wLbl = juce::GlyphArrangement::getStringWidth(fLbl, sLbl);
    const float wVal = juce::GlyphArrangement::getStringWidth(fVal, valueStr);
    const float sx = lblRect.getCentreX() - (wLbl + wVal) * 0.5f;

    g.setFont(fLbl);
    g.setColour(page2Accent ? juce::Colour(pal::kCoralBright) : juce::Colour(pal::kSilkMid));
    g.drawText(sLbl, sx, lblRect.getY(), wLbl + 2.0f, lblRect.getHeight(), juce::Justification::centredLeft, false);

    g.setFont(fVal);
    g.setColour(dragging ? juce::Colour(pal::kCoralBright) : juce::Colour(pal::kSilkWhite));
    g.drawText(valueStr, sx + wLbl, lblRect.getY(), wVal + 4.0f, lblRect.getHeight(), juce::Justification::centredLeft, false);
}

void PulsePanel::drawKnobsStrip(juce::Graphics& g) const {
    const int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    const bool page2 = snap_.hw.shiftPage2;

    for (int col = 0; col < 6; ++col) {
        const auto info = getUpperKnobInfo(actRow, col, page2);
        float norm01 = info.norm01;
        if (dragPotIdx_ == col && snap_.hw.romLoaded) {
            norm01 = float(snap_.pots[size_t(col)]) / 255.0f;
        }
        drawPulseKnob(g, getPotRect(col), norm01, info.label, info.valueStr,
                        col == 0, info.bipolar, hoverPot_ == col, dragPotIdx_ == col, page2);
    }
}

// --- Recessed Smoked-Glass Analog Voice & 24 dB Transistor Ladder Telemetry Strip ---

void PulsePanel::drawTelemetryStrip(juce::Graphics& g) const {
    const auto r = getTelemetryRect();

    // Recessed smoked-glass bay bezel
    g.setColour(juce::Colour(0xFF070A0F));
    g.fillRoundedRectangle(r.expanded(2.0f), 6.0f);
    juce::ColourGradient bayBg(juce::Colour(0xFF0E141E), r.getX(), r.getY(),
                               juce::Colour(0xFF090D14), r.getX(), r.getBottom(), false);
    g.setGradientFill(bayBg);
    g.fillRoundedRectangle(r, 4.5f);

    // Subtle smoked glass reflection across top third
    juce::ColourGradient sheen(juce::Colour(0x10FFFFFF), r.getX(), r.getY(),
                               juce::Colour(0x00FFFFFF), r.getX(), r.getY() + 20.0f, false);
    g.setGradientFill(sheen);
    g.fillRoundedRectangle(r.reduced(1.0f).withHeight(20.0f), 3.5f);

    // Vertical internal section dividers
    const juce::Rectangle<float> scopeR(r.getX() + 8.0f, r.getY() + 4.0f, 620.0f, r.getHeight() - 8.0f);
    const juce::Rectangle<float> filtR(scopeR.getRight() + 10.0f, r.getY() + 4.0f, 324.0f, r.getHeight() - 8.0f);
    const juce::Rectangle<float> oscR(filtR.getRight() + 10.0f, r.getY() + 4.0f, 224.0f, r.getHeight() - 8.0f);
    const juce::Rectangle<float> modR(oscR.getRight() + 10.0f, r.getY() + 4.0f, r.getRight() - oscR.getRight() - 18.0f, r.getHeight() - 8.0f);

    g.setColour(juce::Colour(0xFF1F2A3A));
    for (float vx : { scopeR.getRight() + 5.0f, filtR.getRight() + 5.0f, oscR.getRight() + 5.0f }) {
        g.drawVerticalLine(int(vx), r.getY() + 6.0f, r.getBottom() - 6.0f);
    }

    // 1. Wide Dual-Trace Triggered Analog Oscilloscope (Coral-Red Left + Soft Amber Right)
    {
        g.setColour(juce::Colour(0x12A0C4E8));
        g.drawHorizontalLine(int(scopeR.getCentreY()), scopeR.getX(), scopeR.getRight());
        for (int i = 1; i < 8; ++i) {
            g.drawVerticalLine(int(scopeR.getX() + scopeR.getWidth() * (float(i) / 8.0f)), scopeR.getY(), scopeR.getBottom());
        }

        juce::Path pL, pR;
        int trig = 0;
        for (int i = 1; i < pulse::PulseAnalogEngine::kScopeSize / 2; ++i) {
            if (snap_.scopeL[size_t(i - 1)] <= 0.0f && snap_.scopeL[size_t(i)] > 0.0f) {
                trig = i;
                break;
            }
        }
        constexpr int kDrawLen = 384;
        float scopeMax = 0.22f;
        for (int i = 0; i < kDrawLen; ++i) {
            const int idx = (trig + i) & (pulse::PulseAnalogEngine::kScopeSize - 1);
            scopeMax = std::max(scopeMax, std::max(std::fabs(snap_.scopeL[size_t(idx)]), std::fabs(snap_.scopeR[size_t(idx)])));
        }
        const float autoGain = std::min(3.0f, 0.84f / scopeMax);
        for (int i = 0; i < kDrawLen; ++i) {
            const int idx = (trig + i) & (pulse::PulseAnalogEngine::kScopeSize - 1);
            const float x = scopeR.getX() + (float(i) / float(kDrawLen - 1)) * scopeR.getWidth();
            const float sL = std::clamp(snap_.scopeL[size_t(idx)] * autoGain, -0.88f, 0.88f);
            const float sR = std::clamp(snap_.scopeR[size_t(idx)] * autoGain, -0.88f, 0.88f);
            const float yL = scopeR.getCentreY() - sL * (scopeR.getHeight() * 0.44f);
            const float yR = scopeR.getCentreY() - sR * (scopeR.getHeight() * 0.44f);
            if (i == 0) {
                pL.startNewSubPath(x, yL);
                pR.startNewSubPath(x, yR);
                continue;
            }
            pL.lineTo(x, yL);
            pR.lineTo(x, yR);
        }
        g.setColour(juce::Colour(0x34FF5E40));
        g.strokePath(pL, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0x96FFB866));
        g.strokePath(pR, juce::PathStrokeType(1.15f));
        g.setColour(juce::Colour(pal::kCoralBright));
        g.strokePath(pL, juce::PathStrokeType(1.75f));

        const juce::Rectangle<float> scopeTag(scopeR.getX() + 4.0f, scopeR.getBottom() - 13.5f, 82.0f, 11.5f);
        g.setColour(juce::Colour(0xC8090D14));
        g.fillRoundedRectangle(scopeTag, 2.5f);
        g.setColour(juce::Colour(0xC8E8A088));
        g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
        g.drawText("ANALOG OUTPUT", scopeTag, juce::Justification::centred, false);
    }

    // 2. 24 dB/oct Transistor Ladder Filter Magnitude Response Curve (Luminous Cyan)
    {
        g.setColour(juce::Colour(0x12A0C4E8));
        g.drawHorizontalLine(int(filtR.getCentreY()), filtR.getX(), filtR.getRight());
        for (int i = 1; i < 4; ++i) {
            g.drawVerticalLine(int(filtR.getX() + filtR.getWidth() * (float(i) / 4.0f)), filtR.getY(), filtR.getBottom());
        }

        juce::Path filtPath, filtFill;
        const double fc = std::clamp(snap_.cutoffHz, 20.0, 20000.0);
        const double kRes = std::clamp(snap_.resonanceK, 0.0, 4.2);
        constexpr int kPts = 80;
        for (int i = 0; i < kPts; ++i) {
            const double normX = double(i) / double(kPts - 1);
            const double freq = 20.0 * std::pow(1000.0, normX);
            const double w = freq / fc;
            const double re = 1.0 - 6.0 * w * w + w * w * w * w + kRes * 0.92;
            const double im = 4.0 * w - 4.0 * w * w * w;
            const double mag = (1.0 + kRes * 0.25) / std::sqrt(re * re + im * im + 1.0e-5);
            const double db = std::clamp(20.0 * std::log10(std::max(1.0e-4, mag)), -36.0, 18.0);
            const float x = filtR.getX() + float(normX) * filtR.getWidth();
            const float y = filtR.getBottom() - float((db + 36.0) / 58.0) * (filtR.getHeight() - 4.0f) - 2.0f;
            if (i == 0) {
                filtPath.startNewSubPath(x, y);
                filtFill.startNewSubPath(x, filtR.getBottom());
                filtFill.lineTo(x, y);
                continue;
            }
            filtPath.lineTo(x, y);
            filtFill.lineTo(x, y);
        }
        filtFill.lineTo(filtR.getRight(), filtR.getBottom());
        filtFill.closeSubPath();

        juce::ColourGradient fillG(juce::Colour(0x3628C6F5), filtR.getX(), filtR.getY(),
                                   juce::Colour(0x0428C6F5), filtR.getX(), filtR.getBottom(), false);
        g.setGradientFill(fillG);
        g.fillPath(filtFill);
        g.setColour(juce::Colour(0x3528C6F5));
        g.strokePath(filtPath, juce::PathStrokeType(3.5f));
        g.setColour(juce::Colour(pal::kCyanGlow));
        g.strokePath(filtPath, juce::PathStrokeType(1.6f));

        const juce::String cutStr = (snap_.cutoffHz >= 1000.0)
            ? juce::String::formatted("%.2f kHz", snap_.cutoffHz / 1000.0)
            : juce::String::formatted("%.0f Hz", snap_.cutoffHz);
        const juce::String qStr = juce::String::formatted("Q %.2f", snap_.resonanceK);
        g.setColour(juce::Colour(0xD6A8E4FA));
        g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
        g.drawText("24dB LADDER  " + cutStr + "  |  " + qStr,
                   filtR.withTop(filtR.getBottom() - 13.0f).reduced(6.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    // 3. Hardware Oscillator & Voice Status Pills (O1, O2, O3, NOISE + GATE / SYNC)
    {
        const uint8_t pb = snap_.hw.slavePortB;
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

        const float pillW = (oscR.getWidth() - 12.0f) / 4.0f;
        const float pillH = 22.0f;
        const float py = oscR.getY() + 4.0f;
        for (int k = 0; k < 4; ++k) {
            const juce::Rectangle<float> pr(oscR.getX() + float(k) * (pillW + 4.0f), py, pillW, pillH);
            const bool active = snap_.hw.dac12[size_t(k)] > 40;
            const juce::Colour borderCol = active ? juce::Colour(k == 3 ? pal::kAmber : pal::kCoral)
                                                  : juce::Colour(0xFF283344);
            g.setColour(active ? juce::Colour(0xFF201A1D) : juce::Colour(0xFF121822));
            g.fillRoundedRectangle(pr, 3.0f);
            g.setColour(borderCol);
            g.drawRoundedRectangle(pr, 3.0f, 0.9f);
            g.setColour(active ? juce::Colour(pal::kSilkWhite) : juce::Colour(pal::kSilkDim));
            g.setFont(juce::FontOptions(8.8f, juce::Font::bold));
            const juce::String txt = (k < 3) ? ("O" + juce::String(k + 1) + " " + oscWaveName(k)) : "NOISE";
            g.drawText(txt, pr, juce::Justification::centred, false);
        }

        // Compact GATE + SYNC + EXT IN status row underneath the 4 oscillator pills
        const float sy = oscR.getBottom() - 12.0f;
        drawJewelLed(g, { oscR.getX() + 12.0f, sy }, 3.4f, snap_.hw.gateActive,
                     juce::Colour(pal::kAmber), juce::Colour(0xFF2A2114));
        g.setColour(juce::Colour(snap_.hw.gateActive ? pal::kSilkWhite : pal::kSilkDim));
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText("GATE", int(oscR.getX() + 20), int(sy - 5), 34, 10, juce::Justification::centredLeft, false);

        drawJewelLed(g, { oscR.getX() + 74.0f, sy }, 3.4f, snap_.hw.hardSync,
                     juce::Colour(pal::kCyanGlow), juce::Colour(0xFF14242E));
        g.setColour(juce::Colour(snap_.hw.hardSync ? pal::kCyanGlow : pal::kSilkDim));
        g.drawText("SYNC", int(oscR.getX() + 82), int(sy - 5), 36, 10, juce::Justification::centredLeft, false);

        const bool extActive = snap_.usingPulsePlus && snap_.hw.dac12[pulse::PulseBoard::DacExtInLevel] > 40;
        drawJewelLed(g, { oscR.getX() + 136.0f, sy }, 3.4f, extActive,
                     juce::Colour(pal::kEmerald), juce::Colour(0xFF16261E));
        g.setColour(juce::Colour(extActive ? pal::kEmerald : pal::kSilkDim));
        g.drawText("EXT IN", int(oscR.getX() + 144), int(sy - 5), 48, 10, juce::Justification::centredLeft, false);
    }

    // 4. Four Vertical Segmented LED Modulation Meters (E1, E2, L1, L2)
    {
        struct ModBar { const char* name; float v; bool bipolar; juce::Colour col; };
        const ModBar bars[4] = {
            { "E1", float(snap_.hw.env1Val) / 127.0f, false, juce::Colour(pal::kCoralBright) },
            { "E2", float(snap_.hw.env2Val) / 127.0f, false, juce::Colour(pal::kAmber) },
            { "L1", float(snap_.hw.lfo1Val) / 127.0f, true,  juce::Colour(pal::kEmerald) },
            { "L2", float(snap_.hw.lfo2Val) / 127.0f, true,  juce::Colour(pal::kCyanGlow) }
        };
        const float colW = modR.getWidth() / 4.0f;
        constexpr int kSegs = 6;
        const float stackTop = modR.getY() + 3.0f;
        const float stackH = modR.getHeight() - 16.0f;
        const float segH = (stackH - float(kSegs - 1) * 2.0f) / float(kSegs);

        for (int i = 0; i < 4; ++i) {
            const float cx = modR.getX() + (float(i) + 0.5f) * colW;
            const float segW = 14.0f;
            for (int s = 0; s < kSegs; ++s) {
                // s = 0 is bottom segment, s = kSegs-1 is top segment
                const float y = stackTop + float(kSegs - 1 - s) * (segH + 2.0f);
                const int center = kSegs / 2;
                const int target = std::clamp(int(std::round(((bars[i].v + 1.0f) * 0.5f) * float(kSegs - 1))), 0, kSegs - 1);
                const bool lit = bars[i].bipolar
                    ? (s >= std::min(center, target) && s <= std::max(center, target))
                    : (bars[i].v >= (float(s + 1) / float(kSegs) - 0.12f));
                g.setColour(lit ? bars[i].col : juce::Colour(0xFF1F2937));
                g.fillRoundedRectangle(cx - segW * 0.5f, y, segW, segH, 1.0f);
            }
            g.setColour(juce::Colour(pal::kSilkMid));
            g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
            g.drawText(bars[i].name, int(cx - 12), int(modR.getBottom() - 12), 24, 11,
                       juce::Justification::centred, false);
        }
    }

    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 4.5f, 1.0f);
}

void PulsePanel::drawJewelLed(juce::Graphics& g, juce::Point<float> c, float r,
                              bool on, juce::Colour litCol, juce::Colour offCol) const {
    g.setColour(juce::Colour(0xFF0A0D12));
    g.fillEllipse(c.x - r - 1.8f, c.y - r - 1.8f, (r + 1.8f) * 2.0f, (r + 1.8f) * 2.0f);
    g.setColour(juce::Colour(0xFF475468));
    g.drawEllipse(c.x - r - 1.1f, c.y - r - 1.1f, (r + 1.1f) * 2.0f, (r + 1.1f) * 2.0f, 0.9f);

    if (on) {
        juce::ColourGradient glow(litCol.withAlpha(0.45f), c.x, c.y,
                                  litCol.withAlpha(0.0f), c.x + r * 2.4f, c.y + r * 2.4f, true);
        g.setGradientFill(glow);
        g.fillEllipse(c.x - r * 2.4f, c.y - r * 2.4f, r * 4.8f, r * 4.8f);
    }
    const juce::Colour domeHi = on ? juce::Colours::white.interpolatedWith(litCol, 0.32f) : offCol.brighter(0.28f);
    const juce::Colour domeLo = on ? litCol.darker(0.35f) : offCol.darker(0.45f);
    juce::ColourGradient dome(domeHi, c.x - r * 0.3f, c.y - r * 0.3f,
                              domeLo, c.x + r * 0.8f, c.y + r * 0.8f, true);
    g.setGradientFill(dome);
    g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);

    g.setColour(juce::Colour(on ? 0xC8FFFFFF : 0x3AFFFFFF));
    g.fillEllipse(c.x - r * 0.45f, c.y - r * 0.50f, r * 0.48f, r * 0.38f);
}

// --- Pulse-Inspired Pitch & Mod Wheel Bay + 49-Key Fatar Synth Keybed ---

void PulsePanel::drawWheelBay(juce::Graphics& g) const {
    const float bayX = 56.0f;
    const float bayW = 192.0f;
    const float bayCx = bayX + bayW * 0.5f;

    // Iconic Pulse coral-orange crescent ellipse accent arcs echoing the front panel oval
    auto drawCrescentArc = [&](float yBase, float curveDir) {
        juce::Path arc;
        arc.startNewSubPath(bayX + 6.0f, yBase);
        arc.quadraticTo(bayCx, yBase + curveDir * 17.0f, bayX + bayW - 6.0f, yBase);
        arc.quadraticTo(bayCx, yBase + curveDir * 10.0f, bayX + 6.0f, yBase);
        arc.closeSubPath();
        g.setColour(juce::Colour(pal::kCoral));
        g.fillPath(arc);
    };
    drawCrescentArc(597.0f, -1.0f);
    drawCrescentArc(791.0f,  1.0f);

    // Signature tapered coral/silver intensity wedges flanking Pitch & Mod wheels
    const auto pRect = getPitchWheelRect();
    const auto mRect = getModWheelRect();
    {
        // Bipolar twin-taper wedge left of Pitch wheel (pinches cleanly at center detent)
        const float wx = pRect.getX() - 9.0f;
        const float topY = pRect.getY() + 10.0f;
        const float midY = pRect.getCentreY();
        const float botY = pRect.getBottom() - 10.0f;
        juce::Path pTop, pBot;
        pTop.startNewSubPath(wx - 3.0f, topY);
        pTop.lineTo(wx + 2.5f, topY);
        pTop.lineTo(wx + 0.5f, midY - 4.0f);
        pTop.lineTo(wx - 0.5f, midY - 4.0f);
        pTop.closeSubPath();
        pBot.startNewSubPath(wx - 0.5f, midY + 4.0f);
        pBot.lineTo(wx + 0.5f, midY + 4.0f);
        pBot.lineTo(wx + 2.5f, botY);
        pBot.lineTo(wx - 3.0f, botY);
        pBot.closeSubPath();
        g.setColour(juce::Colour(0xC8E6704B));
        g.fillPath(pTop);
        g.fillPath(pBot);
        g.setColour(juce::Colour(pal::kSilkWhite));
        g.fillEllipse(wx - 1.8f, midY - 1.8f, 3.6f, 3.6f);

        // Unipolar rising wedge right of Mod wheel (widens toward top = maximum modulation)
        const float mx = mRect.getRight() + 9.0f;
        juce::Path mWedge;
        mWedge.startNewSubPath(mx - 2.5f, topY);
        mWedge.lineTo(mx + 3.0f, topY);
        mWedge.lineTo(mx + 0.6f, botY);
        mWedge.lineTo(mx - 0.6f, botY);
        mWedge.closeSubPath();
        juce::ColourGradient mwG(juce::Colour(0xD028C6F5), mx, topY,
                                 juce::Colour(0x554B5C74), mx, botY, false);
        g.setGradientFill(mwG);
        g.fillPath(mWedge);
    }

    drawModWheel(g, pRect, snap_.pitchBend * 0.5f + 0.5f, "PITCH", juce::Colour(pal::kLedRed), true);
    drawModWheel(g, mRect, snap_.modWheel,               "MOD",   juce::Colour(pal::kCyanGlow), false);
}

void PulsePanel::drawModWheel(juce::Graphics& g, juce::Rectangle<float> r, float norm01,
                              const char* label, juce::Colour barCol, bool centerNotch) const {
    // Deep machined wheel housing bezel
    g.setColour(juce::Colour(0xFF070A0F));
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(juce::Colour(pal::kHairline));
    g.drawRoundedRectangle(r, 6.0f, 1.0f);

    // Recessed cylindrical ribbed wheel
    const auto well = r.reduced(8.0f, 9.0f);
    juce::ColourGradient cylGrad(juce::Colour(0xFF0C1017), well.getX(), well.getY(),
                                 juce::Colour(0xFF0B0E14), well.getX(), well.getBottom(), false);
    cylGrad.addColour(0.5, juce::Colour(0xFF313B4B));
    g.setGradientFill(cylGrad);
    g.fillRoundedRectangle(well, 3.5f);

    // Machined horizontal grip grooves
    for (float y = well.getY() + 5.0f; y < well.getBottom() - 4.0f; y += 5.5f) {
        g.setColour(juce::Colour(0x52000000));
        g.drawHorizontalLine(int(y), well.getX() + 1.5f, well.getRight() - 1.5f);
        g.setColour(juce::Colour(0x1BFFFFFF));
        g.drawHorizontalLine(int(y + 1.0f), well.getX() + 1.5f, well.getRight() - 1.5f);
    }

    if (centerNotch) {
        g.setColour(juce::Colour(pal::kSilkMid));
        g.drawLine(r.getX() + 2.0f, well.getCentreY(), well.getX() - 1.5f, well.getCentreY(), 1.5f);
        g.drawLine(well.getRight() + 1.5f, well.getCentreY(), r.getRight() - 2.0f, well.getCentreY(), 1.5f);
    }

    // Illuminated thumb indicator bar (Signal Red on Pitch, Cyan Blue on Mod)
    const float yThumb = well.getBottom() - 9.0f - std::clamp(norm01, 0.0f, 1.0f) * (well.getHeight() - 18.0f);
    const juce::Rectangle<float> notch(well.getX() + 2.0f, yThumb - 4.5f, well.getWidth() - 4.0f, 9.0f);
    g.setColour(barCol.withAlpha(0.45f));
    g.fillRoundedRectangle(notch.expanded(2.5f, 3.0f), 3.0f);
    g.setColour(barCol);
    g.fillRoundedRectangle(notch, 2.0f);
    g.setColour(juce::Colour(0xAAFFFFFF));
    g.drawHorizontalLine(int(notch.getCentreY()), notch.getX() + 4.0f, notch.getRight() - 4.0f);

    g.setColour(juce::Colour(pal::kSilkMid));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText(label, int(r.getX()), int(r.getBottom() + 7.0f), int(r.getWidth()), 14,
               juce::Justification::centred, false);
}

void PulsePanel::drawKeybed(juce::Graphics& g, juce::Rectangle<float> r) const {
    // Deep recessed ebony keybed frame + authentic crimson felt dust strip
    g.setColour(juce::Colour(0xFF070A0F));
    g.fillRoundedRectangle(r.expanded(3.0f), 4.0f);
    g.setColour(juce::Colour(0xFF8C1D1B));
    g.fillRect(r.getX(), r.getY(), r.getWidth(), 5.0f);
    g.setColour(juce::Colour(0x45FF5642));
    g.drawHorizontalLine(int(r.getY() + 1.0f), r.getX(), r.getRight());

    const auto keys = r.withTrimmedTop(4.5f);
    constexpr int kStartNote = 36; // C2
    constexpr int kEndNote = 84;   // C6 (49 keys = 29 white keys)
    int whiteCount = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) ++whiteCount;
    }
    const float kw = keys.getWidth() / float(whiteCount);

    // 1. Sculpted Ivory White Keys
    int wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (isBlackKey(n)) continue;
        const juce::Rectangle<float> kr(keys.getX() + float(wi) * kw, keys.getY(), kw - 1.1f, keys.getHeight());
        const bool held = snap_.heldNotes[size_t(n)];
        juce::ColourGradient kg(juce::Colour(held ? 0xFFD63B2F : 0xFFDFDFDB), kr.getX(), kr.getY(),
                                juce::Colour(held ? 0xFFFF7A66 : 0xFFF6F5F1), kr.getX(), kr.getBottom(), false);
        if (!held) kg.addColour(0.86, juce::Colour(0xFFE7E6E2));
        g.setGradientFill(kg);
        g.fillRoundedRectangle(kr, 2.2f);

        // Front lip depth bevel (subtly depressed when held)
        g.setColour(held ? juce::Colour(0xFF961E15) : juce::Colour(0xFFC2C1BC));
        g.fillRect(kr.getX() + 0.8f, kr.getBottom() - (held ? 3.5f : 5.5f), kr.getWidth() - 1.6f, held ? 3.0f : 5.0f);
        if (held) {
            juce::ColourGradient pressShadow(juce::Colour(0x55000000), kr.getX(), kr.getY(),
                                             juce::Colour(0x00000000), kr.getX(), kr.getY() + 26.0f, false);
            g.setGradientFill(pressShadow);
            g.fillRect(kr.withHeight(26.0f));
        }
        g.setColour(juce::Colour(0xFF1A2029));
        g.drawRoundedRectangle(kr, 2.2f, 0.75f);

        if (n % 12 == 0) {
            g.setColour(held ? juce::Colours::white : juce::Colour(0xFF7B8390));
            g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            g.drawText("C" + juce::String(n / 12 - 1), kr.withTop(kr.getBottom() - 22.0f).withHeight(14.0f),
                       juce::Justification::centred, false);
        }
        ++wi;
    }

    // 2. Overhead lip shadow cast onto upper white keys
    juce::ColourGradient topShadow(juce::Colour(0x64000000), keys.getX(), keys.getY(),
                                   juce::Colour(0x00000000), keys.getX(), keys.getY() + 15.0f, false);
    g.setGradientFill(topShadow);
    g.fillRect(keys.withHeight(15.0f));

    // 3. Sculpted Matte Ebony Black Keys with realistic cast shadows
    wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) { ++wi; continue; }
        const float bx = keys.getX() + float(wi) * kw - kw * 0.34f;
        const juce::Rectangle<float> kr(bx, keys.getY(), kw * 0.67f, keys.getHeight() * 0.61f);
        const bool held = snap_.heldNotes[size_t(n)];

        // Cast drop shadow onto neighboring ivory keys
        g.setColour(juce::Colour(0x52000000));
        g.fillRoundedRectangle(kr.translated(2.8f, 3.5f), 2.5f);

        juce::ColourGradient bodyG(held ? juce::Colour(0xFFFF5A44) : juce::Colour(0xFF282F3A), kr.getX(), kr.getY(),
                                   held ? juce::Colour(0xFFB5221A) : juce::Colour(0xFF0E1117), kr.getX(), kr.getBottom(), false);
        g.setGradientFill(bodyG);
        g.fillRoundedRectangle(kr, 2.0f);

        const auto face = kr.reduced(2.4f, 0.0f).withTrimmedBottom(9.0f);
        juce::ColourGradient faceG(held ? juce::Colour(0xFFFF826C) : juce::Colour(0xFF394252), face.getX(), face.getY(),
                                   held ? juce::Colour(0xFFDA362B) : juce::Colour(0xFF181C24), face.getX(), face.getBottom(), false);
        g.setGradientFill(faceG);
        g.fillRoundedRectangle(face, 1.5f);

        g.setColour(juce::Colour(held ? 0x68FFFFFF : 0x2BFFFFFF));
        g.drawHorizontalLine(int(face.getBottom()), face.getX() + 1.0f, face.getRight() - 1.0f);
        g.setColour(juce::Colour(0xFF080A0F));
        g.drawRoundedRectangle(kr, 2.0f, 0.9f);
    }
}

void PulsePanel::rebuildStaticBackdropIfNeeded(float scale) {
    const float clampedScale = std::clamp(scale, 0.5f, 2.0f);
    const int lh = currentLogicalH();
    const int pw = std::max(1, static_cast<int>(std::lround(float(kLogicalW) * clampedScale)));
    const int ph = std::max(1, static_cast<int>(std::lround(float(lh) * clampedScale)));
    if (staticBackdrop_.isValid()
        && staticBackdrop_.getWidth() == pw
        && staticBackdrop_.getHeight() == ph
        && staticBackdropExpanded_ == editorExpanded_
        && std::abs(staticBackdropScale_ - clampedScale) < 0.01f) {
        return;
    }
    staticBackdropScale_ = clampedScale;
    staticBackdropExpanded_ = editorExpanded_;
    staticBackdrop_ = juce::Image(juce::Image::RGB, pw, ph, true);
    juce::Graphics bg(staticBackdrop_);
    bg.addTransform(juce::AffineTransform::scale(float(pw) / float(kLogicalW), float(ph) / float(lh)));
    drawChassisAndEars(bg);
    drawModChartOval(bg);
    drawPulseLogo(bg);
    drawBrandLogo(bg);
}

void PulsePanel::paint(juce::Graphics& g) {
    const float sx = float(getWidth()) / float(kLogicalW);
    const float sy = float(getHeight()) / float(currentLogicalH());
    const float physScale = std::max(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()) * std::max(sx, sy);
    rebuildStaticBackdropIfNeeded(physScale);

    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(staticBackdrop_, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    g.addTransform(juce::AffineTransform::scale(sx, sy));

    drawTopHeaderBar(g);
    draw7SegDisplay(g);
    drawHardwareButtons(g);
    drawParameterMatrix(g);
    drawKnobsStrip(g);
    drawTelemetryStrip(g);
    drawWheelBay(g);
    drawKeybed(g, getKeyboardRect());

    if (editorExpanded_) {
        editorDeck_.paint(g, snap_, nextelTile_, hoverEditorSlot_, dragEditorSlot_);
    }
    hasPaintedOnce_ = true;
}

// --- Hit-Testing & Interaction ---

int PulsePanel::hitTestKeyboard(juce::Point<float> lp) const {
    const auto r = getKeyboardRect().withTrimmedTop(4.5f);
    if (!r.contains(lp)) return -1;
    constexpr int kStartNote = 36;
    constexpr int kEndNote = 84;
    int whiteCount = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) ++whiteCount;
    }
    const float kw = r.getWidth() / float(whiteCount);

    int wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (!isBlackKey(n)) { ++wi; continue; }
        const juce::Rectangle<float> kr(r.getX() + float(wi) * kw - kw * 0.34f, r.getY(), kw * 0.67f, r.getHeight() * 0.61f);
        if (kr.contains(lp)) return n;
    }
    wi = 0;
    for (int n = kStartNote; n <= kEndNote; ++n) {
        if (isBlackKey(n)) continue;
        const juce::Rectangle<float> kr(r.getX() + float(wi) * kw, r.getY(), kw, r.getHeight());
        if (kr.contains(lp)) return n;
        ++wi;
    }
    return -1;
}

void PulsePanel::beginActiveParamGesture(juce::RangedAudioParameter* param) {
    if (activeGestureParam_ == param && param != nullptr) return;
    endActiveParamGesture();
    if (param == nullptr) return;
    activeGestureParam_ = param;
    activeGestureParam_->beginChangeGesture();
}

void PulsePanel::endActiveParamGesture() {
    if (activeGestureParam_ == nullptr) return;
    auto* param = activeGestureParam_;
    activeGestureParam_ = nullptr;
    param->endChangeGesture();
}

void PulsePanel::applyEditorParam(pulseparams::ParamId id, int rawVal) {
    const auto& s = pulseparams::spec(id);
    const int clamped = pulseparams::clampParam(s, rawVal);

    // Optimistic local snapshot mirror for 0ms visual feedback during fast drags
    const bool isGlobal = (s.cc == pulseparams::kNoCc);
    if (isGlobal) {
        pulseparams::writeGlobalParam(snap_.globals, id, clamped);
    }
    if (!isGlobal) {
        snap_.ccValues[s.cc] = static_cast<uint8_t>(clamped);
        if (!snap_.hw.romLoaded && s.ramOffset < snap_.hw.patchRam.size()) {
            snap_.hw.patchRam[s.ramOffset] = static_cast<uint8_t>(clamped);
        }
    }

    proc_.uiSetParam(id, clamped);
    repaint();
}

void PulsePanel::applyDiscreteEditorParam(pulseparams::ParamId id, int rawVal) {
    auto* param = proc_.apvts().getParameter(pulseparams::spec(id).apvtsId);
    if (param == nullptr || param == activeGestureParam_) {
        applyEditorParam(id, rawVal);
        return;
    }
    param->beginChangeGesture();
    applyEditorParam(id, rawVal);
    param->endChangeGesture();
}

void PulsePanel::stepEditorParamByWheel(pulseparams::ParamId id, float deltaY, bool fine) {
    const auto& s = pulseparams::spec(id);
    const int span = s.maxVal - s.minVal;
    const int step = (span <= 34 || fine) ? 1 : 4;
    const int dir = (deltaY > 0.0f) ? 1 : -1;
    const int cur = snap_.getParamValue(id);
    const int next = pulseparams::clampParam(s, cur + dir * step);
    if (next == cur) return;
    if (dragEditorSlot_ >= 0 && dragEditorSlot_ < int(editorDeck_.controlSlots().size())
        && editorDeck_.controlSlots()[size_t(dragEditorSlot_)].id == id) {
        dragAccumVal_ = float(next);
    }
    if (dragPotIdx_ >= 0 && dragPotParam_ == id) {
        dragAccumVal_ = pulseparams::paramToNorm(s, next) * 255.0f;
    }
    applyDiscreteEditorParam(id, next);
}

void PulsePanel::applyMasterGain(float gain) {
    const float clamped = std::clamp(gain, 0.0f, 1.5f);
    snap_.masterGain = clamped;
    proc_.uiSetMasterGain(clamped);
    repaint();
}

void PulsePanel::openEditorParamMenu(int slotIdx) {
    if (isDestroying_ || slotIdx < 0 || slotIdx >= int(editorDeck_.controlSlots().size())) return;
    const auto& slot = editorDeck_.controlSlots()[size_t(slotIdx)];
    const auto& s = pulseparams::spec(slot.id);
    const int cur = snap_.getParamValue(s.id);

    juce::PopupMenu menu;
    menu.addSectionHeader(juce::String(s.fullName)
                          + (s.cc != pulseparams::kNoCc ? ("  (CC " + juce::String(s.cc) + ")") : "  (SysEx)"));

    const int span = s.maxVal - s.minVal;
    const bool isDiscrete = (span <= 34);
    if (isDiscrete) {
        for (int v = s.minVal; v <= s.maxVal; ++v) {
            menu.addItem(v - s.minVal + 1, pulseparams::formatOption(s, v), true, v == cur);
        }
    }
    if (!isDiscrete) {
        // Quick value presets for continuous knobs (skip duplicate entries when default == min/mid/max)
        menu.addItem(1000 + s.defaultVal, "Default (" + juce::String(pulseparams::formatValue(s, s.defaultVal)) + ")", true, cur == s.defaultVal);
        menu.addSeparator();
        if (s.minVal != s.defaultVal) {
            menu.addItem(1000 + s.minVal, "Minimum (" + juce::String(pulseparams::formatValue(s, s.minVal)) + ")", true, cur == s.minVal);
        }
        if (s.bipolar) {
            const int mid = (s.minVal + s.maxVal + 1) / 2;
            if (mid != s.defaultVal) {
                menu.addItem(1000 + mid, "Center (" + juce::String(pulseparams::formatValue(s, mid)) + ")", true, cur == mid);
            }
        }
        if (!s.bipolar) {
            const int q1 = s.minVal + span / 4;
            const int q2 = s.minVal + span / 2;
            const int q3 = s.minVal + (span * 3) / 4;
            if (q1 != s.defaultVal) menu.addItem(1000 + q1, "25% (" + juce::String(pulseparams::formatValue(s, q1)) + ")", true, cur == q1);
            if (q2 != s.defaultVal) menu.addItem(1000 + q2, "50% (" + juce::String(pulseparams::formatValue(s, q2)) + ")", true, cur == q2);
            if (q3 != s.defaultVal) menu.addItem(1000 + q3, "75% (" + juce::String(pulseparams::formatValue(s, q3)) + ")", true, cur == q3);
        }
        if (s.maxVal != s.defaultVal) {
            menu.addItem(1000 + s.maxVal, "Maximum (" + juce::String(pulseparams::formatValue(s, s.maxVal)) + ")", true, cur == s.maxVal);
        }
    }

    menu.addSeparator();
    const juce::String pid(s.apvtsId);
    const bool locked = proc_.midiCc().isLocked(pid);
    const bool learning = proc_.midiCc().isLearning(pid);
    const int mappedCc = proc_.midiCc().assignment(pid);
    menu.addItem(9001, "Lock Param", true, locked);
    menu.addItem(9002, learning ? "Cancel MIDI Learn" : "MIDI Learn", true, learning);
    if (mappedCc >= 0)
        menu.addItem(9003, "MIDI Unlearn (CC " + juce::String(mappedCc) + ")");
    juce::PopupMenu ccSub;
    proc_.midiCc().addMenuItems(ccSub, pid, 10000);
    menu.addSubMenu("CC Assignment", ccSub);

    ++openMenuCount_;
    const auto paramId = s.id;
    const int minV = s.minVal;
    juce::Component::SafePointer<PulsePanel> safeThis(this);
    auto opts = juce::PopupMenu::Options()
                    .withTargetComponent(this)
                    .withTargetScreenArea(logicalToScreenRect(slot.bounds))
                    .withDeletionCheck(*this);
    menu.showMenuAsync(opts, [safeThis, paramId, minV, isDiscrete, pid](int res) {
        if (safeThis == nullptr) return;
        safeThis->openMenuCount_ = std::max(0, safeThis->openMenuCount_ - 1);
        if (safeThis->isDestroying_ || res <= 0) return;
        if (safeThis->proc_.midiCc().applyLockMenuItem(pid, res, 9001))
            return;
        if (res == 9002) {
            if (safeThis->proc_.midiCc().isLearning(pid)) {
                safeThis->proc_.midiCc().cancelLearn();
                return;
            }
            safeThis->proc_.midiCc().startLearn(pid, safeThis.getComponent());
            return;
        }
        if (res == 9003) {
            if (safeThis->proc_.midiCc().assignment(pid) != -1) {
                safeThis->proc_.midiCc().assignCc(pid, -1);
                safeThis->proc_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
            }
            return;
        }
        if (safeThis->proc_.midiCc().applyMenuItem(pid, res, 10000, safeThis.getComponent()))
            return;
        const int chosen = isDiscrete ? (minV + res - 1) : (res - 1000);
        if (chosen == safeThis->snap_.getParamValue(paramId)
            && std::abs(safeThis->proc_.midiCc().valueFor(pid) - float(chosen)) < 1e-4f)
            return;
        safeThis->applyDiscreteEditorParam(paramId, chosen);
    });
}

void PulsePanel::showPatchBrowserMenu() {
    if (isDestroying_) return;
    const int bundledSlot = proc_.activeBundledSlot();
    juce::PopupMenu menu;
    juce::PopupMenu alanSub, userSub, romSub1, romSub2;
    for (int i = 0; i < 40; ++i)  alanSub.addItem(101 + i, proc_.getProgramName(i), true, bundledSlot == i);
    for (int i = 0; i < 40; ++i)  userSub.addItem(i + 1, OpenAmPulseProcessor::hardwareProgramName(i), true, bundledSlot < 0 && snap_.hw.program == i);
    for (int i = 40; i < 70; ++i) romSub1.addItem(i + 1, proc_.getProgramName(i), true, bundledSlot < 0 && snap_.hw.program == i);
    for (int i = 70; i < 99; ++i) romSub2.addItem(i + 1, proc_.getProgramName(i), true, bundledSlot < 0 && snap_.hw.program == i);
    menu.addSubMenu("Alan M Bank A (P01 - P40)", alanSub);
    menu.addSubMenu("User RAM (P01 - P40)", userSub);
    menu.addSubMenu("Factory ROM (P41 - P70)", romSub1);
    menu.addSubMenu("Factory ROM (P71 - P99)", romSub2);
    menu.addSeparator();
    menu.addItem(100, "P.rn - Pulse Random Patch Generator", true, bundledSlot < 0 && snap_.hw.program == 99);

    ++openMenuCount_;
    juce::Component::SafePointer<PulsePanel> safeThis(this);
    auto opts = juce::PopupMenu::Options()
                    .withTargetComponent(this)
                    .withTargetScreenArea(logicalToScreenRect(getPatchBannerRect()))
                    .withDeletionCheck(*this);
    menu.showMenuAsync(opts, [safeThis](int res) {
        if (safeThis == nullptr) return;
        safeThis->openMenuCount_ = std::max(0, safeThis->openMenuCount_ - 1);
        if (safeThis->isDestroying_) return;
        if (res >= 101 && res <= 140)
            safeThis->proc_.setCurrentProgram(res - 101);
        else if (res >= 1 && res <= 100)
            safeThis->proc_.uiSelectProgram(res - 1);
    });
}

void PulsePanel::openRomChooser() {
    if (isDestroying_) return;
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select Pulse / Pulse+ 32 KB EPROM (.bin)", juce::File(), "*.bin;*.rom");
    juce::Component::SafePointer<PulsePanel> safeThis(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis](const juce::FileChooser& fc) {
                                  if (safeThis == nullptr || safeThis->isDestroying_) return;
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile()) safeThis->proc_.uiLoadRomFile(f);
                              });
}

void PulsePanel::openSysexLoadChooser() {
    if (isDestroying_) return;
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Pulse SysEx (.syx)", juce::File(), "*.syx");
    juce::Component::SafePointer<PulsePanel> safeThis(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis](const juce::FileChooser& fc) {
                                  if (safeThis == nullptr || safeThis->isDestroying_) return;
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile()) safeThis->proc_.uiLoadSysexFile(f);
                              });
}

void PulsePanel::openSysexSaveChooser() {
    if (isDestroying_) return;
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save Pulse SysEx Dump (.syx)", juce::File("pulse_patch.syx"), "*.syx");
    juce::Component::SafePointer<PulsePanel> safeThis(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [safeThis](const juce::FileChooser& fc) {
                                  if (safeThis == nullptr || safeThis->isDestroying_) return;
                                  const auto f = fc.getResult();
                                  if (f != juce::File()) safeThis->proc_.uiSaveSysexDump(f);
                              });
}

void PulsePanel::mouseMove(const juce::MouseEvent& e) {
    const auto lp = toLogical(e.position);
    const int prevTop = hoverTopBtn_;
    const int prevFw = hoverFwPill_;
    const int prevStep = hoverPatchStep_;
    const bool prevEdTog = hoverEditorToggle_;
    const int prevHw = hoverHwBtn_;
    const int prevPot = hoverPot_;
    const int prevMR = hoverMatrixRow_;
    const int prevMC = hoverMatrixCol_;
    const int prevSlot = hoverEditorSlot_;
    const bool prevDisp = hoverDisplay_;
    const bool prevBanner = hoverPatchBanner_;
    const bool prevMaster = hoverMasterKnob_;
    const bool prevPitch = hoverPitchWheel_;
    const bool prevMod = hoverModWheel_;

    hoverTopBtn_ = -1;
    hoverFwPill_ = -1;
    hoverPatchStep_ = -1;
    hoverEditorToggle_ = getEditorToggleRect().contains(lp);
    hoverHwBtn_ = -1;
    hoverPot_ = -1;
    hoverMatrixRow_ = -1;
    hoverMatrixCol_ = -1;
    hoverEditorSlot_ = editorExpanded_ ? editorDeck_.hitTestParam(lp) : -1;
    hoverDisplay_ = getDisplayWindowRect().contains(lp);
    hoverPatchBanner_ = getPatchBannerRect().contains(lp);
    hoverMasterKnob_ = getMasterKnobRect().expanded(5.0f).contains(lp);
    hoverPitchWheel_ = getPitchWheelRect().contains(lp);
    hoverModWheel_ = getModWheelRect().contains(lp);

    hoverFwPill_ = getFwPillRect(false).contains(lp) ? 0
                 : (getFwPillRect(true).contains(lp) ? 1 : -1);
    hoverPatchStep_ = getPatchStepRect(false).contains(lp) ? 0
                    : (getPatchStepRect(true).contains(lp) ? 1 : -1);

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

    const bool changed = (hoverTopBtn_ != prevTop) || (hoverFwPill_ != prevFw)
        || (hoverPatchStep_ != prevStep) || (hoverEditorToggle_ != prevEdTog)
        || (hoverHwBtn_ != prevHw) || (hoverPot_ != prevPot)
        || (hoverMatrixRow_ != prevMR) || (hoverMatrixCol_ != prevMC)
        || (hoverEditorSlot_ != prevSlot) || (hoverDisplay_ != prevDisp)
        || (hoverPatchBanner_ != prevBanner) || (hoverMasterKnob_ != prevMaster)
        || (hoverPitchWheel_ != prevPitch) || (hoverModWheel_ != prevMod);
    if (changed) {
        auto emitHover = [this](const juce::String& name, const juce::String& val,
                                int cc, bool locked, bool learning, const juce::String& desc) {
            if (onHoverInfo)
                onHoverInfo(name, val, cc, locked, learning, desc);
            if (name.isEmpty()) {
                setTooltip({});
                return;
            }
            juce::String tip = name;
            if (val.isNotEmpty()) tip += ": " + val;
            if (cc >= 0) tip += " [CC " + juce::String(cc) + "]";
            if (desc.isNotEmpty()) tip += " — " + desc;
            setTooltip(tip);
        };

        if (hoverEditorSlot_ >= 0 && hoverEditorSlot_ < int(editorDeck_.controlSlots().size())) {
            const auto& slot = editorDeck_.controlSlots()[size_t(hoverEditorSlot_)];
            const auto& s = pulseparams::spec(slot.id);
            const int val = snap_.getParamValue(slot.id);
            const int cc = proc_.midiCc().assignment(s.apvtsId) >= 0
                               ? proc_.midiCc().assignment(s.apvtsId)
                               : (s.cc != pulseparams::kNoCc ? int(s.cc) : -1);
            emitHover(s.fullName, pulseparams::formatValue(s, val), cc,
                      proc_.midiCc().isLocked(s.apvtsId),
                      proc_.midiCc().isLearning(s.apvtsId),
                      "Drag / scroll / right-click for Lock, CC & Value");
        } else if (hoverPot_ >= 0) {
            const int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
            const auto info = getUpperKnobInfo(actRow, hoverPot_, snap_.hw.shiftPage2);
            if (info.paramId != pulseparams::ParamId::Count) {
                const auto& s = pulseparams::spec(info.paramId);
                const int cc = proc_.midiCc().assignment(s.apvtsId) >= 0
                                   ? proc_.midiCc().assignment(s.apvtsId)
                                   : (s.cc != pulseparams::kNoCc ? int(s.cc) : -1);
                emitHover(s.fullName, info.valueStr, cc,
                          proc_.midiCc().isLocked(s.apvtsId),
                          proc_.midiCc().isLearning(s.apvtsId),
                          "Drag or scroll; double-click to reset; right-click for Lock / CC / Value");
            } else {
                emitHover(info.label, info.valueStr, -1, false, false, "Matrix utility selector");
            }
        } else if (hoverMasterKnob_) {
            emitHover("Master Output", juce::String(int(std::lround(snap_.masterGain * 100.0f))) + "%",
                      proc_.midiCc().assignment("master_gain"),
                      proc_.midiCc().isLocked("master_gain"),
                      proc_.midiCc().isLearning("master_gain"),
                      "Analog output gain (double-click to reset; right-click for Lock / CC / Value)");
        } else if (hoverTopBtn_ >= 0) {
            static constexpr const char* kTopNames[5] = {
                "LOAD ROM", "LOAD .SYX", "SAVE .SYX", "P.rn", "REBOOT"
            };
            static constexpr const char* kTopDescs[5] = {
                "Load Pulse / Pulse+ v2.01 32 KB EPROM (.bin / .rom)",
                "Import Pulse Single Program or Bank SysEx (.syx)",
                "Export current Single Program SysEx dump (.syx)",
                "Select P.rn hardware Random Patch Generator (program 100)",
                "Cold-reboot the Dual-68HC11E1 hardware emulator"
            };
            emitHover(kTopNames[hoverTopBtn_], "", -1, false, false, kTopDescs[hoverTopBtn_]);
        } else if (hoverFwPill_ >= 0) {
            emitHover(hoverFwPill_ == 1 ? "PULSE+ 2.01" : "PULSE 2.01",
                      (hoverFwPill_ == 1) == snap_.usingPulsePlus ? "Active" : "Standby",
                      -1, false, false, "Switch active v2.01 hardware firmware model");
        } else if (hoverPatchStep_ >= 0) {
            emitHover(hoverPatchStep_ == 0 ? "Previous Patch" : "Next Patch",
                      proc_.getActivePatchDisplayName(), -1, false, false,
                      hoverPatchStep_ == 0 ? "Step to previous program" : "Step to next program");
        } else if (hoverEditorToggle_) {
            emitHover("Full Parameter Editor", editorExpanded_ ? "Expanded" : "Collapsed",
                      -1, false, false, "Show or hide the 72-parameter editor deck");
        } else if (hoverHwBtn_ >= 0) {
            static constexpr const char* kHwNames[4] = { "DOWN / Store", "UP / Compare", "MODE / Dump", "SHIFT" };
            static constexpr const char* kHwDescs[4] = {
                "Step program/parameter down (Store in Shift mode)",
                "Step program/parameter up (Compare in Shift mode)",
                "Step active matrix row (SysEx Dump in Shift mode)",
                "Toggle Page 2 (coral) matrix parameters"
            };
            emitHover(kHwNames[hoverHwBtn_], "", -1, false, false, kHwDescs[hoverHwBtn_]);
        } else if (hoverMatrixRow_ >= 0 && hoverMatrixCol_ >= 0) {
            const auto& m = matrixCellMeta(hoverMatrixRow_, hoverMatrixCol_, snap_.usingPulsePlus);
            const juce::String label = (m.p2Silk != nullptr && !(hoverMatrixRow_ == 1 && hoverMatrixCol_ == 4 && !snap_.usingPulsePlus))
                                           ? (juce::String(m.p1Silk) + " / " + m.p2Silk)
                                           : juce::String(m.p1Silk);
            emitHover("Matrix Row " + juce::String(hoverMatrixRow_ + 1), label, -1, false, false,
                      "Click left half for Page 1, right half for Page 2");
        } else if (hoverPitchWheel_) {
            emitHover("Pitch Bend Wheel", juce::String(snap_.pitchBend, 2), -1, false, false,
                      "Drag vertically to bend pitch (releases to center)");
        } else if (hoverModWheel_) {
            emitHover("Modulation Wheel", juce::String(int(std::lround(snap_.modWheel * 100.0f))) + "%", 1, false, false,
                      "Drag vertically to send MIDI CC 1 Modulation");
        } else if (hoverDisplay_ || hoverPatchBanner_) {
            emitHover("Program Display", proc_.getActivePatchDisplayName(), -1, false, false,
                      "Click for patch menu; scroll to step patches");
        } else {
            emitHover({}, {}, -1, false, false, {});
        }
        repaint();
    }
}

void PulsePanel::mouseExit(const juce::MouseEvent&) {
    hoverTopBtn_ = -1;
    hoverFwPill_ = -1;
    hoverPatchStep_ = -1;
    hoverEditorToggle_ = false;
    hoverHwBtn_ = -1;
    hoverPot_ = -1;
    hoverMatrixRow_ = -1;
    hoverMatrixCol_ = -1;
    hoverEditorSlot_ = -1;
    hoverDisplay_ = false;
    hoverPatchBanner_ = false;
    hoverMasterKnob_ = false;
    hoverPitchWheel_ = false;
    hoverModWheel_ = false;
    setTooltip({});
    if (onHoverInfo) onHoverInfo({}, {}, -1, false, false, {});
    repaint();
}

void PulsePanel::mouseDown(const juce::MouseEvent& e) {
    releaseActiveMouseInteractions();
    const auto lp = toLogical(e.position);

    if (getEditorToggleRect().contains(lp)) {
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) return;
        const bool next = !editorExpanded_;
        setEditorExpanded(next);
        if (onEditorExpandedChanged) onEditorExpandedChanged(next);
        return;
    }

    // Additive Full Parameter Editor Deck interaction
    if (editorExpanded_ && lp.y >= PulseEditorDeck::kDeckTopY) {
        const int slotIdx = editorDeck_.hitTestParam(lp);
        if (slotIdx < 0) return;

        const auto& slot = editorDeck_.controlSlots()[size_t(slotIdx)];
        const auto& s = pulseparams::spec(slot.id);

        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            proc_.midiCc().showMenu(s.apvtsId, *this, logicalToScreenRect(slot.bounds));
            return;
        }
        if (s.kind == pulseparams::ControlKind::Toggle) {
            const int cur = snap_.getParamValue(s.id);
            applyDiscreteEditorParam(s.id, cur == 0 ? 1 : 0);
            return;
        }
        if (s.kind == pulseparams::ControlKind::Segmented) {
            const int cur = snap_.getParamValue(s.id);
            const int count = std::max(1, s.maxVal - s.minVal + 1);
            const int next = s.minVal + ((cur - s.minVal + 1) % count);
            applyDiscreteEditorParam(s.id, next);
            return;
        }
        if (s.kind == pulseparams::ControlKind::Menu) {
            openEditorParamMenu(slotIdx);
            return;
        }

        dragEditorSlot_ = slotIdx;
        dragLastY_ = lp.y;
        dragAccumVal_ = float(snap_.getParamValue(s.id));
        beginActiveParamGesture(proc_.apvts().getParameter(s.apvtsId));
        repaint();
        return;
    }

    if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
        if (getMasterKnobRect().expanded(5.0f).contains(lp))
            proc_.midiCc().showMenu("master_gain", *this, logicalToScreenRect(getMasterKnobRect()));
        for (int col = 0; col < 6; ++col) {
            const auto info = getUpperKnobInfo(std::clamp<int>(snap_.hw.activeRow, 0, 5), col, snap_.hw.shiftPage2);
            if (getPotRect(col).contains(lp) && info.paramId != pulseparams::ParamId::Count)
                proc_.midiCc().showMenu(pulseparams::spec(info.paramId).apvtsId, *this, logicalToScreenRect(getPotRect(col)));
        }
        return;
    }

    if (getFwPillRect(false).contains(lp) && snap_.hasPulseRom && snap_.usingPulsePlus) {
        proc_.uiSwitchFirmware(false);
        return;
    }
    if (getFwPillRect(true).contains(lp) && snap_.hasPulsePlusRom && !snap_.usingPulsePlus) {
        proc_.uiSwitchFirmware(true);
        return;
    }

    if (getPatchStepRect(false).contains(lp)) {
        proc_.stepPatch(-1);
        return;
    }
    if (getPatchStepRect(true).contains(lp)) {
        proc_.stepPatch(1);
        return;
    }

    for (int i = 0; i < 5; ++i) {
        if (!getTopBtnRect(i).contains(lp)) continue;
        switch (i) {
            case 0: openRomChooser(); break;
            case 1: openSysexLoadChooser(); break;
            case 2: openSysexSaveChooser(); break;
            case 3: proc_.uiSelectProgram(99); break;
            case 4: proc_.uiReboot(false); break;
            default: break;
        }
        return;
    }

    if (getMasterKnobRect().expanded(5.0f).contains(lp)) {
        dragMaster_ = true;
        dragLastY_ = lp.y;
        dragAccumVal_ = snap_.masterGain;
        beginActiveParamGesture(proc_.apvts().getParameter("master_gain"));
        return;
    }

    if (getDisplayWindowRect().contains(lp) || getPatchBannerRect().contains(lp)) {
        showPatchBrowserMenu();
        return;
    }

    for (int i = 0; i < 4; ++i) {
        if (getHwButtonRect(i).contains(lp)) {
            heldHwBtn_ = i;
            proc_.uiSetButton(static_cast<pulse::PulseBoard::Button>(i), true);
            return;
        }
    }

    // Row LED clicks jump directly to that row
    for (int row = 0; row < 6; ++row) {
        if (getRowLedCenter(row).getDistanceFrom(lp) <= 10.0f) {
            proc_.uiSelectMatrixRow(uint8_t(row), snap_.hw.shiftPage2);
            return;
        }
    }

    // Matrix Cells -> click left half for Page 1, right half for Page 2 (when cell has Shift param)
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 6; ++col) {
            const auto cr = getMatrixCellRect(row, col);
            if (!cr.contains(lp)) continue;
            const bool wantPage2 = cellHasPage2(row, col) && (lp.x > cr.getCentreX());
            proc_.uiSelectMatrixRow(uint8_t(row), wantPage2);
            return;
        }
    }

    const int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    const bool page2 = snap_.hw.shiftPage2;
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            dragPotIdx_ = col;
            dragLastY_ = lp.y;
            const auto info = getUpperKnobInfo(actRow, col, page2);
            dragAccumVal_ = info.norm01 * 255.0f;
            dragPotParam_ = pulseparams::ParamId::Count;
            if (info.paramId != pulseparams::ParamId::Count) {
                dragPotParam_ = info.paramId;
                beginActiveParamGesture(proc_.apvts().getParameter(pulseparams::spec(info.paramId).apvtsId));
            }
            return;
        }
    }

    if (getPitchWheelRect().contains(lp)) {
        dragPitch_ = true;
        dragLastY_ = lp.y;
        dragAccumVal_ = snap_.pitchBend;
        return;
    }
    if (getModWheelRect().contains(lp)) {
        dragMod_ = true;
        dragLastY_ = lp.y;
        dragAccumVal_ = snap_.modWheel;
        return;
    }

    const int note = hitTestKeyboard(lp);
    if (note >= 0) {
        mouseMidiNote_ = note;
        proc_.uiNoteOn(note, 112);
    }
}

void PulsePanel::mouseDoubleClick(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) return;
    const auto lp = toLogical(e.position);

    if (editorExpanded_ && lp.y >= PulseEditorDeck::kDeckTopY) {
        const int slotIdx = editorDeck_.hitTestParam(lp);
        if (slotIdx >= 0) {
            const auto& slot = editorDeck_.controlSlots()[size_t(slotIdx)];
            const auto& s = pulseparams::spec(slot.id);
            if (s.kind == pulseparams::ControlKind::Knob || s.kind == pulseparams::ControlKind::RedKnob) {
                dragEditorSlot_ = -1;
                proc_.midiCc().clearOverride(s.apvtsId);
                beginActiveParamGesture(proc_.apvts().getParameter(s.apvtsId));
                applyEditorParam(s.id, s.defaultVal);
                endActiveParamGesture();
            }
        }
        return;
    }

    if (getMasterKnobRect().expanded(5.0f).contains(lp)) {
        dragMaster_ = false;
        proc_.midiCc().clearOverride("master_gain");
        beginActiveParamGesture(proc_.apvts().getParameter("master_gain"));
        applyMasterGain(0.90f);
        endActiveParamGesture();
        return;
    }
    const int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    const bool page2 = snap_.hw.shiftPage2;
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            dragPotIdx_ = -1;
            dragPotParam_ = pulseparams::ParamId::Count;
            const auto info = getUpperKnobInfo(actRow, col, page2);
            if (info.paramId != pulseparams::ParamId::Count) {
                const auto& s = pulseparams::spec(info.paramId);
                proc_.midiCc().clearOverride(s.apvtsId);
                beginActiveParamGesture(proc_.apvts().getParameter(s.apvtsId));
                applyEditorParam(info.paramId, s.defaultVal);
                endActiveParamGesture();
                const uint8_t potVal = uint8_t(std::clamp(int(std::lround(pulseparams::paramToNorm(s, s.defaultVal) * 255.0f)), 0, 255));
                proc_.uiSetPot(uint8_t(col), potVal);
                return;
            }
            endActiveParamGesture();
            proc_.uiSetPot(uint8_t(col), 128);
            return;
        }
    }
}

void PulsePanel::mouseDrag(const juce::MouseEvent& e) {
    const auto lp = toLogical(e.position);
    const float dy = dragLastY_ - lp.y;
    dragLastY_ = lp.y;

    if (dragEditorSlot_ >= 0 && dragEditorSlot_ < int(editorDeck_.controlSlots().size())) {
        const auto& slot = editorDeck_.controlSlots()[size_t(dragEditorSlot_)];
        const auto& s = pulseparams::spec(slot.id);
        const int span = std::max(1, s.maxVal - s.minVal);
        const float baseSens = (span <= 24) ? 0.14f : (float(span) / 160.0f);
        const float sens = e.mods.isShiftDown() ? (baseSens * 0.25f) : baseSens;
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * sens, float(s.minVal), float(s.maxVal));
        const int next = pulseparams::clampParam(s, int(std::lround(dragAccumVal_)));
        if (next != snap_.getParamValue(s.id)) {
            applyEditorParam(s.id, next);
        }
        return;
    }

    if (dragPotIdx_ >= 0) {
        const float sens = e.mods.isShiftDown() ? 0.5f : 1.55f;
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * sens, 0.0f, 255.0f);
        const int v = std::clamp(int(std::round(dragAccumVal_)), 0, 255);
        if (dragPotParam_ != pulseparams::ParamId::Count) {
            const auto& s = pulseparams::spec(dragPotParam_);
            applyEditorParam(dragPotParam_, pulseparams::normToParam(s, float(v) / 255.0f));
        }
        proc_.uiSetPot(uint8_t(dragPotIdx_), uint8_t(v));
        return;
    }
    if (dragMaster_) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * 0.008f, 0.0f, 1.5f);
        applyMasterGain(dragAccumVal_);
        return;
    }
    if (dragPitch_) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * 0.015f, -1.0f, 1.0f);
        proc_.uiSetPitchBend(dragAccumVal_);
        return;
    }
    if (dragMod_) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * 0.008f, 0.0f, 1.0f);
        proc_.uiSetModWheel(dragAccumVal_);
        return;
    }
    if (mouseMidiNote_ >= 0) {
        const int n = hitTestKeyboard(lp);
        if (n < 0) {
            proc_.uiNoteOff(mouseMidiNote_);
            mouseMidiNote_ = -1;
            repaint();
            return;
        }
        if (n != mouseMidiNote_) {
            proc_.uiNoteOff(mouseMidiNote_);
            mouseMidiNote_ = n;
            proc_.uiNoteOn(n, 112);
        }
    }
}

void PulsePanel::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) return;
    releaseActiveMouseInteractions();
    repaint();
}

void PulsePanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!scrollWheelEnabled_ || wheel.deltaY == 0.0f) return;
    const auto lp = toLogical(e.position);

    if (editorExpanded_ && lp.y >= PulseEditorDeck::kDeckTopY) {
        const int slotIdx = editorDeck_.hitTestParam(lp);
        if (slotIdx < 0) return;
        const auto& slot = editorDeck_.controlSlots()[size_t(slotIdx)];
        stepEditorParamByWheel(slot.id, wheel.deltaY, e.mods.isShiftDown());
        return;
    }

    const int actRow = std::clamp<int>(snap_.hw.activeRow, 0, 5);
    const bool page2 = snap_.hw.shiftPage2;
    for (int col = 0; col < 6; ++col) {
        if (getPotRect(col).contains(lp)) {
            const auto info = getUpperKnobInfo(actRow, col, page2);
            if (info.paramId != pulseparams::ParamId::Count) {
                stepEditorParamByWheel(info.paramId, wheel.deltaY, e.mods.isShiftDown());
                const auto& s = pulseparams::spec(info.paramId);
                const float nextNorm = pulseparams::paramToNorm(s, snap_.getParamValue(info.paramId));
                proc_.uiSetPot(uint8_t(col), uint8_t(std::clamp(int(std::lround(nextNorm * 255.0f)), 0, 255)));
                return;
            }
            const int cur = int(std::lround(info.norm01 * 255.0f));
            const int next = std::clamp(cur + (wheel.deltaY > 0.0f ? 8 : -8), 0, 255);
            proc_.uiSetPot(uint8_t(col), uint8_t(next));
            return;
        }
    }
    if (getDisplayWindowRect().contains(lp) || getPatchBannerRect().contains(lp)) {
        proc_.stepPatch(wheel.deltaY > 0.0f ? 1 : -1);
    }
}

} // namespace pulseui
