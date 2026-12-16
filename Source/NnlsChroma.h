#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

/** Chroma by approximate note transcription, after Mauch & Dixon (2010).

    A plain chromagram just folds spectral energy into twelve buckets, so every
    note smears its own harmonics across the wrong pitch classes - a low C
    lights up G and E as well - and the bass, where the tonic usually lives,
    is below the resolution of any affordable FFT.

    This instead solves, for every frame,

        minimise || E x - y ||^2   subject to  x >= 0

    where y is a whitened log-frequency spectrum and each column of E is the
    expected spectrum of one note: its fundamental plus a geometric series of
    harmonics. The activations x are then an estimate of which notes are
    actually sounding, and folding those into pitch classes gives a much
    cleaner chroma. A note whose fundamental is unresolvable is still pinned
    down by its harmonics, which are not.
*/
class NnlsChroma
{
public:
    NnlsChroma();

    /** mono must already be at the analysis sample rate. */
    void compute (const std::vector<float>& mono, double sampleRate,
                  std::array<double, 12>& full,
                  std::array<double, 12>& bass,
                  double& tuningCents);

    static constexpr int fftOrder     = 14;      // 16384 -> 1.35 Hz at 22.05 kHz
    static constexpr int hopDivisor   = 2;       // hop = fftSize / 2

    static constexpr int binsPerSemitone = 3;
    static constexpr int specLowMidi     = 24;   // C1, 32.7 Hz
    static constexpr int specHighMidi    = 120;  // covers harmonics of the top note
    static constexpr int noteLowMidi     = 24;
    static constexpr int noteHighMidi    = 96;   // C7

    static constexpr int numBins  = (specHighMidi - specLowMidi) * binsPerSemitone + 1;
    static constexpr int numNotes = noteHighMidi - noteLowMidi + 1;

private:
    void buildDictionary();
    void solve (const std::vector<float>& y, std::vector<float>& x) const;

    std::vector<float> dictionary;   // numBins x numNotes, column major
    std::vector<float> gram;         // numNotes x numNotes, E^T E

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NnlsChroma)
};
