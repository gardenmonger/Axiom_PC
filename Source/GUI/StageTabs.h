/*
  ==============================================================================

    StageTabs.h

    The mockup's pipeline strip:

        [ IMPORT ][ SEPARATE ][ ANALYZE ][ RECONSTRUCT ][ PLAY ][ EXPORT ]

    A pressed-in well holding six segments; the active one is raised. It is
    both a READOUT (the editor drives it from PipelineStage on every timer
    tick) and a NAVIGATION control (clicking a reachable stage focuses that
    part of the UI via onStageClicked).

    Dumb view — no processor coupling, matching the rest of GUI/.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>

namespace axiom
{

class StageTabs final : public juce::Component
{
public:
    enum class Stage { Import = 0, Separate, Analyze, Reconstruct, Play, Export, numStages };

    StageTabs();

    /** Which stage reads as current (driven by the processor's pipeline). */
    void setActiveStage (Stage s);

    /** Greys out stages the user cannot reach yet. */
    void setStageEnabled (Stage s, bool isEnabled);

    /** Shows an indeterminate/known progress sliver under a stage; < 0 hides. */
    void setStageProgress (Stage s, float progress);

    std::function<void (Stage)> onStageClicked;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> segments;
    Stage active = Stage::Import;
    Stage progressStage = Stage::Import;
    float progressValue = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StageTabs)
};

} // namespace axiom
