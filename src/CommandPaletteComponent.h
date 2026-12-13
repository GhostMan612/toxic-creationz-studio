#pragma once

// WP-01: searchable command palette overlay.
//
// It covers the MainComponent bounds, dims the backdrop and shows a centred
// search field + ranked results. It owns no layout state: closing it restores
// the previously focused component.

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

#include "CommandRegistry.h"

class CommandPaletteComponent : public juce::Component,
                                private juce::KeyListener
{
public:
    explicit CommandPaletteComponent (tcs::ui::CommandRegistry& registryToUse);
    ~CommandPaletteComponent() override;

    void setCurrentWorkspace (tcs::ui::CommandWorkspace workspace);
    void open();
    void close();
    bool isOpen() const noexcept { return isVisible(); }

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;

    // Un-hide Component::keyPressed(KeyPress) (the KeyListener overload below
    // would otherwise trip -Woverloaded-virtual on Clang/GCC).
    using juce::Component::keyPressed;

    // Seams for the headless smoke test (no window/focus needed).
    int getNumResults() const noexcept { return static_cast<int> (matches.size()); }
    juce::String getSelectedCommandId() const;
    bool executeSelected();
    void setSearchText (const juce::String& text);

    std::function<void()> onClosed;

private:
    class ResultsList;

    bool keyPressed (const juce::KeyPress& key, juce::Component* originatingComponent) override;
    void refreshResults();
    void moveSelection (int delta);

    tcs::ui::CommandRegistry& registry;
    tcs::ui::CommandWorkspace currentWorkspace = tcs::ui::CommandWorkspace::any;
    juce::TextEditor searchField;
    std::unique_ptr<ResultsList> resultsList;
    std::vector<tcs::ui::CommandRegistry::ScoredMatch> matches;
    int selectedIndex = -1;
    juce::Rectangle<int> panelBounds;
    juce::Component::SafePointer<juce::Component> previousFocus;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CommandPaletteComponent)
};
