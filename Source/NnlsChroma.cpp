#include "NnlsChroma.h"

namespace
{
    constexpr float kHarmonicRolloff = 0.9f;  // amplitude of each successive partial
    constexpr int   kMaxHarmonics    = 20;
    constexpr int   kSolverIters     = 30;    // 60 gives an identical answer
    constexpr int   kWhitenHalfWin   = 18;    // half an octave, in log-frequency bins
    constexpr int   kBassSplitMidi   = 65;

    inline double midiToHz (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }
}

NnlsChroma::NnlsChroma()
{
    buildDictionary();
}

//==============================================================================
void NnlsChroma::buildDictionary()
{
    dictionary.assign ((size_t) numBins * (size_t) numNotes, 0.0f);

    for (int n = 0; n < numNotes; ++n)
    {
        float* column = dictionary.data() + (size_t) n * (size_t) numBins;
        const double baseSemitone = (double) (noteLowMidi + n - specLowMidi);

        for (int h = 1; h <= kMaxHarmonics; ++h)
        {
            // the h-th partial sits 12*log2(h) semitones above the fundamental
            const double pos = (baseSemitone + 12.0 * std::log2 ((double) h))
                                 * (double) binsPerSemitone;

            if (pos < 0.0 || pos > (double) (numBins - 2))
                break;

            const auto  lower  = (int) std::floor (pos);
            const float frac   = (float) (pos - (double) lower);
            const float amp    = std::pow (kHarmonicRolloff, (float) (h - 1));

            column[(size_t) lower]     += amp * (1.0f - frac);
            column[(size_t) lower + 1] += amp * frac;
        }

        // a little smear, so slightly inharmonic or detuned partials still land
        std::vector<float> smoothed ((size_t) numBins, 0.0f);
        for (int b = 0; b < numBins; ++b)
        {
            const float left  = b > 0 ? column[(size_t) b - 1] : 0.0f;
            const float right = b + 1 < numBins ? column[(size_t) b + 1] : 0.0f;
            smoothed[(size_t) b] = 0.25f * left + 0.5f * column[(size_t) b] + 0.25f * right;
        }

        double norm = 0.0;
        for (int b = 0; b < numBins; ++b) norm += (double) smoothed[(size_t) b] * smoothed[(size_t) b];
        norm = std::sqrt (norm);

        if (norm > 1.0e-9)
            for (int b = 0; b < numBins; ++b)
                column[(size_t) b] = (float) (smoothed[(size_t) b] / norm);
    }

    // E^T E, used by every solve
    gram.assign ((size_t) numNotes * (size_t) numNotes, 0.0f);

    for (int i = 0; i < numNotes; ++i)
        for (int j = i; j < numNotes; ++j)
        {
            const float* a = dictionary.data() + (size_t) i * (size_t) numBins;
            const float* b = dictionary.data() + (size_t) j * (size_t) numBins;

            double sum = 0.0;
            for (int k = 0; k < numBins; ++k) sum += (double) a[k] * b[k];

            gram[(size_t) i * (size_t) numNotes + (size_t) j] = (float) sum;
            gram[(size_t) j * (size_t) numNotes + (size_t) i] = (float) sum;
        }
}

//==============================================================================
void NnlsChroma::solve (const std::vector<float>& y, std::vector<float>& x) const
{
    // E^T y
    std::vector<float> ety ((size_t) numNotes, 0.0f);

    for (int n = 0; n < numNotes; ++n)
    {
        const float* column = dictionary.data() + (size_t) n * (size_t) numBins;
        double sum = 0.0;
        for (int b = 0; b < numBins; ++b) sum += (double) column[b] * y[(size_t) b];
        ety[(size_t) n] = (float) juce::jmax (0.0, sum);
    }

    x.assign ((size_t) numNotes, 1.0f);
    std::vector<float> denom ((size_t) numNotes, 0.0f);

    // multiplicative updates: x <- x .* (E^T y) ./ (E^T E x). Non-negativity is
    // preserved by construction, which is the whole point.
    for (int iter = 0; iter < kSolverIters; ++iter)
    {
        for (int i = 0; i < numNotes; ++i)
        {
            const float* row = gram.data() + (size_t) i * (size_t) numNotes;
            double sum = 0.0;
            for (int j = 0; j < numNotes; ++j) sum += (double) row[j] * x[(size_t) j];
            denom[(size_t) i] = (float) sum;
        }

        for (int i = 0; i < numNotes; ++i)
            x[(size_t) i] *= ety[(size_t) i] / (denom[(size_t) i] + 1.0e-9f);
    }
}

//==============================================================================
void NnlsChroma::compute (const std::vector<float>& mono, double sampleRate,
                          std::array<double, 12>& full,
                          std::array<double, 12>& bass,
                          double& tuningCents)
{
    full.fill (0.0);
    bass.fill (0.0);
    tuningCents = 0.0;

    const int fftSize = 1 << fftOrder;
    const int hop     = fftSize / hopDivisor;

    if ((int) mono.size() < fftSize * 2)
        return;

    juce::dsp::FFT fft (fftOrder);
    juce::dsp::WindowingFunction<float> window ((size_t) fftSize,
                                                juce::dsp::WindowingFunction<float>::hann);

    const double binHz = sampleRate / (double) fftSize;
    const int    numFrames = (int) (((int) mono.size() - fftSize) / hop);

    if (numFrames < 2)
        return;

    // ---- linear spectrum -> log-frequency axis ------------------------------
    // Precomputed once: which FFT bins feed each log bin, and how strongly.
    // The axis is fixed at A=440 here; tuning is applied later as a shift,
    // which is exact because the axis is uniform in semitones.
    struct Contribution { int bin; float weight; };
    std::vector<std::vector<Contribution>> mapping ((size_t) numBins);

    for (int j = 0; j < numBins; ++j)
    {
        const double centre = midiToHz ((double) specLowMidi + (double) j / (double) binsPerSemitone);
        const double half   = juce::jmax (centre * 0.0193, binHz);   // 1/3 semitone, or one bin

        const int lo = juce::jmax (1, (int) std::floor ((centre - half) / binHz));
        const int hi = juce::jmin (fftSize / 2 - 1, (int) std::ceil ((centre + half) / binHz));

        double total = 0.0;
        for (int k = lo; k <= hi; ++k)
        {
            const double w = 1.0 - std::abs ((double) k * binHz - centre) / half;
            if (w > 0.0) { mapping[(size_t) j].push_back ({ k, (float) w }); total += w; }
        }

        if (total > 0.0)
            for (auto& c : mapping[(size_t) j]) c.weight = (float) (c.weight / total);
    }

    // ---- pass over the audio ------------------------------------------------
    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
    std::vector<float> logSpec ((size_t) numFrames * (size_t) numBins, 0.0f);
    std::vector<double> globalSpec ((size_t) numBins, 0.0);

    for (int f = 0; f < numFrames; ++f)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        std::copy (mono.begin() + (size_t) f * (size_t) hop,
                   mono.begin() + (size_t) f * (size_t) hop + (size_t) fftSize,
                   fftData.begin());

        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        float* row = logSpec.data() + (size_t) f * (size_t) numBins;

        for (int j = 0; j < numBins; ++j)
        {
            float sum = 0.0f;
            for (const auto& c : mapping[(size_t) j])
                sum += fftData[(size_t) c.bin] * c.weight;

            row[j] = sum;
            globalSpec[(size_t) j] += (double) sum;
        }
    }

    // ---- tuning, as a fractional shift of the log-frequency axis ------------
    {
        double sumSin = 0.0, sumCos = 0.0;

        for (int j = 0; j < numBins; ++j)
        {
            const double theta = 2.0 * juce::MathConstants<double>::pi
                                   * (double) (j % binsPerSemitone) / (double) binsPerSemitone;
            sumSin += globalSpec[(size_t) j] * std::sin (theta);
            sumCos += globalSpec[(size_t) j] * std::cos (theta);
        }

        double offset = std::atan2 (sumSin, sumCos) / (2.0 * juce::MathConstants<double>::pi);
        if (offset > 0.5) offset -= 1.0;
        if (offset < -0.5) offset += 1.0;

        tuningCents = offset * 100.0;                       // semitone fraction -> cents
    }

    const double shiftBins = tuningCents / 100.0 * (double) binsPerSemitone;

    // ---- per frame: shift, whiten, transcribe, fold -------------------------
    std::vector<float> y ((size_t) numBins, 0.0f);
    std::vector<float> x;
    std::vector<double> prefix ((size_t) numBins + 1, 0.0), prefixSq ((size_t) numBins + 1, 0.0);

    for (int f = 0; f < numFrames; ++f)
    {
        const float* row = logSpec.data() + (size_t) f * (size_t) numBins;

        // shift the axis so the track's own tuning lines up with the dictionary
        for (int j = 0; j < numBins; ++j)
        {
            const double src = (double) j + shiftBins;
            const int    i0  = (int) std::floor (src);
            const double fr  = src - (double) i0;

            const float a = (i0 >= 0 && i0 < numBins) ? row[i0] : 0.0f;
            const float b = (i0 + 1 >= 0 && i0 + 1 < numBins) ? row[i0 + 1] : 0.0f;

            y[(size_t) j] = (float) ((1.0 - fr) * a + fr * b);
        }

        // standardise across half an octave: flattens the spectral envelope so a
        // dull bass-heavy mix and a bright one look the same to the solver
        prefix[0] = prefixSq[0] = 0.0;
        for (int j = 0; j < numBins; ++j)
        {
            prefix[(size_t) j + 1]   = prefix[(size_t) j] + (double) y[(size_t) j];
            prefixSq[(size_t) j + 1] = prefixSq[(size_t) j] + (double) y[(size_t) j] * y[(size_t) j];
        }

        double frameEnergy = prefix[(size_t) numBins];

        for (int j = 0; j < numBins; ++j)
        {
            const int lo = juce::jmax (0, j - kWhitenHalfWin);
            const int hi = juce::jmin (numBins - 1, j + kWhitenHalfWin);
            const double n = (double) (hi - lo + 1);

            const double mean = (prefix[(size_t) hi + 1] - prefix[(size_t) lo]) / n;
            const double var  = (prefixSq[(size_t) hi + 1] - prefixSq[(size_t) lo]) / n - mean * mean;
            const double sd   = std::sqrt (juce::jmax (0.0, var));

            y[(size_t) j] = (float) juce::jmax (0.0, ((double) y[(size_t) j] - mean) / (sd + 1.0e-6));
        }

        if (frameEnergy < 1.0e-6)
            continue;

        solve (y, x);

        // fold note activations into pitch classes, one frame at a time
        std::array<double, 12> frameFull {}, frameBass {};

        for (int n = 0; n < numNotes; ++n)
        {
            const int midi = noteLowMidi + n;
            const int pc = ((midi % 12) + 12) % 12;

            frameFull[(size_t) pc] += (double) x[(size_t) n];
            if (midi < kBassSplitMidi)
                frameBass[(size_t) pc] += (double) x[(size_t) n];
        }

        double sf = 0.0, sb = 0.0;
        for (int i = 0; i < 12; ++i) { sf += frameFull[(size_t) i]; sb += frameBass[(size_t) i]; }

        if (sf > 1.0e-9)
            for (int i = 0; i < 12; ++i) full[(size_t) i] += frameFull[(size_t) i] / sf;

        if (sb > 1.0e-9)
            for (int i = 0; i < 12; ++i) bass[(size_t) i] += frameBass[(size_t) i] / sb;
    }
}
