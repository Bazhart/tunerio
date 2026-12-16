#include "PluginProcessor.h"
#include "PluginEditor.h"

/*  Renders the plugin face to a PNG so the layout can be checked without a host.
      TunerioRender out.png [audioFileToAnalyse]
*/
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const juce::File out { argc > 1 ? juce::String (juce::CharPointer_UTF8 (argv[1]))
                                    : juce::String ("ui.png") };

    TunerioProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setBounds (0, 0, 600, 400);

    const bool liveMode = argc > 3 && juce::String (argv[3]) == "live";

    if (argc > 2 && liveMode)
    {
        // stream the file through the plugin so live mode has something to show
        const juce::File file { juce::String (juce::CharPointer_UTF8 (argv[2])) };

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
       #if JUCE_MAC
        formats.registerFormat (new juce::CoreAudioFormat(), false);
       #endif

        if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (file) })
        {
            const double sr = reader->sampleRate;
            const int blockSize = 512;

            proc.setPlayConfigDetails (2, 2, sr, blockSize);
            proc.prepareToPlay (sr, blockSize);
            proc.setMode (TunerioProcessor::Mode::Live);

            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            juce::int64 pos = 0;
            double fed = 0.0, sinceYield = 0.0;

            while (pos + blockSize < reader->lengthInSamples && fed < 40.0)
            {
                block.clear();
                reader->read (&block, 0, blockSize, pos, true, true);
                proc.processBlock (block, midi);
                pos += blockSize;
                fed += blockSize / sr;
                sinceYield += blockSize / sr;
                if (sinceYield > 0.1) { juce::Thread::sleep (18); sinceYield = 0.0; }
            }

            juce::MessageManager::getInstance()->runDispatchLoopUntil (600);
        }
    }
    else if (argc > 2)
    {
        proc.enqueue ({ juce::String (juce::CharPointer_UTF8 (argv[2])) });

        for (int i = 0; i < 400; ++i)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            if (! proc.getSnapshot().busy && proc.getSnapshot().latest.fileName.isNotEmpty())
                break;
        }
    }

    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), false, 2.0f);

    out.deleteFile();
    if (auto stream = out.createOutputStream())
    {
        juce::PNGImageFormat png;
        png.writeImageToStream (image, *stream);
    }

    std::cout << "wrote " << out.getFullPathName() << std::endl;
    return 0;
}
