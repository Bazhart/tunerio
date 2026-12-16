#include "DropZone.h"
#include "Theme.h"
#include "Analyzer.h"

void DropZone::setStatus (bool isBusy, float progressIn, const juce::String& message)
{
    if (busy == isBusy && juce::approximatelyEqual (progress, progressIn) && status == message)
        return;

    busy = isBusy;
    progress = progressIn;
    status = message;
    repaint();
}

void DropZone::setLive (bool liveMode, bool signalPresent, float levelIn,
                        const juce::String& message)
{
    const bool changed = live != liveMode || signal != signalPresent
                      || status != message || std::abs (level - levelIn) > 0.01f;

    live = liveMode;
    signal = signalPresent;
    level = levelIn;
    status = message;

    if (changed) repaint();
}

void DropZone::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();

    g.setColour (dragOver ? Theme::wash : (hovered ? Theme::paper.darker (0.01f) : Theme::paper));
    g.fillRect (r);

    if (busy)
    {
        auto inner = r.reduced (18.0f, 0.0f);
        auto bar = inner.removeFromBottom (inner.getHeight() * 0.5f).removeFromTop (3.0f);

        g.setColour (Theme::ink);
        g.setFont (Theme::serif (9.0f));
        Theme::drawTracked (g, status.toUpperCase(),
                            inner.withHeight (inner.getHeight()).translated (0.0f, 4.0f),
                            1.6f, juce::Justification::centred);

        g.setColour (Theme::rule);
        g.fillRect (bar.translated (0.0f, 8.0f));
        g.setColour (Theme::ink);
        g.fillRect (bar.withWidth (juce::jmax (2.0f, bar.getWidth() * progress)).translated (0.0f, 8.0f));
        return;
    }

    if (live && ! dragOver)
    {
        auto inner = r.reduced (18.0f, 0.0f);
        auto text  = inner.removeFromTop (inner.getHeight() * 0.58f);

        g.setColour (signal ? Theme::ink : Theme::inkFaint);
        g.setFont (Theme::serif (9.5f));
        Theme::drawTracked (g, status.toUpperCase(), text.translated (0.0f, 3.0f), 1.7f,
                            juce::Justification::centred);

        // input level, so it is obvious whether audio is actually arriving
        auto meter = inner.removeFromTop (3.0f).reduced (inner.getWidth() * 0.25f, 0.0f);
        g.setColour (Theme::rule);
        g.fillRect (meter);
        g.setColour (signal ? Theme::ink : Theme::rule);
        g.fillRect (meter.withWidth (meter.getWidth() * juce::jlimit (0.0f, 1.0f, level)));
        return;
    }

    if (dragOver)
    {
        juce::Path dashed;
        dashed.addRectangle (r.reduced (6.0f));
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, dashed, dashes, 2);
        g.setColour (Theme::highlight);
        g.fillPath (dashed);
    }

    g.setColour (dragOver ? Theme::ink : Theme::inkSoft);
    g.setFont (Theme::serif (9.5f));
    Theme::drawTracked (g, dragOver ? "RELEASE TO ANALYSE"
                                    : (status.isNotEmpty() ? status.toUpperCase()
                                                           : ("DROP A TRACK  " + Theme::dot() + "  OR CLICK TO BROWSE")),
                        r, 1.7f, juce::Justification::centred);
}

void DropZone::mouseUp (const juce::MouseEvent&)    { if (onClick && ! busy) onClick(); }
void DropZone::mouseEnter (const juce::MouseEvent&) { hovered = true;  repaint(); }
void DropZone::mouseExit (const juce::MouseEvent&)  { hovered = false; repaint(); }

//==============================================================================
bool DropZone::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (Analyzer::isSupported (juce::File (f)))
            return true;

    return false;
}

void DropZone::fileDragEnter (const juce::StringArray&, int, int) { dragOver = true;  repaint(); }
void DropZone::fileDragExit  (const juce::StringArray&)           { dragOver = false; repaint(); }

void DropZone::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    if (onFiles) onFiles (files);
}

//==============================================================================
juce::StringArray DropZone::pathsFromText (const juce::String& text)
{
    juce::StringArray out;

    for (auto line : juce::StringArray::fromLines (text))
    {
        line = line.trim().unquoted();
        if (line.isEmpty()) continue;

        if (line.startsWithIgnoreCase ("file://"))
            line = juce::URL (line).getLocalFile().getFullPathName();

        const juce::File f (line);
        if (f.existsAsFile() && Analyzer::isSupported (f))
            out.add (f.getFullPathName());
    }

    return out;
}

bool DropZone::isInterestedInTextDrag (const juce::String& text) { return ! pathsFromText (text).isEmpty(); }
void DropZone::textDragEnter (const juce::String&, int, int)     { dragOver = true;  repaint(); }
void DropZone::textDragExit  (const juce::String&)               { dragOver = false; repaint(); }

void DropZone::textDropped (const juce::String& text, int, int)
{
    dragOver = false;
    repaint();
    if (onFiles) onFiles (pathsFromText (text));
}
