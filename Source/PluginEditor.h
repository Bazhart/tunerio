#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "ArtPanel.h"
#include "DropZone.h"

/** Fixed 600 x 400 face.

        [ left 150 ][   header 300 x 50   ][ right 150 ]
        [          ][   art    300 x 300  ][           ]
        [          ][   footer 300 x 50   ][           ]
*/
class TunerioEditor  : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer
{
public:
    explicit TunerioEditor (TunerioProcessor&);
    ~TunerioEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // the whole window accepts drops too, not just the footer
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void browseForFiles();
    void copyToClipboard();
    void applyMode (TunerioProcessor::Mode);

    /** Whichever result the current mode is showing. */
    const TrackResult& currentResult() const;

    void paintHeader     (juce::Graphics&, juce::Rectangle<int>);
    void paintLeftPanel  (juce::Graphics&, juce::Rectangle<int>);
    void paintRightPanel (juce::Graphics&, juce::Rectangle<int>);
    void paintReadout    (juce::Graphics&, juce::Rectangle<int>,
                          const juce::String& label, const juce::String& value);

    TunerioProcessor& proc;
    TunerioProcessor::Snapshot snap;

    TunerioLookAndFeel lookAndFeel;
    ArtPanel art;
    DropZone dropZone;

    juce::TextButton fileModeButton { "File" };
    juce::TextButton liveModeButton { "Live" };
    juce::TextButton browseButton { "Browse" };
    juce::TextButton listenButton { "Stop" };
    juce::TextButton copyButton   { "Copy" };
    juce::TextButton clearButton  { "Clear" };

    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> headerArea, leftArea, rightArea;
    int rule1Y = 0, rule2Y = 0, fieldsTop = 0;
    juce::String lastShownFile;
    LiveListener::State liveState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunerioEditor)
};
