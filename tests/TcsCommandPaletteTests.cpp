// WP-01: fuzzy scorer and command registry unit tests.

#include <catch2/catch_test_macros.hpp>

#include "CommandRegistry.h"
#include "FuzzyScorer.h"

using tcs::fuzzy::score;

TEST_CASE ("Fuzzy scorer ranks exact over prefix over scattered", "[command-palette]")
{
    const auto exact = score ("Save Session", "Save Session");
    const auto prefix = score ("save", "Save Session");
    const auto scattered = score ("svs", "Save Session");

    REQUIRE (exact.matched);
    REQUIRE (prefix.matched);
    REQUIRE (scattered.matched);
    REQUIRE (exact.score > prefix.score);
    REQUIRE (prefix.score > scattered.score);
}

TEST_CASE ("Fuzzy scorer requires an ordered subsequence", "[command-palette]")
{
    REQUIRE (score ("ses", "Save Session").matched);
    REQUIRE_FALSE (score ("sesx", "Save Session").matched);
    REQUIRE_FALSE (score ("ev", "Save Session").matched); // order matters: no 'v' after 'e'
}

TEST_CASE ("Fuzzy scorer keeps valid matches with a negative score", "[command-palette]")
{
    // Regression for the supplied draft: it rejected any match whose score
    // was < 0, even though the subsequence exists.
    const juce::String target ("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa z z");
    const auto result = score ("zz", target);
    REQUIRE (result.matched);
}

TEST_CASE ("Fuzzy scorer reports exact match positions", "[command-palette]")
{
    const auto result = score ("svs", "Save Session");
    REQUIRE (result.matched);
    REQUIRE (result.positions.size() == 3);

    const juce::String target ("Save Session");
    juce::String extracted;
    for (const int index : result.positions)
        extracted += juce::String::charToString (target[index]);

    REQUIRE (extracted.equalsIgnoreCase ("svs"));

    for (size_t i = 1; i < result.positions.size(); ++i)
        REQUIRE (result.positions[i] > result.positions[i - 1]);
}

TEST_CASE ("Fuzzy scorer handles empty inputs", "[command-palette]")
{
    REQUIRE (score ("", "anything").matched);
    REQUIRE_FALSE (score ("anything", "").matched);
}

TEST_CASE ("Command registry invokes enabled commands and rejects duplicates", "[command-palette]")
{
    tcs::ui::CommandRegistry registry;
    int calls = 0;

    REQUIRE (registry.add ({ "session.save", "Save Session", "Session", { "save", "store" },
                             std::nullopt, {}, [&calls] { ++calls; },
                             tcs::ui::CommandWorkspace::any }));
    REQUIRE_FALSE (registry.add ({ "session.save", "Duplicate", "Session", {},
                                   std::nullopt, {}, [] {}, tcs::ui::CommandWorkspace::any }));

    REQUIRE (registry.find ("session.save") != nullptr);
    REQUIRE (registry.invoke ("session.save"));
    REQUIRE (calls == 1);
    REQUIRE_FALSE (registry.invoke ("missing.command"));

    REQUIRE (registry.add ({ "edit.delete", "Delete Clip", "Edit", {},
                             std::nullopt, [] { return false; }, [] {}, tcs::ui::CommandWorkspace::any }));
    REQUIRE_FALSE (registry.invoke ("edit.delete"));
}

TEST_CASE ("Command registry search honours workspace affinity and enabled state", "[command-palette]")
{
    tcs::ui::CommandRegistry registry;

    REQUIRE (registry.add ({ "studio.mixer", "Toggle Mixer", "Panels", {},
                             std::nullopt, {}, [] {}, tcs::ui::CommandWorkspace::studio }));
    REQUIRE (registry.add ({ "vo.script", "VO Script", "Panels", {},
                             std::nullopt, {}, [] {}, tcs::ui::CommandWorkspace::voBooth }));
    REQUIRE (registry.add ({ "any.save", "Save Session", "Session", {},
                             std::nullopt, {}, [] {}, tcs::ui::CommandWorkspace::any }));
    REQUIRE (registry.add ({ "any.disabled", "Disabled Thing", "Tools", {},
                             std::nullopt, [] { return false; }, [] {}, tcs::ui::CommandWorkspace::any }));

    const auto studioMatches = registry.search ("", tcs::ui::CommandWorkspace::studio);
    REQUIRE (studioMatches.size() == 3);
    for (const auto& match : studioMatches)
        REQUIRE (match.command->id != "vo.script");

    const auto voMatches = registry.search ("", tcs::ui::CommandWorkspace::voBooth);
    REQUIRE (voMatches.size() == 3);
    for (const auto& match : voMatches)
        REQUIRE (match.command->id != "studio.mixer");

    // Disabled commands are returned but sort last.
    const auto filtered = registry.search ("thing", tcs::ui::CommandWorkspace::studio);
    REQUIRE (filtered.size() == 1);
    REQUIRE_FALSE (filtered[0].enabled);
}
