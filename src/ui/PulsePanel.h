#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "PulseEditorDeck.h"

#include <array>
#include <functional>
#include <memory>

namespace pulseui {

// Authentic 1995 Pulse / Pulse+ 2U Nextel faceplate paired with a
// recessed analog telemetry strip, Pulse-styled performance deck, and an
// additive 72-parameter Full Parameter Editor deck underneath.
class PulsePanel : public juce::Component,
                   public juce::SettableTooltipClient,
                   private juce::Timer {
public:
    static constexpr int kLogicalW = 1440;
    static constexpr int kCompactH = 810;
    static constexpr int kExpandedH = 1260;
    static constexpr int kLogicalH = kExpandedH;

    explicit PulsePanel(OpenAmPulseProcessor& proc);
    ~PulsePanel() override;

    void refreshSnapshot();
    void setSnapshotOverride(const OpenAmPulseProcessor::UiSnapshot& snap);
    void releaseActiveMouseInteractions();

    bool isEditorExpanded() const { return editorExpanded_; }
    void setEditorExpanded(bool expanded);
    int currentLogicalH() const { return editorExpanded_ ? kExpandedH : kCompactH; }
    void setScrollWheelEnabled(bool enabled) noexcept {
        scrollWheelEnabled_ = enabled;
        unisonStrip_.setScrollWheelEnabled(enabled);
    }

    std::function<void(const juce::String&, const juce::String&, int, bool, bool, const juce::String&)> onHoverInfo;

    struct UpperKnobInfo {
        pulseparams::ParamId paramId = pulseparams::ParamId::Count;
        const char* label = "";
        int rawVal = 0;
        float norm01 = 0.0f;
        bool bipolar = false;
        juce::String valueStr;
    };

    const PulseEditorDeck& editorDeck() const { return editorDeck_; }
    juce::Rectangle<float> getEditorToggleRect() const;
    juce::Rectangle<float> getMasterKnobRect() const;
    UpperKnobInfo getUpperKnobInfo(int row, int col, bool page2) const;
    juce::Rectangle<float> getPotRect(int col) const;
    void showPatchBrowserMenu();

    std::function<void(bool)> onEditorExpandedChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;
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
    void rebuildStaticBackdropIfNeeded(float scale);
    void layoutUnisonStrip();
    juce::Rectangle<float> getUnisonRect() const noexcept { return { 401.0f, 332.0f, 202.0f, 106.0f }; }

    // Logical layout geometry (1440 x 810 compact / 1440 x 1260 with Full Editor)
    juce::Point<float> toLogical(juce::Point<float> p) const;
    juce::Rectangle<int> logicalToScreenRect(juce::Rectangle<float> lr) const;
    juce::Rectangle<float> getFwPillRect(bool isPlus) const;
    juce::Rectangle<float> getPatchBannerRect() const;
    juce::Rectangle<float> getPatchStepRect(bool next) const;
    juce::Rectangle<float> getTopBtnRect(int idx) const; // 0=LOAD ROM, 1=LOAD .SYX, 2=SAVE .SYX, 3=P.rn, 4=REBOOT
    juce::Rectangle<float> getDisplayWindowRect() const;
    juce::Rectangle<float> getHwButtonRect(int idx) const; // 0=DOWN, 1=UP, 2=MODE, 3=SHIFT
    juce::Point<float> getRowLedCenter(int row) const;
    juce::Rectangle<float> getMatrixRowRect(int row) const;
    juce::Rectangle<float> getMatrixCellRect(int row, int col) const;
    juce::Rectangle<float> getTelemetryRect() const;
    juce::Rectangle<float> getPitchWheelRect() const;
    juce::Rectangle<float> getModWheelRect() const;
    juce::Rectangle<float> getKeyboardRect() const;

    int hitTestKeyboard(juce::Point<float> lp) const;
    bool cellHasPage2(int row, int col) const;

    void beginActiveParamGesture(juce::RangedAudioParameter* param);
    void endActiveParamGesture();
    void applyEditorParam(pulseparams::ParamId id, int rawVal);
    void applyDiscreteEditorParam(pulseparams::ParamId id, int rawVal);
    void stepEditorParamByWheel(pulseparams::ParamId id, float deltaY, bool fine);
    void applyMasterGain(float gain);
    void openEditorParamMenu(int slotIdx);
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
    void drawBrandLogo(juce::Graphics& g) const;
    void drawHardwareButtons(juce::Graphics& g) const;
    void drawParameterMatrix(juce::Graphics& g) const;
    void drawKnobsStrip(juce::Graphics& g) const;
    void drawPulseKnob(juce::Graphics& g, juce::Rectangle<float> r, float liveNorm01,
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
    juce::Image staticBackdrop_;
    float staticBackdropScale_ = 0.0f;
    bool staticBackdropExpanded_ = false;
    bool hasPaintedOnce_ = false;
    bool prevHadAudio_ = false;
    int lastBundledSlot_ = -2;
    PulseEditorDeck editorDeck_;
    bool editorExpanded_ = true;

    // Interactive state
    int dragPotIdx_ = -1;
    pulseparams::ParamId dragPotParam_ = pulseparams::ParamId::Count;
    int dragEditorSlot_ = -1;
    bool dragMaster_ = false;
    bool dragPitch_ = false;
    bool dragMod_ = false;
    float dragLastY_ = 0.0f;
    float dragAccumVal_ = 0.0f;
    juce::RangedAudioParameter* activeGestureParam_ = nullptr;
    int heldHwBtn_ = -1;
    int mouseMidiNote_ = -1;

    int hoverTopBtn_ = -1;
    int hoverFwPill_ = -1; // 0=Pulse, 1=Pulse+
    int hoverPatchStep_ = -1; // 0=prev, 1=next
    bool hoverEditorToggle_ = false;
    int hoverHwBtn_ = -1;
    int hoverPot_ = -1;
    int hoverMatrixRow_ = -1;
    int hoverMatrixCol_ = -1;
    int hoverEditorSlot_ = -1;
    bool hoverDisplay_ = false;
    bool hoverPatchBanner_ = false;
    bool hoverMasterKnob_ = false;
    bool hoverPitchWheel_ = false;
    bool hoverModWheel_ = false;

    int openMenuCount_ = 0;
    bool isDestroying_ = false;
    bool scrollWheelEnabled_ = true;
    suite::AnalogUnisonStrip unisonStrip_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PulsePanel)
};

} // namespace pulseui
