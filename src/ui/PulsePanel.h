#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

#include <array>
#include <memory>

namespace pulseui {

// Authentic 1995 Waldorf Pulse / Pulse+ 2U Nextel faceplate paired with a
// recessed analog telemetry strip and matching Pulse-styled performance deck.
class PulsePanel : public juce::Component, private juce::Timer {
public:
    static constexpr int kLogicalW = 1440;
    static constexpr int kLogicalH = 810;

    explicit PulsePanel(OpenAmPulseProcessor& proc);
    ~PulsePanel() override;

    void refreshSnapshot();
    void setSnapshotOverride(const OpenAmPulseProcessor::UiSnapshot& snap);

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
    void buildNextelTexture();

    // Logical layout geometry (1440 x 810)
    juce::Point<float> toLogical(juce::Point<float> p) const;
    juce::Rectangle<float> getFwPillRect(bool isPlus) const;
    juce::Rectangle<float> getPatchBannerRect() const;
    juce::Rectangle<float> getPatchStepRect(bool next) const;
    juce::Rectangle<float> getTopBtnRect(int idx) const; // 0=LOAD ROM, 1=LOAD .SYX, 2=SAVE .SYX, 3=Prn, 4=REBOOT
    juce::Rectangle<float> getMasterKnobRect() const;
    juce::Rectangle<float> getDisplayWindowRect() const;
    juce::Rectangle<float> getHwButtonRect(int idx) const; // 0=DOWN, 1=UP, 2=MODE, 3=SHIFT
    juce::Point<float> getRowLedCenter(int row) const;
    juce::Rectangle<float> getMatrixRowRect(int row) const;
    juce::Rectangle<float> getMatrixCellRect(int row, int col) const;
    juce::Rectangle<float> getPotRect(int col) const;
    juce::Rectangle<float> getTelemetryRect() const;
    juce::Rectangle<float> getPitchWheelRect() const;
    juce::Rectangle<float> getModWheelRect() const;
    juce::Rectangle<float> getKeyboardRect() const;

    int hitTestKeyboard(juce::Point<float> lp) const;
    int getLiveParamVal(int row, int col, bool page2) const;
    juce::String formatParamValue(int row, int col, bool page2, int rawVal) const;
    bool cellHasPage2(int row, int col) const;

    void showPatchBrowserMenu();
    void openRomChooser();
    void openSysexLoadChooser();
    void openSysexSaveChooser();

    // Hardware & VSTi renderers
    void drawChassisAndEars(juce::Graphics& g) const;
    void drawTopHeaderBar(juce::Graphics& g) const;
    void drawStereoMeters(juce::Graphics& g, juce::Rectangle<float> r) const;
    void drawModChartOval(juce::Graphics& g) const;
    void draw7SegDisplay(juce::Graphics& g) const;
    void drawMitered7SegDigit(juce::Graphics& g, juce::Rectangle<float> r, uint8_t segMask) const;
    void drawPulseLogo(juce::Graphics& g) const;
    void drawWaldorfLogo(juce::Graphics& g) const;
    void drawHardwareButtons(juce::Graphics& g) const;
    void drawParameterMatrix(juce::Graphics& g) const;
    void drawKnobsStrip(juce::Graphics& g) const;
    void drawWaldorfKnob(juce::Graphics& g, juce::Rectangle<float> r, float liveNorm01,
                         const juce::String& shortLabel, const juce::String& valueStr,
                         bool isRedKnob, bool bipolar, bool hovered, bool dragging,
                         bool page2Accent) const;
    void drawTelemetryStrip(juce::Graphics& g) const;
    void drawJewelLed(juce::Graphics& g, juce::Point<float> center, float radius,
                      bool on, juce::Colour litCol, juce::Colour offCol) const;
    void drawWheelBay(juce::Graphics& g) const;
    void drawModWheel(juce::Graphics& g, juce::Rectangle<float> r, float norm01,
                      const char* label, juce::Colour barCol, bool centerNotch) const;
    void drawKeybed(juce::Graphics& g, juce::Rectangle<float> r) const;

    OpenAmPulseProcessor& proc_;
    OpenAmPulseProcessor::UiSnapshot snap_;
    juce::Image nextelTile_;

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
    int hoverPatchStep_ = -1; // 0=prev, 1=next
    int hoverHwBtn_ = -1;
    int hoverPot_ = -1;
    int hoverMatrixRow_ = -1;
    int hoverMatrixCol_ = -1;
    bool hoverDisplay_ = false;
    bool hoverPatchBanner_ = false;

    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PulsePanel)
};

} // namespace pulseui
