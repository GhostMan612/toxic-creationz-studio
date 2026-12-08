#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <tracktion_engine/tracktion_engine.h>

#include <deque>
#include <functional>
#include <map>
#include <vector>

namespace te = tracktion::engine;

class RecordingManager
{
public:
    explicit RecordingManager (te::Engine& targetEngine);
    ~RecordingManager();

    void setEdit (te::Edit* newEdit);

    // Input device enumeration
    juce::StringArray getAvailableAudioInputNames() const;
    juce::StringArray getAvailableMidiInputNames() const;
    juce::StringArray getAllInputOptions() const; // "None", "Virtual MIDI", Wave ins, MIDI ins

    // Track arming, monitoring & input routing (persisted on track->state)
    static bool isTrackArmed (const te::AudioTrack& track);
    static void setTrackArmed (te::Edit& edit, te::AudioTrack& track, bool armed, bool startTransaction = true);

    static bool isInputMonitorEnabled (const te::AudioTrack& track);
    static void setInputMonitorEnabled (te::Edit& edit, te::AudioTrack& track, bool enabled, bool startTransaction = true);

    static juce::String getTrackInputName (const te::AudioTrack& track);
    void setTrackInputName (te::Edit& edit, te::AudioTrack& track, const juce::String& inputName, bool startTransaction = true);
    void syncHardwareInputAssignments (te::Edit& edit);

    // Count-in (0 or 1 bar)
    static int getCountInBars (const te::Edit& edit);
    static void setCountInBars (te::Edit& edit, int bars);

    // Transport recording lifecycle
    bool startRecording (bool headlessVirtualOnly = false);
    int stopRecording (bool notifyListeners = true);
    bool isRecording() const noexcept { return recordingActive; }

    // Live MIDI capture for Virtual MIDI / MidiKeyboardDock during recording
    void captureLiveMidiMessage (const juce::MidiMessage& msg, double beatOverride = -1.0);
    int commitRetrospectiveMidi (te::Edit& targetEdit, int trackIndex = -1);
    int getRetrospectiveNoteCount() const noexcept { return static_cast<int> (retrospectiveNotes.size()); }

    // Non-destructive audio take writer & WaveAudioClip committer.
    // The buffer overload keeps the WHOLE take in RAM: a 10-minute stereo
    // take at 48 kHz is ~115 MB before the WAV write. Long / streamed takes
    // must use commitRecordedAudioTakeFromFile instead — it reads only the
    // WAV header (length + sample rate) and never loads audio bytes, so the
    // max in-RAM window is one drain chunk (4096 frames) on the streaming
    // side. The buffer overload stays for short smoke-test takes only.
    static bool commitRecordedAudioTake (te::Edit& edit,
                                         te::AudioTrack& track,
                                         const juce::AudioBuffer<float>& recordedBuffer,
                                         double sampleRate,
                                         double startBeat,
                                         const juce::File& takesDirectory,
                                         juce::File* outTakeFile = nullptr);

    // File-path commit (O-M5): inserts the wave clip + take-lane entry for a
    // WAV the caller already streamed to disk (Oboe input -> SPSC -> worker
    // accumulator). Validates the file exists and is a readable WAV, reads
    // only its header for the length, and shares the clip-insertion tail
    // with commitRecordedAudioTake. No audio bytes are loaded into RAM.
    // Returns false (and leaves the Edit untouched) when the file is
    // missing, unreadable, or has zero length.
    static bool commitRecordedAudioTakeFromFile (te::Edit& edit,
                                                 te::AudioTrack& track,
                                                 const juce::File& wavFile,
                                                 double startBeat,
                                                 juce::File* outTakeFile = nullptr);

    // Multi-take loop comping. Take lanes live in a TCS_TAKE_LANES child tree
    // on the track's ValueTree so they persist with the .tracktionedit file.
    struct TakeInfo
    {
        juce::String file;
        juce::String name;
        juce::String slate;
        double startBeat = 0.0;
        double endBeat = 0.0;
        bool active = false;
    };

    // Punch-and-roll / A/B/C audition helpers (WO-021).
    static void configurePunchAndRoll (double preRollSeconds = 3.0, double crossfadeMs = 15.0);
    static double getPunchPreRollSeconds() noexcept { return punchPreRollSeconds; }
    static double getPunchCrossfadeMs() noexcept { return punchCrossfadeMs; }

    static juce::File executePunchAndRollSplice (te::Edit& edit, te::AudioTrack& track,
                                                 const juce::File& priorWav, const juce::File& newTakeWav,
                                                 double punchTimeSeconds, double crossfadeMs,
                                                 const juce::File& outWav);
    static bool tagTakeSlate (te::Edit& edit, te::AudioTrack& track,
                              int takeIndex, const juce::String& slate);
    // T-09: the audition WAV is written at the takes' own sample rate,
    // not a hardcoded 44100.0 — takes recorded at 48 kHz were mislabelled
    // as 44.1 kHz. `outSampleRate` (when non-null) receives the rate the
    // file was actually written at, so the RPC can report it.
    static bool exportAbcAuditionString (te::AudioTrack& track,
                                         const std::vector<int>& takeIndices,
                                         double gapSeconds, const juce::File& outWav,
                                         bool monoMixdown = true,
                                         double* outSampleRate = nullptr);

    static juce::Array<TakeInfo> getTrackTakes (const te::AudioTrack& track);
    static bool addRecordedTake (te::Edit& edit, te::AudioTrack& track,
                                 const juce::File& wavFile, double startBeat, double endBeat,
                                 bool startTransaction = true);
    static bool selectActiveTake (te::Edit& edit, te::AudioTrack& track,
                                  int laneIndex, int takeIndex);
    static juce::File flattenCompToClip (te::Edit& edit, te::AudioTrack& track,
                                         double startBeat, double endBeat,
                                         double crossfadeMs, int laneIndex = -1);

    std::function<void (const juce::String& /*status*/)> onRecordingStateChanged;

private:
    struct PendingMidiNote
    {
        int pitch = 60;
        int velocity = 100;
        double startBeat = 0.0;
        double endBeat = 0.5;
    };

    static inline const juce::Identifier armedProp        { "tcsRecordArmed" };
    static inline const juce::Identifier inputMonitorProp { "tcsInputMonitor" };
    static inline const juce::Identifier inputDeviceProp  { "tcsInputDevice" };
    static inline const juce::Identifier countInProp      { "tcsCountInBars" };

    static inline const juce::Identifier takeLanesTree    { "TCS_TAKE_LANES" };
    static inline const juce::Identifier takeLaneTree     { "TAKE_LANE" };
    static inline const juce::Identifier takeTree         { "TAKE" };
    static inline const juce::Identifier takeFileProp     { "file" };
    static inline const juce::Identifier takeNameProp     { "name" };
    static inline const juce::Identifier takeStartProp    { "startBeat" };
    static inline const juce::Identifier takeEndProp      { "endBeat" };
    static inline const juce::Identifier takeActiveProp   { "activeTake" };
    static inline const juce::Identifier takeSlateProp    { "slate" };

    static inline double punchPreRollSeconds = 3.0;
    static inline double punchCrossfadeMs = 15.0;

    te::Engine& engine;
    te::Edit* edit = nullptr;
    bool recordingActive = false;
    double recordStartBeat = 0.0;

    std::map<int, PendingMidiNote> activeNotesByPitch;
    std::vector<PendingMidiNote> completedNotes;
    std::map<int, PendingMidiNote> retroActiveByPitch;
    std::deque<PendingMidiNote> retrospectiveNotes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecordingManager)
};
