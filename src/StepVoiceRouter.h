#pragma once

// Spec 01 — 808 voice stack: the grid -> voice dispatch seam.
//
// Translates evaluated TR-808 sequencer events (tcs::Tr808TriggerEvent,
// produced by Tr808SequencerState::evaluateBlock()) into engine
// triggers. The MIDI-note -> drum-type table lives HERE and nowhere
// else: the engine's triggerNote() consults this table, and the
// plugin's per-sample sequencer loop calls dispatchDue() instead of
// triggering directly.
//
// Sample accuracy (Vital/sfizz delay-stamp shape): events carry a
// sampleOffset inside the block; dispatchDue() fires only the events
// due at or before the current sample index, in offset order, and
// tracks progress in the caller's nextIndex so a later sample in the
// same block picks up where the previous one left off. A swing-shifted
// step fires at its shifted offset, never at the next block boundary.
//
// No allocation, no strings, no locks: dispatch is a plain loop over
// the caller's fixed event array.

#include "DrumVoice.h"
#include "Tr808SequencerState.h"
#include "Voice808Engine.h"

namespace tcs
{

class StepVoiceRouter
{
public:
    // The note -> type table. Notes are the TR-808 sequencer's MIDI
    // notes (kMidiNotes: BD 36, SD 38, LT 41, MT 45, HT 48, RS 37,
    // CP 39, CH 42) plus the open hat (kOpenHatNote 46, emitted by an
    // accented CH step). Returns false for notes that are not drum
    // notes; the caller ignores those.
    [[nodiscard]] static bool noteToType (int midiNote, Drum808Type& typeOut) noexcept;

    // Fire every event whose sampleOffset is <= sampleIndex, in order.
    // nextIndex is the caller's cursor into the (offset-sorted) event
    // array; it advances past each dispatched event. Returns the number
    // of events dispatched by this call. (No [[nodiscard]]: the plugin's
    // per-sample loop legitimately ignores the count.)
    int dispatchDue (const Tr808TriggerEvent* events, int numEvents,
                     int& nextIndex, int sampleIndex,
                     Voice808Engine& engine) const noexcept;

    // Fire every event in the array, regardless of offset (used by
    // tests and by any caller that has already resolved timing).
    int dispatchAll (const Tr808TriggerEvent* events, int numEvents,
                     Voice808Engine& engine) const noexcept;
};

} // namespace tcs
