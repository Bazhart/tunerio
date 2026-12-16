#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Shared look for Tunerio: white paper, elegant black serif, hairline rules. */
namespace Theme
{
    const juce::Colour paper      { 0xfffdfdfc };   // off-white background
    const juce::Colour ink        { 0xff0a0a0a };   // headline black
    const juce::Colour inkSoft    { 0xff6b6b6b };   // secondary text
    const juce::Colour inkFaint   { 0xff9c9c9c };   // labels
    const juce::Colour rule       { 0xffd8d8d4 };   // hairline borders
    const juce::Colour wash       { 0xfff2f1ee };   // subtle fill / hover
    const juce::Colour highlight  { 0xff111111 };   // active drop border

    /** Baskerville if the system has it, otherwise the closest elegant serif. */
    inline const juce::String& serifName()
    {
        static const juce::String name = []
        {
            const auto installed = juce::Font::findAllTypefaceNames();
            for (const char* wanted : { "Baskerville", "Libre Baskerville", "Didot",
                                        "Georgia", "Times New Roman" })
                if (installed.contains (wanted))
                    return juce::String (wanted);

            return juce::Font::getDefaultSansSerifFontName();
        }();

        return name;
    }

    inline juce::Font serif (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions()
                             .withName (serifName())
                             .withHeight (height)
                             .withStyle (bold ? "Bold" : "Regular"));
    }

    /** Small letter-spaced caps, the way the labels read on nice hardware. */
    inline void drawTracked (juce::Graphics& g, const juce::String& text,
                             juce::Rectangle<float> area, float tracking = 1.6f,
                             juce::Justification just = juce::Justification::centredLeft)
    {
        const auto font = g.getCurrentFont();
        float total = 0.0f;
        for (int i = 0; i < text.length(); ++i)
            total += juce::GlyphArrangement::getStringWidth (font, text.substring (i, i + 1)) + tracking;
        total -= tracking;

        float x = area.getX();
        if (just.testFlags (juce::Justification::horizontallyCentred)) x = area.getCentreX() - total * 0.5f;
        else if (just.testFlags (juce::Justification::right))          x = area.getRight() - total;

        for (int i = 0; i < text.length(); ++i)
        {
            const auto ch = text.substring (i, i + 1);
            const float w = juce::GlyphArrangement::getStringWidth (font, ch);
            g.drawText (ch, juce::Rectangle<float> (x, area.getY(), w + 1.0f, area.getHeight()),
                        juce::Justification::centredLeft);
            x += w + tracking;
        }
    }

    /** A real middle dot - string literals here must go through UTF-8. */
    inline juce::String dot()
    {
        return juce::String (juce::CharPointer_UTF8 ("\xc2\xb7"));
    }

    inline void hairline (juce::Graphics& g, float x1, float y1, float x2, float y2)
    {
        g.setColour (rule);
        g.drawLine (x1, y1, x2, y2, 1.0f);
    }
}

/** Buttons that match the paper look: hairline box, serif caps, quiet hover. */
class TunerioLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    TunerioLookAndFeel()
    {
        setColour (juce::TextButton::textColourOffId, Theme::ink);
        setColour (juce::TextButton::textColourOnId,  Theme::ink);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();

        g.setColour (on ? Theme::ink
                        : (down ? Theme::rule : (over ? Theme::wash : Theme::paper)));
        g.fillRect (r);
        g.setColour (on || over || down ? Theme::ink : Theme::rule);
        g.drawRect (r, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? Theme::paper
                                        : (b.isEnabled() ? Theme::ink : Theme::inkFaint));
        g.setFont (Theme::serif (10.0f));
        Theme::drawTracked (g, b.getButtonText().toUpperCase(),
                            b.getLocalBounds().toFloat(), 1.4f,
                            juce::Justification::centred);
    }
};
