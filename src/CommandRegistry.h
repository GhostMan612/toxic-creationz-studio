#pragma once

// WP-01: flat command registry shared by the command palette and the smoke
// harness. Commands are registered once at startup and executed on the
// message thread only.

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "FuzzyScorer.h"

namespace tcs::ui
{

enum class CommandWorkspace
{
    any = 0,
    studio,
    modularRack,
    voBooth
};

struct Command
{
    juce::String id;
    juce::String name;
    juce::String category;
    juce::StringArray keywords;
    std::optional<juce::KeyPress> shortcut;
    std::function<bool()> isEnabled;
    std::function<void()> execute;
    CommandWorkspace affinity = CommandWorkspace::any;
};

class CommandRegistry
{
public:
    CommandRegistry() = default;

    bool add (Command command)
    {
        if (command.id.isEmpty() || find (command.id) != nullptr)
        {
            jassertfalse; // duplicate or empty id: a registry bug, never a silent overwrite
            return false;
        }

        commands.push_back (std::move (command));
        return true;
    }

    const std::vector<Command>& getCommands() const noexcept { return commands; }

    const Command* find (const juce::String& id) const noexcept
    {
        for (const auto& command : commands)
            if (command.id == id)
                return &command;

        return nullptr;
    }

    bool isEnabled (const juce::String& id) const noexcept
    {
        const auto* command = find (id);
        return command != nullptr && (command->isEnabled == nullptr || command->isEnabled());
    }

    bool invoke (const juce::String& id)
    {
        const auto* command = find (id);

        if (command == nullptr || ! isEnabled (id) || command->execute == nullptr)
            return false;

        command->execute();
        return true;
    }

    struct ScoredMatch
    {
        const Command* command = nullptr;
        fuzzy::FuzzyResult fuzzy;
        bool enabled = true;
    };

    /** Fuzzy-ranks commands against the query, honouring workspace affinity.

        Disabled commands are returned (greyed in the palette) but sort after
        enabled ones. An empty query lists everything in registration order. */
    std::vector<ScoredMatch> search (const juce::String& query,
                                    CommandWorkspace currentWorkspace) const
    {
        std::vector<ScoredMatch> matches;

        for (const auto& command : commands)
        {
            if (command.affinity != CommandWorkspace::any && command.affinity != currentWorkspace)
                continue;

            ScoredMatch match;
            match.command = &command;
            match.enabled = command.isEnabled == nullptr || command.isEnabled();

            if (query.isNotEmpty())
            {
                match.fuzzy = fuzzy::score (query, command.name);

                int bestScore = match.fuzzy.matched ? match.fuzzy.score : std::numeric_limits<int>::min();
                std::vector<int> bestPositions = match.fuzzy.positions;

                for (const auto& keyword : command.keywords)
                {
                    const auto keywordScore = fuzzy::score (query, keyword);
                    if (keywordScore.matched && keywordScore.score > bestScore)
                    {
                        bestScore = keywordScore.score;
                        bestPositions.clear(); // highlight only applies to the name
                    }
                }

                if (bestScore == std::numeric_limits<int>::min())
                    continue;

                match.fuzzy.matched = true;
                match.fuzzy.score = bestScore;
                match.fuzzy.positions = bestPositions;
            }

            matches.push_back (std::move (match));
        }

        if (query.isEmpty())
            return matches; // registration order

        std::stable_sort (matches.begin(), matches.end(),
                          [] (const ScoredMatch& a, const ScoredMatch& b)
                          {
                              if (a.enabled != b.enabled)
                                  return a.enabled;
                              if (a.fuzzy.score != b.fuzzy.score)
                                  return a.fuzzy.score > b.fuzzy.score;
                              if (a.command->name.length() != b.command->name.length())
                                  return a.command->name.length() < b.command->name.length();
                              return a.command->name.compareIgnoreCase (b.command->name) < 0;
                          });

        return matches;
    }

private:
    std::vector<Command> commands;
};

} // namespace tcs::ui
