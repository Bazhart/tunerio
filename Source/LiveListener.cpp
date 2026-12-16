#include "LiveListener.h"

namespace
{
    constexpr float  kSilenceGate   = 0.0008f;   // ~ -62 dBFS rms
    constexpr double kMinUpdateGap  = 1.5;       // seconds between analyses

    constexpr double kChromaDecay = 0.90;   // how fast old evidence fades

    // A new key has to win twice in a row before it is shown. This does not
    // make the answer more accurate - measured over 330 tracks it changes
    // nothing - but it stops the readout flickering between two candidates
    // while it is still making its mind up.
    constexpr int kHysteresis = 2;
}

double LiveListener::windowSeconds() { return 24.0; }

LiveListener::LiveListener()  : Thread ("Tunerio Live")
{
    prepare (44100.0, 512);
    startThread (juce::Thread::Priority::low);
}

LiveListener::~LiveListener()
{
    signalThreadShouldExit();
    stopThread (2000);
}

//==============================================================================
void LiveListener::prepare (double sampleRate, int maximumBlockSize)
{
    // called from prepareToPlay, never concurrently with processBlock
    hostRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    const juce::ScopedLock sl (stateLock);

    // a couple of seconds of headroom, so a busy machine that starves the
    // worker thread for a moment does not punch holes in the analysis
    const int capacity = juce::jmax (1 << 15,
                                     juce::jmax (maximumBlockSize * 8,
                                                 (int) (hostRate.load() * 2.0)));
    fifoBuffer.assign ((size_t) capacity, 0.0f);
    fifo.setTotalSize (capacity);
    fifo.reset();

    ring.assign ((size_t) (windowSeconds() * Analyzer::analysisRate()), 0.0f);
    writePos = 0;
    filled = 0;
    readPhase = 0.0;
    haveLastSample = false;
}

void LiveListener::pushAudio (const juce::AudioBuffer<float>& buffer)
{
    if (! listening.load())
        return;

    const int numSamples  = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    float peak = 0.0f;

    const auto scope = fifo.write (numSamples);
    const float scale = 1.0f / (float) numChannels;

    auto writeRange = [&] (int startIndex, int blockSize, int sourceOffset)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                sum += buffer.getSample (ch, sourceOffset + i);

            sum *= scale;
            peak = juce::jmax (peak, std::abs (sum));
            fifoBuffer[(size_t) (startIndex + i)] = sum;
        }
    };

    if (scope.blockSize1 > 0) writeRange (scope.startIndex1, scope.blockSize1, 0);
    if (scope.blockSize2 > 0) writeRange (scope.startIndex2, scope.blockSize2, scope.blockSize1);

    // simple decaying peak so the meter does not flicker
    const float previous = peakLevel.load();
    peakLevel.store (juce::jmax (peak, previous * 0.90f));
}

//==============================================================================
void LiveListener::setActive (bool shouldListen)
{
    if (listening.load() == shouldListen)
        return;

    listening = shouldListen;

    const juce::ScopedLock sl (stateLock);
    state.active = shouldListen;

    if (! shouldListen)
    {
        state.signalPresent = false;
        state.level = 0.0f;
    }
}

void LiveListener::reset()
{
    const juce::ScopedLock sl (stateLock);

    std::fill (ring.begin(), ring.end(), 0.0f);
    writePos = 0;
    filled = 0;
    accumFull.fill (0.0);
    accumBass.fill (0.0);
    accumWeight = 0.0;
    accumAcf.clear();
    newSamplesSinceAnalysis = 0.0;
    totalSamplesHeard = 0.0;

    state.hasResult = false;
    state.settled = false;
    state.result = {};
    state.secondsHeard = 0.0;
    lastKey = {};
    pendingKey = {};
    pendingCount = 0;
    lastKeyChangeSeconds = 0.0;
}

LiveListener::State LiveListener::getState() const
{
    const juce::ScopedLock sl (stateLock);
    auto copy = state;
    copy.level = peakLevel.load();
    return copy;
}

//==============================================================================
void LiveListener::run()
{
    while (! threadShouldExit())
    {
        if (! listening.load())
        {
            fifo.reset();
            peakLevel.store (peakLevel.load() * 0.5f);
            wait (100);
            continue;
        }

        drainFifo();

        const double gap = juce::jmax (kMinUpdateGap, lastAnalysisSeconds * 4.0);

        if (newSamplesSinceAnalysis >= gap * Analyzer::analysisRate()
             && filled >= (size_t) (minimumSeconds * Analyzer::analysisRate()))
        {
            newSamplesSinceAnalysis = 0.0;
            analyseWindow();
        }

        wait (60);
    }
}

void LiveListener::drainFifo()
{
    const juce::ScopedLock sl (stateLock);

    const double ratio = hostRate.load() / Analyzer::analysisRate();
    int available = fifo.getNumReady();

    while (available > 0)
    {
        const int want = juce::jmin (available, 4096);
        const auto scope = fifo.read (want);

        // copy out first: the resampler needs one contiguous run
        std::vector<float> chunk;
        chunk.reserve ((size_t) want + 1);

        if (haveLastSample)
            chunk.push_back (lastSample);

        for (int i = 0; i < scope.blockSize1; ++i)
            chunk.push_back (fifoBuffer[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i)
            chunk.push_back (fifoBuffer[(size_t) (scope.startIndex2 + i)]);

        const double offset = haveLastSample ? 1.0 : 0.0;

        while (readPhase + offset + 1.0 < (double) chunk.size())
        {
            const double pos = readPhase + offset;
            const int    i0  = (int) pos;
            const double fr  = pos - (double) i0;

            const float value = (float) (chunk[(size_t) i0] * (1.0 - fr)
                                       + chunk[(size_t) i0 + 1] * fr);

            if (! ring.empty())
            {
                ring[writePos] = value;
                writePos = (writePos + 1) % ring.size();
                filled = juce::jmin (filled + 1, ring.size());
            }

            newSamplesSinceAnalysis += 1.0;
            totalSamplesHeard += 1.0;
            readPhase += ratio;
        }

        // rebase onto the next chunk, where -1 means "start from the carried sample"
        readPhase -= (double) (chunk.size() - (size_t) offset);
        readPhase = juce::jmax (readPhase, -1.0);

        lastSample = chunk.back();
        haveLastSample = true;

        available -= want;
    }

    state.secondsHeard = totalSamplesHeard / Analyzer::analysisRate();
}

void LiveListener::analyseWindow()
{
    const auto startTime = juce::Time::getMillisecondCounterHiRes();

    // take an ordered copy of the ring
    std::vector<float> window;
    {
        const juce::ScopedLock sl (stateLock);

        if (filled == 0 || ring.empty())
            return;

        window.resize (filled);
        const size_t start = (writePos + ring.size() - filled) % ring.size();

        for (size_t i = 0; i < filled; ++i)
            window[i] = ring[(start + i) % ring.size()];
    }

    // is anything actually playing?
    double sumSquares = 0.0;
    for (auto s : window) sumSquares += (double) s * (double) s;
    const float rms = (float) std::sqrt (sumSquares / (double) window.size());

    if (rms < kSilenceGate)
    {
        const juce::ScopedLock sl (stateLock);
        state.signalPresent = false;
        return;
    }

    // normalise so quiet passages carry the same weight as loud ones
    float peak = 0.0f;
    for (auto s : window) peak = juce::jmax (peak, std::abs (s));
    if (peak > 1.0e-6f)
    {
        const float gain = 1.0f / peak;
        for (auto& s : window) s *= gain;
    }

    std::array<double, 12> full {}, bass {};
    double tuningCents = 0.0;
    Analyzer::chromaOf (window, full, bass, tuningCents);

    auto normalise = [] (std::array<double, 12>& v)
    {
        double sum = 0.0;
        for (auto x : v) sum += x;
        if (sum > 1.0e-12) for (auto& x : v) x /= sum;
    };

    normalise (full);
    normalise (bass);

    std::vector<double> acf;
    double fps = 0.0;
    Analyzer::tempoAcfOf (window, acf, fps);

    TrackResult r;

    {
        const juce::ScopedLock sl (stateLock);

        for (int i = 0; i < 12; ++i)
        {
            accumFull[(size_t) i] = accumFull[(size_t) i] * kChromaDecay + full[(size_t) i];
            accumBass[(size_t) i] = accumBass[(size_t) i] * kChromaDecay + bass[(size_t) i];
        }
        accumWeight = accumWeight * kChromaDecay + 1.0;

        // accumulate the autocorrelation itself rather than the tempos it
        // implies - averaging tempos across windows that disagree about the
        // metrical level just lands somewhere between them
        double bpm = 0.0, tempoConfidence = 0.0;

        if (! acf.empty())
        {
            if (accumAcf.size() != acf.size())
                accumAcf.assign (acf.size(), 0.0);

            for (size_t i = 0; i < acf.size(); ++i)
                accumAcf[i] = accumAcf[i] * kChromaDecay + acf[i];

            accumFps = fps;
            bpm = Analyzer::tempoFromAcf (accumAcf, accumFps, tempoConfidence);
        }

        r.ok            = true;
        r.fileName      = "Live input";
        r.tuningCents   = tuningCents;
        r.bpm           = bpm;
        r.bpmRounded    = (int) std::llround (bpm);
        r.bpmConfidence = (int) juce::jlimit (0.0, 100.0, tempoConfidence * 100.0);

        Analyzer::fillKeyFields (r, accumFull, accumBass);

        if (r.keyShort != lastKey)
        {
            if (r.keyShort == pendingKey) ++pendingCount;
            else                          { pendingKey = r.keyShort; pendingCount = 1; }

            if (pendingCount >= kHysteresis)
            {
                lastKey = r.keyShort;
                lastKeyChangeSeconds = state.secondsHeard;
                pendingCount = 0;
            }
            else if (state.hasResult)
            {
                // hold the previous reading rather than flickering to a new one
                r.key      = state.result.key;
                r.keyShort = state.result.keyShort;
                r.camelot  = state.result.camelot;
                r.altKey   = state.result.altKey;
                r.altKeyShort = state.result.altKeyShort;
                r.altCamelot  = state.result.altCamelot;
            }
        }
        else
        {
            pendingCount = 0;
        }

        state.settled = (state.secondsHeard - lastKeyChangeSeconds) >= 15.0;
        state.signalPresent = true;
        state.hasResult = true;
        r.lengthSeconds = state.secondsHeard;
        state.result = r;
    }

    lastAnalysisSeconds = (juce::Time::getMillisecondCounterHiRes() - startTime) / 1000.0;
}
