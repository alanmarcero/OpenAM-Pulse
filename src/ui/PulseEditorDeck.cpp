#include "PulseEditorDeck.h"

#include <algorithm>
#include <cmath>

namespace pulseui {

namespace {

namespace epal {
    constexpr uint32_t kDeckTop      = 0xFF1A2331;
    constexpr uint32_t kDeckBot      = 0xFF111822;
    constexpr uint32_t kCardTop      = 0xFF161F2D;
    constexpr uint32_t kCardBot      = 0xFF0E141E;
    constexpr uint32_t kCardHdr      = 0xFF1E293A;
    constexpr uint32_t kPillBg       = 0xFF0A0F17;
    constexpr uint32_t kPillHover    = 0xFF16202F;
    constexpr uint32_t kCoral        = 0xFFE6704B;
    constexpr uint32_t kCoralBright  = 0xFFFF8860;
    constexpr uint32_t kRedKnobMid   = 0xFFDC221A;
    constexpr uint32_t kCyanGlow     = 0xFF28C6F5;
    constexpr uint32_t kEmerald      = 0xFF39E87B;
    constexpr uint32_t kSilkWhite    = 0xFFEDF1F7;
    constexpr uint32_t kSilkMid      = 0xFFA4B0C2;
    constexpr uint32_t kSilkDim      = 0xFF6B778A;
    constexpr uint32_t kHairline     = 0xFF303D4F;
    constexpr uint32_t kHairlineLit  = 0xFF53657F;
}

void drawMiniJewel(juce::Graphics& g, juce::Point<float> c, float r,
                   bool on, juce::Colour litCol, juce::Colour offCol) {
    g.setColour(juce::Colour(0xFF080B10));
    g.fillEllipse(c.x - r - 1.2f, c.y - r - 1.2f, (r + 1.2f) * 2.0f, (r + 1.2f) * 2.0f);
    if (on) {
        juce::ColourGradient glow(litCol.withAlpha(0.45f), c.x, c.y,
                                  litCol.withAlpha(0.0f), c.x + r * 2.4f, c.y + r * 2.4f, true);
        g.setGradientFill(glow);
        g.fillEllipse(c.x - r * 2.4f, c.y - r * 2.4f, r * 4.8f, r * 4.8f);
    }
    g.setColour(on ? litCol : offCol);
    g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    g.setColour(juce::Colour(on ? 0xC8FFFFFF : 0x2AFFFFFF));
    g.fillEllipse(c.x - r * 0.45f, c.y - r * 0.48f, r * 0.45f, r * 0.36f);
}

void drawWaveformMiniGlyph(juce::Graphics& g, juce::Rectangle<float> r, int shapeIdx,
                           bool hasCrossMod, juce::Colour col) {
    juce::Path p;
    const float x0 = r.getX();
    const float x1 = r.getRight();
    const float yTop = r.getY() + 1.5f;
    const float yBot = r.getBottom() - 1.5f;
    const float yMid = r.getCentreY();
    const float w = r.getWidth();

    switch (shapeIdx) {
        case 0:
            // Pulse wave
            p.startNewSubPath(x0, yBot);
            p.lineTo(x0, yTop);
            p.lineTo(x0 + w * 0.42f, yTop);
            p.lineTo(x0 + w * 0.42f, yBot);
            p.lineTo(x1, yBot);
            break;
        case 1:
            // Sawtooth
            p.startNewSubPath(x0, yBot);
            p.lineTo(x0 + w * 0.50f, yTop);
            p.lineTo(x0 + w * 0.50f, yBot);
            p.lineTo(x1, yTop);
            break;
        case 2:
            // Triangle
            p.startNewSubPath(x0, yMid);
            p.lineTo(x0 + w * 0.25f, yTop);
            p.lineTo(x0 + w * 0.75f, yBot);
            p.lineTo(x1, yMid);
            break;
        default:
            if (hasCrossMod) {
                // Cross-Mod X glyph
                p.startNewSubPath(x0 + 2.0f, yTop);
                p.lineTo(x1 - 2.0f, yBot);
                p.startNewSubPath(x1 - 2.0f, yTop);
                p.lineTo(x0 + 2.0f, yBot);
            }
            break;
    }

    g.setColour(col);
    g.strokePath(p, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}

bool isModSlotLit(const OpenAmPulseProcessor::UiSnapshot& snap, int modSlotIdx) {
    using pulseparams::ParamId;
    if (modSlotIdx == 4) {
        return snap.usingPulsePlus
            && snap.getParamValue(ParamId::Cv2Source) != 0
            && snap.getParamValue(ParamId::Cv2Amount) != 64;
    }
    static constexpr ParamId kSrc[4] = { ParamId::Mod1Source, ParamId::Mod2Source, ParamId::Mod3Source, ParamId::Mod4Source };
    static constexpr ParamId kAmt[4] = { ParamId::Mod1Amount, ParamId::Mod2Amount, ParamId::Mod3Amount, ParamId::Mod4Amount };
    if (modSlotIdx < 0 || modSlotIdx > 3) return false;
    return snap.getParamValue(kSrc[modSlotIdx]) != 0 && snap.getParamValue(kAmt[modSlotIdx]) != 64;
}

} // namespace

PulseEditorDeck::PulseEditorDeck() {
    buildLayout();
}

void PulseEditorDeck::buildLayout() {
    using pulseparams::ParamId;
    cards_.clear();
    slots_.clear();
    slots_.reserve(pulseparams::kParamCount);

    constexpr float kLeftX = 56.0f;
    constexpr float kGap = 8.0f;
    constexpr float kCardHdrH = 18.0f;

    auto addRowCard = [&](const char* title, const char* tag,
                          float x, float y, float w, float h,
                          bool coralTag,
                          std::initializer_list<ParamId> params,
                          std::initializer_list<float> weights = {}) {
        cards_.push_back({ title, tag, { x, y, w, h }, coralTag, false, -1 });
        const float bodyX = x + 4.0f;
        const float bodyY = y + kCardHdrH + 1.0f;
        const float bodyW = w - 8.0f;
        const float bodyH = h - kCardHdrH - 3.0f;
        const size_t n = params.size();
        if (n == 0) return;

        std::vector<float> ws(n, 1.0f);
        float totalW = float(n);
        if (weights.size() == n) {
            ws.assign(weights.begin(), weights.end());
            totalW = 0.0f;
            for (float wt : ws) totalW += wt;
        }

        float cx = bodyX;
        size_t i = 0;
        for (ParamId pid : params) {
            const float cw = bodyW * (ws[i] / totalW);
            slots_.push_back({ pid, { cx + 1.0f, bodyY, cw - 2.0f, bodyH }, false });
            cx += cw;
            ++i;
        }
    };

    // --- ROW 1 (y = 842..946, H = 104): OSC 1 (4), OSC 2 (6), OSC 3 (3), MIXER (5) ---
    constexpr float r1Y = 842.0f;
    constexpr float r1H = 104.0f;
    addRowCard("OSCILLATOR 1", "OSC1", kLeftX, r1Y, 288.0f, r1H, false,
               { ParamId::Osc1Semi, ParamId::Osc1Tune, ParamId::Osc1Shape, ParamId::Osc1Pw });
    addRowCard("OSCILLATOR 2", "OSC2", kLeftX + 288.0f + kGap, r1Y, 432.0f, r1H, false,
               { ParamId::Osc2Semi, ParamId::Osc2Tune, ParamId::Osc2Shape, ParamId::Osc2Pw,
                 ParamId::Osc2Sync, ParamId::Osc2Keytrack });
    addRowCard("OSCILLATOR 3", "OSC3", kLeftX + 720.0f + kGap * 2.0f, r1Y, 218.0f, r1H, false,
               { ParamId::Osc3Semi, ParamId::Osc3Tune, ParamId::Osc3Shape });
    addRowCard("ANALOG MIXER", "MIX", kLeftX + 938.0f + kGap * 3.0f, r1Y, 366.0f, r1H, false,
               { ParamId::Osc1Level, ParamId::Osc2Level, ParamId::Osc3Level,
                 ParamId::NoiseLevel, ParamId::ExtInLevel });

    // --- ROW 2 (y = 952..1056, H = 104): VCF (7), VCA (3), ENV 1 (6), ENV 2 (6) ---
    constexpr float r2Y = 952.0f;
    constexpr float r2H = 104.0f;
    addRowCard("24 dB LADDER VCF", "VCF", kLeftX, r2Y, 432.0f, r2H, true,
               { ParamId::Cutoff, ParamId::Resonance, ParamId::VcfKeytrack,
                 ParamId::VcfEnv1Sens, ParamId::VcfVeloSens, ParamId::VcfModAmt, ParamId::VcfModSrc },
               { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.28f });
    addRowCard("STEREO VCA", "VCA", kLeftX + 432.0f + kGap, r2Y, 180.0f, r2H, false,
               { ParamId::Volume, ParamId::VcaVeloSens, ParamId::Panning });
    addRowCard("ENV 1  \xC2\xB7  FILTER", "ENV1", kLeftX + 612.0f + kGap * 2.0f, r2Y, 346.0f, r2H, false,
               { ParamId::Env1Attack, ParamId::Env1Decay, ParamId::Env1Sustain,
                 ParamId::Env1Release, ParamId::Env1Keytrack, ParamId::Env1Trigger },
               { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.15f });
    addRowCard("ENV 2  \xC2\xB7  AMP", "ENV2", kLeftX + 958.0f + kGap * 3.0f, r2Y, 346.0f, r2H, false,
               { ParamId::Env2Attack, ParamId::Env2Decay, ParamId::Env2Sustain,
                 ParamId::Env2Release, ParamId::Env2Keytrack, ParamId::Env2Trigger },
               { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.15f });

    // --- ROW 3 (y = 1062..1166, H = 104): LFO (4), PITCH/GLIDE (5), ARP (5), GLOBAL (4) ---
    constexpr float r3Y = 1062.0f;
    constexpr float r3H = 104.0f;
    addRowCard("LFO 1 & 2", "LFO", kLeftX, r3Y, 290.0f, r3H, false,
               { ParamId::Lfo1Speed, ParamId::Lfo1Shape, ParamId::Lfo2Speed, ParamId::Lfo2Delay },
               { 1.0f, 1.22f, 1.0f, 1.0f });
    addRowCard("PITCH & PORTAMENTO", "PTCH", kLeftX + 290.0f + kGap, r3Y, 364.0f, r3H, false,
               { ParamId::PitchModAmt, ParamId::PitchModSrc, ParamId::GlideTime,
                 ParamId::GlideMode, ParamId::PitchbendScale },
               { 1.0f, 1.22f, 1.0f, 0.96f, 1.0f });
    addRowCard("ARPEGGIATOR", "ARP", kLeftX + 654.0f + kGap * 2.0f, r3Y, 364.0f, r3H, false,
               { ParamId::ArpActive, ParamId::ArpRange, ParamId::ArpClock,
                 ParamId::ArpTempo, ParamId::ArpMode },
               { 1.05f, 0.95f, 1.15f, 1.0f, 1.12f });
    addRowCard("GLOBAL  \xC2\xB7  SYSEX", "GLB", kLeftX + 1018.0f + kGap * 3.0f, r3Y, 286.0f, r3H, true,
               { ParamId::GlobalMasterTune, ParamId::GlobalControlX,
                 ParamId::GlobalMidiChannel, ParamId::GlobalDeviceId },
               { 1.0f, 1.0f, 1.22f, 0.95f });

    // Row 4 (y = 1172..1248, H = 76): MOD MATRIX SLOTS 1..4 + PULSE+ CV 2
    constexpr float r4Y = 1172.0f;
    constexpr float r4H = 76.0f;
    constexpr float modW = 260.0f;
    static constexpr const char* kModTitles[4] = { "MOD UNIT 1", "MOD UNIT 2", "MOD UNIT 3", "MOD UNIT 4" };
    static constexpr const char* kModTags[4]   = { "MOD1", "MOD2", "MOD3", "MOD4" };
    static constexpr ParamId kModIds[4][3] = {
        { ParamId::Mod1Source, ParamId::Mod1Amount, ParamId::Mod1Dest },
        { ParamId::Mod2Source, ParamId::Mod2Amount, ParamId::Mod2Dest },
        { ParamId::Mod3Source, ParamId::Mod3Amount, ParamId::Mod3Dest },
        { ParamId::Mod4Source, ParamId::Mod4Amount, ParamId::Mod4Dest }
    };

    for (int m = 0; m < 4; ++m) {
        const float x = kLeftX + float(m) * (modW + kGap);
        cards_.push_back({ kModTitles[m], kModTags[m], { x, r4Y, modW, r4H }, false, false, m });
        const float by = r4Y + 18.0f;
        const float bh = r4H - 20.0f;
        slots_.push_back({ kModIds[m][0], { x + 6.0f,   by, 88.0f, bh }, true });
        slots_.push_back({ kModIds[m][1], { x + 97.0f,  by, 66.0f, bh }, true });
        slots_.push_back({ kModIds[m][2], { x + 166.0f, by, 88.0f, bh }, true });
    }

    // Slot 5: Pulse+ CV 2 Output Mod Routing (CC 22 + CC 23)
    const float cvX = kLeftX + 4.0f * (modW + kGap);
    constexpr float cvW = 256.0f;
    cards_.push_back({ "CV 2 OUT", "PULSE+", { cvX, r4Y, cvW, r4H }, true, true, 4 });
    const float by = r4Y + 18.0f;
    const float bh = r4H - 20.0f;
    slots_.push_back({ ParamId::Cv2Source, { cvX + 6.0f,   by, 94.0f, bh }, true });
    slots_.push_back({ ParamId::Cv2Amount, { cvX + 104.0f, by, 68.0f, bh }, true });
}

int PulseEditorDeck::hitTestParam(juce::Point<float> lp) const {
    if (lp.y < kDeckTopY) return -1;
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].bounds.contains(lp)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

juce::Rectangle<float> PulseEditorDeck::getControlRect(pulseparams::ParamId id) const {
    for (const auto& s : slots_) {
        if (s.id == id) return s.bounds;
    }
    return {};
}

void PulseEditorDeck::drawSlantedCardTag(juce::Graphics& g,
                                         juce::Rectangle<float> headerRect,
                                         float tagW,
                                         const char* tag,
                                         juce::Colour fillCol) const {
    const float slant = 4.5f;
    const float xRight = headerRect.getRight();
    const float xLeftTop = xRight - tagW + slant;
    const float xLeftBot = xRight - tagW;

    juce::Path p;
    p.startNewSubPath(xLeftTop, headerRect.getY());
    p.lineTo(xRight, headerRect.getY());
    p.lineTo(xRight, headerRect.getBottom());
    p.lineTo(xLeftBot, headerRect.getBottom());
    p.closeSubPath();

    g.setColour(fillCol);
    g.fillPath(p);

    g.setColour(juce::Colour(0xFF121822));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold | juce::Font::italic));
    const juce::Rectangle<float> tr(xLeftBot + slant * 0.6f, headerRect.getY(),
                                    tagW - slant * 0.6f, headerRect.getHeight());
    g.drawText(tag, tr, juce::Justification::centred, false);
}

void PulseEditorDeck::drawMiniKnob(juce::Graphics& g,
                                   juce::Rectangle<float> r,
                                   const pulseparams::ParamSpec& s,
                                   int rawVal,
                                   bool compact,
                                   bool isRed,
                                   bool dimmed,
                                   bool hovered,
                                   bool dragging) const {
    const float cx = r.getCentreX();
    const float skirtR = compact ? 13.0f : 15.8f;
    const float capR   = compact ? 9.8f  : 11.8f;
    const float cy     = compact ? (r.getY() + 22.5f) : (r.getY() + 38.5f);

    const float startA = -2.356f;
    const float endA   =  2.356f;
    const float norm   = pulseparams::paramToNorm(s, rawVal);
    const float curA   = startA + norm * (endA - startA);
    const float alpha  = dimmed ? 0.68f : 1.0f;

    // Top parameter label (omitted on compact Row 4 knob; "AMT" renders inline in its readout pill)
    if (!compact) {
        const juce::Rectangle<float> lblR(r.getX(), r.getY() + 1.0f, r.getWidth(), 13.0f);
        const bool isPlusBadge = s.pulsePlusOnly;
        g.setFont(juce::FontOptions(8.4f, juce::Font::bold));
        juce::Colour lblCol = juce::Colour(epal::kSilkMid);
        if (isPlusBadge) lblCol = juce::Colour(dimmed ? 0xFF8B99AE : epal::kEmerald);
        if (hovered) lblCol = juce::Colours::white;
        if (dragging) lblCol = juce::Colour(epal::kCoralBright);
        g.setColour(lblCol.withMultipliedAlpha(alpha));
        g.drawText(isPlusBadge ? juce::String(s.shortLabel) + "+" : juce::String(s.shortLabel),
                   lblR, juce::Justification::centred, false);
    }

    // Arc track + luminous value arc
    const float arcR = skirtR + 3.2f;
    juce::Path bgArc;
    bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, startA, endA, true);
    g.setColour(juce::Colour(0xFF283344).withMultipliedAlpha(alpha));
    g.strokePath(bgArc, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float aFrom = s.bipolar ? 0.0f : startA;
    const float aLow  = std::min(aFrom, curA);
    const float aHigh = std::max(aFrom, curA);
    if (aHigh - aLow > 0.01f) {
        juce::Path valArc;
        valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, aLow, aHigh, true);
        juce::Colour arcCol = juce::Colour(epal::kCyanGlow);
        if (s.bipolar) arcCol = juce::Colour(epal::kCoralBright);
        if (s.pulsePlusOnly) arcCol = juce::Colour(epal::kEmerald);
        if (isRed) arcCol = juce::Colour(0xFFFF4634);
        g.setColour(arcCol.withAlpha(0.24f * alpha));
        g.strokePath(valArc, juce::PathStrokeType(3.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(arcCol.withMultipliedAlpha(alpha));
        g.strokePath(valArc, juce::PathStrokeType(1.75f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Center detent tick for bipolar knobs
    if (s.bipolar) {
        g.setColour(juce::Colour(epal::kSilkMid).withMultipliedAlpha(alpha));
        g.fillEllipse(cx - 1.1f, cy - arcR - 2.6f, 2.2f, 2.2f);
    }

    // Studio cast drop shadow
    g.setColour(juce::Colour(0x8803060A));
    g.fillEllipse(cx - skirtR + 1.8f, cy - skirtR + 3.8f, skirtR * 2.0f, skirtR * 2.0f);

    // Tapered Waldorf knob skirt
    const juce::Colour skirtTop = isRed ? juce::Colour(0xFFD8281D) : juce::Colour(0xFF495464);
    const juce::Colour skirtBot = isRed ? juce::Colour(0xFF6B0D0A) : juce::Colour(0xFF1A202B);
    juce::ColourGradient skirtG(skirtTop.withMultipliedAlpha(alpha), cx - skirtR * 0.6f, cy - skirtR * 0.7f,
                                skirtBot.withMultipliedAlpha(alpha), cx + skirtR * 0.65f, cy + skirtR * 0.8f, false);
    g.setGradientFill(skirtG);
    g.fillEllipse(cx - skirtR, cy - skirtR, skirtR * 2.0f, skirtR * 2.0f);

    juce::Colour skirtBorder = juce::Colour(hovered ? 0x90FFFFFF : 0x6606090E);
    if (dragging) skirtBorder = juce::Colour(epal::kCoralBright);
    g.setColour(skirtBorder);
    g.drawEllipse(cx - skirtR, cy - skirtR, skirtR * 2.0f, skirtR * 2.0f, dragging ? 1.3f : 0.9f);

    // Sculpted matte cap
    const juce::Colour capTop = isRed ? juce::Colour(0xFFF63D2D) : juce::Colour(0xFF7B8798);
    const juce::Colour capMid = isRed ? juce::Colour(epal::kRedKnobMid) : juce::Colour(0xFF566172);
    const juce::Colour capBot = isRed ? juce::Colour(0xFF9F1611) : juce::Colour(0xFF37404E);
    juce::ColourGradient capG(capTop.withMultipliedAlpha(alpha), cx - capR * 0.6f, cy - capR * 0.65f,
                              capBot.withMultipliedAlpha(alpha), cx + capR * 0.6f, cy + capR * 0.75f, false);
    capG.addColour(0.52, capMid.withMultipliedAlpha(alpha));
    g.setGradientFill(capG);
    g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

    // Crisp white pointer notch
    const float ix0 = cx + std::sin(curA) * 3.0f;
    const float iy0 = cy - std::cos(curA) * 3.0f;
    const float ix1 = cx + std::sin(curA) * (capR - 1.2f);
    const float iy1 = cy - std::cos(curA) * (capR - 1.2f);
    g.setColour(juce::Colour(0x68000000));
    g.drawLine(ix0 + 0.8f, iy0 + 0.8f, ix1 + 0.8f, iy1 + 0.8f, 2.4f);
    g.setColour(juce::Colours::white.withMultipliedAlpha(alpha));
    g.drawLine(ix0, iy0, ix1, iy1, 2.0f);

    // Crisp recessed dark value pill underneath
    const float valY = compact ? (r.getBottom() - 15.5f) : (r.getBottom() - 18.0f);
    const float valH = compact ? 14.5f : 16.0f;
    const juce::Rectangle<float> valPill(r.getX() + 2.0f, valY, r.getWidth() - 4.0f, valH);
    g.setColour(juce::Colour(epal::kPillBg));
    g.fillRoundedRectangle(valPill, 3.0f);
    juce::Colour pillBorder = juce::Colour(hovered ? epal::kHairlineLit : 0xFF232E3E);
    if (dragging) pillBorder = juce::Colour(epal::kCoralBright);
    g.setColour(pillBorder);
    g.drawRoundedRectangle(valPill, 3.0f, 0.85f);

    const juce::String valStr(pulseparams::formatValue(s, rawVal));
    if (compact) {
        const juce::Font fTag(juce::FontOptions(7.6f, juce::Font::bold));
        const juce::Font fVal(juce::FontOptions(8.5f, juce::Font::bold));
        const juce::String sTag("AMT ");
        const float wTag = juce::GlyphArrangement::getStringWidth(fTag, sTag);
        const float wVal = juce::GlyphArrangement::getStringWidth(fVal, valStr);
        const float sx = valPill.getCentreX() - (wTag + wVal) * 0.5f;
        g.setFont(fTag);
        g.setColour(juce::Colour(epal::kSilkDim).withMultipliedAlpha(alpha));
        g.drawText(sTag, sx, valPill.getY(), wTag + 2.0f, valPill.getHeight(), juce::Justification::centredLeft, false);
        g.setFont(fVal);
        g.setColour((dragging ? juce::Colour(epal::kCoralBright) : juce::Colour(epal::kSilkWhite))
                        .withMultipliedAlpha(alpha));
        g.drawText(valStr, sx + wTag, valPill.getY(), wVal + 4.0f, valPill.getHeight(), juce::Justification::centredLeft, false);
        return;
    }
    g.setFont(juce::FontOptions(8.9f, juce::Font::bold));
    g.setColour((dragging ? juce::Colour(epal::kCoralBright) : juce::Colour(epal::kSilkWhite))
                    .withMultipliedAlpha(alpha));
    g.drawText(valStr, valPill, juce::Justification::centred, false);
}

void PulseEditorDeck::drawToggleControl(juce::Graphics& g,
                                        juce::Rectangle<float> r,
                                        const pulseparams::ParamSpec& s,
                                        int rawVal,
                                        bool hovered) const {
    const bool on = (rawVal != 0);
    juce::Colour ledCol = juce::Colour(epal::kCoralBright);
    if (s.id == pulseparams::ParamId::Osc2Keytrack) ledCol = juce::Colour(epal::kEmerald);
    if (s.id == pulseparams::ParamId::Osc2Sync) ledCol = juce::Colour(epal::kCyanGlow);

    // Top micro-label
    g.setFont(juce::FontOptions(8.4f, juce::Font::bold));
    g.setColour(hovered ? juce::Colours::white : juce::Colour(epal::kSilkMid));
    g.drawText(s.shortLabel, juce::Rectangle<float>(r.getX(), r.getY() + 1.0f, r.getWidth(), 13.0f),
               juce::Justification::centred, false);

    // Sculpted tactile square switch cap
    const float swW = std::min(44.0f, r.getWidth() - 10.0f);
    const float swH = 34.0f;
    const juce::Rectangle<float> swR(r.getCentreX() - swW * 0.5f, r.getY() + 21.5f, swW, swH);

    g.setColour(juce::Colour(0xFF070A0F));
    g.fillRoundedRectangle(swR.expanded(1.5f), 5.0f);
    uint32_t capTopHex = hovered ? 0xFF242F3F : 0xFF1C2431;
    if (on) capTopHex = 0xFF2A3748;
    juce::ColourGradient capG(juce::Colour(capTopHex),
                              swR.getX(), swR.getY(),
                              juce::Colour(on ? 0xFF1A2330 : 0xFF121822),
                              swR.getX(), swR.getBottom(), false);
    g.setGradientFill(capG);
    g.fillRoundedRectangle(swR, 4.0f);
    juce::Colour swBorder = juce::Colour(hovered ? epal::kHairlineLit : epal::kHairline);
    if (on) swBorder = ledCol.withAlpha(0.85f);
    g.setColour(swBorder);
    g.drawRoundedRectangle(swR, 4.0f, on ? 1.15f : 0.9f);

    drawMiniJewel(g, { swR.getCentreX(), swR.getY() + 10.0f }, 3.2f, on, ledCol, juce::Colour(0xFF28313D));

    const juce::String valStr(pulseparams::formatValue(s, rawVal));
    g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
    g.setColour(on ? juce::Colours::white : juce::Colour(epal::kSilkDim));
    g.drawText(valStr, swR.withTrimmedTop(14.0f), juce::Justification::centred, false);

    // Bottom MIDI CC legend pill (aligns cleanly with neighboring knob readouts without duplicating state text)
    const juce::Rectangle<float> subPill(r.getX() + 3.0f, r.getBottom() - 18.0f, r.getWidth() - 6.0f, 16.0f);
    g.setColour(juce::Colour(epal::kPillBg));
    g.fillRoundedRectangle(subPill, 3.0f);
    g.setColour(on ? ledCol.withAlpha(0.35f) : juce::Colour(0xFF232E3E));
    g.drawRoundedRectangle(subPill, 3.0f, 0.85f);
    g.setFont(juce::FontOptions(8.1f, juce::Font::plain));
    g.setColour(juce::Colour(epal::kSilkDim));
    g.drawText("CC " + juce::String(s.cc), subPill, juce::Justification::centred, false);
}

void PulseEditorDeck::drawSegmentedControl(juce::Graphics& g,
                                           juce::Rectangle<float> r,
                                           const pulseparams::ParamSpec& s,
                                           int rawVal,
                                           bool hovered) const {
    const int count = std::max(1, s.maxVal - s.minVal + 1);
    const int curIdx = std::clamp(rawVal - s.minVal, 0, count - 1);
    const bool isWave = (s.fmt == pulseparams::ParamFormat::Osc13Shape || s.fmt == pulseparams::ParamFormat::Osc2Shape);
    const bool isArpAct = (s.id == pulseparams::ParamId::ArpActive);
    const juce::Colour accent = (isArpAct && curIdx > 0) ? juce::Colour(epal::kEmerald)
                                                         : juce::Colour(epal::kCoralBright);

    // Top micro-label
    g.setFont(juce::FontOptions(8.4f, juce::Font::bold));
    g.setColour(hovered ? juce::Colours::white : juce::Colour(epal::kSilkMid));
    g.drawText(s.shortLabel, juce::Rectangle<float>(r.getX(), r.getY() + 1.0f, r.getWidth(), 13.0f),
               juce::Justification::centred, false);

    // Tactile stepped selector pad
    const juce::Rectangle<float> pad(r.getX() + 3.0f, r.getY() + 20.5f, r.getWidth() - 6.0f, 36.0f);
    juce::ColourGradient bg(juce::Colour(hovered ? 0xFF222D3E : 0xFF17202E), pad.getX(), pad.getY(),
                            juce::Colour(0xFF101620), pad.getX(), pad.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(pad, 4.0f);
    g.setColour(hovered ? juce::Colour(epal::kCoral) : juce::Colour(epal::kHairline));
    g.drawRoundedRectangle(pad, 4.0f, hovered ? 1.15f : 0.9f);

    if (isWave) {
        const juce::Rectangle<float> waveR(pad.getCentreX() - 14.0f, pad.getY() + 6.0f, 28.0f, 14.0f);
        drawWaveformMiniGlyph(g, waveR, curIdx, s.fmt == pulseparams::ParamFormat::Osc2Shape, accent);
    }
    if (!isWave) {
        g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
        g.setColour(isArpAct && curIdx == 0 ? juce::Colour(epal::kSilkMid) : juce::Colours::white);
        g.drawText(pulseparams::formatValue(s, rawVal),
                   pad.withTrimmedBottom(10.0f), juce::Justification::centred, false);
    }

    // Step dots indicating active option position
    const float dotSpacing = std::min(10.0f, (pad.getWidth() - 10.0f) / float(count));
    const float dotsW = dotSpacing * float(count - 1);
    const float dotStartX = pad.getCentreX() - dotsW * 0.5f;
    const float dotY = pad.getBottom() - 6.5f;
    for (int i = 0; i < count; ++i) {
        const bool active = (i == curIdx);
        const float dx = dotStartX + float(i) * dotSpacing;
        const float dotR = active ? 2.4f : 1.6f;
        g.setColour(active ? accent : juce::Colour(0xFF3A4658));
        g.fillEllipse(dx - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);
    }

    // Bottom readout pill (shows wave name under wave glyph; shows CC legend under text-labeled pads)
    const juce::Rectangle<float> valPill(r.getX() + 3.0f, r.getBottom() - 18.0f, r.getWidth() - 6.0f, 16.0f);
    g.setColour(juce::Colour(epal::kPillBg));
    g.fillRoundedRectangle(valPill, 3.0f);
    g.setColour(hovered ? juce::Colour(epal::kHairlineLit) : juce::Colour(0xFF232E3E));
    g.drawRoundedRectangle(valPill, 3.0f, 0.85f);
    if (isWave) {
        g.setFont(juce::FontOptions(8.7f, juce::Font::bold));
        g.setColour(juce::Colour(epal::kSilkWhite));
        g.drawText(pulseparams::formatValue(s, rawVal), valPill, juce::Justification::centred, false);
        return;
    }
    g.setFont(juce::FontOptions(8.1f, juce::Font::plain));
    g.setColour(juce::Colour(epal::kSilkDim));
    g.drawText("CC " + juce::String(s.cc), valPill, juce::Justification::centred, false);
}

void PulseEditorDeck::drawMenuControl(juce::Graphics& g,
                                      juce::Rectangle<float> r,
                                      const pulseparams::ParamSpec& s,
                                      int rawVal,
                                      bool compact,
                                      bool dimmed,
                                      bool hovered) const {
    const float alpha = dimmed ? 0.68f : 1.0f;
    const bool isAssigned = (s.fmt == pulseparams::ParamFormat::ModSrc) ? (rawVal != 0) : true;

    const juce::Rectangle<float> lblR(r.getX(), r.getY() + (compact ? 3.0f : 1.0f),
                                      r.getWidth(), compact ? 12.0f : 13.0f);
    g.setFont(juce::FontOptions(compact ? 8.0f : 8.4f, juce::Font::bold));
    g.setColour((hovered ? juce::Colours::white : juce::Colour(epal::kSilkMid)).withMultipliedAlpha(alpha));
    g.drawText(s.shortLabel, lblR, juce::Justification::centred, false);

    // Smoked-glass interactive dropdown pill
    const juce::Rectangle<float> pill = compact
        ? juce::Rectangle<float>(r.getX() + 2.0f, r.getY() + 18.0f, r.getWidth() - 4.0f, 32.0f)
        : juce::Rectangle<float>(r.getX() + 3.0f, r.getY() + 24.0f, r.getWidth() - 6.0f, 30.0f);

    g.setColour(juce::Colour(hovered ? epal::kPillHover : epal::kPillBg).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(pill, 4.0f);
    juce::Colour borderCol = juce::Colour(epal::kHairline);
    if (isAssigned && compact) borderCol = juce::Colour(0xFF3E4F66);
    if (hovered) borderCol = juce::Colour(epal::kCoralBright);
    g.setColour(borderCol.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(pill, 4.0f, hovered ? 1.15f : 0.9f);

    // Text left-aligned with clean clearance for dropdown chevron
    const juce::String valStr(pulseparams::formatValue(s, rawVal));
    g.setFont(juce::FontOptions(compact ? 9.3f : 9.0f, juce::Font::bold));
    g.setColour((isAssigned ? juce::Colour(epal::kSilkWhite) : juce::Colour(epal::kSilkDim))
                    .withMultipliedAlpha(alpha));
    g.drawText(valStr, pill.withTrimmedLeft(5.0f).withTrimmedRight(13.0f),
               juce::Justification::centredLeft, true);

    // Crisp vector downward chevron
    const float ax = pill.getRight() - 7.5f;
    const float ay = pill.getCentreY();
    juce::Path chev;
    chev.startNewSubPath(ax - 2.8f, ay - 1.4f);
    chev.lineTo(ax, ay + 1.9f);
    chev.lineTo(ax + 2.8f, ay - 1.4f);
    g.setColour(juce::Colour(hovered ? epal::kCoralBright : epal::kSilkMid).withMultipliedAlpha(alpha));
    g.strokePath(chev, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

    // Subtle hint pill at bottom of non-compact menu controls so baseline matches knobs cleanly
    if (!compact) {
        const juce::Rectangle<float> subPill(r.getX() + 3.0f, r.getBottom() - 18.0f, r.getWidth() - 6.0f, 16.0f);
        g.setColour(juce::Colour(epal::kPillBg));
        g.fillRoundedRectangle(subPill, 3.0f);
        g.setColour(juce::Colour(0xFF232E3E));
        g.drawRoundedRectangle(subPill, 3.0f, 0.85f);
        g.setFont(juce::FontOptions(8.1f, juce::Font::plain));
        g.setColour(juce::Colour(epal::kSilkDim));
        const juce::String ccTag = (s.cc != pulseparams::kNoCc)
            ? ("CC " + juce::String(s.cc))
            : "SYSEX";
        g.drawText(ccTag, subPill, juce::Justification::centred, false);
    }
}

void PulseEditorDeck::paint(juce::Graphics& g,
                            const OpenAmPulseProcessor::UiSnapshot& snap,
                            const juce::Image& nextelTile,
                            int hoverSlotIdx,
                            int dragSlotIdx) const {
    constexpr float kW = 1440.0f;

    // 1. Machined horizontal seam separating keyboard unit from Full Editor Deck
    g.setColour(juce::Colour(0xFF070A0F));
    g.fillRect(0.0f, kDeckTopY - 1.0f, kW, 3.0f);
    g.setColour(juce::Colour(0x22FFFFFF));
    g.drawHorizontalLine(int(kDeckTopY + 2.0f), 44.0f, kW - 44.0f);

    // 2. Main Nextel deck plate + cached powder-coat grain
    const juce::Rectangle<float> body(44.0f, kDeckTopY + 2.0f, kW - 88.0f, kDeckHeight - 2.0f);
    juce::ColourGradient deckGrad(juce::Colour(epal::kDeckTop), 0.0f, body.getY(),
                                  juce::Colour(epal::kDeckBot), 0.0f, body.getBottom(), false);
    g.setGradientFill(deckGrad);
    g.fillRect(body);

    if (nextelTile.isValid()) {
        g.setTiledImageFill(nextelTile, 0, 0, 1.0f);
        g.fillRect(body);
    }

    // 3. Matching beveled gunmetal Waldorf side cheeks extending cleanly down to y = 1260
    auto drawCheek = [&](float x, bool isLeft) {
        const juce::Rectangle<float> cheek(x, kDeckTopY + 2.0f, 44.0f, kDeckHeight - 2.0f);
        juce::ColourGradient cg(juce::Colour(isLeft ? 0xFF232C3B : 0xFF141B25), x, kDeckTopY,
                                juce::Colour(isLeft ? 0xFF141B25 : 0xFF232C3B), x + 44.0f, kDeckTopY, false);
        g.setGradientFill(cg);
        g.fillRect(cheek);
        const float seamX = isLeft ? 44.0f : kW - 44.0f;
        g.setColour(juce::Colour(0xFF080B10));
        g.drawVerticalLine(int(seamX), kDeckTopY, kDeckBottomY);
        g.setColour(juce::Colour(0x1EFFFFFF));
        g.drawVerticalLine(int(seamX + (isLeft ? 1.0f : -1.0f)), kDeckTopY, kDeckBottomY);
    };
    drawCheek(0.0f, true);
    drawCheek(kW - 44.0f, false);

    // 4. Full Parameter Editor Deck Header Strip (y = 814..838)
    {
        g.setColour(juce::Colour(epal::kCoral));
        g.fillRoundedRectangle(56.0f, kDeckTopY + 8.0f, 3.5f, 14.0f, 1.5f);

        g.setColour(juce::Colour(epal::kSilkWhite));
        g.setFont(juce::FontOptions(10.8f, juce::Font::bold));
        g.drawText("FULL PARAMETER EDITOR", 66, int(kDeckTopY + 6.0f), 178, 18,
                   juce::Justification::centredLeft, false);

        g.setColour(juce::Colour(epal::kSilkDim));
        g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
        g.drawText(juce::String(juce::CharPointer_UTF8("\xC2\xB7  ALL 72 WALDORF PULSE / PULSE+ PARAMETERS")),
                   244, int(kDeckTopY + 7.0f), 310, 16, juce::Justification::centredLeft, false);

        // Dynamic live parameter inspection readout on the right (or subtle interaction legend when idle)
        const int inspectIdx = (dragSlotIdx >= 0) ? dragSlotIdx : hoverSlotIdx;
        const bool hasInspect = (inspectIdx >= 0 && inspectIdx < int(slots_.size()));
        if (hasInspect) {
            const auto& s = pulseparams::spec(slots_[size_t(inspectIdx)].id);
            const int v = snap.getParamValue(s.id);
            const juce::String srcTag = (s.cc != pulseparams::kNoCc)
                ? ("CC " + juce::String(s.cc))
                : "SYSEX GLB";
            const juce::String info = juce::String(s.fullName).toUpperCase()
                + "  (" + srcTag + ")  =  " + juce::String(pulseparams::formatOption(s, v));

            const juce::Rectangle<float> pill(840.0f, kDeckTopY + 6.0f, 544.0f, 19.0f);
            g.setColour(juce::Colour(epal::kPillBg));
            g.fillRoundedRectangle(pill, 4.0f);
            g.setColour(juce::Colour(dragSlotIdx >= 0 ? epal::kCoralBright : epal::kCoral));
            g.drawRoundedRectangle(pill, 4.0f, 0.9f);
            g.setColour(juce::Colour(epal::kSilkWhite));
            g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
            g.drawText(info, pill.reduced(8.0f, 0.0f), juce::Justification::centredRight, true);
        }
        if (!hasInspect) {
            g.setColour(juce::Colour(epal::kSilkDim));
            g.setFont(juce::FontOptions(8.7f, juce::Font::plain));
            g.drawText(juce::String(juce::CharPointer_UTF8(
                           "DRAG KNOBS  \xC2\xB7  SHIFT FINE  \xC2\xB7  DBL-CLICK DEFAULT  \xC2\xB7  SCROLL STEP  \xC2\xB7  CLICK MENUS")),
                       746, int(kDeckTopY + 7.0f), 526, 16, juce::Justification::centredRight, false);

            const juce::Rectangle<float> badge(1278.0f, kDeckTopY + 6.5f, 106.0f, 18.0f);
            g.setColour(juce::Colour(snap.usingPulsePlus ? 0xFF172C24 : 0xFF17202E));
            g.fillRoundedRectangle(badge, 3.5f);
            g.setColour(juce::Colour(snap.usingPulsePlus ? epal::kEmerald : epal::kHairlineLit));
            g.drawRoundedRectangle(badge, 3.5f, 0.9f);
            g.setColour(juce::Colour(snap.usingPulsePlus ? epal::kEmerald : epal::kSilkMid));
            g.setFont(juce::FontOptions(8.4f, juce::Font::bold));
            g.drawText(snap.usingPulsePlus ? "PULSE+  72 PARAMS" : "PULSE  72 PARAMS",
                       badge, juce::Justification::centred, false);
        }
    }

    // 5. Render all 17 authentic Waldorf Nextel Module Cards (12 Rows 1-3 + 5 Row 4 Mod/CV2 Slots)
    for (const auto& card : cards_) {
        const auto cb = card.bounds;
        const bool cardDimmed = card.pulsePlusCard && !snap.usingPulsePlus;

        juce::ColourGradient cardBg(juce::Colour(epal::kCardTop), cb.getX(), cb.getY(),
                                    juce::Colour(epal::kCardBot), cb.getX(), cb.getBottom(), false);
        g.setGradientFill(cardBg);
        g.fillRoundedRectangle(cb, 4.0f);

        const juce::Rectangle<float> hdr(cb.getX(), cb.getY(), cb.getWidth(), 18.0f);
        g.setColour(juce::Colour(epal::kCardHdr));
        g.fillRoundedRectangle(hdr, 3.5f);
        g.fillRect(hdr.withTop(hdr.getBottom() - 4.0f));

        // Subtle Mod Slot active jewel LED inside Row 4 card headers
        float titleX = hdr.getX() + 7.0f;
        if (card.modSlotIndex >= 0) {
            const bool lit = isModSlotLit(snap, card.modSlotIndex);
            const juce::Colour dotCol = (card.modSlotIndex == 4)
                ? juce::Colour(epal::kEmerald)
                : juce::Colour(epal::kCoralBright);
            drawMiniJewel(g, { hdr.getX() + 10.0f, hdr.getCentreY() }, 3.0f,
                          lit, dotCol, juce::Colour(0xFF283344));
            titleX = hdr.getX() + 19.0f;
        }

        g.setColour(juce::Colour(cardDimmed ? 0xFF8B99AE : epal::kSilkWhite));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(juce::String(juce::CharPointer_UTF8(card.title)),
                   int(titleX), int(hdr.getY()), int(hdr.getWidth() - 56.0f), int(hdr.getHeight()),
                   juce::Justification::centredLeft, false);

        juce::Colour tagCol = juce::Colour(card.coralTag ? epal::kCoral : epal::kSilkWhite);
        if (card.pulsePlusCard) tagCol = juce::Colour(snap.usingPulsePlus ? epal::kEmerald : 0xFF8B99AE);
        drawSlantedCardTag(g, hdr, card.pulsePlusCard ? 46.0f : 40.0f, card.tag, tagCol);

        g.setColour(juce::Colour(card.coralTag && !cardDimmed ? 0x99E6704B : epal::kHairline));
        g.drawHorizontalLine(int(hdr.getBottom()), cb.getX(), cb.getRight());
        g.drawRoundedRectangle(cb, 4.0f, 1.0f);

        // Static CV 2 analog jack indicator on right side of Slot 5 card (aligned with dropdown pill)
        if (card.modSlotIndex == 4) {
            const juce::Rectangle<float> jackR(cb.getRight() - 78.0f, cb.getY() + 36.0f, 70.0f, 32.0f);
            g.setColour(juce::Colour(epal::kPillBg));
            g.fillRoundedRectangle(jackR, 4.0f);
            g.setColour(juce::Colour(snap.usingPulsePlus ? 0x6639E87B : 0xFF283446));
            g.drawRoundedRectangle(jackR, 4.0f, 0.9f);
            g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
            g.setColour(juce::Colour(snap.usingPulsePlus ? epal::kEmerald : 0xFF8B99AE));
            g.drawText("CV 2 JACK", jackR.withHeight(16.0f), juce::Justification::centred, false);
            g.setFont(juce::FontOptions(7.5f, juce::Font::plain));
            g.setColour(juce::Colour(snap.usingPulsePlus ? epal::kSilkMid : epal::kSilkDim));
            g.drawText(snap.usingPulsePlus ? "ACTIVE" : "PULSE+ ONLY",
                       jackR.withTrimmedTop(15.0f), juce::Justification::centred, false);
        }
    }

    // 6. Render all 72 individual Waldorf parameter controls
    for (size_t i = 0; i < slots_.size(); ++i) {
        const auto& slot = slots_[i];
        const auto& s = pulseparams::spec(slot.id);
        const int rawVal = snap.getParamValue(slot.id);
        const bool hov = (hoverSlotIdx == int(i));
        const bool drg = (dragSlotIdx == int(i));
        const bool dim = s.pulsePlusOnly && !snap.usingPulsePlus;

        switch (s.kind) {
            case pulseparams::ControlKind::Knob:
                drawMiniKnob(g, slot.bounds, s, rawVal, slot.compactRow4, false, dim, hov, drg);
                break;
            case pulseparams::ControlKind::RedKnob:
                drawMiniKnob(g, slot.bounds, s, rawVal, slot.compactRow4, true, dim, hov, drg);
                break;
            case pulseparams::ControlKind::Toggle:
                drawToggleControl(g, slot.bounds, s, rawVal, hov);
                break;
            case pulseparams::ControlKind::Segmented:
                drawSegmentedControl(g, slot.bounds, s, rawVal, hov);
                break;
            case pulseparams::ControlKind::Menu:
                drawMenuControl(g, slot.bounds, s, rawVal, slot.compactRow4, dim, hov);
                break;
        }
    }
}

} // namespace pulseui
