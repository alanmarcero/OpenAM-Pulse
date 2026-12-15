#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "PulseParams.h"

#include <functional>
#include <vector>

namespace pulseui {

// Additive 1995 Waldorf Nextel Full Parameter Editor Deck (y = 810..1260 in 1440-wide logical space).
// Exposes all 72 Waldorf Pulse / Pulse+ parameters (68 sound CCs + 4 Global SysEx params) with
// zero removals from the authentic upper hardware faceplate and keyboard.
class PulseEditorDeck {
public:
    static constexpr float kDeckTopY = 810.0f;
    static constexpr float kDeckBottomY = 1260.0f;
    static constexpr float kDeckHeight = kDeckBottomY - kDeckTopY;

    struct ControlSlot {
        pulseparams::ParamId id = pulseparams::ParamId::Cutoff;
        juce::Rectangle<float> bounds;
        bool compactRow4 = false; // Row 4 mod matrix slots use tighter mini-knobs/dropdowns
    };

    struct CardBox {
        const char* title = "";
        const char* tag = "";
        juce::Rectangle<float> bounds;
        bool coralTag = false;
        bool pulsePlusCard = false;
        int modSlotIndex = -1; // 0..3 for Mod 1..4, 4 for CV2, -1 otherwise
    };

    PulseEditorDeck();

    const std::vector<ControlSlot>& controlSlots() const { return slots_; }
    const std::vector<CardBox>& cardBoxes() const { return cards_; }

    int hitTestParam(juce::Point<float> lp) const;
    juce::Rectangle<float> getControlRect(pulseparams::ParamId id) const;

    void paint(juce::Graphics& g,
               const OpenAmPulseProcessor::UiSnapshot& snap,
               const juce::Image& nextelTile,
               int hoverSlotIdx,
               int dragSlotIdx) const;

private:
    void buildLayout();

    void drawMiniKnob(juce::Graphics& g,
                      juce::Rectangle<float> r,
                      const pulseparams::ParamSpec& s,
                      int rawVal,
                      bool compact,
                      bool isRed,
                      bool dimmed,
                      bool hovered,
                      bool dragging) const;

    void drawToggleControl(juce::Graphics& g,
                           juce::Rectangle<float> r,
                           const pulseparams::ParamSpec& s,
                           int rawVal,
                           bool hovered) const;

    void drawSegmentedControl(juce::Graphics& g,
                              juce::Rectangle<float> r,
                              const pulseparams::ParamSpec& s,
                              int rawVal,
                              bool hovered) const;

    void drawMenuControl(juce::Graphics& g,
                         juce::Rectangle<float> r,
                         const pulseparams::ParamSpec& s,
                         int rawVal,
                         bool compact,
                         bool dimmed,
                         bool hovered) const;

    void drawSlantedCardTag(juce::Graphics& g,
                            juce::Rectangle<float> headerRect,
                            float tagW,
                            const char* tag,
                            juce::Colour fillCol) const;

    std::vector<CardBox> cards_;
    std::vector<ControlSlot> slots_;
};

} // namespace pulseui
