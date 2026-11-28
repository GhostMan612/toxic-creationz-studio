#include "ScriptPrompterComponent.h"

namespace
{
const juce::Identifier voScriptTree { "VOSCRIPT" };
const juce::Identifier propTitle { "title" };
const juce::Identifier propText { "text" };
const juce::Identifier propWpm { "wpm" };
const juce::Identifier propFontSize { "fontSize" };
const juce::Identifier propAdrEnabled { "adrEnabled" };
const juce::Identifier propAdrBeep { "adrBeepIntervalSec" };
const juce::Identifier propAdrLine { "adrLineSec" };

struct AcademyQuizItem
{
    const char* question;
    const char* choices[4];
    int answerIndex;
    const char* explanation;
};

const AcademyQuizItem kQuizBank[] = {
    { "ACX Audiobook Max Peak?", { "-0.1 dBFS", "-1.0 dBFS", "-3.0 dBFS", "-6.0 dBFS" }, 2,
      "ACX requires peaks <= -3.0 dBFS, RMS -23 to -18 dB, noise floor <= -60 dB." },
    { "Primary Anime ADR timing constraint?", { "Speak fast", "Match lip-flaps naturally", "Whisper lines", "No headphones" }, 1,
      "Match animated mouth flaps while keeping emotional pauses believable." },
    { "Which strains vocal cords MORE than soft speech?", { "Lip trills", "Hydration", "Whispering", "Hiss breathing" }, 2,
      "Whispering squeezes the vocal folds tightly; gentle normal speech or rest is safer." },
    { "5-P Character Creation System dials?", { "Pitch/Pace/Placement/Posture/Personality", "Power/Plosive/Preamp/Pop/Pan", "Phase/Peak/Pitch/Pause/Polish", "Projection/Presence/Proximity" }, 0,
      "Pitch, Pace, Placement, Posture, Personality build distinct characters safely." }
};

struct CareerResourceLink
{
    const char* label;
    const char* url;
};

const CareerResourceLink kCareerResources[4] = {
    { "VO Roadmap (DBB)", "https://iwanttobeavoiceactor.com/" },
    { "Casting Call Club", "https://www.castingcall.club/" },
    { "ACX Audiobooks", "https://www.acx.com/" },
    { "GVAA Rate Guide", "https://globalvoiceacademy.com/gvaa-rate-guide-2/" }
};
}

ScriptPrompterComponent::ScriptPrompterComponent()
{
    scriptEditor.setMultiLine (true);
    scriptEditor.setReturnKeyStartsNewLine (true);
    scriptEditor.setScrollbarsShown (true);
    scriptEditor.setFont (juce::Font (juce::FontOptions (state.fontSize)));
    scriptEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff12151c));
    scriptEditor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe2e8f0));
    scriptEditor.setText ("Load a script from the AI Voice Director or drop a .txt / .md file here.", false);
    addAndMakeVisible (scriptEditor);

    fontSizeSlider.setRange (14.0, 36.0, 1.0);
    fontSizeSlider.setValue (static_cast<double> (state.fontSize), juce::dontSendNotification);
    fontSizeSlider.onValueChange = [this]
    {
        state.fontSize = static_cast<float> (fontSizeSlider.getValue());
        scriptEditor.setFont (juce::Font (juce::FontOptions (state.fontSize)));
        persistToEdit();
    };
    addAndMakeVisible (fontSizeSlider);

    wpmSlider.setRange (80.0, 220.0, 1.0);
    wpmSlider.setValue (static_cast<double> (state.wpm), juce::dontSendNotification);
    wpmSlider.onValueChange = [this]
    {
        state.wpm = static_cast<int> (wpmSlider.getValue());
        persistToEdit();
    };
    addAndMakeVisible (wpmSlider);

    adrToggleButton.setClickingTogglesState (true);
    adrToggleButton.setToggleState (state.adrEnabled, juce::dontSendNotification);
    adrToggleButton.onClick = [this]
    {
        state.adrEnabled = adrToggleButton.getToggleState();
        monitorAdrEnabled.store (state.adrEnabled, std::memory_order_release);
        persistToEdit();
        updateStatus();
    };
    addAndMakeVisible (adrToggleButton);

    dropCueButton.onClick = [this] { dropCueMarker(); };
    addAndMakeVisible (dropCueButton);

    warmupButton.setClickingTogglesState (true);
    warmupButton.onClick = [this]
    {
        warmupActive = warmupButton.getToggleState();
        warmupStartedSec = 0.001 * juce::Time::getMillisecondCounterHiRes();
        updateStatus();
    };
    addAndMakeVisible (warmupButton);

    fontSizeLabel.setText ("Font", juce::dontSendNotification);
    fontSizeLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    wpmLabel.setText ("WPM", juce::dontSendNotification);
    wpmLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    addAndMakeVisible (fontSizeLabel);
    addAndMakeVisible (wpmLabel);
    addAndMakeVisible (statusLabel);

    modePrompterButton.setClickingTogglesState (true);
    modeAcademyButton.setClickingTogglesState (true);
    modePrompterButton.setToggleState (true, juce::dontSendNotification);
    modePrompterButton.onClick = [this] { setAcademyMode (false); };
    modeAcademyButton.onClick  = [this] { setAcademyMode (true); };
    addAndMakeVisible (modePrompterButton);
    addAndMakeVisible (modeAcademyButton);

    warmupChecklistLabel.setText (
        "Daily Warm-Up Checklist: [1] 4-2-15s diaphragmatic hiss x3   [2] Lip trill pitch sirens x5   [3] Red leather, yellow leather x5",
        juce::dontSendNotification);
    warmupChecklistLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    warmupChecklistLabel.setColour (juce::Label::textColourId, juce::Colour (0xff94a3b8));
    addChildComponent (warmupChecklistLabel);

    loadDrillButton.onClick = [this]
    {
        static const char* drills[2] = {
            "[DRILL 1 - 25s Cold Read Switch: terrified -> furious -> trying not to laugh -> calmly threatening]\nI left the keys on the kitchen table.",
            "[DRILL 2 - 30s Cold Read Switch: betrayed -> exhausted -> manic villain -> whispering secret -> heroic]\nYou told me the gate would hold until sunrise."
        };
        auto nextState = getScriptState();
        nextState.title = "VO Academy Cold-Read Drill #" + juce::String ((drillIndex % 2) + 1);
        nextState.text = drills[drillIndex % 2];
        ++drillIndex;
        setScript (nextState, edit != nullptr);
        setAcademyMode (false);
    };
    addChildComponent (loadDrillButton);

    quizQuestionLabel.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
    addChildComponent (quizQuestionLabel);
    quizFeedbackLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    quizFeedbackLabel.setColour (juce::Label::textColourId, juce::Colour (0xff38bdf8));
    addChildComponent (quizFeedbackLabel);
    for (int i = 0; i < 4; ++i)
    {
        quizChoiceButtons[static_cast<size_t> (i)].onClick = [this, i]
        {
            const auto& q = kQuizBank[quizIndex % 4];
            const bool right = (i == q.answerIndex);
            quizFeedbackLabel.setText ((right ? "Correct! " : "Not quite — ") + juce::String (q.explanation),
                                       juce::dontSendNotification);
        };
        addChildComponent (quizChoiceButtons[static_cast<size_t> (i)]);
    }
    nextQuizButton.onClick = [this] { ++quizIndex; loadQuizCard (quizIndex); };
    addChildComponent (nextQuizButton);

    for (int i = 0; i < 4; ++i)
    {
        careerResourceButtons[static_cast<size_t> (i)].setButtonText (kCareerResources[i].label);
        careerResourceButtons[static_cast<size_t> (i)].onClick = [i]
        {
            juce::URL (kCareerResources[i].url).launchInDefaultBrowser();
        };
        addChildComponent (careerResourceButtons[static_cast<size_t> (i)]);
    }

    prompterControls = { &scriptEditor, &dropCueButton, &warmupButton, &adrToggleButton,
                         &fontSizeSlider, &wpmSlider, &fontSizeLabel, &wpmLabel };
    academyControls = { &warmupChecklistLabel, &loadDrillButton, &quizQuestionLabel,
                        &quizChoiceButtons[0], &quizChoiceButtons[1], &quizChoiceButtons[2],
                        &quizChoiceButtons[3], &nextQuizButton, &quizFeedbackLabel,
                        &careerResourceButtons[0], &careerResourceButtons[1],
                        &careerResourceButtons[2], &careerResourceButtons[3] };
    loadQuizCard (0);

    startTimerHz (20);
}

ScriptPrompterComponent::~ScriptPrompterComponent()
{
    stopTimer();
    modePrompterButton.onClick = nullptr;
    modeAcademyButton.onClick = nullptr;
    loadDrillButton.onClick = nullptr;
    nextQuizButton.onClick = nullptr;
    for (auto& b : quizChoiceButtons) b.onClick = nullptr;
    for (auto& b : careerResourceButtons) b.onClick = nullptr;
    fontSizeSlider.onValueChange = nullptr;
    wpmSlider.onValueChange = nullptr;
    adrToggleButton.onClick = nullptr;
    dropCueButton.onClick = nullptr;
    warmupButton.onClick = nullptr;
    setEdit (nullptr);
}

void ScriptPrompterComponent::setEdit (te::Edit* newEdit)
{
    edit = newEdit;
    if (edit != nullptr)
        syncFromEdit();
}

void ScriptPrompterComponent::setScript (const ScriptState& newState, bool persist)
{
    state = newState;
    state.fontSize = juce::jlimit (14.0f, 36.0f, state.fontSize);
    state.wpm = juce::jlimit (80, 220, state.wpm);
    state.adrLineSec = juce::jlimit (1.0, 15.0, state.adrLineSec);
    state.adrBeepIntervalSec = juce::jlimit (0.5, 1.0, state.adrBeepIntervalSec);

    scriptEditor.setText (state.text, false);
    scriptEditor.setFont (juce::Font (juce::FontOptions (state.fontSize)));
    fontSizeSlider.setValue (static_cast<double> (state.fontSize), juce::dontSendNotification);
    wpmSlider.setValue (static_cast<double> (state.wpm), juce::dontSendNotification);
    adrToggleButton.setToggleState (state.adrEnabled, juce::dontSendNotification);
    scrollLine = 0;

    monitorBeepIntervalSec.store (state.adrBeepIntervalSec, std::memory_order_relaxed);
    monitorLineDurationSec.store (state.adrLineSec, std::memory_order_relaxed);
    monitorAdrEnabled.store (state.adrEnabled, std::memory_order_release);

    if (persist)
        persistToEdit();
    updateStatus();
}

ScriptPrompterComponent::ScriptState ScriptPrompterComponent::getScriptState() const
{
    auto out = state;
    out.text = scriptEditor.getText();
    out.fontSize = static_cast<float> (fontSizeSlider.getValue());
    out.wpm = static_cast<int> (wpmSlider.getValue());
    out.adrEnabled = adrToggleButton.getToggleState();
    return out;
}

void ScriptPrompterComponent::persistToEdit()
{
    if (edit == nullptr)
        return;

    auto& um = edit->getUndoManager();
    um.beginNewTransaction ("VO Booth Script Update");
    auto tree = edit->state.getOrCreateChildWithName (voScriptTree, &um);
    tree.setProperty (propTitle, state.title, &um);
    tree.setProperty (propText, getScriptState().text, &um);
    tree.setProperty (propWpm, state.wpm, &um);
    tree.setProperty (propFontSize, state.fontSize, &um);
    tree.setProperty (propAdrEnabled, state.adrEnabled, &um);
    tree.setProperty (propAdrBeep, state.adrBeepIntervalSec, &um);
    tree.setProperty (propAdrLine, state.adrLineSec, &um);
}

void ScriptPrompterComponent::syncFromEdit()
{
    if (edit == nullptr)
        return;

    const auto tree = edit->state.getChildWithName (voScriptTree);
    if (! tree.isValid())
        return;

    ScriptState restored;
    restored.title = tree.getProperty (propTitle, "").toString();
    restored.text = tree.getProperty (propText, "").toString();
    restored.wpm = static_cast<int> (tree.getProperty (propWpm, 140));
    restored.fontSize = static_cast<float> (tree.getProperty (propFontSize, 18.0));
    restored.adrEnabled = static_cast<bool> (tree.getProperty (propAdrEnabled, false));
    restored.adrBeepIntervalSec = static_cast<double> (tree.getProperty (propAdrBeep, 0.65));
    restored.adrLineSec = static_cast<double> (tree.getProperty (propAdrLine, 4.0));
    setScript (restored, false);
}

juce::String ScriptPrompterComponent::currentLine() const
{
    const auto lines = juce::StringArray::fromLines (scriptEditor.getText());
    return juce::isPositiveAndBelow (scrollLine, lines.size()) ? lines[scrollLine] : juce::String();
}

void ScriptPrompterComponent::dropCueMarker()
{
    if (edit == nullptr)
        return;

    auto& mm = edit->getMarkerManager();
    const auto pos = edit->getTransport().getPosition();
    if (auto marker = mm.createMarker (mm.getNextUniqueID(), pos, {}, nullptr))
        marker->setName (currentLine().isEmpty() ? "VO Cue" : currentLine().substring (0, 48));
}

void ScriptPrompterComponent::timerCallback()
{
    if (edit != nullptr && edit->getTransport().isPlaying() && ! scriptEditor.getText().isEmpty())
    {
        const double wordsPerMs = std::max (1, state.wpm) / 60000.0;
        const double elapsed = edit->getTransport().getPosition().inSeconds();
        const int targetLine = juce::jlimit (0,
            std::max (0, juce::StringArray::fromLines (scriptEditor.getText()).size() - 1),
            static_cast<int> (elapsed * wordsPerMs * 10.0));
        if (targetLine != scrollLine)
            scrollLine = targetLine;
    }
    updateStatus();
}

void ScriptPrompterComponent::updateStatus()
{
    if (warmupActive)
    {
        const double elapsed = 0.001 * juce::Time::getMillisecondCounterHiRes() - warmupStartedSec;
        double remaining = 0.0;
        const auto stage = tcs::vo::AdrCueGenerator::getPacerStage (elapsed, remaining);
        statusLabel.setText (juce::String (tcs::vo::AdrCueGenerator::pacerLabel (stage))
                             + "  " + juce::String (remaining, 1) + " s", juce::dontSendNotification);
        return;
    }

    juce::String text = state.title.isEmpty() ? juce::String ("VO Booth") : state.title;
    text += "  |  " + juce::String (state.wpm) + " WPM";
    text += state.adrEnabled ? "  |  ADR ON" : "  |  ADR OFF";
    statusLabel.setText (text, juce::dontSendNotification);
}

void ScriptPrompterComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12151c));
    g.setColour (juce::Colour (0xff232937));
    g.drawRect (getLocalBounds(), 1);

    auto bar = getLocalBounds().removeFromBottom (26).reduced (6, 6);
    g.setColour (juce::Colour (0xff0b0e13));
    g.fillRect (bar);

    if (state.adrEnabled)
    {
        const int step = bar.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
        {
            const auto slot = bar.removeFromLeft (step);
            g.setColour (i < 3 ? juce::Colour (0xfffbbf24) : juce::Colour (0xff22c55e));
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawText (i < 3 ? juce::String (i + 1) : "GO!", slot, juce::Justification::centred, false);
        }

        if (edit != nullptr && edit->getTransport().isPlaying())
        {
            const double lineSec = juce::jlimit (1.0, 15.0, state.adrLineSec);
            const double playhead = edit->getTransport().getPosition().inSeconds();
            const double nextBoundary = (std::floor (std::max (0.0, playhead) / lineSec) + 1.0) * lineSec;
            monitorLineStartSec.store (nextBoundary, std::memory_order_relaxed);
            const double progress = std::fmod (std::max (0.0, playhead), lineSec) / lineSec;
            g.setColour (juce::Colour (0xff0ea5e9));
            g.fillRect (bar.removeFromLeft (static_cast<int> (bar.getWidth() * progress)));
        }
    }
    else
    {
        g.setColour (juce::Colour (0xff64748b));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("ADR streamer idle", bar, juce::Justification::centred, false);
    }
}

void ScriptPrompterComponent::setAcademyMode (bool showAcademy)
{
    academyMode = showAcademy;
    modePrompterButton.setToggleState (! showAcademy, juce::dontSendNotification);
    modeAcademyButton.setToggleState (showAcademy, juce::dontSendNotification);
    for (auto* c : prompterControls)
        if (c != nullptr) c->setVisible (! showAcademy);
    for (auto* c : academyControls)
        if (c != nullptr) c->setVisible (showAcademy);
    resized();
    repaint();
}

void ScriptPrompterComponent::loadQuizCard (int idx)
{
    const auto& q = kQuizBank[idx % 4];
    quizQuestionLabel.setText (juce::String ("Quiz ") + juce::String ((idx % 4) + 1) + "/4: " + q.question,
                               juce::dontSendNotification);
    for (int i = 0; i < 4; ++i)
        quizChoiceButtons[static_cast<size_t> (i)].setButtonText (q.choices[i]);
    quizFeedbackLabel.setText ("Pick an answer to check ACX / ADR / 5-P fundamentals.", juce::dontSendNotification);
}

void ScriptPrompterComponent::resized()
{
    auto area = getLocalBounds().reduced (6);
    area.removeFromBottom (32);

    auto controls = area.removeFromTop (28);
    modePrompterButton.setBounds (controls.removeFromLeft (72).reduced (1));
    modeAcademyButton.setBounds (controls.removeFromLeft (68).reduced (1));
    controls.removeFromLeft (6);

    if (! academyMode)
    {
        fontSizeLabel.setBounds (controls.removeFromLeft (38));
        fontSizeSlider.setBounds (controls.removeFromLeft (104));
        wpmLabel.setBounds (controls.removeFromLeft (36));
        wpmSlider.setBounds (controls.removeFromLeft (104));
        adrToggleButton.setBounds (controls.removeFromLeft (86));
        dropCueButton.setBounds (controls.removeFromLeft (120));
        warmupButton.setBounds (controls.removeFromLeft (104));
        statusLabel.setBounds (controls);
        scriptEditor.setBounds (area);
    }
    else
    {
        loadDrillButton.setBounds (controls.removeFromLeft (130).reduced (1));
        nextQuizButton.setBounds (controls.removeFromLeft (90).reduced (1));
        statusLabel.setBounds (controls);
        warmupChecklistLabel.setBounds (area.removeFromTop (20));
        quizQuestionLabel.setBounds (area.removeFromTop (20));
        auto qRow = area.removeFromTop (26);
        const int cw = std::max (80, qRow.getWidth() / 4);
        for (int i = 0; i < 4; ++i)
            quizChoiceButtons[static_cast<size_t> (i)].setBounds (qRow.removeFromLeft (cw).reduced (2));
        quizFeedbackLabel.setBounds (area.removeFromTop (20));
        auto resRow = area.removeFromTop (26);
        const int rw = std::max (80, resRow.getWidth() / 4);
        for (int i = 0; i < 4; ++i)
            careerResourceButtons[static_cast<size_t> (i)].setBounds (resRow.removeFromLeft (rw).reduced (2));
    }
}
