#include "CommandPaletteComponent.h"

#include <algorithm>

namespace
{
const juce::Colour paletteBackground (0xff151a23);
const juce::Colour paletteEdge       (0xff2b3342);
const juce::Colour paletteText       (0xffe6edf3);
const juce::Colour paletteMuted      (0xff8b949e);
const juce::Colour paletteAccent     (0xff2dff8f);
const juce::Colour selectionFill     (0xff1e2a3a);
constexpr int rowHeight = 28;
}

//==============================================================================
class CommandPaletteComponent::ResultsList : public juce::Component
{
public:
    explicit ResultsList (CommandPaletteComponent& ownerComponent) : owner (ownerComponent) {}

    void resetScroll() { scrollOffset = 0; repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0f1218));

        const int count = static_cast<int> (owner.matches.size());
        if (count == 0)
        {
            g.setColour (paletteMuted);
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("No matching commands", getLocalBounds(), juce::Justification::centred);
            return;
        }

        const int visibleRows = std::max (1, getHeight() / rowHeight);

        if (owner.selectedIndex < scrollOffset)
            scrollOffset = owner.selectedIndex;
        if (owner.selectedIndex >= scrollOffset + visibleRows)
            scrollOffset = owner.selectedIndex - visibleRows + 1;
        scrollOffset = juce::jlimit (0, std::max (0, count - visibleRows), scrollOffset);

        for (int row = 0; row < visibleRows; ++row)
        {
            const int index = scrollOffset + row;
            if (index >= count)
                break;

            const auto& match = owner.matches[static_cast<size_t> (index)];
            auto rowArea = juce::Rectangle<int> (0, row * rowHeight, getWidth(), rowHeight);

            if (index == owner.selectedIndex)
            {
                g.setColour (selectionFill);
                g.fillRect (rowArea);
                g.setColour (paletteAccent);
                g.fillRect (rowArea.removeFromLeft (3));
            }

            auto textArea = rowArea.reduced (10, 0);
            const auto shortcutArea = textArea.removeFromRight (110);
            const auto categoryArea = textArea.removeFromRight (80);

            g.setColour (match.enabled ? paletteText : paletteMuted.withAlpha (0.6f));
            g.setFont (juce::Font (juce::FontOptions (13.0f, match.fuzzy.matched ? juce::Font::bold
                                                                               : juce::Font::plain)));
            g.drawText (match.command->name, textArea, juce::Justification::centredLeft, true);

            g.setColour (paletteMuted.withAlpha (0.85f));
            g.setFont (juce::Font (juce::FontOptions (10.5f)));
            g.drawText (match.command->category, categoryArea, juce::Justification::centredRight, true);

            if (match.command->shortcut.has_value())
                g.drawText (match.command->shortcut->getTextDescription(),
                            shortcutArea, juce::Justification::centredRight, true);

            if (index != count - 1)
            {
                g.setColour (paletteEdge.withAlpha (0.45f));
                g.drawHorizontalLine (row * rowHeight + rowHeight - 1, 8.0f, static_cast<float> (getWidth() - 8));
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = e.y / rowHeight + scrollOffset;
        if (juce::isPositiveAndBelow (index, static_cast<int> (owner.matches.size())))
        {
            owner.selectedIndex = index;
            owner.executeSelected();
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        scrollOffset = std::max (0, scrollOffset + (wheel.deltaY > 0.0f ? -1 : 1));
        repaint();
    }

private:
    CommandPaletteComponent& owner;
    int scrollOffset = 0;
};

//==============================================================================
CommandPaletteComponent::CommandPaletteComponent (tcs::ui::CommandRegistry& registryToUse)
    : registry (registryToUse)
{
    setInterceptsMouseClicks (true, true);

    searchField.setMultiLine (false);
    searchField.setReturnKeyStartsNewLine (false);
    searchField.setTextToShowWhenEmpty ("Type a command...", paletteMuted);
    searchField.setFont (juce::Font (juce::FontOptions (15.0f)));
    searchField.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0f1218));
    searchField.setColour (juce::TextEditor::textColourId, paletteText);
    searchField.setColour (juce::TextEditor::outlineColourId, paletteEdge);
    searchField.setColour (juce::TextEditor::focusedOutlineColourId, paletteAccent);
    searchField.setColour (juce::TextEditor::highlightColourId, paletteAccent.withAlpha (0.25f));
    searchField.onTextChange = [this] { refreshResults(); };
    searchField.addKeyListener (this);
    addAndMakeVisible (searchField);

    resultsList = std::make_unique<ResultsList> (*this);
    addAndMakeVisible (*resultsList);

    setVisible (false);
    refreshResults();
}

CommandPaletteComponent::~CommandPaletteComponent()
{
    searchField.removeKeyListener (this);
    searchField.onTextChange = nullptr;
    resultsList.reset();
    onClosed = nullptr;
}

void CommandPaletteComponent::setCurrentWorkspace (tcs::ui::CommandWorkspace workspace)
{
    if (currentWorkspace == workspace)
        return;

    currentWorkspace = workspace;
    refreshResults();
}

void CommandPaletteComponent::open()
{
    if (isVisible())
        return;

    previousFocus = juce::Component::getCurrentlyFocusedComponent();
    searchField.setText ({}, false);
    refreshResults();
    setVisible (true);
    toFront (true);
    searchField.grabKeyboardFocus();
}

void CommandPaletteComponent::close()
{
    if (! isVisible())
        return;

    setVisible (false);

    if (previousFocus != nullptr)
        previousFocus->grabKeyboardFocus();

    if (onClosed != nullptr)
        onClosed();
}

void CommandPaletteComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xaa000000));

    const auto panel = panelBounds.toFloat();
    g.setColour (paletteBackground);
    g.fillRoundedRectangle (panel, 8.0f);
    g.setColour (paletteEdge);
    g.drawRoundedRectangle (panel, 8.0f, 1.0f);
}

void CommandPaletteComponent::resized()
{
    const int width = juce::jmin (560, std::max (280, getWidth() - 40));
    const int height = juce::jmin (480, std::max (120, getHeight() - 100));
    panelBounds = juce::Rectangle<int> (width, height).withCentre (getLocalBounds().getCentre());

    auto inner = panelBounds.reduced (10);
    searchField.setBounds (inner.removeFromTop (34));
    inner.removeFromTop (6);
    resultsList->setBounds (inner);
}

void CommandPaletteComponent::mouseDown (const juce::MouseEvent& e)
{
    if (! panelBounds.contains (e.getPosition()))
        close();
}

bool CommandPaletteComponent::keyPressed (const juce::KeyPress& key, juce::Component* originatingComponent)
{
    if (originatingComponent != &searchField)
        return false;

    if (key == juce::KeyPress::upKey)    { moveSelection (-1); return true; }
    if (key == juce::KeyPress::downKey)  { moveSelection (1);  return true; }
    if (key == juce::KeyPress::returnKey) { executeSelected(); return true; }
    if (key == juce::KeyPress::escapeKey) { close();           return true; }

    return false;
}

void CommandPaletteComponent::refreshResults()
{
    matches = registry.search (searchField.getText(), currentWorkspace);
    selectedIndex = matches.empty() ? -1 : 0;

    if (resultsList != nullptr)
        resultsList->resetScroll();

    repaint();
}

void CommandPaletteComponent::moveSelection (int delta)
{
    if (matches.empty())
        return;

    selectedIndex = juce::jlimit (0, static_cast<int> (matches.size()) - 1, selectedIndex + delta);

    if (resultsList != nullptr)
        resultsList->repaint();
}

juce::String CommandPaletteComponent::getSelectedCommandId() const
{
    if (! juce::isPositiveAndBelow (selectedIndex, static_cast<int> (matches.size())))
        return {};

    return matches[static_cast<size_t> (selectedIndex)].command->id;
}

bool CommandPaletteComponent::executeSelected()
{
    if (! juce::isPositiveAndBelow (selectedIndex, static_cast<int> (matches.size())))
        return false;

    const auto commandId = matches[static_cast<size_t> (selectedIndex)].command->id;
    const bool enabled = matches[static_cast<size_t> (selectedIndex)].enabled;

    close();

    return enabled && registry.invoke (commandId);
}

void CommandPaletteComponent::setSearchText (const juce::String& text)
{
    searchField.setText (text, true);
    refreshResults();
}
