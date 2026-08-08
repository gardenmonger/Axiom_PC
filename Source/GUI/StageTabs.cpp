#include "StageTabs.h"
#include "AxiomLookAndFeel.h"

namespace axiom
{

StageTabs::StageTabs()
{
    static const char* names[] = { "IMPORT", "SEPARATE", "ANALYZE",
                                   "RECONSTRUCT", "PLAY", "EXPORT" };

    for (int i = 0; i < (int) Stage::numStages; ++i)
    {
        auto* b = segments.add (new juce::TextButton (names[i]));
        b->setClickingTogglesState (false);
        b->setToggleState (i == 0, juce::dontSendNotification);
        b->onClick = [this, i]
        {
            if (onStageClicked) onStageClicked ((Stage) i);
        };
        addAndMakeVisible (b);
    }
}

void StageTabs::setActiveStage (Stage s)
{
    if (s == active) return;
    active = s;

    for (int i = 0; i < segments.size(); ++i)
        segments[i]->setToggleState (i == (int) s, juce::dontSendNotification);

    repaint();
}

void StageTabs::setStageEnabled (Stage s, bool isEnabled)
{
    if (auto* b = segments[(int) s])
        b->setEnabled (isEnabled);
}

void StageTabs::setStageProgress (Stage s, float progress)
{
    progressStage = s;
    progressValue = progress;
    repaint();
}

void StageTabs::paint (juce::Graphics& g)
{
    AxiomLookAndFeel::drawWell (g, getLocalBounds().toFloat(), 18.0f, 5.0f);

    if (progressValue >= 0.0f)
    {
        if (auto* b = segments[(int) progressStage])
        {
            auto bar = b->getBounds().toFloat().removeFromBottom (3.0f).reduced (10.0f, 0.0f);
            g.setColour (palette::outline);
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (palette::accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progressValue)), 1.5f);
        }
    }
}

void StageTabs::resized()
{
    auto r = getLocalBounds().reduced (8);
    const int w = r.getWidth() / juce::jmax (1, segments.size());

    for (auto* b : segments)
        b->setBounds (r.removeFromLeft (w).reduced (3, 0));
}

} // namespace axiom
