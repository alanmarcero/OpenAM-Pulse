#include "PluginEditor.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

int mapQwertyToMidiNote(int keyCode) {
    switch (keyCode) {
        case 'Z': return 48; case 'S': return 49; case 'X': return 50; case 'D': return 51;
        case 'C': return 52; case 'V': return 53; case 'G': return 54; case 'B': return 55;
        case 'H': return 56; case 'N': return 57; case 'J': return 58; case 'M': return 59;
        case ',': return 60;
        case 'Q': return 60; case '2': return 61; case 'W': return 62; case '3': return 63;
        case 'E': return 64; case 'R': return 65; case '5': return 66; case 'T': return 67;
        case '6': return 68; case 'Y': return 69; case '7': return 70; case 'U': return 71;
        case 'I': return 72;
        default:  return -1;
    }
}

int computeFittedWidth(const juce::Component* comp, int logicalW, int logicalH, int preferredWidth) {
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* disp = (comp != nullptr && comp->isShowing())
        ? displays.getDisplayForRect(comp->getScreenBounds())
        : displays.getPrimaryDisplay();
    if (disp == nullptr) disp = displays.getPrimaryDisplay();
    if (disp != nullptr) {
        const auto area = disp->userArea;
        if (area.getWidth() > 0 && area.getHeight() > 0) {
            const double maxW = std::max(800.0, double(area.getWidth()) - 64.0);
            const double maxH = std::max(540.0, double(area.getHeight()) - 72.0);
            const double fitScale = std::min({ 1.0, maxW / double(logicalW), maxH / double(logicalH) });
            const int maxFittedW = std::clamp(int(std::lround(double(logicalW) * fitScale)), 800, logicalW);
            return std::min(preferredWidth, maxFittedW);
        }
    }
    return preferredWidth;
}

} // namespace

OpenAmPulseEditor::OpenAmPulseEditor(OpenAmPulseProcessor& proc)
    : AudioProcessorEditor(&proc), processor_(proc), panel_(proc)
{
    setWantsKeyboardFocus(false);
    addAndMakeVisible(panel_);
    addAndMakeVisible(hoverBar_);

    panel_.onEditorExpandedChanged = [this](bool expanded) {
        setEditorExpanded(expanded);
    };
    panel_.onHoverInfo = [this](const juce::String& n, const juce::String& v, int cc, bool lck, bool lrn, const juce::String& d) {
        if (processor_.midiCc().isLearning()) {
            hoverBar_.setInfo(processor_.midiCc().learningDisplayName(), "", -1, false, true,
                              "Listening for incoming MIDI CC (Esc or click banner to cancel)");
            return;
        }
        if (n.isEmpty()) {
            hoverBar_.clearInfo();
            return;
        }
        hoverBar_.setInfo(n, v, cc, lck, lrn, d);
    };

    suite::SuiteToolbar::Callbacks cb;
    cb.onPrevPatch = [this] { processor_.stepPatch(-1); };
    cb.onNextPatch = [this] { processor_.stepPatch(1); };
    cb.onOpenBrowser = [this] { togglePatchBrowserOverlay(); };
    cb.onUndo = [this] { processor_.performUndo(); };
    cb.onRedo = [this] { processor_.performRedo(); };
    cb.onSelectAb = [this](int slot) { processor_.selectAbSlot(slot); };
    cb.onCopyAb = [this] { processor_.copyActiveAbSlot(); };
    cb.onPanic = [this] {
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
        processor_.allNotesOff();
    };
    cb.onMasterVolumeChanged = [this](float db) {
        auto s = processor_.getExtendedSettings();
        s.rt.masterVolumeDb = db;
        processor_.applyExtendedSettings(s);
    };
    cb.onLimiterModeChanged = [this](int mode) {
        auto s = processor_.getExtendedSettings();
        s.rt.limiterMode = mode;
        processor_.applyExtendedSettings(s);
    };
    cb.onMasterLockToggled = [this](bool locked) {
        auto s = processor_.getExtendedSettings();
        s.rt.lockMasterSection = locked;
        processor_.applyExtendedSettings(s);
    };
    cb.onRenderWav = [this]() -> juce::File { return processor_.renderPreviewWav(); };
    cb.onTogglePostFx = [this] {
        auto s = processor_.getExtendedSettings();
        s.rt.postFx.enabled = !s.rt.postFx.enabled;
        processor_.applyExtendedSettings(s);
        if (suiteToolbar_) suiteToolbar_->setPostFxActive(s.rt.postFx.enabled);
    };
    cb.onZoomSelected = [this](float factor) {
        const bool exp = panel_.isEditorExpanded();
        const int logH = exp ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
        if (factor <= 0.0f) {
            applyAspectAndSize(exp, computeFittedWidth(this, pulseui::PulsePanel::kLogicalW, logH, pulseui::PulsePanel::kLogicalW));
            return;
        }
        applyAspectAndSize(exp, juce::roundToInt(pulseui::PulsePanel::kLogicalW * std::clamp(factor, 0.55f, 2.0f)));
    };
    cb.onOpenSettings = [this] { toggleExtendedSettingsOverlay(); };

    suiteToolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(cb), false, true, false);
    addAndMakeVisible(*suiteToolbar_);

    applyUiPreferences(processor_.getExtendedSettings());

    setResizable(true, true);
    const bool expanded = panel_.isEditorExpanded();
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const int sw = processor_.savedEditorWidth();
    const int initW = (sw >= 800) ? sw : computeFittedWidth(this, pulseui::PulsePanel::kLogicalW, logicalH, pulseui::PulsePanel::kLogicalW);
    applyAspectAndSize(expanded, initW);

    timerCallback();
    startTimerHz(20);
}

OpenAmPulseEditor::~OpenAmPulseEditor() {
    stopTimer();
    releaseAllQwertyNotes();
    panel_.releaseActiveMouseInteractions();
    fileChooser_.reset();
    patchBrowser_.reset();
    settingsDialog_.reset();
    suiteToolbar_.reset();
}

void OpenAmPulseEditor::applyUiPreferences(const suite::ExtendedSettings& s) {
    uiTheme_ = s.theme;
    qwertyEnabled_ = s.qwertyCaptureEnabled;
    showHoverBar_ = s.hoverBarEnabled;
    setWantsKeyboardFocus(qwertyEnabled_);
    panel_.setScrollWheelEnabled(s.scrollWheelEnabled);
    tooltipWindow_.setMillisecondsBeforeTipAppears(s.tooltipsEnabled ? 550 : 1000000);
    hoverBar_.setVisible(showHoverBar_);
    const auto th = suite::ToolbarTheme::forTheme(uiTheme_, juce::Colour(0xFFE05248));
    if (suiteToolbar_) {
        suiteToolbar_->setTheme(th);
        suiteToolbar_->setPostFxActive(s.rt.postFx.enabled);
    }
    hoverBar_.setTheme(th);
    resized();
    repaint();
}

void OpenAmPulseEditor::setBrowserOverlayVisible(bool show) {
    if (show && !patchBrowser_) { togglePatchBrowserOverlay(); return; }
    if (!show && patchBrowser_) {
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
        patchBrowser_.reset();
        repaint();
    }
}

void OpenAmPulseEditor::setSettingsOverlayVisible(bool show) {
    if (show && !settingsDialog_) { toggleExtendedSettingsOverlay(); return; }
    if (!show && settingsDialog_) { settingsDialog_.reset(); repaint(); }
}

void OpenAmPulseEditor::togglePatchBrowserOverlay() {
    if (patchBrowser_) {
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
        patchBrowser_.reset();
        repaint();
        return;
    }
    settingsDialog_.reset();
    processor_.rebuildPatchManagerBanks();

    suite::PatchBrowserComponent::Callbacks cb;
    cb.onLoadPatch = [this](const suite::PatchRecord& r) { processor_.loadPatchRecord(r); };
    cb.onAutoAudition = [this] {
        // Release after 300 ms, or in releaseAllQwertyNotes() if the editor closes first.
        processor_.uiNoteOn(48, 105);
        qwertyDown_[48] = true;
        juce::Timer::callAfterDelay(300, [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)] {
            if (safe != nullptr && safe->qwertyDown_[48]) {
                safe->qwertyDown_[48] = false;
                safe->processor_.uiNoteOff(48);
            }
        });
    };
    cb.onSavePatch = [this](const juce::String& n, const juce::String&) {
        processor_.saveCurrentPatchToUserBank(n, "user_default");
    };
    cb.onSavePatchAs = cb.onSavePatch;
    cb.onRevertPatch = [this] { processor_.revertToSavedPatch(); };
    cb.onInitPatch = [this] { processor_.initPatch(); };
    cb.onMutatePatch = [this](float amt) { processor_.mutateCurrentPatch(amt); };
    cb.onCopyPatch = [this] { processor_.copyPatchToClipboard(); };
    cb.onPastePatch = [this] { processor_.pastePatchFromClipboard(); };
    cb.onImportFiles = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Import Pulse Patches / SysEx / ROM",
            juce::File::getSpecialLocation(juce::File::userHomeDirectory),
            "*.syx;*.pulsepatch;*.bin;*.rom");
        fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectMultipleItems,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      for (const auto& f : fc.getResults()) safe->processor_.importPatchFile(f);
                                      safe->processor_.rebuildPatchManagerBanks();
                                      if (safe->patchBrowser_) safe->patchBrowser_->reload();
                                  });
    };
    cb.onExportSyx = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Export Pulse Program SysEx (.syx)",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("pulse_patch.syx"),
            "*.syx");
        fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      const auto f = fc.getResult();
                                      if (f != juce::File()) safe->processor_.uiSaveSysexDump(f);
                                  });
    };
    cb.onExportZip = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Export Pulse Patch Pack (.zip)",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenAM-Pulse-Pack.zip"),
            "*.zip");
        fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      const auto f = fc.getResult();
                                      if (f != juce::File()) safe->processor_.exportPatchPackZip(f);
                                  });
    };
    cb.onCreateUserBank = [this](const juce::String& n) { processor_.createUserPatchBank(n); if (patchBrowser_) patchBrowser_->reload(); };
    cb.onRenameUserBank = [this](const juce::String& id, const juce::String& n) { processor_.renameUserPatchBank(id, n); if (patchBrowser_) patchBrowser_->reload(); };
    cb.onDuplicateUserBank = [this](const juce::String& id) { processor_.duplicateUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
    cb.onDeleteUserBank = [this](const juce::String& id) { processor_.deleteUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
    cb.onRescan = [this] { processor_.rebuildPatchManagerBanks(); };
    cb.onStopAudition = [this] {
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
    };
    cb.onClose = [this] {
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
        patchBrowser_.reset();
        repaint();
    };

    patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(processor_.patchManager(), std::move(cb));
    addAndMakeVisible(*patchBrowser_);
    resized();
}

void OpenAmPulseEditor::toggleExtendedSettingsOverlay() {
    if (settingsDialog_) { settingsDialog_.reset(); repaint(); return; }
    patchBrowser_.reset();

    suite::ExtendedSettingsDialog::Callbacks cb;
    cb.onSettingsChanged = [this](const suite::ExtendedSettings& next) {
        processor_.applyExtendedSettings(next);
        applyUiPreferences(next);
    };
    cb.onSaveDefaults = [this]() { processor_.getExtendedSettings().saveDefaults("OpenAM-Pulse"); };
    cb.onSaveCcProfile = [this](const juce::File& f) { processor_.midiCc().saveProfile(f); };
    cb.onLoadCcProfile = [this](const juce::File& f) { processor_.midiCc().loadProfile(f); };
    cb.onClose = [this] { settingsDialog_.reset(); repaint(); };

    auto romInfo = processor_.buildHardwareRomInfo();
    romInfo.onBrowseRom = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Select Pulse / Pulse+ v2.01 EPROM (.bin / .rom)",
            juce::File::getSpecialLocation(juce::File::userHomeDirectory), "*.bin;*.rom");
        fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      const auto f = fc.getResult();
                                      if (f.existsAsFile()) safe->processor_.uiLoadRomFile(f);
                                  });
    };
    romInfo.onBackupNvram = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Save Pulse 8KB NVRAM Backup",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("pulse_nvram.bin"), "*.bin");
        fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      const auto f = fc.getResult();
                                      if (f != juce::File()) safe->processor_.exportNvramBackup(f);
                                  });
    };
    romInfo.onRestoreNvram = [this] {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Restore Pulse 8KB NVRAM Backup",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.bin");
        fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<OpenAmPulseEditor>(this)](const juce::FileChooser& fc) {
                                      if (safe == nullptr) return;
                                      const auto f = fc.getResult();
                                      if (f.existsAsFile()) safe->processor_.importNvramBackup(f);
                                  });
    };

    // The Pulse engine reads none of these settings.
    suite::ExtendedSettingsCapabilities caps;
    caps.showQuality = false;
    caps.showSafetyBuffer = false;
    caps.showTurboMidi = false;
    caps.showMulticore = false;
    caps.showOpenGl = false;
    caps.showAftertouchCurve = false;
    caps.showPitchBendOverride = false;
    caps.showMpe = false;
    caps.showMacros = false;
    caps.showTuningControls = false;
    caps.showVoiceControls = false;
    caps.showVintageDrift = false;
    caps.showVoiceSpread = false;
    caps.showAuthenticDac = false;
    caps.showKeyboardToggle = false;
    settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
        processor_.getExtendedSettings(), &processor_.midiCc(), &processor_.mtsClient(), romInfo, std::move(cb), "OpenAM-Pulse",
        std::move(caps));
    addAndMakeVisible(*settingsDialog_);
    resized();
}

void OpenAmPulseEditor::timerCallback() {
    if (processor_.midiCc().isLearning()) {
        hoverBar_.setInfo(processor_.midiCc().learningDisplayName(), "", -1, false, true,
                          "Listening for incoming MIDI CC (Esc or click banner to cancel)");
        wasLearning_ = true;
    }
    if (!processor_.midiCc().isLearning() && wasLearning_) {
        wasLearning_ = false;
        hoverBar_.clearInfo();
    }
    if (!suiteToolbar_) return;
    const auto s = processor_.getUiSnapshot();
    suiteToolbar_->setPatchDisplay(processor_.getActivePatchDisplayName(), processor_.isPatchDirty());
    suiteToolbar_->setUndoState(processor_.canUndo(), processor_.canRedo());
    suiteToolbar_->setAbState(processor_.abActiveSlot());
    const auto& ext = processor_.getExtendedSettings();
    suiteToolbar_->setMasterState(ext.rt.masterVolumeDb, ext.rt.limiterMode, ext.rt.lockMasterSection);
    suiteToolbar_->setPostFxActive(ext.rt.postFx.enabled);
    suiteToolbar_->setZoomPercent(juce::roundToInt(100.0f * float(getWidth()) / float(pulseui::PulsePanel::kLogicalW)));
    suiteToolbar_->updateTelemetry(s.peakL, s.peakR, s.limiterGrDb, s.clipped, s.activeVoices, s.cpuLoadPct);
}

void OpenAmPulseEditor::applyAspectAndSize(bool expanded, int preferredWidth) {
    const int logicalW = pulseui::PulsePanel::kLogicalW;
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const double ratio = double(logicalW) / double(logicalH);
    const int minW = 800;
    const int minH = int(std::lround(double(minW) / ratio));
    const int maxW = 2880;
    const int maxH = int(std::lround(double(maxW) / ratio));

    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio(ratio);
    setResizeLimits(minW, minH, maxW, maxH);

    const int w = std::clamp(preferredWidth, minW, maxW);
    const int h = int(std::lround(double(w) / ratio));
    setSize(w, h);
}

void OpenAmPulseEditor::setEditorExpanded(bool expanded) {
    panel_.setEditorExpanded(expanded);
    const int curW = (getWidth() > 0) ? getWidth() : pulseui::PulsePanel::kLogicalW;
    const int logicalH = expanded ? pulseui::PulsePanel::kExpandedH : pulseui::PulsePanel::kCompactH;
    const int targetW = expanded
        ? computeFittedWidth(this, pulseui::PulsePanel::kLogicalW, logicalH, curW)
        : curW;
    applyAspectAndSize(expanded, targetW);
}

void OpenAmPulseEditor::paint(juce::Graphics& g) {
    g.fillAll(suite::ToolbarTheme::forTheme(uiTheme_, juce::Colour(0xFFE05248)).bg);
}

void OpenAmPulseEditor::paintOverChildren(juce::Graphics& g) {
    if (!dragHover_) return;
    const auto b = getLocalBounds().toFloat().reduced(8.0f);
    g.setColour(juce::Colour(0xCC0D1014));
    g.fillRoundedRectangle(b, 10.0f);
    g.setColour(juce::Colour(0xFFE05248));
    g.drawRoundedRectangle(b, 10.0f, 2.5f);
    g.setFont(juce::Font(juce::FontOptions(22.0f).withStyle("Bold")));
    g.setColour(juce::Colours::white);
    g.drawText("DROP PULSE / PULSE+ EPROM (.BIN) OR SYSEX (.SYX)",
               b.toNearestInt(), juce::Justification::centred);
}

void OpenAmPulseEditor::resized() {
    processor_.setSavedEditorSize(getWidth(), getHeight());
    auto area = getLocalBounds();
    if (suiteToolbar_) suiteToolbar_->setBounds(area.removeFromTop(kToolbarH));
    if (showHoverBar_) hoverBar_.setBounds(area.removeFromBottom(kHoverH));
    else               hoverBar_.setBounds(0, 0, 0, 0);
    panel_.setBounds(area);

    auto overlayArea = getLocalBounds().withTrimmedTop(kToolbarH);
    if (patchBrowser_) patchBrowser_->setBounds(overlayArea);
    if (settingsDialog_) settingsDialog_->setBounds(overlayArea);
}

bool OpenAmPulseEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& f : files) {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".bin" || ext == ".rom" || ext == ".syx" || ext == ".pulsepatch") return true;
    }
    return false;
}

void OpenAmPulseEditor::filesDropped(const juce::StringArray& files, int, int) {
    dragHover_ = false;
    for (const auto& f : files) processor_.importPatchFile(juce::File(f));
    panel_.refreshSnapshot();
    repaint();
}

void OpenAmPulseEditor::releaseAllQwertyNotes() {
    for (size_t note = 0; note < qwertyDown_.size(); ++note) {
        if (qwertyDown_[note]) {
            qwertyDown_[note] = false;
            processor_.uiNoteOff(int(note));
        }
    }
}

void OpenAmPulseEditor::focusLost(FocusChangeType /*cause*/) {
    releaseAllQwertyNotes();
}

bool OpenAmPulseEditor::keyPressed(const juce::KeyPress& key) {
    if (juce::Component::getCurrentlyModalComponent() != nullptr) return false;
    if (key == juce::KeyPress::escapeKey) {
        if (processor_.midiCc().isLearning()) { processor_.midiCc().cancelLearn(); return true; }
        releaseAllQwertyNotes();
        panel_.releaseActiveMouseInteractions();
        if (patchBrowser_ != nullptr) { setBrowserOverlayVisible(false); return true; }
        if (settingsDialog_ != nullptr) { setSettingsOverlayVisible(false); return true; }
        processor_.allNotesOff();
        return true;
    }
    if (patchBrowser_ != nullptr || settingsDialog_ != nullptr) return false;
    if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && !mods.isAltDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')) {
        if (mods.isShiftDown()) processor_.performRedo();
        else                    processor_.performUndo();
        return true;
    }
    if (!qwertyEnabled_ || mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;
    const int code = std::toupper(key.getKeyCode());
    const int note = mapQwertyToMidiNote(code);
    if (note >= 0 && !qwertyDown_[size_t(note)]) {
        qwertyDown_[size_t(note)] = true;
        processor_.uiNoteOn(note, 108);
        return true;
    }
    return false;
}

bool OpenAmPulseEditor::keyStateChanged(bool /*isKeyDown*/) {
    if (!qwertyEnabled_) return false;
    static constexpr int kKeys[] = {
        'Z','S','X','D','C','V','G','B','H','N','J','M',',',
        'Q','2','W','3','E','R','5','T','6','Y','7','U','I'
    };
    bool handled = false;
    for (int k : kKeys) {
        const int note = mapQwertyToMidiNote(k);
        if (note < 0) continue;
        const bool down = juce::KeyPress::isKeyCurrentlyDown(k);
        if (qwertyDown_[size_t(note)] && !down) {
            qwertyDown_[size_t(note)] = false;
            processor_.uiNoteOff(note);
            handled = true;
        }
    }
    return handled;
}
