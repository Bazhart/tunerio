#include "Analyzer.h"
#include <iostream>
#include <cstdlib>

/*  Console harness for checking the detector outside a DAW.

      TunerioTest track.wav [more...]        human readable
      TunerioTest --tsv track.wav [more...]  path <tab> keyShort <tab> camelot <tab> bpm ...
*/
int main (int argc, char* argv[])
{
    Analyzer analyzer;

    bool tsv = false;
    juce::StringArray paths;

    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg { juce::CharPointer_UTF8 (argv[i]) };
        if (arg == "--tsv") tsv = true;
        else                paths.add (arg);
    }

    for (const auto& p : paths)
    {
        const juce::File f { p };
        const auto t = analyzer.analyse (f);

        if (std::getenv ("TN_CHROMA") != nullptr)
        {
            std::cout << f.getFullPathName();
            for (int i = 0; i < 12; ++i) std::cout << "\t" << juce::String (t.chroma[(size_t) i], 6);
            std::cout << std::endl;
            continue;
        }

        if (tsv)
        {
            std::cout << f.getFullPathName() << "\t"
                      << (t.ok ? t.keyShort : juce::String ("?")) << "\t"
                      << (t.ok ? t.camelot  : juce::String ("?")) << "\t"
                      << juce::String (t.bpm, 2) << "\t"
                      << t.keyConfidence << "\t" << t.bpmConfidence << "\t"
                      << (t.ok ? juce::String ("ok") : t.error) << std::endl;
        }
        else
        {
            std::cout << f.getFileName() << "  ->  ";

            if (! t.ok)
                std::cout << "FAILED: " << t.error << std::endl;
            else
                std::cout << t.key << " (" << t.camelot << ", conf " << t.keyConfidence << "%)"
                          << "   " << t.bpmRounded << " BPM"
                          << " [" << juce::String (t.bpm, 2) << ", conf " << t.bpmConfidence << "%]"
                          << "   tuning " << juce::String (t.tuningCents, 1) << "c"
                      << "   " << juce::String (t.lengthSeconds, 1) << "s" << std::endl;
        }
    }

    return 0;
}
