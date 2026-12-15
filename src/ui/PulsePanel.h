#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

#include <array>
#include <memory>

namespace pulseui {

// Flagship industrial-design hardware faceplate & studio monitor UI for OpenAM-Pulse.
// Models the iconic 1995 Waldorf Pulse / Pulse+ 2U brushed-graphite rackmount faceplate
// with signal-vermilion accents, mitered italic 7-segment LTS547AP LED readout,
// sculpted tactile switches, live 6x6x2 silkscreen matrix with vertical column guides,
// fluted metallic rotary potentiometers with live parameter rings, real-time dual-trace
// oscilloscope + 24 dB/oct Moog ladder frequency response analyzer, modulation meters,
// ribbed Pitch/Mod wheels, and a 49-key velocity keybed.
class PulsePanel : public juce::Component, private juce::Timer {
public:
    static constexpr int kLogicalW = 1380;
    static constexpr int kLogicalH = 800;

    explicit PulsePanel(OpenAmPulseProcessor& proc);
    ~PulsePanel() override;

    void refreshSnapshot();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    void timerCallback() override;

    // Logical layout geometry (1380 x 800)
    juce::Point<float> toLogical(juce::Point<float> p) const;
    juce::Rectangle<float> getFwPillRect(bool isPlus) const;
    juce::Rectangle<float> getTopBtnRect(int idx) const; // 0=LOAD ROM, 1=LOAD SYX, 2=SAVE SYX, 3=RANDOM, 4=REBOOT
    juce::Rectangle<float> getMasterKnobRect() const;
    juce::Rectangle<float> getDisplayWindowRect() const;
    juce::Rectangle<float> getPatchBannerRect() const;
    juce::Rectangle<float> getHwButtonRect(int idx) const; // 0=DOWN, 1=UP, 2=MODE, 3=SHIFT
    juce::Rectangle<float> getMatrixBayRect() const;
    juce::Rectangle<float> getMatrixCellRect(int row, int col) const;
    juce::Rectangle<float> getPotRect(int col) const;
    juce::Rectangle<float> getAnalyzerRect() const;
    juce::Rectangle<float> getPitchWheelRect() const;
    juce::Rectangle<float> getModWheelRect() const;
    juce::Rectangle<float> getKeyboardRect() const;

    int hitTestKeyboard(juce::Point<float> lp) const;
    int getLiveParamVal(int row, int col, bool page2) const;
    juce::String formatParamValue(int row, int col, bool page2, int rawVal) const;

    void showPatchBrowserMenu();
    void openRomChooser();
    void openSysexLoadChooser();
    void openSysexSaveChooser();

    // High-craft custom vector renderers
    void drawBrushedChassis(juce::Graphics& g) const;
    void drawRackEars(juce::Graphics& g) const;
    void drawTopHeaderBar(juce::Graphics& g) const;
    void drawBrandHeader(juce::Graphics& g) const;
    void draw7SegDisplayWindow(juce::Graphics& g) const;
    void drawMitered7SegDigit(juce::Graphics& g, juce::Rectangle<float> r, uint8_t segMask) const;
    void drawHardwareButtons(juce::Graphics& g) const;
    void drawStudioAnalyzer(juce::Graphics& g) const;
    void drawMatrixBay(juce::Graphics& g) const;
    void drawKnobsStrip(juce::Graphics& g) const;
    void drawHardwareKnob(juce::Graphics& g, juce::Rectangle<float> r, float liveNorm01,
                          const juce::String& label, const juce::String& valueStr,
                          bool bipolar, bool hovered, bool dragging, bool page2Accent) const;
    void drawJewelLed(juce::Graphics& g, juce::Point<float> center, float radius,
                      bool on, juce::Colour litCol, juce::Colour offCol) const;
    void drawStereoMeters(juce::Graphics& g, juce::Rectangle<float> r) const;
    void drawModWheel(juce::Graphics& g, juce::Rectangle<float> r, float norm01,
                      const char* label, bool centerNotch) const;
    void drawKeybed(juce::Graphics& g, juce::Rectangle<float> r) const;

    OpenAmPulseProcessor& proc_;
    OpenAmPulseProcessor::UiSnapshot snap_;

    // Interactive state
    int dragPotIdx_ = -1;
    bool dragMaster_ = false;
    bool dragPitch_ = false;
    bool dragMod_ = false;
    float dragStartY_ = 0.0f;
    float dragStartVal_ = 0.0f;
    int heldHwBtn_ = -1;
    int mouseMidiNote_ = -1;

    int hoverTopBtn_ = -1;
    int hoverFwPill_ = -1; // 0=Pulse, 1=Pulse+
    int hoverHwBtn_ = -1;
    int hoverPot_ = -1;
    int hoverMatrixRow_ = -1;
    int hoverMatrixCol_ = -1;
    bool hoverDisplay_ = false;

    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PulsePanel)
};

} // namespace pulseui
