#pragma once

// Desktop-only VO booth dock: quiet-booth script teleprompter, ADR cue streamer
// and 4-2-15 warm-up pacer. Never include this header from tcs_core.

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include "AdrCueGenerator.h"

#include <atomic>
#include <array>

namespace te = tracktion::engine;

class ScriptPrompterComponent : public juce::Component,
                                private juce::Timer
{
public:
    ScriptPrompterComponent();
    ~ScriptPrompterComponent() override;

    struct ScriptState
    {
        juce::String title;
        juce::String text;
        int wpm = 140;
        float fontSize = 18.0f;
        bool adrEnabled = false;
        double adrBeepIntervalSec = 0.65;
        double adrLineSec = 4.0;
    };

    struct MonitorSnapshot
    {
        bool enabled = false;
        double lineStartSec = 0.0;
        tcs::vo::AdrCueConfig config;
    };

    void getMonitorSnapshot (MonitorSnapshot& out) const noexcept
    {
        out.enabled = monitorAdrEnabled.load (std::memory_order_acquire);
        out.lineStartSec = monitorLineStartSec.load (std::memory_order_relaxed);
        out.config.enabled = out.enabled;
        out.config.beepIntervalSec = monitorBeepIntervalSec.load (std::memory_order_relaxed);
        out.config.lineDurationSec = monitorLineDurationSec.load (std::memory_order_relaxed);
    }

    void setEdit (te::Edit* newEdit);
    void setScript (const ScriptState& state, bool persist = true);
    ScriptState getScriptState() const;
    void syncFromEdit();

    void dropCueMarker();
    void paint (juce::Graphics& g) override;
    void resized() override;

    juce::String getStatusText() const { return statusLabel.getText(); }

private:
    void timerCallback() override;
    void persistToEdit();
    void updateStatus();
    juce::String currentLine() const;

    te::Edit* edit = nullptr;
    ScriptState state;
    bool warmupActive = false;
    double warmupStartedSec = 0.0;
    double lineStartSec = 0.0;
    int scrollLine = 0;
    std::atomic<bool> monitorAdrEnabled { false };
    std::atomic<double> monitorLineStartSec { 0.0 };
    std::atomic<double> monitorBeepIntervalSec { 0.65 };
    std::atomic<double> monitorLineDurationSec { 4.0 };

    juce::TextEditor scriptEditor;
    juce::TextButton modePrompterButton { "Prompter" };
    juce::TextButton modeAcademyButton  { "Academy" };
    juce::TextButton dropCueButton   { "+ Drop Cue Marker" };
    juce::TextButton warmupButton    { "Warm-Up 4-2-15" };
    juce::TextButton adrToggleButton { "ADR Cue" };
    juce::Slider fontSizeSlider;
    juce::Slider wpmSlider;
    juce::Label statusLabel;
    juce::Label fontSizeLabel;
    juce::Label wpmLabel;

    // WO-035 VO Career Academy sub-tab controls
    bool academyMode = false;
    int quizIndex = 0;
    int drillIndex = 0;
    juce::Label warmupChecklistLabel;
    juce::TextButton loadDrillButton { "Load Tryout Drill" };
    juce::Label quizQuestionLabel;
    std::array<juce::TextButton, 4> quizChoiceButtons;
    juce::TextButton nextQuizButton { "Next Quiz" };
    juce::Label quizFeedbackLabel;
    std::array<juce::TextButton, 4> careerResourceButtons;
    std::vector<juce::Component*> prompterControls;
    std::vector<juce::Component*> academyControls;

    void setAcademyMode (bool showAcademy);
    void loadQuizCard (int idx);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScriptPrompterComponent)
};
