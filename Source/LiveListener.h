#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Analyzer.h"

/** Listens to whatever is playing through the plugin and works out the key.

    The audio thread only ever writes into a lock-free FIFO. A background
    thread drains it, resamples down to the analysis rate, keeps a rolling
    window of the last ~24 seconds and re-analyses it every couple of seconds.
    Chroma evidence is accumulated across updates, so the reading settles as it
    hears more, rather than jumping about bar to bar.
*/
class LiveListener  : private juce::Thread
{
public:
    LiveListener();
    ~LiveListener() override;

    //== audio thread ========================================================
    void prepare (double sampleRate, int maximumBlockSize);
    void pushAudio (const juce::AudioBuffer<float>& buffer);    // realtime safe

    //== message thread ======================================================
    void setActive (bool shouldListen);
    void reset();

    struct State
    {
        bool        active        = false;
        bool        signalPresent = false;
        float       level         = 0.0f;   // 0..1, for the meter
        double      secondsHeard  = 0.0;    // audio actually listened to
        bool        hasResult     = false;
        bool        settled       = false;   // key has held steady long enough
        TrackResult result;
    };

    State getState() const;

    static double windowSeconds();
    static constexpr double minimumSeconds = 6.0;   // before the first reading

private:
    void run() override;
    void drainFifo();
    void analyseWindow();

    // --- shared with the audio thread ---
    juce::AbstractFifo fifo { 1 };
    std::vector<float> fifoBuffer;
    std::atomic<bool>  listening { false };
    std::atomic<float> peakLevel { 0.0f };
    std::atomic<double> hostRate { 44100.0 };

    // --- worker thread only ---
    std::vector<float> ring;              // circular, analysis rate
    size_t writePos = 0, filled = 0;
    double readPhase = 0.0;               // fractional position for resampling
    float  lastSample = 0.0f;
    bool   haveLastSample = false;
    double newSamplesSinceAnalysis = 0.0;
    double totalSamplesHeard = 0.0;
    double lastAnalysisSeconds = 0.25;
    std::vector<double> accumAcf;
    double accumFps = 0.0;
    juce::String lastKey;
    double lastKeyChangeSeconds = 0.0;

    std::array<double, 12> accumFull {}, accumBass {};
    juce::String pendingKey;
    int pendingCount = 0;
    double accumWeight = 0.0;

    // --- guarded ---
    mutable juce::CriticalSection stateLock;
    State state;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveListener)
};
