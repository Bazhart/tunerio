#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

/** One analysed track. */
struct TrackResult
{
    bool        ok            = false;
    juce::String fileName;
    juce::String error;

    juce::String key;            // e.g. "F# Minor"
    juce::String keyShort;       // e.g. "F#m"
    juce::String camelot;        // e.g. "11A"
    int          keyConfidence   = 0;   // 0..100
    juce::String altKey;         // runner-up, usually the relative major/minor
    juce::String altKeyShort;
    juce::String altCamelot;

    double       bpm             = 0.0; // refined value, e.g. 141.8
    int          bpmRounded      = 0;
    int          bpmConfidence   = 0;   // 0..100

    double       tuningCents     = 0.0;   // deviation from A=440
    double       lengthSeconds   = 0.0;
    double       sampleRate      = 0.0;
    int          channels        = 0;

    std::array<double, 12> chroma {};    // pitch-class weights the key came from

    juce::String summary() const;       // "F# Minor / 11A / 142 BPM"
};

/** Decodes an audio file and estimates musical key + tempo.
    Pure DSP, no dependencies beyond JUCE. Safe to call from a background thread.
*/
class Analyzer
{
public:
    Analyzer();

    /** progress: 0..1, called from the calling thread. shouldAbort may be null. */
    TrackResult analyse (const juce::File& file,
                         std::function<void (float)> progress = {},
                         const std::atomic<bool>* shouldAbort = nullptr);

    static bool isSupported (const juce::File& file);
    static juce::String supportedExtensions();

    //== pieces of the pipeline, shared with live listening =================
    /** Everything downstream of decoding runs at this rate. */
    static constexpr double analysisRate() { return 22050.0; }

    /** Which chroma front-end to use.

        false: peak-picked FFT chroma with harmonic voting (Analyzer.cpp).
        true:  NNLS note transcription (NnlsChroma.cpp).

        Measured over 330 labelled tracks the two are indistinguishable - 196
        correct either way in file mode, and 58.3% both in live mode. The FFT
        one is the default because it is simpler and slightly cheaper. See the
        README for the full comparison before changing this.
    */
    static constexpr bool useNnlsFrontEnd = false;

    /** Chroma of a mono buffer already at analysisRate(). */
    static void   chromaOf (const std::vector<float>& mono,
                            std::array<double, 12>& full, std::array<double, 12>& bass,
                            double& tuningCents);

    /** Tempo of a mono buffer already at analysisRate(). */
    static double tempoOf (const std::vector<float>& mono, double& confidence);

    /** Onset autocorrelation of a buffer. Accumulating these across successive
        windows and reading the tempo off the sum is far steadier than averaging
        the tempos themselves, which hop between metrical levels. */
    static void   tempoAcfOf (const std::vector<float>& mono,
                              std::vector<double>& acf, double& framesPerSecond);

    /** Pick the tempo out of an autocorrelation produced by tempoAcfOf. */
    static double tempoFromAcf (const std::vector<double>& acf, double framesPerSecond,
                                double& confidence);

    /** Turn accumulated chroma into the key, camelot and runner-up fields. */
    static void   fillKeyFields (TrackResult& result,
                                 const std::array<double, 12>& full,
                                 const std::array<double, 12>& bass);

private:
    juce::AudioFormatManager formatManager;

    // analysis pipeline pieces
    static void   buildOnsetEnvelope (const std::vector<float>& mono, double sr,
                                      std::vector<float>& env, double& framesPerSecond);
    static void   autocorrelate (const std::vector<float>& env, double fps, std::vector<double>& acf);
    static void   buildChroma (const std::vector<float>& mono, double sr,
                               std::array<double, 12>& full, std::array<double, 12>& bass,
                               double& tuningCents);
    static void   estimateKey (const std::array<double, 12>& full,
                               const std::array<double, 12>& bass,
                               int& pitchClass, bool& isMinor, double& confidence,
                               std::array<double, 12>& chromaOut,
                               int& altPitchClass, bool& altIsMinor);
};
