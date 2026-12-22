#include "PluginEditor.h"

namespace aki::ui
{

using namespace aki::theme;
using aki::params::airAmount;
using aki::params::airTone;
using aki::params::bands;
using aki::params::dryWet;
using aki::params::fftSize;
using aki::params::formantMode;
using aki::params::formantShift;
using aki::params::limiter;
using aki::params::outputGain;
using aki::params::pitchShift;
using aki::params::tilt;
using aki::params::width;

AkiTiltAudioProcessorEditor::AkiTiltAudioProcessorEditor (AkiTiltAudioProcessor& p)
    : AudioProcessorEditor (p),
      processorRef (p),
      formantKnob (p.getParameterTree(), formantShift, "Formant", MintKnob::Format::Cents),
      bandsKnob (p.getParameterTree(), aki::params::bands, "Bands", MintKnob::Format::Bands),
      pitchKnob (p.getParameterTree(), pitchShift, "Pitch", MintKnob::Format::Semitones),
      tiltKnob (p.getParameterTree(), tilt, "Tilt", MintKnob::Format::Decibels),
      mixKnob (p.getParameterTree(), dryWet, "Dry/Wet", MintKnob::Format::Percent),
      widthKnob (p.getParameterTree(), width, "Width", MintKnob::Format::Percent),
      airKnob (p.getParameterTree(), airAmount, "Air", MintKnob::Format::Percent),
      toneKnob (p.getParameterTree(), airTone, "Tone", MintKnob::Format::Percent),
      outKnob (p.getParameterTree(), outputGain, "Out", MintKnob::Format::Decibels),
      limiterAttachment (p.getParameterTree(), limiter, limiterButton),
      bypassAttachment (p.getParameterTree(), aki::params::bypass, bypassButton),
      autoFormantAttachment (p.getParameterTree(), formantMode, autoFormantButton)
{
    setLookAndFeel (&lookAndFeel);

    formantParam = p.getParameterTree().getRawParameterValue (formantShift);
    pitchParam = p.getParameterTree().getRawParameterValue (pitchShift);
    bandsParam = p.getParameterTree().getRawParameterValue (aki::params::bands);
    tiltParam = p.getParameterTree().getRawParameterValue (tilt);
    widthParam = p.getParameterTree().getRawParameterValue (width);
    airParam = p.getParameterTree().getRawParameterValue (airAmount);
    toneParam = p.getParameterTree().getRawParameterValue (airTone);
    outParam = p.getParameterTree().getRawParameterValue (outputGain);

    // Gesture brackets pair with the pad's press/release so hosts record the
    // drag as an automation curve; unchanged axes skip the redundant send.
    pad.onGestureStart = [this]
    {
        if (auto* formant = processorRef.getParameterTree().getParameter (formantShift))
            formant->beginChangeGesture();
        if (auto* pitch = processorRef.getParameterTree().getParameter (pitchShift))
            pitch->beginChangeGesture();
    };
    pad.onGestureEnd = [this]
    {
        if (auto* formant = processorRef.getParameterTree().getParameter (formantShift))
            formant->endChangeGesture();
        if (auto* pitch = processorRef.getParameterTree().getParameter (pitchShift))
            pitch->endChangeGesture();
    };
    pad.onChange = [this] (float cents, float st)
    {
        if (auto* formant = processorRef.getParameterTree().getParameter (formantShift))
        {
            const float normalized = formant->convertTo0to1 ((float) cents);
            if (! juce::approximatelyEqual (formant->getValue(), normalized))
                formant->setValueNotifyingHost (normalized);
        }
        if (auto* pitch = processorRef.getParameterTree().getParameter (pitchShift))
        {
            const float normalized = pitch->convertTo0to1 ((float) st);
            if (! juce::approximatelyEqual (pitch->getValue(), normalized))
                pitch->setValueNotifyingHost (normalized);
        }
    };
    canvas.addAndMakeVisible (pad);

    refreshPresets (0);
    // A host reopening a project (or a user preset) restored a state whose
    // presetName names the entry it came from: start on that entry instead of
    // always claiming "Init".
    selectPresetFromState();
    presetBar.onPresetChosen = [this] (int index) { applyPresetEntry (index); };
    presetBar.onPrev = [this]()
    {
        const int n = (int) presetEntries.size();
        applyPresetEntry ((currentPresetIndex - 1 + n) % n);
    };
    presetBar.onNext = [this]()
    {
        const int n = (int) presetEntries.size();
        applyPresetEntry ((currentPresetIndex + 1) % n);
    };
    presetBar.onSave = [this]() { openSaveDialog(); };
    presetBar.onOpenFolder = [this]()
    {
        auto dir = aki::presets::userPresetDirectory();
        dir.createDirectory();
        dir.startAsProcess();
    };
    presetBar.onSlot = [this] (char slot)
    {
        if (slot == activeSlot)
            return;
        saveCurrentSlot();
        activeSlot = slot;
        auto& tree = processorRef.getParameterTree();
        tree.replaceState (slotTrees[slot == 'A' ? 0 : 1]);
    };
    canvas.addAndMakeVisible (presetBar);

    canvas.addAndMakeVisible (limiterButton);
    canvas.addAndMakeVisible (bypassButton);

    // FFT size selector: the items must exist before the attachment syncs,
    // so the attachment is created here instead of the init list.
    for (int i = 0; i < aki::dsp::FormantShifterEngine::numFftOrders; ++i)
        fftBox.addItem (juce::String (1 << (aki::dsp::FormantShifterEngine::minFftOrder + i)), i + 1);
    fftBox.setSelectedId (aki::dsp::FormantShifterEngine::defaultFftOrder
                              - aki::dsp::FormantShifterEngine::minFftOrder + 1,
                          juce::dontSendNotification);
    fftBox.setJustificationType (juce::Justification::centredLeft);
    fftBox.setColour (juce::ComboBox::textColourId, colours::textPrimary);
    fftBox.setColour (juce::ComboBox::backgroundColourId, colours::surface2);
    fftBox.setColour (juce::ComboBox::outlineColourId, colours::border);
    fftBox.setColour (juce::ComboBox::arrowColourId, colours::textSecondary);
    fftBox.setTooltip ("Analysis window size - smaller = lower latency and tighter"
                       " tracking, larger = smoother formants. Changing it briefly"
                       " silences the wet path.");
    canvas.addAndMakeVisible (fftBox);
    fftAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        p.getParameterTree(), fftSize, fftBox);

    autoFormantButton.setTooltip ("Auto formant - the shift follows the detected"
                                  " input pitch; the knob becomes a fine offset");
    canvas.addAndMakeVisible (autoFormantButton);
    autoFormantButton.onStateChange = [this] { refreshAutoMode(); };

    for (auto* b : { &xLock, &yLock })
    {
        b->setClickingTogglesState (true);
        canvas.addAndMakeVisible (b);
    }
    xLock.onStateChange = [this]()
    {
        pad.setLockX (xLock.getToggleState());
        // A locked axis also locks its knob; the padlock badge releases it.
        const bool locked = xLock.getToggleState();
        formantKnob.setEnabled (! locked);
        formantLockBadge.setVisible (locked);
        formantKnob.setTooltip (locked ? "Locked - press the padlock to unlock" : "");
    };
    yLock.onStateChange = [this]()
    {
        pad.setLockY (yLock.getToggleState());
        const bool locked = yLock.getToggleState();
        pitchKnob.setEnabled (! locked);
        pitchLockBadge.setVisible (locked);
        pitchKnob.setTooltip (locked ? "Locked - press the padlock to unlock" : "");
    };
    for (auto* badge : { &formantLockBadge, &pitchLockBadge })
    {
        badge->onClick = [this, badge]()
        {
            (badge == &formantLockBadge ? xLock : yLock)
                .setToggleState (false, juce::sendNotificationSync);
        };
        badge->setTooltip ("Release the axis lock");
    }
    xLock.setTooltip ("Lock the formant axis (hold Alt to invert)");
    yLock.setTooltip ("Lock the pitch axis (hold Alt to invert)");
    presetBar.save.setTooltip ("Save the current settings as a user preset");
    presetBar.openFolder.setTooltip ("Open the user preset folder");

    for (auto* knob : { &formantKnob, &bandsKnob, &pitchKnob, &tiltKnob, &mixKnob,
                        &widthKnob, &airKnob, &toneKnob, &outKnob })
        canvas.addAndMakeVisible (*knob);

    // Overlay badges must sit above the (disabled) knobs to catch clicks.
    canvas.addChildComponent (formantLockBadge);
    canvas.addChildComponent (pitchLockBadge);

    canvas.addAndMakeVisible (inMeter);
    canvas.addAndMakeVisible (outMeter);

    statusLabel.setText ({}, juce::dontSendNotification);
    statusLabel.setFont (mono (10.0f));
    statusLabel.setColour (juce::Label::textColourId, colours::textSecondary);
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    canvas.addAndMakeVisible (statusLabel);

    slotTrees[0] = processorRef.getParameterTree().copyState();
    slotTrees[1] = slotTrees[0];

    // Everything above was added to the canvas, the editor's only child and
    // the only component carrying the window-size transform.
    canvas.onPaintBackground = [this] (juce::Graphics& g) { paintBackground (g); };
    canvas.onLayoutChildren = [this]() { layoutCanvasChildren(); };
    addAndMakeVisible (canvas);
    canvas.setDesignScale (1.0f);

    // Stable IDs for the GUI tests (and for host-side UI automation).
    pad.setComponentID ("xyPad");
    presetBar.setComponentID ("presetBar");
    limiterButton.setComponentID ("limiter");
    bypassButton.setComponentID ("power");
    autoFormantButton.setComponentID ("autoFormant");
    xLock.setComponentID ("lockX");
    yLock.setComponentID ("lockY");
    fftBox.setComponentID ("fftSize");
    inMeter.setComponentID ("inMeter");
    outMeter.setComponentID ("outMeter");
    statusLabel.setComponentID ("status");
    presetBar.selector.setComponentID ("presetSelector");
    presetBar.slotA.setComponentID ("slotA");
    presetBar.slotB.setComponentID ("slotB");
    presetBar.save.setComponentID ("presetSave");

    setSize (defaultWidth, defaultHeight);
    setResizable (true, true);
    setResizeLimits (minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    getConstrainer()->setFixedAspectRatio ((double) defaultWidth / (double) defaultHeight);
    // Paint the first frame in its true state rather than waiting for the timer.
    refreshNeutralHint();
    startTimerHz (30);
}

AkiTiltAudioProcessorEditor::~AkiTiltAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void AkiTiltAudioProcessorEditor::refreshAutoMode()
{
    const bool autoOn = autoFormantButton.getToggleState();
    if (autoOn == lastAutoVisual)
        return;
    lastAutoVisual = autoOn;
    pad.setAutoMode (autoOn);
    // While the detector owns the X axis, the manual lock controls are
    // unavailable (dimmed, not hidden).
    xLock.setEnabled (! autoOn);
    formantLockBadge.setEnabled (! autoOn);
    // The knob stays usable as the fine offset while Auto is on, even when
    // the X axis was already locked before Auto was engaged.
    formantKnob.setEnabled (autoOn || ! xLock.getToggleState());
    xLock.setTooltip (autoOn ? "Auto formant drives the X axis"
                             : "Lock the formant axis (hold Alt to invert)");
    formantLockBadge.setTooltip (autoOn ? "Auto formant drives this axis"
                                        : "Release the axis lock");
    formantKnob.setTooltip (autoOn
                                ? "Formant offset added on top of the auto-tracked shift"
                                : (xLock.getToggleState()
                                       ? "Locked - press the padlock to unlock"
                                       : ""));
}

void AkiTiltAudioProcessorEditor::refreshNeutralHint()
{
    // At Formant 0 ct / Pitch 0 st with no tilt, air, width shift or gain
    // change the plugin is genuinely transparent, which is easy to mistake for
    // a broken plugin — say so on the pad. The hint clears as soon as any of
    // those is engaged (limiter and bypass included, since both change the
    // output), so it never lies about an audible state.
    const bool inert = std::abs (formantParam->load()) < 0.5f
                    && std::abs (pitchParam->load()) < 0.01f
                    && std::abs (tiltParam->load()) < 0.05f
                    && airParam->load() < 0.5f
                    && std::abs (widthParam->load() - 100.0f) < 0.5f
                    && std::abs (outParam->load()) < 0.05f
                    && ! limiterButton.getToggleState()
                    && ! bypassButton.getToggleState();
    pad.setNeutralHint (inert);
}

void AkiTiltAudioProcessorEditor::timerCallback()
{
    refreshAutoMode();
    if (autoFormantButton.getToggleState())
        pad.setAutoCursorCents (processorRef.effectiveFormantCents.load());

    if (! pad.isDragging())
        pad.setCursor (formantParam->load(), pitchParam->load());

    // Repaint the panel only when the engine published a new frame and it
    // carries energy (silence gates the repaint entirely).
    const juce::uint32 frame = processorRef.engine.getFrameCounter();
    if (frame != lastPaintedFrame)
    {
        lastPaintedFrame = frame;
        float spectrum[aki::dsp::FormantShifterEngine::maxBins];
        float envelope[aki::dsp::FormantShifterEngine::maxBins];
        const int bins = processorRef.engine.getPublishedBins();
        processorRef.engine.copyLatestSpectrum (spectrum, bins);
        processorRef.engine.copyLatestEnvelope (envelope, bins);
        pad.setSpectrum (spectrum, envelope, bins,
                         processorRef.getSampleRate() > 0.0 ? processorRef.getSampleRate() : 48000.0,
                         processorRef.engine.getPublishedWidth(),
                         (processorRef.engine.getPublishedBins() - 1) * 2);
    }
    pad.setOverlay (bandsParam->load(), tiltParam->load(), widthParam->load(),
                    airParam->load(), toneParam->load(), outParam->load());

    refreshNeutralHint();

    // Live status: the current STFT size and its reported latency.
    const double sr = processorRef.getSampleRate() > 0.0 ? processorRef.getSampleRate() : 48000.0;
    const int fftNow = (processorRef.engine.getPublishedBins() - 1) * 2;
    juce::String status;
    status << "STFT " << fftNow << "\n"
           << juce::String (fftNow / sr * 1000.0, 1) << " ms latency";
    if (status != lastStatusText)
    {
        lastStatusText = status;
        statusLabel.setText (status, juce::dontSendNotification);
    }

    inMeter.setLevelDb (processorRef.inPeakDb.load());
    outMeter.setLevelDb (processorRef.outPeakDb.load());
}

void AkiTiltAudioProcessorEditor::saveCurrentSlot()
{
    slotTrees[activeSlot == 'A' ? 0 : 1] = processorRef.getParameterTree().copyState();
}

void AkiTiltAudioProcessorEditor::refreshPresets (int selectedIndex)
{
    presetEntries = aki::presets::scanPresets();
    juce::StringArray names;
    for (const auto& entry : presetEntries)
        names.add (entry.name);
    const int factoryCount = (int) aki::presets::getAll().size();
    presetBar.setItems (names, factoryCount, juce::jlimit (0, names.size() - 1, selectedIndex));
}

void AkiTiltAudioProcessorEditor::applyPresetEntry (int index)
{
    if (index < 0 || index >= (int) presetEntries.size())
        return;
    const auto& entry = presetEntries[(size_t) index];
    // User files may turn out to be anything on disk; only switch when the
    // state actually parses as a preset, otherwise keep the old selection.
    bool applied = true;
    if (entry.isFactory)
    {
        aki::presets::apply (processorRef.getParameterTree(), entry.factoryIndex);
        // Factory presets only push parameter values, so record the name
        // explicitly: the selector must still identify this preset after the
        // host saves and reloads the project.
        processorRef.getParameterTree().state.setProperty ("presetName", entry.name, nullptr);
    }
    else
    {
        applied = aki::presets::applyFile (processorRef.getParameterTree(), entry.file);
        if (applied)
            processorRef.getParameterTree().state.setProperty ("presetName", entry.name, nullptr);
    }
    if (! applied)
    {
        presetBar.setSelectedIndex (currentPresetIndex);
        return;
    }
    currentPresetIndex = index;
    presetBar.setSelectedIndex (index);
}

void AkiTiltAudioProcessorEditor::selectPresetFromState()
{
    // The preset name rides inside the saved parameter state (PresetManager
    // writes "presetName"), so a state the host restored — or a user preset
    // file the plugin was reopened on — can name itself. Without this the
    // selector always showed "Init" while the parameters held something else,
    // which reads as a broken preset browser.
    const auto name = processorRef.getParameterTree()
                          .state.getProperty ("presetName").toString();
    if (name.isEmpty())
        return;

    for (int i = 0; i < (int) presetEntries.size(); ++i)
    {
        if (presetEntries[(size_t) i].name == name)
        {
            currentPresetIndex = i;
            presetBar.setSelectedIndex (i);
            return;
        }
    }
    // A name with no matching entry (the file was renamed or deleted) leaves
    // the selector on its previous item rather than lying about it.
}

void AkiTiltAudioProcessorEditor::loadPreset (int index)
{
    applyPresetEntry (index);
}

void AkiTiltAudioProcessorEditor::openSaveDialog()
{
    if (saveWindow != nullptr)
        return;
    // Created with this as its associated component (for centring over the
    // plugin window) and themed, so the dialog sits in the Aki look and
    // feel instead of the host's defaults; ownership stays with saveWindow.
    saveWindow.reset (new juce::AlertWindow ("Save preset", "Preset name:",
                                             juce::AlertWindow::NoIcon, this));
    saveWindow->setLookAndFeel (&lookAndFeel);
    saveWindow->addTextEditor ("name", "My preset");
    saveWindow->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    saveWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    // The host can destroy the editor while the dialog is still open; the
    // modal callback then still fires (a deleted modal component cancels
    // asynchronously), so guard both follow-ups with a SafePointer.
    juce::Component::SafePointer<AkiTiltAudioProcessorEditor> safeThis (this);
    saveWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis] (int result)
    {
        if (safeThis == nullptr)
            return;
        if (result == 1 && safeThis->saveWindow != nullptr)
        {
            const auto name = safeThis->saveWindow->getTextEditorContents ("name");
            if (aki::presets::saveUserPreset (safeThis->processorRef.getParameterTree(), name))
            {
                const auto clean = aki::presets::sanitiseName (name);
                int select = 0;
                auto entries = aki::presets::scanPresets();
                for (int i = 0; i < (int) entries.size(); ++i)
                    if (! entries[(size_t) i].isFactory && entries[(size_t) i].name == clean)
                        select = i;
                safeThis->refreshPresets (select);
                safeThis->applyPresetEntry (select);
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::NoIcon,
                    "Save preset", "That name is invalid or could not be written.",
                    "OK", safeThis.getComponent());
            }
        }
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->saveWindow.reset();
        });
    }), false);
}

//==============================================================================
// Design-space canvas: the editor's single child. It is laid out at a fixed
// 780 x 540 design size and scaled as a whole, so every child's own painting
// (fonts, strokes, tick marks, glyph paths) scales with the window instead of
// staying at nominal size while only the parent's layout grew.

void DesignSpaceCanvas::setDesignScale (float newScale)
{
    newScale = juce::jmax (0.01f, newScale);
    designScale = newScale;

    // Bounds stay at the design size; only the transform grows them. That
    // matters beyond aesthetics: JUCE clips a transformed child against its
    // local bounds expressed in the child's own (design) units, so a canvas
    // sized in window pixels would cut off everything past that edge at
    // scales below 1 — the right and bottom cards would vanish when the window
    // was shrunk.
    setBounds (0, 0, juce::roundToInt (designWidth), juce::roundToInt (designHeight));
    setTransform (juce::AffineTransform::scale (designScale));

    if (onLayoutChildren != nullptr)
        onLayoutChildren();
}

void DesignSpaceCanvas::resized()
{
    // Position children in design coordinates; the transform does the rest and
    // is inverted automatically for mouse hit-testing and host automation.
    if (onLayoutChildren != nullptr)
        onLayoutChildren();
}

void DesignSpaceCanvas::paint (juce::Graphics& g)
{
    if (onPaintBackground != nullptr)
        onPaintBackground (g);
}

void AkiTiltAudioProcessorEditor::paint (juce::Graphics&)
{
    // The canvas paints the whole panel; nothing belongs to the editor itself.
}

void AkiTiltAudioProcessorEditor::paintBackground (juce::Graphics& g)
{
    // Design-space painting: the canvas transform hands these coordinates to
    // the window scale, so fonts and radii must NOT be pre-multiplied here.
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f,
                                          DesignSpaceCanvas::designWidth,
                                          DesignSpaceCanvas::designHeight);

    g.setColour (colours::bgBase);
    g.fillAll();

    // Subtle aurora tints, ramp-only colours at low opacity.
    juce::ColourGradient aurora1 (colours::gradB.withAlpha (0.10f), bounds.getWidth() * 0.12f,
                                  -40.0f, juce::Colour (0x00000000), bounds.getWidth() * 0.12f,
                                  bounds.getHeight() * 0.7f, true);
    g.setFillType (juce::FillType (aurora1));
    g.fillAll();
    juce::ColourGradient aurora2 (colours::gradA.withAlpha (0.07f), bounds.getWidth() * 0.92f,
                                  bounds.getHeight() + 40.0f, juce::Colour (0x00000000),
                                  bounds.getWidth() * 0.92f, bounds.getHeight() * 0.35f, true);
    g.setFillType (juce::FillType (aurora2));
    g.fillAll();

    auto card = [&] (float x, float y, float w, float h, juce::Colour fill)
    { AkiLookAndFeel::drawCard (g, { x, y, w, h }, fill, 24.0f, true); };

    card (18.0f, 14.0f, 744.0f, 58.0f, colours::surface1);
    card (518.0f, 82.0f, 244.0f, 300.0f, colours::surface1);
    card (18.0f, 394.0f, 744.0f, 96.0f, colours::surface1);

    g.setColour (colours::textPrimary);
    g.setFont (display (23.0f));
    g.drawText ("AkiTilt", juce::Rectangle<float> (24.0f, 20.0f, 220.0f, 30.0f),
                juce::Justification::centredLeft);

    g.setColour (colours::textSecondary);
    g.setFont (sansSemiBold (9.5f));
    g.drawText ("FORMANT & TEXTURE MORPH  -  FOR BOTANICA MAKERS",
                juce::Rectangle<float> (25.0f, 50.0f, 320.0f, 14.0f),
                juce::Justification::centredLeft);

    g.setColour (colours::textSecondary);
    g.setFont (mono (10.5f));
    g.drawText ("v2.0.2  -  Akiro", juce::Rectangle<float> (400.0f, 502.0f, 336.0f, 16.0f),
                juce::Justification::centredRight);
}

void AkiTiltAudioProcessorEditor::resized()
{
    // The canvas is laid out in design units and transformed up to the window:
    // 780 x 540 content at every window size. Its own bounds follow the window
    // through the scale, which keeps paint clipping correct at scales below 1.
    const float scale = (float) getWidth() / DesignSpaceCanvas::designWidth;
    canvas.setDesignScale (scale);
}

void AkiTiltAudioProcessorEditor::layoutCanvasChildren()
{
    auto rect = [] (float x, float y, float w, float h)
    { return juce::Rectangle<float> { x, y, w, h }.toNearestInt(); };

    presetBar.setBounds (rect (346, 29, 372, 28));
    bypassButton.setBounds (rect (722, 30, 26, 26));

    pad.setBounds (rect (18, 82, 490, 300));

    limiterButton.setBounds (rect (587, 96, 104, 28));

    xLock.setBounds (rect (448, 310, 20, 15));
    yLock.setBounds (rect (470, 310, 20, 15));
    autoFormantButton.setBounds (rect (426, 310, 20, 15));

    formantLockBadge.setBounds (rect (124, 400, 15, 17));
    pitchLockBadge.setBounds (rect (272, 400, 15, 17));

    widthKnob.setBounds (rect (532, 136, 72, 114));
    airKnob.setBounds (rect (604, 136, 72, 114));
    toneKnob.setBounds (rect (676, 136, 72, 114));

    outKnob.setBounds (rect (532, 256, 72, 114));
    inMeter.setBounds (rect (614, 264, 16, 98));
    outMeter.setBounds (rect (638, 264, 16, 98));
    fftBox.setBounds (rect (662, 264, 92, 24));
    statusLabel.setBounds (rect (662, 292, 92, 70));

    const float cellWidth = 744.0f / 5.0f;
    MintKnob* bottomKnobs[] = { &formantKnob, &pitchKnob, &bandsKnob, &tiltKnob, &mixKnob };
    for (int i = 0; i < 5; ++i)
    {
        const float x = 18.0f + cellWidth * (float) i;
        bottomKnobs[i]->setBounds (rect (x + 24.0f, 398.0f, 100.0f, 88.0f));
    }
}

} // namespace aki::ui
