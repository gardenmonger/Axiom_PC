/*
  ==============================================================================

    AxiomLookAndFeel.h  —  LIGHT NEOMORPHIC THEME

    Drop-in replacement for Source/GUI/AxiomLookAndFeel.h.

    Every public name, signature and token NAME is unchanged, so PatchView,
    WaveformView, PresetBar and EmbeddingSphereView re-theme without edits.
    Only the token VALUES and the shadow direction change: SG's dark surfaces
    become the light neomorphic palette (#e6e9ef), lit from the upper-left.

    Two tokens are new (surfaceHi / surfaceLo) because true light neomorphism
    needs a distinct highlight colour rather than a translucent white sheen.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>

namespace axiom
{

namespace palette
{
    inline const juce::Colour background   { 0xffe6e9ef };   // primary background
    inline const juce::Colour panel        { 0xffe6e9ef };   // panels share the bg: depth comes from shadow, not fill
    inline const juce::Colour panelRaised  { 0xffe9ecf2 };
    inline const juce::Colour card         { 0xffeaedf3 };
    inline const juce::Colour outline      { 0xffd2d8e2 };

    inline const juce::Colour accent       { 0xff58b7ff };   // Neural Blue (kept)
    inline const juce::Colour cyan         { 0xff17c3b2 };   // darkened for light-bg contrast
    inline const juce::Colour accentAlt    { 0xff7a56e0 };
    inline const juce::Colour success      { 0xff2fae74 };
    inline const juce::Colour warning      { 0xffcf8a1d };
    inline const juce::Colour error        { 0xffd94d4d };
    inline const juce::Colour gold         { 0xffc9992a };

    inline const juce::Colour text         { 0xff3f4757 };
    inline const juce::Colour textDim      { 0xff8b95ab };

    // Neomorphic light source: shadow lower-right, highlight upper-left.
    inline const juce::Colour shadowDark   { 0x66c5cad4 };
    inline const juce::Colour shadowLight  { 0xfffbfdff };
    inline const juce::Colour glass        { 0x99ffffff };

    inline const juce::Colour surfaceHi    { 0xfffbfdff };   // NEW
    inline const juce::Colour surfaceLo    { 0xffc8cdd7 };   // NEW

    /** The embedding sphere stays a deep-space well even in the light theme —
        it reads as the inset orb in the mockup. */
    inline const juce::Colour sphereWell   { 0xff1b2030 };
}

namespace metrics
{
    inline constexpr float radiusButton = 14.0f;
    inline constexpr float radiusCard   = 20.0f;
    inline constexpr float radiusPanel  = 26.0f;
    inline constexpr int   grid         = 8;
    inline constexpr int   navBarHeight = 64;
}

//==============================================================================
class AxiomLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    AxiomLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getLabelFont (juce::Label&) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;

    /** Unchanged signature — raised neomorphic card. */
    static void drawPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                           float cornerRadius = metrics::radiusCard,
                           juce::Colour fill = palette::panel);

    /** NEW: pressed-in well (tab strip, meters, stem rail selection, sphere
        surround). JUCE has no inset shadow, so this fakes one with an
        even-odd path + DropShadow. */
    static void drawWell (juce::Graphics& g, juce::Rectangle<float> bounds,
                          float cornerRadius = metrics::radiusCard,
                          float depth = 5.0f);

    /** NEW: mono section caption, e.g. "3. INSTRUMENT ANALYSIS". */
    static void drawCaption (juce::Graphics& g, juce::Rectangle<int> area,
                             const juce::String& text);

    static void setPrimary (juce::Button& b) { b.getProperties().set ("sgPrimary", true); }
};

} // namespace axiom
