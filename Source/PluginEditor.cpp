#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Core/ParamIDs.h"

using namespace axiom;

namespace
{
    constexpr int gap        = 12;
    constexpr int stageStrip = 56;
    constexpr int playHeight = 150;
    constexpr int statusH    = 30;
    constexpr int leftWidth  = 306;
    constexpr int rightWidth = 360;
}

//==============================================================================
AxiomAudioProcessorEditor::AxiomAudioProcessorEditor (AxiomAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lookAndFeel);

    // --- Stage strip -----------------------------------------------------
    addAndMakeVisible (stageTabs);
    stageTabs.onStageClicked = [this] (StageTabs::Stage s)
    {
        switch (s)
        {
            case StageTabs::Stage::Import:    waveformView.openFilePicker(); break;
            case StageTabs::Stage::Separate:  processor.requestStemSeparation(); break;
            case StageTabs::Stage::Export:    launchExport(); break;
            default: break;   // Analyze / Reconstruct / Play are readouts
        }
    };

    // --- Waveform (unchanged wiring) -------------------------------------
    addAndMakeVisible (waveformView);
    waveformView.onFileSelected = [this] (const juce::File& f) { processor.importSampleFile (f); };
    waveformView.onZoneChanged  = [this] (const AudioZone& z)  { processor.setZoneAndReanalyze (z); };

    addAndMakeVisible (sphereView);
    addAndMakeVisible (patchView);

    // --- Preset bar (unchanged wiring) -----------------------------------
    addAndMakeVisible (presetBar);
    presetBar.onSelect         = [this] (int i) { processor.loadPresetAtIndex (i); };
    presetBar.onNavigate       = [this] (int d) { processor.navigatePreset (d); };
    presetBar.onToggleFavorite = [this] { processor.togglePresetFavorite(); };
    presetBar.onDeleteCurrent  = [this] { processor.deleteCurrentPreset(); };
    presetBar.onUpdateCurrent  = [this] { processor.updateCurrentPreset(); };
    presetBar.onRevert         = [this] { processor.revertPresetChanges(); };
    presetBar.onSave = [this] (juce::String name)
    {
        if (auto result = processor.savePresetAs (name); result.failed())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "Save Preset", result.getErrorMessage());
    };

    // --- Actions, now inside their numbered panels ------------------------
    addAndMakeVisible (importButton);
    importButton.onClick = [this] { waveformView.openFilePicker(); };

    addAndMakeVisible (separateButton);
    separateButton.setTooltip ("Split the imported audio into stems");
    separateButton.onClick = [this] { processor.requestStemSeparation(); };
    AxiomLookAndFeel::setPrimary (separateButton);

    addAndMakeVisible (exportButton);
    exportButton.onClick = [this] { launchExport(); };
    AxiomLookAndFeel::setPrimary (exportButton);

    // --- Header output trim ----------------------------------------------
    masterKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    masterKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterKnob.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                    juce::MathConstants<float>::pi * 2.75f, true);
    addAndMakeVisible (masterKnob);
    masterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                           processor.apvts, params::masterGain, masterKnob);

    // --- Performance row --------------------------------------------------
    keyboard.setAvailableRange (21, 108);
    keyboard.setOctaveForMiddleC (4);
    addAndMakeVisible (keyboard);

    pitchWheel.setRange (-1.0, 1.0, 0.0);
    pitchWheel.setValue (0.0);
    pitchWheel.setDoubleClickReturnValue (true, 0.0);   // spring back to centre
    pitchWheel.onValueChange = [this]
    {
        processor.postPitchWheel (juce::roundToInt (
            juce::jmap (pitchWheel.getValue(), -1.0, 1.0, 0.0, 16383.0)));
    };
    pitchWheel.onDragEnd = [this] { pitchWheel.setValue (0.0); };
    addAndMakeVisible (pitchWheel);

    modWheel.setRange (0.0, 1.0, 0.0);
    modWheel.setValue (0.0);
    modWheel.onValueChange = [this]
    {
        processor.postModWheel (juce::roundToInt (modWheel.getValue() * 127.0));
    };
    addAndMakeVisible (modWheel);

    statusLabel.setJustificationType (juce::Justification::centredLeft);
    statusLabel.setColour (juce::Label::textColourId, palette::textDim);
    statusLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    addAndMakeVisible (statusLabel);

    processor.addChangeListener (this);
    startTimerHz (10);

    setResizable (true, true);
    setResizeLimits (1120, 780, 2000, 1400);
    setSize (1360, 900);

    refreshFromProcessor();
}

AxiomAudioProcessorEditor::~AxiomAudioProcessorEditor()
{
    processor.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void AxiomAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (palette::background);

    // Brand: soft badge + wordmark (no nav gradient — the light theme reads
    // hierarchy from shadow depth instead).
    auto header = getLocalBounds().removeFromTop (metrics::navBarHeight).reduced (18, 12);
    {
        auto badge = header.removeFromLeft (44).toFloat().reduced (2.0f);
        AxiomLookAndFeel::drawPanel (g, badge, 13.0f);
        g.setColour (palette::textDim);
        g.drawEllipse (badge.withSizeKeepingCentre (16.0f, 16.0f), 1.5f);

        auto text = header.removeFromLeft (220).withTrimmedLeft (12);
        g.setColour (palette::text);
        g.setFont (juce::Font (juce::FontOptions (21.0f)).boldened().withExtraKerningFactor (0.14f));
        g.drawText ("AXIOM", text.removeFromTop (text.getHeight() / 2),
                    juce::Justification::bottomLeft);

        g.setColour (palette::textDim);
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                                  9.0f, juce::Font::plain))
                       .withExtraKerningFactor (0.22f));
        g.drawText ("AI INSTRUMENT ENGINE", text, juce::Justification::topLeft);
    }

    // Numbered panels.
    auto panel = [&g] (juce::Rectangle<int> r, const juce::String& caption)
    {
        if (r.isEmpty()) return;
        AxiomLookAndFeel::drawPanel (g, r.toFloat(), metrics::radiusCard);
        if (caption.isNotEmpty())
            AxiomLookAndFeel::drawCaption (g, r.reduced (16, 14).removeFromTop (14), caption);
    };

    panel (importPanel,   "1. IMPORT AUDIO");
    panel (stemsPanel,    "2. STEM SEPARATION");
    panel (analysisPanel, "3. INSTRUMENT ANALYSIS");
    panel (patchPanel,    "4. RECONSTRUCTED INSTRUMENT");
    panel (playPanel,     "5. PLAY INSTRUMENT");

    if (! statusPanel.isEmpty())
        AxiomLookAndFeel::drawWell (g, statusPanel.toFloat(), 16.0f, 4.0f);

    // Analysis gauges flanking the sphere, fed by the real feature set.
    if (! analysisPanel.isEmpty())
    {
        const auto& feats = processor.getLastFeatures();
        const auto& patch = processor.getCurrentPatch();
        const bool ready  = processor.getStage() == AxiomAudioProcessor::PipelineStage::Ready;

        auto row = analysisPanel.reduced (16).withTrimmedTop (26).removeFromTop (92);
        auto left  = row.removeFromLeft (96);
        auto right = row.removeFromRight (96);

        const float confidence = ready ? patch.confidence : 0.0f;
        const float brightness = ready ? patch.character.brightness : 0.0f;

        paintGauge (g, left,  "Timbre match", brightness,
                    ready ? juce::String (juce::roundToInt (brightness * 100.0f)) + "%" : "--");
        paintGauge (g, right, "Confidence",   confidence,
                    ready ? juce::String (juce::roundToInt (confidence * 100.0f)) + "%" : "--");

        juce::ignoreUnused (feats);
    }
}

void AxiomAudioProcessorEditor::paintGauge (juce::Graphics& g, juce::Rectangle<int> area,
                                            const juce::String& label, float value01,
                                            const juce::String& readout) const
{
    g.setColour (palette::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText (label, area.removeFromTop (16), juce::Justification::centredLeft, false);

    const float d = (float) juce::jmin (area.getWidth(), area.getHeight());
    auto dial = area.toFloat().withSizeKeepingCentre (d, d);
    AxiomLookAndFeel::drawWell (g, dial, d * 0.5f, 4.0f);

    juce::Path arc;
    arc.addCentredArc (dial.getCentreX(), dial.getCentreY(), d * 0.5f - 3.0f, d * 0.5f - 3.0f,
                       0.0f, juce::MathConstants<float>::pi * -0.75f,
                       juce::MathConstants<float>::pi * (-0.75f + 1.5f * juce::jlimit (0.0f, 1.0f, value01)),
                       true);
    g.setColour (palette::accent);
    g.strokePath (arc, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    g.setColour (palette::text);
    g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                              13.0f, juce::Font::plain)));
    g.drawText (readout, dial.toNearestInt(), juce::Justification::centred, false);
}

//==============================================================================
void AxiomAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // Nav bar: brand (painted) · preset bar centred · output trim right.
    {
        auto header = area.removeFromTop (metrics::navBarHeight).reduced (18, 12);
        header.removeFromLeft (264);                     // brand block
        masterKnob.setBounds (header.removeFromRight (44));
        header.removeFromRight (gap);
        presetBar.setBounds (header.withSizeKeepingCentre (juce::jmin (460, header.getWidth()),
                                                           header.getHeight()));
    }

    area.reduce (gap, 0);
    stageTabs.setBounds (area.removeFromTop (stageStrip));
    area.removeFromTop (gap);
    area.removeFromBottom (gap);

    statusPanel = area.removeFromBottom (statusH);
    statusLabel.setBounds (statusPanel.reduced (18, 4));
    area.removeFromBottom (gap);

    // 5. PLAY: wheels + 88 keys.
    playPanel = area.removeFromBottom (playHeight);
    {
        auto p = playPanel.reduced (16);
        p.removeFromTop (26);                            // caption
        pitchWheel.setBounds (p.removeFromLeft (28));
        p.removeFromLeft (8);
        modWheel  .setBounds (p.removeFromLeft (28));
        p.removeFromLeft (16);
        keyboard.setBounds (p);
        keyboard.setKeyWidth (juce::jmax (10.0f, (float) keyboard.getWidth() / 52.0f));
    }
    area.removeFromBottom (gap);

    // Columns.
    auto left  = area.removeFromLeft (leftWidth);   area.removeFromLeft (gap);
    patchPanel = area.removeFromRight (juce::jmin (rightWidth, area.getWidth() / 2));
    area.removeFromRight (gap);
    analysisPanel = area;

    // 1. IMPORT + 2. STEMS stacked in the left column.
    importPanel = left.removeFromTop (juce::jmax (220, left.getHeight() * 52 / 100));
    left.removeFromTop (gap);
    stemsPanel = left;

    {
        auto p = importPanel.reduced (16);
        p.removeFromTop (26);
        importButton.setBounds (p.removeFromBottom (34).withSizeKeepingCentre (140, 32));
        p.removeFromBottom (10);
        waveformView.setBounds (p);
    }

    {
        auto p = stemsPanel.reduced (16);
        p.removeFromTop (26);
        separateButton.setBounds (p.removeFromTop (36));
        p.removeFromTop (12);
        exportButton.setBounds (p.removeFromBottom (34));
        p.removeFromBottom (10);

        // Stem rail: one full-width row per stem (replaces the chip row).
        const int rowH = juce::jlimit (26, 34, p.getHeight() / juce::jmax (1, stemButtons.size()));
        for (auto* b : stemButtons)
        {
            b->setBounds (p.removeFromTop (rowH).reduced (0, 2));
            if (p.getHeight() < rowH) break;
        }
    }

    // 3. ANALYSIS: gauges painted at the top, sphere fills the rest.
    {
        auto p = analysisPanel.reduced (16);
        p.removeFromTop (26 + 92 + 8);                   // caption + gauge row
        sphereView.setBounds (p);
    }

    patchView.setBounds (patchPanel.reduced (16).withTrimmedTop (26));
}

//==============================================================================
void AxiomAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromProcessor();
}

void AxiomAudioProcessorEditor::refreshFromProcessor()
{
    juce::AudioBuffer<float> audio;
    double sr = 0.0;
    juce::String name;
    if (processor.getActiveAudio (audio, sr, name))
        waveformView.setAudio (audio, sr, name);
    else if (processor.getCurrentSampleFile().existsAsFile())
        waveformView.setFileAudio (processor.getCurrentSampleFile());
    waveformView.setZone (processor.getZone());

    {
        auto tier = processor.getReconstructionTier();
        if (const auto ddspTier = processor.getDdspTierName(); ddspTier.isNotEmpty())
            tier += (tier.isNotEmpty() ? " + " : "") + ddspTier;
        patchView.setPatchInfo (processor.getCurrentPatch(), tier);
    }

    if (processor.getStage() == AxiomAudioProcessor::PipelineStage::Ready
        && processor.getLastFeatures().isValid())
        sphereView.setFeatures (processor.getLastFeatures(), processor.getCurrentPatch());

    {
        juce::StringArray names;
        juce::Array<bool> favorites;
        for (auto& info : processor.getPresetManager().getPresets())
        {
            names.add (info.name);
            favorites.add (info.favorite);
        }
        presetBar.refresh (names, favorites,
                           processor.getPresetManager().getCurrentIndex(),
                           processor.getPresetDisplayName());
    }

    rebuildStemRail();
    updateStatusStrip();
    repaint();
}

void AxiomAudioProcessorEditor::rebuildStemRail()
{
    const auto names  = processor.getStemNames();
    const int  active = processor.getActiveStemIndex();

    stemButtons.clear();
    if (! names.isEmpty())
    {
        auto addRow = [this] (const juce::String& text, int stemIndex, bool isActive)
        {
            auto* b = stemButtons.add (new juce::TextButton (text));
            b->setClickingTogglesState (false);
            b->setToggleState (isActive, juce::dontSendNotification);
            b->onClick = [this, stemIndex] { processor.setActiveStem (stemIndex); };
            addAndMakeVisible (b);
        };

        addRow ("Full Mix", -1, active < 0);
        for (int i = 0; i < names.size(); ++i)
            addRow (names[i], i, active == i);
    }
    resized();
}

void AxiomAudioProcessorEditor::updateStageTabs()
{
    using PS = AxiomAudioProcessor::PipelineStage;
    using ST = StageTabs::Stage;

    const auto stage    = processor.getStage();
    const auto progress = processor.getPipelineProgress();
    const bool hasFile  = processor.getCurrentSampleFile().existsAsFile();
    const bool busy     = processor.isPipelineBusy();

    ST tab = ST::Import;
    switch (stage)
    {
        case PS::Empty:
        case PS::Loading:        tab = ST::Import;      break;
        case PS::Separating:     tab = ST::Separate;    break;
        case PS::Analyzing:      tab = ST::Analyze;     break;
        case PS::Reconstructing: tab = ST::Reconstruct; break;
        case PS::Ready:          tab = processor.isExporting() ? ST::Export : ST::Play; break;
        case PS::Failed:         tab = ST::Analyze;     break;
    }
    stageTabs.setActiveStage (tab);

    stageTabs.setStageEnabled (ST::Import,      ! busy);
    stageTabs.setStageEnabled (ST::Separate,    ! busy && hasFile && stage != PS::Empty
                                                && stage != PS::Loading);
    stageTabs.setStageEnabled (ST::Analyze,     hasFile);
    stageTabs.setStageEnabled (ST::Reconstruct, stage == PS::Ready);
    stageTabs.setStageEnabled (ST::Play,        stage == PS::Ready);
    stageTabs.setStageEnabled (ST::Export,      stage == PS::Ready && ! busy && ! processor.isExporting());

    stageTabs.setStageProgress (tab, busy || processor.isExporting()
                                         ? (processor.isExporting() ? processor.getExportProgress()
                                                                    : progress)
                                         : -1.0f);
}

void AxiomAudioProcessorEditor::timerCallback()
{
    updateStatusStrip();
    updateStageTabs();
    presetBar.setDirty (processor.isPresetDirty());

    using Stage = AxiomAudioProcessor::PipelineStage;
    const auto stage    = processor.getStage();
    const auto progress = processor.getPipelineProgress();

    switch (stage)
    {
        case Stage::Empty:
            waveformView.setStatus ({}, {}, -1.0f);
            break;
        case Stage::Loading:
            waveformView.setStatus ("Importing ", "decoding audio", progress);
            break;
        case Stage::Separating:
            waveformView.setStatus ("Separating stems ",
                                    processor.getSeparationBackendName(), progress);
            break;
        case Stage::Analyzing:
            waveformView.setStatus ("Analyzing ", "pitch  spectrum  envelope  modulation", progress);
            break;
        case Stage::Reconstructing:
            waveformView.setStatus ("Reconstructing instrument ", "inferring synthesis parameters", progress);
            break;
        case Stage::Ready:
        {
            const auto& feats = processor.getLastFeatures();
            juce::String detail;
            if (feats.f0Hz > 0.0f)
                detail = "root " + juce::MidiMessage::getMidiNoteName (feats.rootMidiNote, true, true, 4)
                       + "    " + juce::String (feats.f0Hz, 1) + " Hz";
            waveformView.setStatus (processor.isExporting() ? "Exporting " : "Ready   play the keyboard",
                                    detail,
                                    processor.isExporting() ? processor.getExportProgress() : -1.0f);
            break;
        }
        case Stage::Failed:
            waveformView.setStatus ("Analysis failed", "adjust the zone or pick another stem", -1.0f);
            break;
    }

    const bool busy = processor.isPipelineBusy();
    importButton.setEnabled (! busy);
    separateButton.setEnabled (! busy && processor.getCurrentSampleFile().existsAsFile()
                               && stage != Stage::Empty && stage != Stage::Loading);
    exportButton.setEnabled (stage == Stage::Ready && ! busy && ! processor.isExporting());
}

void AxiomAudioProcessorEditor::updateStatusStrip()
{
    const auto sr    = processor.getReportedSampleRate();
    const auto block = processor.getReportedBlockSize();
    const auto ms    = sr > 0.0 ? 1000.0 * block / sr : 0.0;

    statusLabel.setText (juce::String::formatted ("CPU %4.1f%%      Voices %d/%d      %d smp @ %.0f kHz = %.1f ms      ",
                                                  processor.getCpuLoad() * 100.0f,
                                                  processor.getVoiceCount(),
                                                  axiom::SynthEngine::maxVoices,
                                                  block, sr / 1000.0, ms)
                             + "AI: " + processor.getAiBackendName()
                             + "      Separation: " + processor.getSeparationBackendName()
                             + "      DDSP: " + (processor.getDdspTierName().isNotEmpty()
                                                     ? processor.getDdspTierName()
                                                     : juce::String ("none")),
                         juce::dontSendNotification);
}

//==============================================================================
void AxiomAudioProcessorEditor::launchExport()
{
    exportChooser = std::make_unique<juce::FileChooser> ("Export instrument to folder ",
                                                         juce::File::getSpecialLocation (
                                                             juce::File::userDocumentsDirectory));

    exportChooser->launchAsync (juce::FileBrowserComponent::openMode
                                    | juce::FileBrowserComponent::canSelectDirectories,
                                [this] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (! dir.isDirectory())
            return;

        processor.startExport (dir, [] (juce::Result result)
        {
            juce::AlertWindow::showMessageBoxAsync (
                result.wasOk() ? juce::MessageBoxIconType::InfoIcon
                               : juce::MessageBoxIconType::WarningIcon,
                "Axiom Export",
                result.wasOk() ? "Instrument exported: .axiom patch, SFZ + samples, DecentSampler preset."
                               : result.getErrorMessage());
        });
    });
}
