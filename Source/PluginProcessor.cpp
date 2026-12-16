#include "PluginProcessor.h"
#include "PluginEditor.h"

TunerioProcessor::TunerioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Thread ("Tunerio Analysis")
{
    startThread (juce::Thread::Priority::low);
}

TunerioProcessor::~TunerioProcessor()
{
    abortFlag = true;
    signalThreadShouldExit();
    work.signal();
    stopThread (4000);
}

//==============================================================================
void TunerioProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    live.prepare (sampleRate, blockSize);
}

void TunerioProcessor::setMode (Mode newMode)
{
    mode.store ((int) newMode);
    live.setActive (newMode == Mode::Live);
}

bool TunerioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out
        || layouts.getMainInputChannelSet() == juce::AudioChannelSet::disabled();
}

void TunerioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // straight passthrough - just tidy up any output channels with no input
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // in Live mode, hand a copy of what is going past to the listener
    if (mode.load() == (int) Mode::Live)
        live.pushAudio (buffer);
}

juce::AudioProcessorEditor* TunerioProcessor::createEditor()
{
    return new TunerioEditor (*this);
}

//==============================================================================
void TunerioProcessor::enqueue (const juce::StringArray& paths)
{
    {
        const juce::ScopedLock sl (stateLock);

        for (const auto& p : paths)
        {
            juce::File f (p);
            if (f.existsAsFile() && Analyzer::isSupported (f))
                queue.add (p);
        }

        state.queued = queue.size();
    }

    work.signal();
}

void TunerioProcessor::clearResults()
{
    const juce::ScopedLock sl (stateLock);
    state.history.clear();
    state.latest = {};
    queue.clear();
    state.queued = 0;
}

TunerioProcessor::Snapshot TunerioProcessor::getSnapshot() const
{
    const juce::ScopedLock sl (stateLock);
    return state;
}

//==============================================================================
void TunerioProcessor::run()
{
    while (! threadShouldExit())
    {
        juce::String next;

        {
            const juce::ScopedLock sl (stateLock);

            if (! queue.isEmpty())
            {
                next = queue[0];
                queue.remove (0);
                state.queued      = queue.size();
                state.busy        = true;
                state.progress    = 0.0f;
                state.currentFile = juce::File (next).getFileName();
            }
            else
            {
                state.busy = false;
            }
        }

        if (next.isEmpty())
        {
            work.wait (200);
            continue;
        }

        auto onProgress = [this] (float p)
        {
            const juce::ScopedLock sl (stateLock);
            state.progress = p;
        };

        const auto result = analyzer.analyse (juce::File (next), onProgress, &abortFlag);

        {
            const juce::ScopedLock sl (stateLock);
            state.latest = result;
            state.history.insert (0, result);
            while (state.history.size() > kMaxHistory)
                state.history.removeLast();
            state.progress = 1.0f;
            state.busy     = ! queue.isEmpty();
        }
    }
}

//==============================================================================
void TunerioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto snap = getSnapshot();

    juce::ValueTree tree ("TUNERIO");
    tree.setProperty ("file",    snap.latest.fileName, nullptr);
    tree.setProperty ("key",     snap.latest.key, nullptr);
    tree.setProperty ("keyShort",snap.latest.keyShort, nullptr);
    tree.setProperty ("camelot", snap.latest.camelot, nullptr);
    tree.setProperty ("altKey",     snap.latest.altKey, nullptr);
    tree.setProperty ("altShort",   snap.latest.altKeyShort, nullptr);
    tree.setProperty ("altCamelot", snap.latest.altCamelot, nullptr);
    tree.setProperty ("tuning",     snap.latest.tuningCents, nullptr);
    tree.setProperty ("bpm",     snap.latest.bpm, nullptr);
    tree.setProperty ("length",  snap.latest.lengthSeconds, nullptr);
    tree.setProperty ("keyConf", snap.latest.keyConfidence, nullptr);
    tree.setProperty ("bpmConf", snap.latest.bpmConfidence, nullptr);
    tree.setProperty ("ok",      snap.latest.ok, nullptr);
    tree.setProperty ("mode",    mode.load(), nullptr);

    juce::MemoryOutputStream stream (destData, false);
    tree.writeToStream (stream);
}

void TunerioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false);
    const auto tree = juce::ValueTree::readFromStream (stream);

    if (! tree.hasType ("TUNERIO"))
        return;

    TrackResult r;
    r.ok            = tree.getProperty ("ok", false);
    r.fileName      = tree.getProperty ("file", "").toString();
    r.key           = tree.getProperty ("key", "").toString();
    r.keyShort      = tree.getProperty ("keyShort", "").toString();
    r.camelot       = tree.getProperty ("camelot", "").toString();
    r.altKey        = tree.getProperty ("altKey", "").toString();
    r.altKeyShort   = tree.getProperty ("altShort", "").toString();
    r.altCamelot    = tree.getProperty ("altCamelot", "").toString();
    r.tuningCents   = tree.getProperty ("tuning", 0.0);
    r.bpm           = tree.getProperty ("bpm", 0.0);
    r.bpmRounded    = (int) std::llround (r.bpm);
    r.lengthSeconds = tree.getProperty ("length", 0.0);
    r.keyConfidence = tree.getProperty ("keyConf", 0);
    r.bpmConfidence = tree.getProperty ("bpmConf", 0);

    setMode ((Mode) (int) tree.getProperty ("mode", (int) Mode::File));

    const juce::ScopedLock sl (stateLock);
    state.latest = r;
    if (r.ok)
    {
        state.history.clear();
        state.history.add (r);
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TunerioProcessor();
}
