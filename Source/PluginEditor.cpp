#include "PluginEditor.h"

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "dev"
#endif

namespace
{
    juce::String formatClock (double seconds)
    {
        const int total = juce::jmax (0, (int) seconds);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }

    juce::String formatTime (double seconds)
    {
        if (seconds <= 0.0) return "--:--";
        const int total = (int) std::round (seconds);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }
}

//==============================================================================
TunerioEditor::TunerioEditor (TunerioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setResizable (false, false);
    setSize (600, 400);

    addAndMakeVisible (art);
    addAndMakeVisible (dropZone);

    dropZone.onFiles = [this] (const juce::StringArray& files)
    {
        applyMode (TunerioProcessor::Mode::File);
        proc.enqueue (files);
    };
    dropZone.onClick = [this]
    {
        if (proc.getMode() == TunerioProcessor::Mode::Live)
            proc.setListening (! proc.isListening());
        else
            browseForFiles();
    };

    for (auto* b : { &fileModeButton, &liveModeButton })
    {
        addAndMakeVisible (b);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1001);
    }

    fileModeButton.onClick = [this] { applyMode (TunerioProcessor::Mode::File); };
    liveModeButton.onClick = [this] { applyMode (TunerioProcessor::Mode::Live); };

    for (auto* b : { &browseButton, &listenButton, &copyButton, &clearButton })
        addAndMakeVisible (b);

    listenButton.setVisible (false);
    listenButton.onClick = [this]
    {
        proc.setListening (! proc.isListening());
        repaint();
    };

    browseButton.onClick = [this] { browseForFiles(); };
    copyButton.onClick   = [this] { copyToClipboard(); };
    clearButton.onClick  = [this]
    {
        if (proc.getMode() == TunerioProcessor::Mode::Live)
        {
            proc.resetLive();
            proc.setListening (true);   // clear and start over in one click
        }
        else
        {
            proc.clearResults();
        }
        repaint();
    };

    snap = proc.getSnapshot();
    liveState = proc.getLiveState();
    lastShownFile = snap.latest.fileName;

    fileModeButton.setToggleState (proc.getMode() == TunerioProcessor::Mode::File,
                                   juce::dontSendNotification);
    liveModeButton.setToggleState (proc.getMode() == TunerioProcessor::Mode::Live,
                                   juce::dontSendNotification);
    startTimerHz (20);
}

TunerioEditor::~TunerioEditor()
{
    setLookAndFeel (nullptr);
}

//==============================================================================
void TunerioEditor::resized()
{
    auto r = getLocalBounds();                  // 600 x 400

    leftArea  = r.removeFromLeft (150);
    rightArea = r.removeFromRight (150);        // leaves the centre column, x 150..450

    headerArea = r.removeFromTop (50);
    auto footer = r.removeFromBottom (50);
    art.setBounds (r);                          // exactly 300 x 300
    dropZone.setBounds (footer);

    // the left column: wordmark, mode switch, then the fields
    auto column = leftArea.reduced (16, 0);
    int y = leftArea.getY() + 16 + 26 + 12 + 10;    // wordmark + caption + gap
    rule1Y = y;
    y += 14;

    const int half = (column.getWidth() - 4) / 2;
    fileModeButton.setBounds (column.getX(), y, half, 22);
    liveModeButton.setBounds (column.getRight() - half, y, half, 22);

    y += 22 + 14;
    rule2Y = y;
    fieldsTop = y + 14;

    // buttons live at the foot of the left column
    auto buttons = leftArea.reduced (16, 0).withTrimmedBottom (16);
    buttons = buttons.removeFromBottom (3 * 24 + 2 * 6);

    const auto topSlot = buttons.removeFromTop (24);
    browseButton.setBounds (topSlot);
    listenButton.setBounds (topSlot);
    buttons.removeFromTop (6);
    copyButton.setBounds (buttons.removeFromTop (24));
    buttons.removeFromTop (6);
    clearButton.setBounds (buttons.removeFromTop (24));
}

//==============================================================================
void TunerioEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::paper);

    paintHeader (g, headerArea);
    paintLeftPanel (g, leftArea);
    paintRightPanel (g, rightArea);

    // structural hairlines
    Theme::hairline (g, 150.0f, 0.0f, 150.0f, 400.0f);
    Theme::hairline (g, 450.0f, 0.0f, 450.0f, 400.0f);
    Theme::hairline (g, 150.0f, 50.0f, 450.0f, 50.0f);
    Theme::hairline (g, 150.0f, 350.0f, 450.0f, 350.0f);

    g.setColour (Theme::rule);
    g.drawRect (getLocalBounds(), 1);
}

void TunerioEditor::paintHeader (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto& t = currentResult();

    auto keyCell = area.removeFromLeft (area.getWidth() / 2);
    Theme::hairline (g, (float) area.getX(), (float) area.getY() + 10.0f,
                        (float) area.getX(), (float) area.getBottom() - 10.0f);

    paintReadout (g, keyCell, "KEY", t.ok ? t.key : juce::String ("--"));
    paintReadout (g, area,    "BPM", t.ok ? juce::String (t.bpmRounded) : juce::String ("--"));
}

void TunerioEditor::paintReadout (juce::Graphics& g, juce::Rectangle<int> cell,
                                  const juce::String& label, const juce::String& value)
{
    auto r = cell.reduced (14, 8).toFloat();

    g.setColour (Theme::inkFaint);
    g.setFont (Theme::serif (8.0f));
    Theme::drawTracked (g, label, r.removeFromTop (11.0f), 1.8f);

    g.setColour (Theme::ink);

    float height = 23.0f;
    auto font = Theme::serif (height, true);
    while (juce::GlyphArrangement::getStringWidth (font, value) > r.getWidth() && height > 11.0f)
    {
        height -= 1.0f;
        font = Theme::serif (height, true);
    }

    g.setFont (font);
    g.drawText (value, r, juce::Justification::centredLeft);
}

//==============================================================================
void TunerioEditor::paintLeftPanel (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto& t = currentResult();
    const bool  isLive = proc.getMode() == TunerioProcessor::Mode::Live;

    auto r = area.reduced (16).toFloat();

    // wordmark
    g.setColour (Theme::ink);
    g.setFont (Theme::serif (21.0f, true));
    g.drawText ("Tunerio", r.removeFromTop (26.0f), juce::Justification::topLeft);

    g.setColour (Theme::inkFaint);
    g.setFont (Theme::serif (7.5f));
    Theme::drawTracked (g, "KEY & TEMPO", r.removeFromTop (12.0f), 1.9f);

    Theme::hairline (g, r.getX(), (float) rule1Y, r.getRight(), (float) rule1Y);
    Theme::hairline (g, r.getX(), (float) rule2Y, r.getRight(), (float) rule2Y);

    r.setY ((float) fieldsTop);

    auto field = [&] (const juce::String& label, const juce::String& value, int valueLines = 1)
    {
        g.setColour (Theme::inkFaint);
        g.setFont (Theme::serif (7.5f));
        Theme::drawTracked (g, label, r.removeFromTop (11.0f), 1.7f);

        g.setColour (Theme::ink);
        g.setFont (Theme::serif (11.0f));
        auto box = r.removeFromTop (valueLines * 13.0f);
        g.drawFittedText (value, box.toNearestInt(), juce::Justification::topLeft, valueLines);
        r.removeFromTop (12.0f);
    };

    if (isLive)
    {
        field ("SOURCE", ! liveState.active     ? "Stopped"
                       : liveState.signalPresent ? "Listening to this track"
                                                 : "Waiting for audio", 2);
        field ("HEARD",  formatClock (liveState.secondsHeard));
    }
    else
    {
        field ("TRACK",  t.fileName.isNotEmpty() ? t.fileName : juce::String ("no file yet"), 3);
        field ("LENGTH", t.ok ? formatTime (t.lengthSeconds) : juce::String ("--:--"));
    }

    field ("TUNING", t.ok ? (juce::String (t.tuningCents >= 0.0 ? "+" : "")
                                + juce::String ((int) std::round (t.tuningCents)) + " cents")
                          : juce::String ("--"));

    // which build is actually loaded - so a stale plugin is obvious at a glance
    {
        auto line = juce::Rectangle<float> (r.getX(), (float) browseButton.getY() - 18.0f,
                                            r.getWidth(), 12.0f);
        g.setColour (Theme::inkFaint);
        g.setFont (Theme::serif (7.0f));
        Theme::drawTracked (g, (juce::String ("v") + JucePlugin_VersionString
                                  + "  " + Theme::dot() + "  "
                                  + juce::String (__DATE__).replace ("  ", " ")).toUpperCase(),
                            line, 1.4f);
    }
}

void TunerioEditor::paintRightPanel (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto& t = currentResult();
    auto r = area.reduced (16).toFloat();

    g.setColour (Theme::inkFaint);
    g.setFont (Theme::serif (7.5f));
    Theme::drawTracked (g, "CAMELOT", r.removeFromTop (11.0f), 1.7f);

    g.setColour (Theme::ink);
    g.setFont (Theme::serif (30.0f, true));
    g.drawText (t.ok ? t.camelot : juce::String ("--"),
                r.removeFromTop (34.0f), juce::Justification::topLeft);

    r.removeFromTop (6.0f);

    // the runner-up, which is nearly always the relative major/minor - worth
    // showing because that is exactly the call that is easy to get wrong
    g.setColour (Theme::inkFaint);
    g.setFont (Theme::serif (7.5f));
    Theme::drawTracked (g, "OR", r.removeFromTop (11.0f), 1.7f);

    g.setColour (Theme::inkSoft);
    g.setFont (Theme::serif (11.0f));
    g.drawText (t.ok ? t.altKeyShort + "  " + Theme::dot() + "  " + t.altCamelot
                     : juce::String ("--"),
                r.removeFromTop (14.0f), juce::Justification::centredLeft);

    r.removeFromTop (12.0f);
    Theme::hairline (g, r.getX(), r.getY(), r.getRight(), r.getY());
    r.removeFromTop (12.0f);

    // confidence meters
    auto meter = [&] (const juce::String& label, int percent)
    {
        g.setColour (Theme::inkFaint);
        g.setFont (Theme::serif (7.5f));
        Theme::drawTracked (g, label, r.removeFromTop (11.0f), 1.7f);

        auto bar = r.removeFromTop (3.0f);
        g.setColour (Theme::rule);
        g.fillRect (bar);
        g.setColour (Theme::ink);
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, percent / 100.0f)));
        r.removeFromTop (11.0f);
    };

    meter ("KEY CONFIDENCE", t.ok ? t.keyConfidence : 0);
    meter ("BPM CONFIDENCE", t.ok ? t.bpmConfidence : 0);

    r.removeFromTop (4.0f);
    Theme::hairline (g, r.getX(), r.getY(), r.getRight(), r.getY());
    r.removeFromTop (12.0f);

    g.setColour (Theme::inkFaint);
    g.setFont (Theme::serif (7.5f));
    Theme::drawTracked (g, "RECENT", r.removeFromTop (12.0f), 1.7f);

    const int firstRecent = proc.getMode() == TunerioProcessor::Mode::Live ? 0 : 1;

    for (int i = firstRecent; i < snap.history.size() && r.getHeight() > 22.0f; ++i)
    {
        const auto& h = snap.history.getReference (i);

        g.setColour (Theme::inkSoft);
        g.setFont (Theme::serif (9.0f));
        g.drawText (h.fileName, r.removeFromTop (11.0f).toNearestInt(),
                    juce::Justification::centredLeft, true);

        g.setColour (Theme::ink);
        g.setFont (Theme::serif (10.0f, true));
        g.drawText (h.ok ? h.keyShort + "  " + Theme::dot() + "  " + juce::String (h.bpmRounded) + " BPM"
                         : juce::String ("failed"),
                    r.removeFromTop (12.0f).toNearestInt(), juce::Justification::centredLeft);
        r.removeFromTop (6.0f);
    }
}

//==============================================================================
const TrackResult& TunerioEditor::currentResult() const
{
    if (proc.getMode() == TunerioProcessor::Mode::Live && liveState.hasResult)
        return liveState.result;

    return snap.latest;
}

void TunerioEditor::applyMode (TunerioProcessor::Mode newMode)
{
    proc.setMode (newMode);

    fileModeButton.setToggleState (newMode == TunerioProcessor::Mode::File,
                                   juce::dontSendNotification);
    liveModeButton.setToggleState (newMode == TunerioProcessor::Mode::Live,
                                   juce::dontSendNotification);

    clearButton.setButtonText (newMode == TunerioProcessor::Mode::Live ? "Reset" : "Clear");
    repaint();
}

void TunerioEditor::timerCallback()
{
    const auto fresh = proc.getSnapshot();
    const auto freshLive = proc.getLiveState();
    const bool isLive = proc.getMode() == TunerioProcessor::Mode::Live;

    const bool changed = fresh.busy != snap.busy
                      || ! juce::approximatelyEqual (fresh.progress, snap.progress)
                      || fresh.currentFile != snap.currentFile
                      || fresh.latest.summary() != snap.latest.summary()
                      || fresh.history.size() != snap.history.size()
                      || (isLive && (freshLive.result.summary() != liveState.result.summary()
                                      || freshLive.signalPresent != liveState.signalPresent
                                      || (int) freshLive.secondsHeard != (int) liveState.secondsHeard));

    snap = fresh;
    liveState = freshLive;

    // the mode can also change from outside the editor (state restore, a drop
    // while in live mode), so mirror it every tick rather than only on click
    if (fileModeButton.getToggleState() != ! isLive)
    {
        fileModeButton.setToggleState (! isLive, juce::dontSendNotification);
        liveModeButton.setToggleState (isLive, juce::dontSendNotification);
        clearButton.setButtonText (isLive ? "Reset" : "Clear");
        browseButton.setVisible (! isLive);
        listenButton.setVisible (isLive);
    }

    if (isLive)
        listenButton.setButtonText (liveState.active ? "Stop" : "Listen");

    if (isLive)
    {
        juce::String message;

        if (! liveState.active)
            message = liveState.hasResult
                        ? "Stopped " + Theme::dot() + " click to listen again"
                        : "Stopped " + Theme::dot() + " click to listen";
        else if (! liveState.signalPresent)
            message = liveState.secondsHeard > 1.0 ? "Listening " + Theme::dot() + " no audio"
                                                   : "Play something in the DAW";
        else if (! liveState.hasResult)
            message = "Listening " + Theme::dot() + " " + formatClock (liveState.secondsHeard);
        else
            message = (liveState.settled ? "Locked " : "Listening ") + Theme::dot() + " "
                        + formatClock (liveState.secondsHeard);

        dropZone.setLive (true, liveState.signalPresent, liveState.level, message);
    }
    else
    {
        dropZone.setLive (false, false, 0.0f, {});
        dropZone.setStatus (snap.busy, snap.progress,
                            snap.busy ? ("Analysing  " + snap.currentFile
                                           + (snap.queued > 0 ? "  (+" + juce::String (snap.queued) + ")" : ""))
                                      : juce::String());
    }

    // fresh painting for every freshly analysed track
    if (! isLive && snap.latest.ok && snap.latest.fileName != lastShownFile)
    {
        lastShownFile = snap.latest.fileName;
        art.shuffle();
    }

    const bool hasResult = currentResult().ok && ! snap.busy;
    copyButton.setEnabled (hasResult);
    clearButton.setEnabled (hasResult || isLive);
    browseButton.setEnabled (! snap.busy);

    if (changed || (isLive && liveState.signalPresent))
        repaint();
}

void TunerioEditor::browseForFiles()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose audio to analyse",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   Analyzer::supportedExtensions());

    const auto flags = juce::FileBrowserComponent::openMode
                     | juce::FileBrowserComponent::canSelectFiles
                     | juce::FileBrowserComponent::canSelectMultipleItems;

    chooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        juce::StringArray paths;
        for (const auto& f : fc.getResults())
            paths.add (f.getFullPathName());

        if (! paths.isEmpty())
            proc.enqueue (paths);
    });
}

void TunerioEditor::copyToClipboard()
{
    const auto& t = currentResult();
    if (! t.ok) return;

    juce::SystemClipboard::copyTextToClipboard (
        t.key + "  " + Theme::dot() + "  " + t.camelot + "  "
          + Theme::dot() + "  " + juce::String (t.bpmRounded) + " BPM");
}

//==============================================================================
bool TunerioEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (Analyzer::isSupported (juce::File (f)))
            return true;

    return false;
}

void TunerioEditor::filesDropped (const juce::StringArray& files, int, int)
{
    applyMode (TunerioProcessor::Mode::File);
    proc.enqueue (files);
}
