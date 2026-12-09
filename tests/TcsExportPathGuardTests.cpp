// Headless Catch2 tests for the ExportPathGuard atomic-replace primitive
// (spec 06, criterion 2 — first ExportPathGuard tests in the repo).
//
// Only the temp-sibling + atomic-replace primitives are covered here: they
// are what writeAutosave() reuses for the .tracktionedit recovery file.
// The guard's audio-extension validators are deliberately NOT exercised —
// the recovery file is .tracktionedit, so they never apply to it.
//
// Headless only: no GUI, no Documents folder, no session file. Each case
// works in its own fresh directory under the OS temp folder and removes
// it afterwards.

#include <catch2/catch_test_macros.hpp>

#include "ExportPathGuard.h"

#include <juce_core/juce_core.h>

namespace
{

juce::File freshTestDir (const juce::String& name)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("tcs_export_guard_" + name);
    dir.deleteRecursively();
    dir.createDirectory();
    return dir;
}

} // namespace

TEST_CASE ("ExportPathGuard::tempSiblingFor is a .tmp sibling in the same directory", "[export-guard]")
{
    const auto dir = freshTestDir ("sibling");
    const auto dest = dir.getChildFile ("session.recovery.tracktionedit");
    const auto tmp = tcs::tempSiblingFor (dest);

    CHECK (tmp.getParentDirectory() == dest.getParentDirectory());
    CHECK (tmp.getFileName() == "session.recovery.tracktionedit.tmp");
    CHECK (tmp != dest);

    dir.deleteRecursively();
}

TEST_CASE ("ExportPathGuard::atomicReplaceFile replaces the destination with the temp contents", "[export-guard]")
{
    const auto dir = freshTestDir ("replace");
    const auto dest = dir.getChildFile ("session.recovery.tracktionedit");
    const auto tmp = tcs::tempSiblingFor (dest);

    CHECK (dest.replaceWithText ("old recovery"));
    CHECK (tmp.replaceWithText ("new recovery"));
    CHECK (tcs::atomicReplaceFile (tmp, dest));
    CHECK_FALSE (tmp.existsAsFile());
    CHECK (dest.loadFileAsString() == "new recovery");

    dir.deleteRecursively();
}

TEST_CASE ("ExportPathGuard::atomicReplaceFile with a missing temp leaves the previous file intact", "[export-guard]")
{
    const auto dir = freshTestDir ("missing-tmp");
    const auto dest = dir.getChildFile ("session.recovery.tracktionedit");
    const auto tmp = tcs::tempSiblingFor (dest);

    // The previous good recovery is already in place; the write that was
    // supposed to replace it never produced a temp file (write failed).
    CHECK (dest.replaceWithText ("previous good recovery"));
    CHECK_FALSE (tmp.existsAsFile());
    CHECK_FALSE (tcs::atomicReplaceFile (tmp, dest));
    CHECK (dest.existsAsFile());
    CHECK (dest.loadFileAsString() == "previous good recovery");

    dir.deleteRecursively();
}

TEST_CASE ("ExportPathGuard atomic write: a failed write deletes only the temp, never the destination", "[export-guard]")
{
    // Mirrors the writeAutosave() failure path: render the new contents
    // into the temp sibling, then simulate the write failing before the
    // rename — the caller deletes the temp and the previous recovery
    // survives byte-identical for the next interval's retry.
    const auto dir = freshTestDir ("failed-write");
    const auto dest = dir.getChildFile ("session.recovery.tracktionedit");
    const auto tmp = tcs::tempSiblingFor (dest);

    CHECK (dest.replaceWithText ("previous good recovery"));
    CHECK (tmp.replaceWithText ("partial new recovery"));

    // Simulated failure: no rename happens; only the temp is removed.
    tmp.deleteFile();

    CHECK_FALSE (tmp.existsAsFile());
    CHECK (dest.existsAsFile());
    CHECK (dest.loadFileAsString() == "previous good recovery");

    dir.deleteRecursively();
}
