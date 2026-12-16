#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Analyzer.h"
#include "LiveListener.h"

/** Tunerio: drop a track on it, read the key and the tempo.

    The plugin passes audio through untouched - it is an analysis utility,
    not a processor. All the work happens on a background thread so the
    editor (and the host) never block.
*/
class TunerioProcessor  : public juce::AudioProcessor,
                          private juce::Thread
{
public:
    TunerioProcessor();
    ~TunerioProcessor() override;

    //== analysis API used by the editor ======================================
    struct Snapshot
    {
        bool                    busy = false;
        float                   progress = 0.0f;
        juce::String            currentFile;
        int                     queued = 0;
        TrackResult             latest;
        juce::Array<TrackResult> history;   // newest first, capped
    };

    /** File mode analyses dropped audio; Live mode listens to the track it sits on. */
    enum class Mode { File, Live };

    void setMode (Mode newMode);
    Mode getMode() const                                     { return (Mode) mode.load(); }
    LiveListener::State getLiveState() const                 { return live.getState(); }
    void resetLive()                                         { live.reset(); }

    /** Pause or resume listening without leaving Live mode. */
    void setListening (bool shouldListen)                    { live.setActive (shouldListen); }
    bool isListening() const                                 { return live.getState().active; }

    void enqueue (const juce::StringArray& paths);
    void clearResults();
    Snapshot getSnapshot() const;

    //== AudioProcessor ======================================================
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                          { return true; }

    const juce::String getName() const override              { return "Tunerio"; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.0; }

    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void run() override;

    Analyzer                  analyzer;
    LiveListener              live;
    std::atomic<int>          mode { (int) Mode::File };
    juce::StringArray         queue;
    Snapshot                  state;
    mutable juce::CriticalSection stateLock;
    std::atomic<bool>         abortFlag { false };
    juce::WaitableEvent       work;

    static constexpr int kMaxHistory = 8;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunerioProcessor)
};
