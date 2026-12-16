#include "PluginProcessor.h"
#include <iostream>

/*  Streams a file through the plugin the way a DAW would, so live mode can be
    checked outside a host:
        TunerioLiveTest track.wav
*/
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc < 2) { std::cout << "usage: TunerioLiveTest [--tsv] [--secs N] <audio files...>" << std::endl; return 1; }

    bool tsv = false;
    double listenSeconds = 90.0;
    juce::StringArray paths;

    for (int i = 1; i < argc; ++i)
    {
        const juce::String a { juce::CharPointer_UTF8 (argv[i]) };
        if (a == "--tsv") tsv = true;
        else if (a == "--secs" && i + 1 < argc) listenSeconds = juce::String (argv[++i]).getDoubleValue();
        else paths.add (a);
    }

    for (const auto& path : paths)
    {
    const juce::File file { path };

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
   #if JUCE_MAC
    formats.registerFormat (new juce::CoreAudioFormat(), false);
   #endif

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) { std::cout << file.getFullPathName() << "\tREADFAIL" << std::endl; continue; }

    const double sr = reader->sampleRate;
    const int blockSize = 512;

    TunerioProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, blockSize);
    proc.prepareToPlay (sr, blockSize);
    proc.setMode (TunerioProcessor::Mode::Live);

    juce::AudioBuffer<float> block (2, blockSize);
    juce::MidiBuffer midi;

    if (! tsv) std::cout << file.getFileName() << "  (streaming as a DAW would)" << std::endl;

    juce::int64 pos = 0;
    double fedSeconds = 0.0, nextReport = 8.0, sinceYield = 0.0;
    proc.resetLive();

    while (pos + blockSize < reader->lengthInSamples && fedSeconds < listenSeconds)
    {
        block.clear();
        reader->read (&block, 0, blockSize, pos, true, true);
        proc.processBlock (block, midi);

        pos += blockSize;
        fedSeconds += blockSize / sr;
        sinceYield += blockSize / sr;

        // let the listener thread keep up without running in true real time
        if (sinceYield > 0.1) { juce::Thread::sleep (20); sinceYield = 0.0; }

        if (! tsv && fedSeconds >= nextReport)
        {
            nextReport += 8.0;
            juce::Thread::sleep (250);

            const auto s = proc.getLiveState();
            std::cout << "   after " << (int) fedSeconds << "s fed: ";

            if (! s.hasResult) std::cout << "(no reading yet, signal=" << (s.signalPresent ? "yes" : "no") << ")";
            else std::cout << s.result.key << " / " << s.result.camelot
                           << "   " << s.result.bpmRounded << " BPM"
                           << "   [alt " << s.result.altKeyShort << "]"
                           << "   heard " << juce::String (s.secondsHeard, 1) << "s";

            std::cout << std::endl;
        }
    }

    juce::Thread::sleep (400);
    const auto s = proc.getLiveState();

    if (tsv)
        std::cout << file.getFullPathName() << "\t"
                  << (s.hasResult ? s.result.keyShort : juce::String ("?")) << "\t"
                  << (s.hasResult ? s.result.camelot : juce::String ("?")) << "\t"
                  << juce::String (s.hasResult ? s.result.bpm : 0.0, 2) << "\t"
                  << (s.hasResult ? s.result.keyConfidence : 0) << "\t"
                  << (s.hasResult ? s.result.bpmConfidence : 0) << "\t"
                  << (s.hasResult ? "ok" : "no result") << std::endl;
    }

    return 0;
}
