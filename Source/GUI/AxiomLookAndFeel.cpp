#include "AxiomLookAndFeel.h"

namespace axiom
{

AxiomLookAndFeel::AxiomLookAndFeel()
{
    for (auto& name : juce::Font::findAllTypefaceNames())
        if (name == "Inter")
        {
            setDefaultSansSerifTypefaceName ("Inter");
            break;
        }

    setColour (juce::ResizableWindow::backgroundColourId, palette::background);

    setColour (juce::Slider::rotarySliderFillColourId,    palette::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, palette::outline);
    setColour (juce::Slider::thumbColourId,               palette::text);
    setColour (juce::Slider::textBoxTextColourId,         palette::textDim);
    setColour (juce::Slider::textBoxOutlineColourId,      juce::Colours::transparentBlack);

    setColour (juce::Label::textColourId,                 palette::text);

    setColour (juce::TextButton::buttonColourId,          palette::panel);
    setColour (juce::TextButton::buttonOnColourId,        palette::panel);
    setColour (juce::TextButton::textColourOffId,         palette::textDim);
    setColour (juce::TextButton::textColourOnId,          palette::text);

    setColour (juce::ComboBox::backgroundColourId,        palette::panel);
    setColour (juce::ComboBox::textColourId,              palette::text);
    setColour (juce::ComboBox::outlineColourId,           juce::Colours::transparentBlack);
    setColour (juce::ComboBox::arrowColourId,             palette::textDim);

    setColour (juce::PopupMenu::backgroundColourId,       palette::panelRaised);
    setColour (juce::PopupMenu::textColourId,             palette::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, palette::accent.withAlpha (0.20f));
    setColour (juce::PopupMenu::highlightedTextColourId,  palette::text);

    // Performance dock: bright keys on the light deck.
    setColour (juce::MidiKeyboardComponent::whiteNoteColourId,        juce::Colour (0xfff4f6fa));
    setColour (juce::MidiKeyboardComponent::blackNoteColourId,        juce::Colour (0xff3d4453));
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xffd6dae3));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, palette::accent.withAlpha (0.28f));
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId,      palette::accent.withAlpha (0.60f));
    setColour (juce::MidiKeyboardComponent::shadowColourId,           juce::Colours::transparentBlack);

    setColour (juce::AlertWindow::backgroundColourId,     palette::panel);
    setColour (juce::AlertWindow::textColourId,           palette::text);
    setColour (juce::AlertWindow::outlineColourId,        palette::outline);

    setColour (juce::TooltipWindow::backgroundColourId,   palette::panelRaised);
    setColour (juce::TooltipWindow::textColourId,         palette::text);
}

//==============================================================================
void AxiomLookAndFeel::drawPanel (juce::Graphics& g, juce::Rectangle<float> b,
                                  float radius, juce::Colour fill)
{
    juce::Path p;
    p.addRoundedRectangle (b, radius);

    // Lower-right shadow, then upper-left highlight — the light-neomorphic
    // pair. Offsets scale with the panel so small cards do not smear.
    const int depth = juce::jlimit (3, 10, (int) (juce::jmin (b.getWidth(), b.getHeight()) * 0.05f));

    juce::DropShadow (palette::shadowDark, depth * 2, { depth, depth }).drawForPath (g, p);
    juce::DropShadow (palette::shadowLight, depth * 2, { -depth, -depth }).drawForPath (g, p);

    g.setColour (fill);
    g.fillRoundedRectangle (b, radius);
}

void AxiomLookAndFeel::drawWell (juce::Graphics& g, juce::Rectangle<float> b,
                                 float radius, float depth)
{
    g.setColour (palette::panel);
    g.fillRoundedRectangle (b, radius);

    juce::Path clip;
    clip.addRoundedRectangle (b, radius);
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (clip);

    // Even-odd "hole" paths: the drop shadow of the inverted shape lands
    // inside the rectangle, which is what an inset shadow looks like.
    auto innerShadow = [&] (juce::Point<float> offset, juce::Colour colour)
    {
        juce::Path hole;
        hole.addRectangle (b.expanded (depth * 4.0f));
        hole.addRoundedRectangle (b.translated (offset.x, offset.y), radius);
        hole.setUsingNonZeroWinding (false);
        juce::DropShadow (colour, (int) (depth * 2.0f), {}).drawForPath (g, hole);
    };

    innerShadow ({  depth * 0.6f,  depth * 0.6f }, palette::surfaceLo);
    innerShadow ({ -depth * 0.6f, -depth * 0.6f }, palette::surfaceHi);
}

void AxiomLookAndFeel::drawCaption (juce::Graphics& g, juce::Rectangle<int> area,
                                    const juce::String& text)
{
    g.setColour (palette::textDim);
    g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.0f,
                                              juce::Font::plain))
                   .withExtraKerningFactor (0.16f));
    g.drawText (text.toUpperCase(), area, juce::Justification::centredLeft, false);
}

//==============================================================================
void AxiomLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float pos, float startAngle, float endAngle,
                                         juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y,
                                                (float) width, (float) height).reduced (4.0f);
    const float size   = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto  centre = bounds.getCentre();
    const float radius = size * 0.5f;
    const float angle  = startAngle + pos * (endAngle - startAngle);

    const bool enabled = slider.isEnabled();
    const bool hot     = enabled && slider.isMouseOverOrDragging();

    // Extruded cap.
    {
        const auto body = juce::Rectangle<float> (size, size).withCentre (centre)
                              .reduced (size * 0.14f);
        juce::Path p;
        p.addEllipse (body);

        const int depth = juce::jlimit (2, 7, (int) (size * 0.09f));
        juce::DropShadow (palette::shadowDark, depth * 2, { depth, depth }).drawForPath (g, p);
        juce::DropShadow (palette::shadowLight, depth * 2, { -depth, -depth }).drawForPath (g, p);

        g.setGradientFill (juce::ColourGradient (palette::surfaceHi, centre.x, body.getY(),
                                                 palette::panel,     centre.x, body.getBottom(),
                                                 false));
        g.fillEllipse (body);
    }

    // Value arc: track well + Neural Blue fill.
    const float arcRadius = radius - 1.5f;
    const float thickness = juce::jmax (2.0f, size * 0.055f);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                         startAngle, endAngle, true);
    g.setColour (palette::outline);
    g.strokePath (track, juce::PathStrokeType (thickness, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    const auto ringColour = enabled ? palette::accent : palette::textDim.withAlpha (0.4f);
    juce::Path value;
    value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                         startAngle, angle, true);
    if (hot)
    {
        g.setColour (ringColour.withAlpha (0.28f));
        g.strokePath (value, juce::PathStrokeType (thickness * 2.2f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    }
    g.setColour (hot ? ringColour.darker (0.10f) : ringColour);
    g.strokePath (value, juce::PathStrokeType (thickness, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // Pointer.
    const auto tipOuter = centre.getPointOnCircumference (radius * 0.66f, angle);
    const auto tipInner = centre.getPointOnCircumference (radius * 0.32f, angle);
    g.setColour (enabled ? palette::textDim : palette::textDim.withAlpha (0.4f));
    g.drawLine ({ tipInner, tipOuter }, juce::jmax (2.0f, size * 0.04f));
}

//==============================================================================
void AxiomLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                             const juce::Colour&,
                                             bool highlighted, bool down)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (2.0f);
    const float radius = juce::jmin (metrics::radiusButton, bounds.getHeight() * 0.5f);

    const bool primary = button.getProperties().contains ("sgPrimary");
    const bool pressed = down || button.getToggleState();

    if (primary)
    {
        juce::Path p;
        p.addRoundedRectangle (bounds, radius);
        if (! down)
            juce::DropShadow (palette::accent.withAlpha (0.35f), 10, { 0, 4 }).drawForPath (g, p);

        auto fill = down ? palette::accent.darker (0.18f)
                         : highlighted ? palette::accent.brighter (0.06f) : palette::accent;
        if (! button.isEnabled()) fill = fill.withAlpha (0.3f);

        g.setGradientFill (juce::ColourGradient (fill.brighter (0.10f), bounds.getX(), bounds.getY(),
                                                 fill.darker (0.10f),   bounds.getX(), bounds.getBottom(),
                                                 false));
        g.fillRoundedRectangle (bounds, radius);
        return;
    }

    // Secondary: raised when idle, pressed-in when down or toggled on.
    if (pressed) drawWell  (g, bounds, radius, 4.0f);
    else         drawPanel (g, bounds, radius, palette::panel);

    if (highlighted && ! pressed)
    {
        g.setColour (palette::accent.withAlpha (0.10f));
        g.fillRoundedRectangle (bounds, radius);
    }
}

juce::Font AxiomLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    auto font = juce::Font (juce::FontOptions ((float) juce::jmin (14, buttonHeight - 6)));
    if (button.getProperties().contains ("sgPrimary") || button.getToggleState())
        font = font.boldened();
    return font;
}

juce::Font AxiomLookAndFeel::getLabelFont (juce::Label& label)
{
    return juce::Font (juce::FontOptions (juce::jmin (14.0f, (float) label.getHeight() - 2.0f)));
}

//==============================================================================
void AxiomLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isDown,
                                     int, int, int, int, juce::ComboBox&)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (2.0f);
    const float radius = juce::jmin (metrics::radiusButton, bounds.getHeight() * 0.5f);

    if (isDown) drawWell  (g, bounds, radius, 4.0f);
    else        drawPanel (g, bounds, radius, palette::panel);

    juce::Path arrow;
    const float ax = (float) width - 16.0f, ay = (float) height * 0.5f;
    arrow.startNewSubPath (ax - 4.5f, ay - 2.0f);
    arrow.lineTo (ax, ay + 3.0f);
    arrow.lineTo (ax + 4.5f, ay - 2.0f);
    g.setColour (palette::textDim);
    g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
}

} // namespace axiom
