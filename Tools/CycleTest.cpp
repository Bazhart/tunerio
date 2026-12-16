#include "PluginProcessor.h"
#include <iostream>

/*  Exercises the live transport: listen -> stop -> reset -> listen again.
        TunerioCycleTest track.wav
*/
namespace
{
    struct Feeder
    {
        juce::AudioFormatManager formats;
        std::unique_ptr<juce::AudioFormatReader> reader;
        juce::AudioBuffer<float> block { 2, 512 };
        juce::MidiBuffer midi;
        juce::int64 pos = 0;

        bool open (const juce::File& f)
        {
            formats.registerBasicFormats();
           #if JUCE_MAC
            formats.registerFormat (new juce::CoreAudioFormat(), false);
           #endif
            reader.reset (formats.createReaderFor (f));
            return reader != nullptr;
        }

        void feed (TunerioProcessor& proc, double seconds)
        {
            const double sr = reader->sampleRate;
            double fed = 0.0, sinceYield = 0.0;

            while (fed < seconds && pos + 512 < reader->lengthInSamples)
            {
                block.clear();
                reader->read (&block, 0, 512, pos, true, true);
                proc.processBlock (block, midi);
                pos += 512;
                fed += 512 / sr;
                sinceYield += 512 / sr;
                if (sinceYield > 0.1) { juce::Thread::sleep (18); sinceYield = 0.0; }
            }

            juce::Thread::sleep (400);
        }
    };

    int failures = 0;

    void check (const juce::String& what, bool ok)
    {
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc < 2) { std::cout << "usage: TunerioCycleTest <audio file>" << std::endl; return 1; }

    Feeder feeder;
    if (! feeder.open (juce::File { juce::String (juce::CharPointer_UTF8 (argv[1])) }))
    { std::cout << "could not read file" << std::endl; return 1; }

    TunerioProcessor proc;
    proc.setPlayConfigDetails (2, 2, feeder.reader->sampleRate, 512);
    proc.prepareToPlay (feeder.reader->sampleRate, 512);

    // --- switching to live mode starts listening -------------------------
    proc.setMode (TunerioProcessor::Mode::Live);
    check ("live mode starts listening", proc.isListening());

    feeder.feed (proc, 14.0);
    auto s = proc.getLiveState();
    check ("a reading appears after ~14s", s.hasResult && s.result.key.isNotEmpty());
    const auto firstKey = s.result.key;
    const auto heardAtStop = s.secondsHeard;
    std::cout << "        reading: " << firstKey << " / " << s.result.bpmRounded << " BPM"
              << "  heard " << juce::String (s.secondsHeard, 1) << "s" << std::endl;

    // --- stop freezes it --------------------------------------------------
    proc.setListening (false);
    check ("stop clears the listening flag", ! proc.isListening());

    feeder.feed (proc, 8.0);
    s = proc.getLiveState();
    check ("audio while stopped is ignored",
           std::abs (s.secondsHeard - heardAtStop) < 0.5);
    check ("the reading is held while stopped", s.result.key == firstKey);

    // --- reset clears and starts over ------------------------------------
    proc.resetLive();
    proc.setListening (true);
    s = proc.getLiveState();
    check ("reset clears the reading", ! s.hasResult);
    check ("reset zeroes the time heard", s.secondsHeard < 0.5);
    check ("reset resumes listening", proc.isListening());

    feeder.feed (proc, 14.0);
    s = proc.getLiveState();
    check ("it reads again after reset", s.hasResult);
    std::cout << "        reading: " << s.result.key << " / " << s.result.bpmRounded << " BPM"
              << "  heard " << juce::String (s.secondsHeard, 1) << "s" << std::endl;

    // --- leaving live mode stops it --------------------------------------
    proc.setMode (TunerioProcessor::Mode::File);
    check ("switching to file mode stops listening", ! proc.isListening());

    std::cout << std::endl << (failures == 0 ? "ALL CHECKS PASSED" : "FAILURES: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
