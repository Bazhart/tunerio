#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** The strip along the bottom that takes files.

    Accepts an OS file drag (Finder, the FL browser, anywhere) and also plain
    text drags, since some hosts hand paths over that way. Highlights while a
    drag is over it, and doubles as the progress readout during analysis.
*/
class DropZone  : public juce::Component,
                  public juce::FileDragAndDropTarget,
                  public juce::TextDragAndDropTarget
{
public:
    DropZone() = default;

    std::function<void (const juce::StringArray&)> onFiles;
    std::function<void()> onClick;

    void setStatus (bool isBusy, float progressIn, const juce::String& message);

    /** Live mode turns the strip into a level meter and listening readout. */
    void setLive (bool liveMode, bool signalPresent, float levelIn, const juce::String& message);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    bool isInterestedInTextDrag (const juce::String& text) override;
    void textDragEnter (const juce::String&, int, int) override;
    void textDragExit (const juce::String&) override;
    void textDropped (const juce::String& text, int, int) override;

    static juce::StringArray pathsFromText (const juce::String& text);

private:
    bool dragOver = false, hovered = false, busy = false;
    bool live = false, signal = false;
    float level = 0.0f;
    float progress = 0.0f;
    juce::String status;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DropZone)
};
