#include "Analyzer.h"
#include "NnlsChroma.h"

namespace
{
    constexpr double kAnalysisRate     = 22050.0;   // everything is resampled to this
    constexpr double kMaxAnalysisSecs  = 600.0;     // 10 minutes is plenty
    constexpr int    kOnsetFftOrder    = 10;        // 1024
    constexpr int    kOnsetHop         = 128;       // -> 172.3 frames/sec
    constexpr int    kChromaFftOrder   = 13;        // 8192, resolves bass notes

    const char* kNoteMajor[12] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    const char* kNoteMinor[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };

    // Camelot wheel positions indexed by pitch class
    const int kCamelotMajor[12] = { 8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1 };
    const int kCamelotMinor[12] = { 5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10 };






    // Profiles fitted to this detector's own chroma output over a labelled
    // library of modern productions - they beat the textbook ones because they
    // describe what this analysis actually measures, not an idealised listener.
    const double kMajorLearned[12] = { 1.735, 0.528, 1.225, 0.607, 1.251, 1.245, 0.511, 1.414, 0.602, 1.226, 0.717, 0.939 };
    const double kMinorLearned[12] = { 1.858, 0.644, 1.027, 1.246, 0.613, 1.205, 0.530, 1.534, 1.212, 0.579, 0.980, 0.573 };



    double pearson (const double* a, const double* b, int n)
    {
        double ma = 0.0, mb = 0.0;
        for (int i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
        ma /= n; mb /= n;

        double num = 0.0, da = 0.0, db = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double x = a[i] - ma, y = b[i] - mb;
            num += x * y; da += x * x; db += y * y;
        }
        const double den = std::sqrt (da * db);
        return den > 1.0e-12 ? num / den : 0.0;
    }

    void normalise (std::array<double, 12>& v)
    {
        double sum = 0.0;
        for (auto x : v) sum += x;
        if (sum > 1.0e-12)
            for (auto& x : v) x /= sum;
    }
}

//==============================================================================
juce::String TrackResult::summary() const
{
    if (! ok)
        return error.isNotEmpty() ? error : juce::String ("No result");

    return key + "  /  " + camelot + "  /  " + juce::String (bpmRounded) + " BPM";
}

//==============================================================================
Analyzer::Analyzer()
{
    formatManager.registerBasicFormats();
   #if JUCE_MAC
    // gives us mp3 / m4a / aac / caf for free, via CoreAudio
    formatManager.registerFormat (new juce::CoreAudioFormat(), false);
   #endif
}

juce::String Analyzer::supportedExtensions()
{
    return "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.aac;*.caf";
}

bool Analyzer::isSupported (const juce::File& file)
{
    return supportedExtensions().contains ("*" + file.getFileExtension().toLowerCase() + ";")
        || supportedExtensions().endsWith ("*" + file.getFileExtension().toLowerCase());
}

//==============================================================================
TrackResult Analyzer::analyse (const juce::File& file,
                               std::function<void (float)> progress,
                               const std::atomic<bool>* shouldAbort)
{
    TrackResult r;
    r.fileName = file.getFileName();

    auto bail = [&r] (const juce::String& msg) { r.ok = false; r.error = msg; return r; };
    auto aborted = [shouldAbort] { return shouldAbort != nullptr && shouldAbort->load(); };
    auto report  = [&progress] (float p) { if (progress) progress (p); };

    if (! file.existsAsFile())
        return bail ("File not found");

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr)
        return bail ("Unsupported or damaged file");

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return bail ("Empty audio file");

    r.sampleRate    = reader->sampleRate;
    r.channels      = (int) reader->numChannels;
    r.lengthSeconds = (double) reader->lengthInSamples / reader->sampleRate;

    // ---- decode to mono @ kAnalysisRate ------------------------------------
    const juce::int64 maxSourceSamples = (juce::int64) (kMaxAnalysisSecs * reader->sampleRate);
    const juce::int64 sourceSamples    = juce::jmin (reader->lengthInSamples, maxSourceSamples);
    const double ratio                 = reader->sampleRate / kAnalysisRate;
    const int    outSamples            = (int) ((double) sourceSamples / ratio);

    if (outSamples < (int) (kAnalysisRate * 2.0))
        return bail ("Track is too short to analyse");

    std::vector<float> mono ((size_t) outSamples, 0.0f);

    {
        const int blockIn = 1 << 16;
        juce::AudioBuffer<float> block ((int) juce::jmax (1u, reader->numChannels), blockIn);

        juce::int64 sourcePos = 0;
        double      readPos   = 0.0;    // position in source samples, fractional
        int         written   = 0;

        std::vector<float> tail;        // carry-over so interpolation never crosses a gap

        while (sourcePos < sourceSamples && written < outSamples)
        {
            const int want = (int) juce::jmin ((juce::int64) blockIn, sourceSamples - sourcePos);
            block.clear();
            reader->read (&block, 0, want, sourcePos, true, true);

            // downmix this block to mono, prefixed with the previous block's last sample
            std::vector<float> chunk;
            chunk.reserve ((size_t) want + 1);
            if (! tail.empty()) chunk.push_back (tail.back());

            for (int i = 0; i < want; ++i)
            {
                float sum = 0.0f;
                for (int ch = 0; ch < block.getNumChannels(); ++ch)
                    sum += block.getSample (ch, i);
                chunk.push_back (sum / (float) juce::jmax (1, block.getNumChannels()));
            }

            const double chunkStart = (double) sourcePos - (tail.empty() ? 0.0 : 1.0);

            while (written < outSamples)
            {
                const double local = readPos - chunkStart;
                if (local + 1.0 >= (double) chunk.size())
                    break;

                const int    i0 = (int) local;
                const double fr = local - (double) i0;
                mono[(size_t) written++] = (float) (chunk[(size_t) i0] * (1.0 - fr)
                                                  + chunk[(size_t) i0 + 1] * fr);
                readPos += ratio;
            }

            tail.assign (1, chunk.back());
            sourcePos += want;

            report (0.35f * (float) sourcePos / (float) sourceSamples);
            if (aborted()) return bail ("Cancelled");
        }

        mono.resize ((size_t) juce::jmax (1, written));
    }

    // normalise level so thresholds behave the same for quiet and loud files
    {
        float peak = 0.0f;
        for (auto s : mono) peak = juce::jmax (peak, std::abs (s));
        if (peak > 1.0e-6f)
        {
            const float g = 1.0f / peak;
            for (auto& s : mono) s *= g;
        }
        else
        {
            return bail ("File is silent");
        }
    }

    if (aborted()) return bail ("Cancelled");

    // ---- tempo -------------------------------------------------------------
    {
        double conf = 0.0;
        const double bpm = tempoOf (mono, conf);
        report (0.65f);

        if (aborted()) return bail ("Cancelled");

        r.bpm           = bpm;
        r.bpmRounded    = (int) std::llround (bpm);
        r.bpmConfidence = (int) juce::jlimit (0.0, 100.0, conf * 100.0);
    }

    report (0.75f);
    if (aborted()) return bail ("Cancelled");

    // ---- key ---------------------------------------------------------------
    {
        std::array<double, 12> full {}, bass {};
        double tuningCents = 0.0;
        chromaOf (mono, full, bass, tuningCents);
        r.tuningCents = tuningCents;

        fillKeyFields (r, full, bass);
    }

    report (1.0f);
    r.ok = true;
    return r;
}

//==============================================================================
void Analyzer::chromaOf (const std::vector<float>& mono,
                         std::array<double, 12>& full, std::array<double, 12>& bass,
                         double& tuningCents)
{
    if constexpr (useNnlsFrontEnd)
    {
        // the dictionary is fixed once built, so one shared instance is fine
        static NnlsChroma nnls;
        nnls.compute (mono, kAnalysisRate, full, bass, tuningCents);
    }
    else
    {
        buildChroma (mono, kAnalysisRate, full, bass, tuningCents);
    }
}

double Analyzer::tempoOf (const std::vector<float>& mono, double& confidence)
{
    std::vector<double> acf;
    double fps = 0.0;
    tempoAcfOf (mono, acf, fps);
    return tempoFromAcf (acf, fps, confidence);
}

void Analyzer::tempoAcfOf (const std::vector<float>& mono,
                           std::vector<double>& acf, double& framesPerSecond)
{
    std::vector<float> env;
    buildOnsetEnvelope (mono, kAnalysisRate, env, framesPerSecond);
    autocorrelate (env, framesPerSecond, acf);
}

void Analyzer::fillKeyFields (TrackResult& r,
                              const std::array<double, 12>& full,
                              const std::array<double, 12>& bass)
{
    int  pc = 0, altPc = 0;
    bool minor = false, altMinor = false;
    double conf = 0.0;

    estimateKey (full, bass, pc, minor, conf, r.chroma, altPc, altMinor);

    r.key           = juce::String (minor ? kNoteMinor[pc] : kNoteMajor[pc])
                        + (minor ? " Minor" : " Major");
    r.keyShort      = juce::String (minor ? kNoteMinor[pc] : kNoteMajor[pc])
                        + (minor ? "m" : "");
    r.camelot       = juce::String (minor ? kCamelotMinor[pc] : kCamelotMajor[pc])
                        + (minor ? "A" : "B");
    r.keyConfidence = (int) juce::jlimit (0.0, 100.0, conf * 100.0);

    r.altKey        = juce::String (altMinor ? kNoteMinor[altPc] : kNoteMajor[altPc])
                        + (altMinor ? " Minor" : " Major");
    r.altKeyShort   = juce::String (altMinor ? kNoteMinor[altPc] : kNoteMajor[altPc])
                        + (altMinor ? "m" : "");
    r.altCamelot    = juce::String (altMinor ? kCamelotMinor[altPc] : kCamelotMajor[altPc])
                        + (altMinor ? "A" : "B");
}

//==============================================================================
void Analyzer::buildOnsetEnvelope (const std::vector<float>& mono, double sr,
                                  std::vector<float>& env, double& framesPerSecond)
{
    const int fftSize = 1 << kOnsetFftOrder;
    const int hop     = kOnsetHop;
    framesPerSecond   = sr / (double) hop;

    juce::dsp::FFT fft (kOnsetFftOrder);
    juce::dsp::WindowingFunction<float> window ((size_t) fftSize,
                                                juce::dsp::WindowingFunction<float>::hann);

    const int numFrames = (int) ((mono.size() > (size_t) fftSize)
                                    ? (mono.size() - (size_t) fftSize) / (size_t) hop : 0);
    env.assign ((size_t) juce::jmax (0, numFrames), 0.0f);

    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
    std::vector<float> prev    ((size_t) fftSize / 2, 0.0f);

    // log-spaced band edges, roughly 40 Hz .. Nyquist
    const int numBands = 12;
    std::vector<int> bandEdges ((size_t) numBands + 1);
    {
        const double binHz = sr / (double) fftSize;
        const double lo = 40.0, hi = juce::jmin (sr * 0.5, 10000.0);
        for (int b = 0; b <= numBands; ++b)
        {
            const double f0 = lo * std::pow (hi / lo, (double) b / (double) numBands);
            bandEdges[(size_t) b] = juce::jlimit (1, fftSize / 2, (int) std::round (f0 / binHz));
        }
        for (int b = 1; b <= numBands; ++b)
            bandEdges[(size_t) b] = juce::jmax (bandEdges[(size_t) b], bandEdges[(size_t) b - 1] + 1);
        bandEdges[(size_t) numBands] = juce::jmin (fftSize / 2, bandEdges[(size_t) numBands]);
    }

    for (int f = 0; f < numFrames; ++f)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        std::copy (mono.begin() + (size_t) f * (size_t) hop,
                   mono.begin() + (size_t) f * (size_t) hop + (size_t) fftSize,
                   fftData.begin());

        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        // flux is summed per log-spaced band, so a busy hi-hat cannot drown
        // out the kick and vice versa
        float flux = 0.0f;
        for (int b = 0; b < numBands; ++b)
        {
            float bandFlux = 0.0f;
            for (int k = bandEdges[(size_t) b]; k < bandEdges[(size_t) b + 1]; ++k)
            {
                const float mag  = std::log1p (200.0f * fftData[(size_t) k]);
                const float diff = mag - prev[(size_t) k];
                if (diff > 0.0f) bandFlux += diff;
                prev[(size_t) k] = mag;
            }
            flux += bandFlux;
        }

        env[(size_t) f] = flux;
    }

    // subtract a local mean, then half-wave rectify: kills slow level drift
    const int   half = 20;
    std::vector<float> smoothed = env;
    const int   n = (int) env.size();

    for (int i = 0; i < n; ++i)
    {
        const int lo = juce::jmax (0, i - half);
        const int hi = juce::jmin (n - 1, i + half);
        float sum = 0.0f;
        for (int j = lo; j <= hi; ++j) sum += env[(size_t) j];
        const float mean = sum / (float) (hi - lo + 1);
        smoothed[(size_t) i] = juce::jmax (0.0f, env[(size_t) i] - mean);
    }

    env.swap (smoothed);
}

//==============================================================================
void Analyzer::autocorrelate (const std::vector<float>& env, double fps,
                              std::vector<double>& acf)
{
    acf.clear();

    const int n = (int) env.size();
    const int maxLag = (int) std::ceil (60.0 * fps / 55.0) * 4 + 4;

    if (n < 64 || fps <= 0.0 || n <= maxLag + 8)
        return;

    acf.assign ((size_t) maxLag + 1, 0.0);

    for (int lag = 1; lag <= maxLag; ++lag)
    {
        double sum = 0.0;
        for (int i = 0; i + lag < n; ++i)
            sum += (double) env[(size_t) i] * (double) env[(size_t) i + lag];
        acf[(size_t) lag] = sum / (double) (n - lag);   // unbiased
    }

    double acfMax = 0.0;
    for (auto v : acf) acfMax = juce::jmax (acfMax, v);

    if (acfMax <= 1.0e-12) { acf.clear(); return; }

    for (auto& v : acf) v /= acfMax;
}

double Analyzer::tempoFromAcf (const std::vector<double>& acf, double fps,
                               double& confidenceOut)
{
    confidenceOut = 0.0;

    if (acf.size() < 16 || fps <= 0.0)
        return 120.0;

    const double minBpm = 55.0, maxBpm = 215.0;
    const int    maxLag = (int) acf.size() - 1;

    auto acfAt = [&acf, maxLag] (double lag) -> double
    {
        if (lag < 1.0 || lag > (double) maxLag - 1.0) return 0.0;
        const int    i = (int) lag;
        const double f = lag - (double) i;
        return acf[(size_t) i] * (1.0 - f) + acf[(size_t) i + 1] * f;
    };

    // comb-filter score: a true beat period repeats at 2x, 3x, 4x as well
    const double harmonicWeight[4] = { 1.0, 0.55, 0.4, 0.3 };

    // Tempo prior, tuned against a few hundred labelled tracks: producers write
    // 130-175 far more often than the textbook 120, and without this the comb
    // happily settles on half or two thirds of the real tempo.
    const double priorCentre = 148.0;
    const double priorSigma  = 0.30;

    auto scoreFor = [&] (double bpm) -> double
    {
        const double lag = 60.0 * fps / bpm;
        double s = 0.0;
        for (int h = 1; h <= 4; ++h)
            s += harmonicWeight[h - 1] * acfAt (lag * (double) h);

        // log-normal prior: most music sits near 125 BPM
        const double lp = std::log2 (bpm / priorCentre) / priorSigma;
        return s * std::exp (-0.5 * lp * lp);
    };

    double bestBpm = 120.0, bestScore = -1.0;
    std::vector<double> allScores;
    allScores.reserve (3300);

    for (double bpm = minBpm; bpm <= maxBpm; bpm += 0.05)
    {
        const double s = scoreFor (bpm);
        allScores.push_back (s);
        if (s > bestScore) { bestScore = s; bestBpm = bpm; }
    }

    // fine refinement around the winner
    for (double bpm = bestBpm - 0.1; bpm <= bestBpm + 0.1; bpm += 0.005)
    {
        const double s = scoreFor (bpm);
        if (s > bestScore) { bestScore = s; bestBpm = bpm; }
    }

    // The comb sum is good at finding *a* pulse but happily lands on half or
    // two-thirds of the real tempo. Re-decide the metrical level using the
    // strength of the fundamental peak alone, which is what actually tracks
    // the beat.
    {
        const double family[] = { 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0 };
        double levelBest = -1.0, levelBpm = bestBpm;

        for (double mult : family)
        {
            const double cand = bestBpm * mult;
            if (cand < 65.0 || cand > 200.0) continue;

            // sharpen: take the best fundamental peak within a hair of the candidate
            double local = 0.0, localBpm = cand;
            for (double d = -1.5; d <= 1.5; d += 0.05)
            {
                const double c2 = cand + d;
                const double v = acfAt (60.0 * fps / c2);
                if (v > local) { local = v; localBpm = c2; }
            }

            const double lp = std::log2 (localBpm / priorCentre) / priorSigma;
            const double s  = local * std::exp (-0.5 * lp * lp);

            if (s > levelBest) { levelBest = s; levelBpm = localBpm; }
        }

        if (levelBest > 0.0) bestBpm = levelBpm;

    }

    // confidence: how far the peak stands above the typical score
    std::sort (allScores.begin(), allScores.end());
    const double median = allScores[allScores.size() / 2];
    confidenceOut = juce::jlimit (0.0, 1.0, (bestScore - median) / juce::jmax (1.0e-9, bestScore));

    // producers write round numbers - snap when we are already almost there
    if (std::abs (bestBpm - std::round (bestBpm)) < 0.12)
        bestBpm = std::round (bestBpm);

    return bestBpm;
}

//==============================================================================
void Analyzer::buildChroma (const std::vector<float>& mono, double sr,
                            std::array<double, 12>& full, std::array<double, 12>& bass,
                            double& tuningCents)
{
    full.fill (0.0);
    bass.fill (0.0);
    tuningCents = 0.0;

    const int order   = kChromaFftOrder;
    const int fftSize = 1 << order;
    const int hop     = fftSize / 2;

    if (mono.size() < (size_t) fftSize * 2)
        return;

    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) fftSize,
                                                juce::dsp::WindowingFunction<float>::hann);

    const double binHz = sr / (double) fftSize;
    const double fLo   = 52.0;      // the bass carries the tonic, keep it in
    const double fHi   = 2100.0;
    const int    kLo   = juce::jmax (2, (int) std::floor (fLo / binHz));
    const int    kHi   = juce::jmin (fftSize / 2 - 2, (int) std::ceil (fHi / binHz));
    const int    nb    = kHi - kLo + 1;

    const int numFrames = (int) ((mono.size() - (size_t) fftSize) / (size_t) hop);
    if (numFrames < 4 || nb < 8)
        return;

    // ---- magnitude spectrogram over the band we care about -----------------
    std::vector<float> spec ((size_t) numFrames * (size_t) nb, 0.0f);
    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        std::copy (mono.begin() + (size_t) f * (size_t) hop,
                   mono.begin() + (size_t) f * (size_t) hop + (size_t) fftSize,
                   fftData.begin());

        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        std::copy (fftData.begin() + kLo, fftData.begin() + kLo + nb,
                   spec.begin() + (size_t) f * (size_t) nb);
    }

    // ---- harmonic / percussive split ---------------------------------------
    // Sustained notes are smooth along time, drums are smooth along frequency.
    // Smoothing each way and keeping the harmonic share strips most of the
    // drum energy out of the chroma, which matters a lot in beat-driven music.
    {
        const int tWin = 9, fWin = 9;
        std::vector<float> harm (spec.size(), 0.0f), perc (spec.size(), 0.0f);

        for (int k = 0; k < nb; ++k)                    // smooth along time
        {
            double acc = 0.0;
            const int w = juce::jmin (tWin, numFrames);
            for (int f = 0; f < numFrames; ++f)
            {
                const int lo = juce::jmax (0, f - w / 2), hi = juce::jmin (numFrames - 1, f + w / 2);
                if (f == 0)
                    for (int j = lo; j <= hi; ++j) acc += spec[(size_t) j * (size_t) nb + (size_t) k];
                else
                {
                    const int prevLo = juce::jmax (0, f - 1 - w / 2), prevHi = juce::jmin (numFrames - 1, f - 1 + w / 2);
                    if (hi != prevHi) acc += spec[(size_t) hi * (size_t) nb + (size_t) k];
                    if (lo != prevLo) acc -= spec[(size_t) prevLo * (size_t) nb + (size_t) k];
                }
                harm[(size_t) f * (size_t) nb + (size_t) k] = (float) (acc / (double) (hi - lo + 1));
            }
        }

        for (int f = 0; f < numFrames; ++f)             // smooth along frequency
        {
            const float* row = spec.data() + (size_t) f * (size_t) nb;
            float* out = perc.data() + (size_t) f * (size_t) nb;
            double acc = 0.0;
            for (int k = 0; k < nb; ++k)
            {
                const int lo = juce::jmax (0, k - fWin / 2), hi = juce::jmin (nb - 1, k + fWin / 2);
                if (k == 0)
                    for (int j = lo; j <= hi; ++j) acc += row[j];
                else
                {
                    const int prevLo = juce::jmax (0, k - 1 - fWin / 2), prevHi = juce::jmin (nb - 1, k - 1 + fWin / 2);
                    if (hi != prevHi) acc += row[hi];
                    if (lo != prevLo) acc -= row[prevLo];
                }
                out[k] = (float) (acc / (double) (hi - lo + 1));
            }
        }

        for (size_t i = 0; i < spec.size(); ++i)
        {
            const double h = (double) harm[i] * (double) harm[i];
            const double pp = (double) perc[i] * (double) perc[i];
            const double mask = (h + pp) > 1.0e-18 ? h / (h + pp) : 0.0;
            spec[i] = (float) ((double) spec[i] * mask);
        }
    }

    // ---- peak picking ------------------------------------------------------
    struct Peak { float pitch; float mag; int frame; };
    std::vector<Peak> peaks;
    peaks.reserve ((size_t) numFrames * 16);

    for (int f = 0; f < numFrames; ++f)
    {
        const float* row = spec.data() + (size_t) f * (size_t) nb;

        double frameEnergy = 0.0;
        for (int k = 0; k < nb; ++k) frameEnergy += row[k];
        if (frameEnergy < 1.0e-4) continue;

        const float peakFloor = (float) (frameEnergy / (double) nb) * 1.5f;

        for (int k = 1; k < nb - 1; ++k)
        {
            const float m = row[k];
            if (m < peakFloor) continue;
            if (m < row[k - 1] || m < row[k + 1]) continue;

            const float a = row[k - 1], b = m, c = row[k + 1];
            const float denom = a - 2.0f * b + c;
            const float delta = std::abs (denom) > 1.0e-9f
                                    ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / denom) : 0.0f;

            const double freq = ((double) (k + kLo) + (double) delta) * binHz;
            if (freq < fLo || freq > fHi) continue;

            peaks.push_back ({ (float) (69.0 + 12.0 * std::log2 (freq / 440.0)),
                               std::sqrt (m), f });
        }
    }

    if (peaks.empty())
        return;

    // ---- global tuning offset (tracks are not always at A=440) -------------
    double sumSin = 0.0, sumCos = 0.0;
    for (const auto& p : peaks)
    {
        const double frac  = (double) p.pitch - std::floor ((double) p.pitch);
        const double theta = 2.0 * juce::MathConstants<double>::pi * frac;
        sumSin += p.mag * std::sin (theta);
        sumCos += p.mag * std::cos (theta);
    }

    double tuning = std::atan2 (sumSin, sumCos) / (2.0 * juce::MathConstants<double>::pi);
    if (tuning > 0.5)  tuning -= 1.0;
    if (tuning < -0.5) tuning += 1.0;
    tuning = juce::jlimit (-0.5, 0.5, tuning);
    tuningCents = tuning * 100.0;

    // ---- fold into chroma --------------------------------------------------
    // A note also lights up its own 5th and 3rd through harmonics 3 and 5,
    // which is what makes naive chroma confuse a key with its dominant, so
    // each peak votes for the fundamentals it could plausibly belong to.
    struct HarmonicVote { int offset; double weight; };
    const HarmonicVote votes[] = { {  0, 1.00 },
                                   {  5, 0.45 },
                                   {  8, 0.22 },
                                   {  2, 0.10 } };

    // Normalise each frame before adding it in, otherwise the loudest section
    // of the track decides the key on its own.
    const bool frameNorm = true;

    std::array<double, 12> fFull {}, fBass {};
    int currentFrame = peaks.front().frame;

    auto flushFrame = [&]
    {
        double sf = 0.0, sb = 0.0;
        for (int i = 0; i < 12; ++i) { sf += fFull[(size_t) i]; sb += fBass[(size_t) i]; }

        if (sf > 1.0e-9)
            for (int i = 0; i < 12; ++i)
                full[(size_t) i] += frameNorm ? fFull[(size_t) i] / sf : fFull[(size_t) i];

        if (sb > 1.0e-9)
            for (int i = 0; i < 12; ++i)
                bass[(size_t) i] += frameNorm ? fBass[(size_t) i] / sb : fBass[(size_t) i];

        fFull.fill (0.0);
        fBass.fill (0.0);
    };

    const double bassSplit = 350.0;

    for (const auto& p : peaks)
    {
        if (p.frame != currentFrame) { flushFrame(); currentFrame = p.frame; }

        const double corrected = (double) p.pitch - tuning;
        const double freq      = 440.0 * std::pow (2.0, (corrected - 69.0) / 12.0);
        int pc = (int) std::llround (corrected) % 12;
        if (pc < 0) pc += 12;

        for (const auto& v : votes)
        {
            const int target = (pc + v.offset) % 12;
            fFull[(size_t) target] += p.mag * v.weight;
            if (freq < bassSplit)
                fBass[(size_t) target] += p.mag * v.weight;
        }
    }

    flushFrame();
}

//==============================================================================
void Analyzer::estimateKey (const std::array<double, 12>& fullIn,
                            const std::array<double, 12>& bassIn,
                            int& pitchClass, bool& isMinor, double& confidence,
                            std::array<double, 12>& chromaOut,
                            int& altPitchClass, bool& altIsMinor)
{
    pitchClass = 0; isMinor = false; confidence = 0.0;
    altPitchClass = 0; altIsMinor = false;

    auto full = fullIn, bass = bassIn;
    normalise (full);
    normalise (bass);

    double bassSum = 0.0;
    for (auto x : bassIn) bassSum += x;

    std::array<double, 12> chroma {};
    for (int i = 0; i < 12; ++i)
        chroma[(size_t) i] = bassSum > 0.0 ? 0.65 * full[(size_t) i] + 0.35 * bass[(size_t) i]
                                           : full[(size_t) i];

    double best = -2.0, second = -2.0;
    int    bestPc = 0, secondPc = 0;
    bool   bestMinor = false, secondMinor = false;

    for (int mode = 0; mode < 2; ++mode)
    {
        const double* profile = (mode == 0) ? kMajorLearned : kMinorLearned;

        for (int root = 0; root < 12; ++root)
        {
            double rotated[12];
            for (int i = 0; i < 12; ++i)
                rotated[i] = profile[(i - root + 12) % 12];

            const double r = pearson (chroma.data(), rotated, 12);

            if (r > best)
            {
                second      = best;
                secondPc    = bestPc;
                secondMinor = bestMinor;
                best        = r;
                bestPc      = root;
                bestMinor   = (mode == 1);
            }
            else if (r > second)
            {
                second      = r;
                secondPc    = root;
                secondMinor = (mode == 1);
            }
        }
    }

    chromaOut     = chroma;
    altPitchClass = secondPc;
    altIsMinor    = secondMinor;
    pitchClass    = bestPc;
    isMinor    = bestMinor;
    confidence = juce::jlimit (0.0, 1.0, (best - second) / 0.30);
}
