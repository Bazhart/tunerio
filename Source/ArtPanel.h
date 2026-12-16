#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** The 300x300 plate in the middle of the plugin.

    Shows a random painting, scaled to fill the square edge to edge with no
    letterboxing. Images are read from
        ~/Library/Application Support/Tunerio/Art
    so the artwork can be swapped without rebuilding; anything shipped inside
    the binary is used when that folder is empty. Click to shuffle.
*/
class ArtPanel  : public juce::Component
{
public:
    ArtPanel();

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** Pick a different picture (called on each new analysis). */
    void shuffle();

    /** Folder the plugin scans for artwork. */
    static juce::File artFolder();

private:
    void loadFromFolder();

    juce::Array<juce::File> files;
    juce::Image image;
    int lastIndex = -1;
    bool hovered = false;
    juce::Random random;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArtPanel)
};
