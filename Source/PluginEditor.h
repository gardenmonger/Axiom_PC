/*
  ==============================================================================

    PluginEditor.h  —  mockup layout

    Replaces the two-column layout with the mockup's staged flow:

        ┌──────────────────────────────────────────────────────────────┐
        │ AXIOM · tagline      ‹ Preset ›  ♥        output · meter     │  nav
        ├──────────────────────────────────────────────────────────────┤
        │ [IMPORT][SEPARATE][ANALYZE][RECONSTRUCT][PLAY][EXPORT]       │  stages
        ├──────────────┬───────────────────────┬───────────────────────┤
        │ 1. IMPORT    │ 3. INSTRUMENT         │ 4. RECONSTRUCTED      │
        │    (Waveform)│    ANALYSIS           │    INSTRUMENT         │
        │ 2. SEPARATE  │    (EmbeddingSphere   │    (PatchView)        │
        │    STEMS     │     + gauges)         │                       │
        │    (rail)    │                       │                       │
        ├──────────────┴───────────────────────┴───────────────────────┤
        │ 5. PLAY INSTRUMENT — pitch/mod + 88 keys                     │
        ├──────────────────────────────────────────────────────────────┤
        │ CPU · voices · latency · backends                            │  status
        └──────────────────────────────────────────────────────────────┘

    Behaviour is unchanged from the original editor: still a passive view
    (ChangeListener + 10 Hz timer) forwarding intent to the processor. The
    stem CHIP ROW becomes a vertical STEM RAIL; the header action buttons
    move into their numbered panels; StageTabs is new.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "GUI/AxiomLookAndFeel.h"
#include "GUI/EmbeddingSphereView.h"
#include "GUI/PatchView.h"
#include "GUI/PresetBar.h"
#include "GUI/StageTabs.h"
#include "GUI/WaveformView.h"

//==============================================================================
class AxiomAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::ChangeListener,
                                  private juce::Timer
{
public:
    explicit AxiomAudioProcessorEditor (AxiomAudioProcessor&);
    ~AxiomAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void refreshFromProcessor();
    void rebuildStemRail();
    void updateStatusStrip();
    void updateStageTabs();
    void launchExport();

    /** Analysis gauges read straight off AnalysisFeatures / InstrumentPatch. */
    void paintGauge (juce::Graphics&, juce::Rectangle<int>, const juce::String& label,
                     float value01, const juce::String& readout) const;

    AxiomAudioProcessor& processor;

    axiom::AxiomLookAndFeel lookAndFeel;

    axiom::StageTabs           stageTabs;
    axiom::WaveformView        waveformView;
    axiom::EmbeddingSphereView sphereView;
    axiom::PatchView           patchView { processor.apvts };
    axiom::PresetBar           presetBar;

    juce::TextButton importButton   { "Browse" };
    juce::TextButton separateButton { "Separate" };
    juce::TextButton exportButton   { "Export" };

    juce::OwnedArray<juce::TextButton> stemButtons;   // [0] = Full Mix
    juce::Slider masterKnob;                          // header output trim

    juce::MidiKeyboardComponent keyboard { processor.keyboardState,
                                           juce::MidiKeyboardComponent::horizontalKeyboard };
    juce::Slider pitchWheel { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider modWheel   { juce::Slider::LinearVertical, juce::Slider::NoTextBox };

    juce::Label statusLabel;

    // Panel rectangles, painted in paint() and filled in resized().
    juce::Rectangle<int> importPanel, stemsPanel, analysisPanel,
                         patchPanel, playPanel, statusPanel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttachment;
    std::unique_ptr<juce::FileChooser> exportChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AxiomAudioProcessorEditor)
};
