#include "ArtPanel.h"
#include "Theme.h"
#include "BinaryData.h"

ArtPanel::ArtPanel()
{
    loadFromFolder();
    shuffle();
}

juce::File ArtPanel::artFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Tunerio")
             .getChildFile ("Art");
}

void ArtPanel::loadFromFolder()
{
    files.clear();

    const auto folder = artFolder();

    if (folder.isDirectory())
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false,
                                                    "*.png;*.jpg;*.jpeg"))
            if (f.getSize() > 0 && ! f.getFileName().startsWithChar ('.'))
                files.add (f);
}

void ArtPanel::shuffle()
{
    const int fromFolder = files.size();
    const int embedded   = BinaryData::namedResourceListSize;
    const int total      = fromFolder > 0 ? fromFolder : embedded;

    if (total <= 0)
    {
        image = {};
        repaint();
        return;
    }

    int index = random.nextInt (total);
    if (total > 1 && index == lastIndex)
        index = (index + 1) % total;
    lastIndex = index;

    if (fromFolder > 0)
    {
        image = juce::ImageFileFormat::loadFrom (files[index]);
    }
    else
    {
        int size = 0;
        if (const auto* data = BinaryData::getNamedResource (
                BinaryData::namedResourceList[index], size))
            image = juce::ImageFileFormat::loadFrom (data, (size_t) size);
    }

    repaint();
}

void ArtPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();

    if (image.isValid())
    {
        // fillDestination crops rather than letterboxes, so the square is
        // always covered corner to corner whatever the source aspect is
        g.drawImageWithin (image, r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                           juce::RectanglePlacement::fillDestination, false);
    }
    else
    {
        // clean fallback when there is no artwork at all
        g.setColour (Theme::wash);
        g.fillRect (r);
        g.setColour (Theme::inkFaint);
        g.setFont (Theme::serif (10.0f));
        Theme::drawTracked (g, "NO ARTWORK", r.toFloat(), 2.0f,
                            juce::Justification::centred);
    }

    if (hovered)
    {
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (r);
    }

    g.setColour (Theme::rule);
    g.drawRect (r, 1);
}

void ArtPanel::mouseUp (const juce::MouseEvent&)   { shuffle(); }
void ArtPanel::mouseEnter (const juce::MouseEvent&) { hovered = true;  repaint(); }
void ArtPanel::mouseExit (const juce::MouseEvent&)  { hovered = false; repaint(); }
