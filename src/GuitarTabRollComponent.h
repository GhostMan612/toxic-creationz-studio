#pragma once

// WO-033: interactive six-string tab roll. The solver itself lives in tcs_core.

#include <juce_gui_basics/juce_gui_basics.h>

#include "GuitarTabSolver.h"

#include <array>
#include <functional>
#include <vector>

class GuitarTabRollComponent : public juce::Component
{
public:
    GuitarTabRollComponent()
    {
        titleLabel.setFont (juce::Font (juce::FontOptions (14.0f).withStyle ("Bold")));
        addAndMakeVisible (titleLabel);
        for (const auto& tuning : tcs::GuitarTabSolver::getBuiltInTunings())
            tuningCombo.addItem (tuning.name, tuningCombo.getNumItems() + 1);
        tuningCombo.setSelectedId (1);
        addAndMakeVisible (tuningCombo);
        solveButton.onClick = [this] { if (onSolve) onSolve (getTuningName()); };
        exportButton.onClick = [this] { if (onExport) onExport (tabEditor.getText()); };
        asciiToggleButton.setClickingTogglesState (true);
        asciiToggleButton.onClick = [this]
        {
            const bool showAscii = asciiToggleButton.getToggleState();
            tabEditor.setVisible (showAscii);
            tabCanvas.setVisible (! showAscii);
            repaint();
        };
        addAndMakeVisible (solveButton);
        addAndMakeVisible (exportButton);
        addAndMakeVisible (asciiToggleButton);
        addAndMakeVisible (tabCanvas);
        tabEditor.setMultiLine (true);
        tabEditor.setReadOnly (false);
        tabEditor.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain)));
        addChildComponent (tabEditor);
    }

    ~GuitarTabRollComponent() override
    {
        solveButton.onClick = nullptr;
        exportButton.onClick = nullptr;
        asciiToggleButton.onClick = nullptr;
        onSolve = nullptr;
        onExport = nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0e131b));
        g.setColour (juce::Colour (0xff243041));
        g.drawRect (getLocalBounds(), 1);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        auto topBar = area.removeFromTop (24);
        titleLabel.setBounds (topBar.removeFromLeft (200));
        tuningCombo.setBounds (topBar.removeFromLeft (140));
        topBar.removeFromLeft (6);
        solveButton.setBounds (topBar.removeFromLeft (130));
        topBar.removeFromLeft (6);
        exportButton.setBounds (topBar.removeFromLeft (120));
        topBar.removeFromLeft (6);
        asciiToggleButton.setBounds (topBar.removeFromLeft (90));
        area.removeFromTop (6);
        tabCanvas.setBounds (area);
        tabEditor.setBounds (area);
    }

    void setAsciiTab (const juce::String& text) { tabEditor.setText (text, false); }
    juce::String getAsciiTab() const { return tabEditor.getText(); }
    juce::String getTuningName() const { return tuningCombo.getText(); }

    void setSolvedTab (const std::vector<tcs::TabNoteSolved>& notes, const tcs::GuitarTuning& tuning)
    {
        tabCanvas.setData (notes, tuning);
        setAsciiTab (juce::String (tcs::GuitarTabSolver::renderAsciiTab (notes, tuning)));
    }

    std::function<void (const juce::String&)> onSolve;
    std::function<void (const juce::String&)> onExport;

private:
    struct TabCanvas : public juce::Component
    {
        void setData (std::vector<tcs::TabNoteSolved> newNotes, tcs::GuitarTuning newTuning)
        {
            solvedNotes = std::move (newNotes);
            currentTuning = std::move (newTuning);
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            g.setColour (juce::Colour (0xff121823));
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (juce::Colour (0xff283548));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);

            const int leftMargin = 38;
            const int topMargin = 14;
            const int bottomMargin = 10;
            const int spanH = std::max (36, r.getHeight() - topMargin - bottomMargin);
            const float stepY = static_cast<float> (spanH) / 5.0f;

            static const std::array<const char*, 12> kNames {
                "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
            };

            g.setFont (juce::Font (juce::FontOptions (11.5f).withStyle ("Bold")));
            for (int s = 0; s < 6; ++s)
            {
                const int strIdx = 5 - s;
                const float y = static_cast<float> (topMargin) + static_cast<float> (s) * stepY;
                g.setColour (juce::Colour (0xff7e93ad));
                const int pc = currentTuning.openMidi[static_cast<size_t> (strIdx)] % 12;
                g.drawText (kNames[static_cast<size_t> (pc)], 6, static_cast<int> (y) - 8, 26, 16,
                            juce::Justification::centredRight);
                g.setColour (juce::Colour (0xff2d3d52));
                g.drawLine (static_cast<float> (leftMargin), y,
                            static_cast<float> (r.getRight() - 10), y,
                            1.0f + 0.25f * static_cast<float> (5 - strIdx));
            }

            if (solvedNotes.empty())
            {
                g.setColour (juce::Colour (0xff8a9db5));
                g.drawText ("Select a MIDI track and click 'Solve Tab from MIDI' to map optimal fretboard positions",
                            r.withTrimmedLeft (leftMargin), juce::Justification::centred);
                return;
            }

            double maxBeat = 8.0;
            for (const auto& n : solvedNotes)
                maxBeat = std::max (maxBeat, n.startBeat + n.durationBeats);
            const float availW = static_cast<float> (std::max (40, r.getWidth() - leftMargin - 16));
            const float pxPerBeat = availW / static_cast<float> (maxBeat);

            for (int b = 0; b <= static_cast<int> (std::ceil (maxBeat)); ++b)
            {
                const float bx = static_cast<float> (leftMargin) + static_cast<float> (b) * pxPerBeat;
                g.setColour ((b % 4 == 0) ? juce::Colour (0xff394c66) : juce::Colour (0xff1d2735));
                g.drawVerticalLine (static_cast<int> (bx), static_cast<float> (topMargin - 6),
                                        static_cast<float> (r.getBottom() - bottomMargin + 4));
            }

            for (const auto& n : solvedNotes)
            {
                const int visualRow = 5 - juce::jlimit (0, 5, n.stringIndex);
                const float y = static_cast<float> (topMargin) + static_cast<float> (visualRow) * stepY;
                const float x = static_cast<float> (leftMargin) + static_cast<float> (n.startBeat) * pxPerBeat;
                const float w = std::max (16.0f, static_cast<float> (n.durationBeats) * pxPerBeat - 2.0f);

                g.setColour (juce::Colour (0x552bc4ff));
                g.fillRoundedRectangle (x, y - 8.0f, w, 16.0f, 4.0f);
                g.setColour (juce::Colour (0xff19b5fe));
                g.fillRoundedRectangle (x, y - 9.0f, 18.0f, 18.0f, 9.0f);
                g.setColour (juce::Colours::black);
                g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
                g.drawText (juce::String (n.fret), static_cast<int> (x), static_cast<int> (y - 9.0f), 18, 18,
                            juce::Justification::centred);
            }
        }

        std::vector<tcs::TabNoteSolved> solvedNotes;
        tcs::GuitarTuning currentTuning { "Standard E", { 40, 45, 50, 55, 59, 64 } };
    };

    juce::Label titleLabel { {}, "Guitar Tab Roll — 6 strings" };
    juce::ComboBox tuningCombo;
    juce::TextButton solveButton { "Solve Tab from MIDI" };
    juce::TextButton exportButton { "Export ASCII Tab" };
    juce::TextButton asciiToggleButton { "ASCII View" };
    TabCanvas tabCanvas;
    juce::TextEditor tabEditor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarTabRollComponent)
};
