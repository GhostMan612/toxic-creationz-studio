#include "DawIpcServer.h"

#include "AudioToMidiTranscriber.h"
#include "AutomationManager.h"
#include "ExportPathGuard.h"
#include "HardwareRackPlugins.h"
#include "LoudnessMeter.h"
#include "VocalSpecAnalyzer.h"
#include "MixdownExporter.h"
#include "PluginPresetManager.h"
#include "SidechainCompressorPlugin.h"
#include "GameAssetExporter.h"
#include "MusicTheoryEngine.h"
#include "GhostBrain.h"
#include "GhostKnowledge.h"
#include "RpgSoundboardPlugin.h"
#include "UiSoundService.h"
#include "GuitarTabSolver.h"
#include "GuitarPedalPlugins.h"
#include "MixerComponent.h"
#include "SfxForgeEngine.h"
#include "VocalChannelPlugin.h"
#include "VocalPitchTunerPlugins.h"
#include "WaveformEditorComponent.h"
#include "FxFingerprintAnalyzer.h"
#include "MixCdBlender.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <utility>
#include <vector>

namespace
{
// Q-01 (recon6-auth): per-launch loopback token design — FLAG FOR GLENN'S
// REVIEW (see also the [DAW_IPC] handshake print in startListening()).
//
// The DAW mints one random 256-bit token per listen session, keeps it only
// in memory, and requires it as the first frame on every IPC connection.
// The bridge learns the token in one of two ways, in this order:
//   1. TCS_DAW_IPC_TOKEN set in the environment before the DAW starts — the
//      DAW uses that value verbatim, so a launcher script (or one shell
//      that starts both processes) can pre-share it. This is the reliable
//      path for a GUI launch, where the DAW has no visible console.
//   2. Otherwise the DAW generates the token and prints it once on stdout
//      as "[DAW_IPC] listening ... token=<hex> scope=<scope>"; a console
//      launcher can capture that line and hand it to the bridge.
// There is deliberately NO on-disk token file (a file would outlive the
// launch and widen the secret's lifetime) and NO in-app token display yet:
// a GUI double-click launch currently has no way to show the operator the
// token, so until Glenn picks a UI surface (status bar / settings panel)
// the env-var flow is the supported GUI path. Printing the token to stdout
// means it can land in console logs for that one launch; that is accepted
// because the token dies with the process and is loopback-only. If Glenn
// prefers a different handoff (e.g. an in-app display, or a per-client
// token minted after an operator confirmation), the generation site is
// startListening() and the check site is authenticateConnection().
juce::String generateSessionToken()
{
    // 256 bits drawn straight from the OS-backed random_device
    // (BCryptGenRandom under MSVC): one byte per draw, no PRNG seeding
    // involved, so the token space is the full 2^256.
    std::random_device rd;
    static constexpr char hexDigits[] = "0123456789abcdef";
    juce::String token;
    token.preallocateBytes (64);
    for (int i = 0; i < 32; ++i)
    {
        const auto byte = static_cast<std::uint8_t> (rd());
        token += hexDigits[(byte >> 4) & 0xf];
        token += hexDigits[byte & 0xf];
    }
    return token;
}

std::optional<DawIpcServer::Scope> scopeFromName (const juce::String& name)
{
    const auto lower = name.trim().toLowerCase();
    if (lower == "read_only" || lower == "readonly" || lower == "read-only")
        return DawIpcServer::Scope::ReadOnly;
    if (lower == "mutate")
        return DawIpcServer::Scope::Mutate;
    if (lower == "destructive")
        return DawIpcServer::Scope::Destructive;
    return std::nullopt;
}

juce::String scopeName (DawIpcServer::Scope scope)
{
    switch (scope)
    {
        case DawIpcServer::Scope::ReadOnly:    return "read_only";
        case DawIpcServer::Scope::Mutate:      return "mutate";
        case DawIpcServer::Scope::Destructive: return "destructive";
    }
    return "read_only";
}

std::vector<int> getScaleIntervals (const juce::String& rawScale, bool allowPentatonic)
{
    const auto s = rawScale.trim().toLowerCase();
    if (s == "major" || s == "ionian")
        return { 0, 2, 4, 5, 7, 9, 11 };
    if (s == "dorian")
        return { 0, 2, 3, 5, 7, 9, 10 };
    if (s == "phrygian")
        return { 0, 1, 3, 5, 7, 8, 10 };
    if (allowPentatonic && (s == "pentatonic_minor" || s == "minor_pentatonic"))
        return { 0, 3, 5, 7, 10 };
    if (s == "minor" || s == "natural_minor" || s == "aeolian")
        return { 0, 2, 3, 5, 7, 8, 10 };
    return {};
}

bool parseRomanChordToken (const juce::String& rawToken,
                           int keyPc,
                           const std::vector<int>& scale,
                           std::vector<int>& outPitchClasses)
{
    outPitchClasses.clear();
    if (scale.size() < 7)
        return false;

    juce::String t = rawToken.trim();
    if (t.isEmpty())
        return false;

    int accidental = 0;
    while (t.startsWithChar ('b') || t.startsWithChar ('#'))
    {
        accidental += (t[0] == 'b') ? -1 : 1;
        t = t.substring (1);
    }

    int len = 0;
    while (len < t.length())
    {
        const auto ch = juce::CharacterFunctions::toUpperCase (t[len]);
        if (ch == 'I' || ch == 'V')
            ++len;
        else
            break;
    }

    if (len == 0)
        return false;

    const auto romanPart = t.substring (0, len);
    const auto romanUpper = romanPart.toUpperCase();
    int degree = -1;
    if (romanUpper == "I")        degree = 0;
    else if (romanUpper == "II")  degree = 1;
    else if (romanUpper == "III") degree = 2;
    else if (romanUpper == "IV")  degree = 3;
    else if (romanUpper == "V")   degree = 4;
    else if (romanUpper == "VI")  degree = 5;
    else if (romanUpper == "VII") degree = 6;
    else                          return false;

    const auto suffix = t.substring (len).trim().toLowerCase();
    const bool isLower = (romanPart == romanPart.toLowerCase());

    const int rootPc = (keyPc + scale[static_cast<size_t> (degree)] + accidental + 120) % 12;
    int thirdInterval = ((scale[static_cast<size_t> ((degree + 2) % 7)] + (degree + 2 >= 7 ? 12 : 0))
                         - scale[static_cast<size_t> (degree)]);
    int fifthInterval = ((scale[static_cast<size_t> ((degree + 4) % 7)] + (degree + 4 >= 7 ? 12 : 0))
                         - scale[static_cast<size_t> (degree)]);

    if (isLower && thirdInterval > 3)
        thirdInterval = 3;
    else if (! isLower && thirdInterval < 4 && ! suffix.contains ("dim"))
        thirdInterval = 4;

    if (suffix.contains ("dim"))
    {
        thirdInterval = 3;
        fifthInterval = 6;
    }

    outPitchClasses.push_back (rootPc);
    outPitchClasses.push_back ((rootPc + thirdInterval) % 12);
    outPitchClasses.push_back ((rootPc + fifthInterval) % 12);

    if (suffix.contains ("maj7"))
        outPitchClasses.push_back ((rootPc + 11) % 12);
    else if (suffix.contains ("m7") || suffix.contains ("7"))
    {
        if (suffix.contains ("m7"))
            outPitchClasses[1] = (rootPc + 3) % 12;
        outPitchClasses.push_back ((rootPc + 10) % 12);
    }

    return true;
}

std::vector<int> buildVoicedChord (const std::vector<int>& pcs,
                                   int baseOctaveMidi,
                                   const std::vector<int>& prevNotes,
                                   bool voiceLead)
{
    std::vector<int> baseNotes;
    baseNotes.reserve (pcs.size());

    for (size_t i = 0; i < pcs.size(); ++i)
    {
        int midi = baseOctaveMidi + pcs[i];
        while (midi < baseOctaveMidi)
            midi += 12;
        if (i > 0 && midi <= baseNotes.back())
            midi += 12;
        baseNotes.push_back (juce::jlimit (24, 96, midi));
    }

    if (! voiceLead || prevNotes.empty() || baseNotes.empty())
        return baseNotes;

    int prevSum = 0;
    for (int n : prevNotes)
        prevSum += n;
    const double prevCentroid = static_cast<double> (prevSum) / static_cast<double> (prevNotes.size());

    // Generate compact inversions by octave-shifting each tone around prevCentroid.
    std::vector<int> best = baseNotes;
    double bestCost = 1.0e9;

    const int nTones = static_cast<int> (baseNotes.size());
    std::vector<std::vector<int>> candidates (static_cast<size_t> (nTones));
    for (int t = 0; t < nTones; ++t)
    {
        const int pc = baseNotes[static_cast<size_t> (t)] % 12;
        for (int oct = 2; oct <= 6; ++oct)
        {
            const int note = oct * 12 + pc;
            if (note >= 36 && note <= 88)
                candidates[static_cast<size_t> (t)].push_back (note);
        }
    }

    std::vector<int> cur (static_cast<size_t> (nTones), 60);
    auto search = [&] (auto& self, int idx) -> void
    {
        if (idx == nTones)
        {
            auto sorted = cur;
            std::sort (sorted.begin(), sorted.end());
            if (sorted.back() - sorted.front() > 16)
                return;

            double motion = 0.0;
            double curSum = 0.0;
            for (int i = 0; i < nTones; ++i)
            {
                const int ref = prevNotes[static_cast<size_t> (std::min (i, static_cast<int> (prevNotes.size()) - 1))];
                motion += std::abs (sorted[static_cast<size_t> (i)] - ref);
                curSum += sorted[static_cast<size_t> (i)];
            }
            const double centroidDiff = std::abs ((curSum / nTones) - prevCentroid);
            const double totalCost = motion + 0.35 * centroidDiff;
            if (totalCost < bestCost)
            {
                bestCost = totalCost;
                best = sorted;
            }
            return;
        }

        for (int note : candidates[static_cast<size_t> (idx)])
        {
            cur[static_cast<size_t> (idx)] = note;
            self (self, idx + 1);
        }
    };

    search (search, 0);
    return best;
}

int snapMidiPitchToScale (int pitch, int keyPc, const std::vector<int>& scale)
{
    auto isInScale = [&] (int p)
    {
        const int rel = ((p - keyPc) % 12 + 12) % 12;
        return std::find (scale.begin(), scale.end(), rel) != scale.end();
    };

    if (isInScale (pitch))
        return pitch;

    for (int d = 1; d <= 6; ++d)
    {
        if (pitch - d >= 0 && isInScale (pitch - d))
            return pitch - d; // tie-break downward
        if (pitch + d <= 127 && isInScale (pitch + d))
            return pitch + d;
    }

    return pitch;
}

//==============================================================================
// RPC export guard (recon6 Q-02 + Q-03). The currently-open project file
// and the roots an RPC export may land under, read through the callbacks
// MainComponent wires (see DawIpcServer.h). Unset callbacks mean "no
// project context": the guard then enforces the extension + project-file
// checks only, and accepts any other location — the pre-recon6 behaviour.
//==============================================================================
juce::File getRpcProjectFile (const std::function<juce::File()>& callback)
{
    return callback ? callback() : juce::File();
}

juce::Array<juce::File> getRpcExportRoots (const juce::File& projectFile,
                                          const std::function<juce::File()>& takesCallback)
{
    juce::Array<juce::File> roots;

    // The project directory: exports of the open session belong with it.
    if (projectFile != juce::File())
        roots.add (projectFile.getParentDirectory());

    // The session Takes directory: the server's own bounce/stem area.
    if (takesCallback)
    {
        const auto takes = takesCallback();
        if (takes != juce::File())
            roots.add (takes);
    }

    return roots;
}
} // namespace

DawIpcServer::DawIpcServer (RiffLibrary& targetRiffLibrary,
                            RecordingManager& targetRecordingManager)
    : juce::Thread ("DawIpcServer"),
      riffLibrary (targetRiffLibrary),
      recordingManager (targetRecordingManager)
{
}

DawIpcServer::~DawIpcServer()
{
    stopListening();
    setEdit (nullptr);
}

void DawIpcServer::setEdit (te::Edit* newEdit)
{
    edit = newEdit;
    // Q-10: keep the socket-thread-visible mirror in step so the ping fast
    // path can answer edit_loaded without touching the Edit pointer.
    editLoaded.store (newEdit != nullptr, std::memory_order_release);
}

bool DawIpcServer::startListening (int listenPort, std::optional<Scope> sessionScopeOverride)
{
    stopListening();

    if (! serverSocket.createListener (listenPort, "127.0.0.1"))
        return false;

    // Q-01: mint the per-listen-session loopback token before the listener
    // thread starts. TCS_DAW_IPC_TOKEN pre-shares it (a launcher sets the
    // same value for the bridge); otherwise generate a fresh random token.
    // A pre-shared token shorter than 16 chars is too weak to honour, so it
    // is ignored with a warning and a generated token is used instead.
    const auto envToken = juce::SystemStats::getEnvironmentVariable ("TCS_DAW_IPC_TOKEN", "").trim();
    if (envToken.length() >= 16)
    {
        sessionToken = envToken;
    }
    else
    {
        if (envToken.isNotEmpty())
            std::cerr << "[DAW_IPC] TCS_DAW_IPC_TOKEN is shorter than 16 characters; ignoring it" << std::endl;

        sessionToken = generateSessionToken();
    }

    // Scope the token is issued with: explicit caller wins, else
    // TCS_DAW_IPC_SCOPE, else read_only (the safest default).
    if (sessionScopeOverride.has_value())
    {
        sessionScope = *sessionScopeOverride;
    }
    else
    {
        const auto envScope = juce::SystemStats::getEnvironmentVariable ("TCS_DAW_IPC_SCOPE", "").trim();
        if (envScope.isNotEmpty())
        {
            if (const auto parsed = scopeFromName (envScope))
            {
                sessionScope = *parsed;
            }
            else
            {
                std::cerr << "[DAW_IPC] TCS_DAW_IPC_SCOPE has unknown value '" << envScope
                          << "'; falling back to read_only" << std::endl;
                sessionScope = Scope::ReadOnly;
            }
        }
        else
        {
            sessionScope = Scope::ReadOnly;
        }
    }

    // Q-01 handshake: one stdout line carrying the token, so a console
    // launcher can capture it and hand it to the bridge. See the design
    // flag at generateSessionToken() — Glenn's call whether this handoff
    // (env-var pre-share / stdout line) is the final shape.
    std::cout << "[DAW_IPC] listening on 127.0.0.1:" << listenPort
              << " token=" << sessionToken
              << " scope=" << scopeName (sessionScope) << std::endl;

    // A-m4: reset the flag's VALUE, never replace the shared_ptr — a lambda
    // posted under a previous listen session holds this same object, so a
    // swapped pointer would leave it checking a stale flag that stopListening()
    // never clears. The flag object is created once (see DawIpcServer.h) and
    // lives as long as the server.
    if (aliveFlag != nullptr)
        aliveFlag->store (true, std::memory_order_release);
    boundPort.store (listenPort, std::memory_order_release);
    listening.store (true, std::memory_order_release);

    startThread();

    return true;
}

void DawIpcServer::stopListening()
{
    if (aliveFlag != nullptr)
        aliveFlag->store (false, std::memory_order_release);

    signalThreadShouldExit();
    listening.store (false, std::memory_order_release);
    serverSocket.close();

    {
        std::lock_guard<std::mutex> lock (queueMutex);

        while (! pendingQueue.empty())
        {
            pendingQueue.front().responsePromise->set_value (
                makeErrorResponse (juce::var(), -32001, "IPC server shutting down"));
            pendingQueue.pop_front();
        }
    }

    stopThread (2000);

    boundPort.store (0, std::memory_order_release);

    // Q-01: the token dies with the listen session. Cleared only after the
    // listener thread has joined, so no in-flight connection can observe a
    // half-cleared token.
    sessionToken.clear();
    sessionScope = Scope::ReadOnly;
}

void DawIpcServer::run()
{
    while (! threadShouldExit())
    {
        const int ready = serverSocket.waitUntilReady (true, 200);

        if (threadShouldExit())
            break;

        if (ready <= 0)
            continue;

        std::unique_ptr<juce::StreamingSocket> client (serverSocket.waitForNextConnection());

        if (client != nullptr)
            handleClient (*client);
    }
}

void DawIpcServer::handleClient (juce::StreamingSocket& client)
{
    // Q-01: the first frame on every connection is the auth frame. No token
    // (or a wrong token / an unknown scope) ends the connection after one
    // -32001 error frame; the connection never reaches the RPC loop.
    const auto connectionScope = authenticateConnection (client);

    if (! connectionScope.has_value())
        return;

    juce::MemoryBlock lineBuffer;
    char ch = 0;
    bool requestInFlight = false;
    auto lastActivityMs = juce::Time::getMillisecondCounterHiRes();

    while (! threadShouldExit() && client.isConnected())
    {
        const int ready = client.waitUntilReady (true, 200);

        if (threadShouldExit())
            break;

        if (ready < 0)
            break;

        if (ready == 0)
        {
            // Q-01: 30 s idle timeout. A connection that sent nothing for
            // 30 s is dropped. A request already dispatched keeps the
            // connection alive until its reply is written, so a 30 s render
            // cannot be cut off by the same timeout that guards idleness.
            if (! requestInFlight
                && juce::Time::getMillisecondCounterHiRes() - lastActivityMs > idleTimeoutMs)
                break;

            continue;
        }

        const int bytesRead = client.read (&ch, 1, false);

        if (bytesRead <= 0)
            break;

        lastActivityMs = juce::Time::getMillisecondCounterHiRes();

        if (ch == '\n')
        {
            const auto rawJson = juce::String::fromUTF8 (
                static_cast<const char*> (lineBuffer.getData()),
                static_cast<int> (lineBuffer.getSize())).trim();

            lineBuffer.reset();

            if (rawJson.isNotEmpty())
            {
                // Q-10: socket-thread ping — a health probe must answer even
                // while the message thread is wedged in a render (Q-07), so
                // a daw.ping frame never enters the queue. Anything else, or
                // an unparsable frame, takes the normal path below. The
                // audit line is appended here too (Q-09: every RPC logs
                // one line); the append is mutex-guarded and bounded, and
                // the socket thread is not the audio thread.
                juce::var probe;
                if (juce::JSON::parse (rawJson, probe).wasOk() && probe.isObject()
                    && probe.getProperty ("method", "").toString() == "daw.ping")
                {
                    const auto pingResponse = buildPingResponse (probe.getProperty ("id", juce::var())) + "\n";
                    appendAuditLogLine ("daw.ping", "{}", "ok");
                    client.write (pingResponse.toRawUTF8(),
                                  static_cast<int> (pingResponse.getNumBytesAsUTF8()));
                    lastActivityMs = juce::Time::getMillisecondCounterHiRes();
                    continue;
                }

                requestInFlight = true;
                const auto responseJson = enqueueAndWaitForMessageThread (rawJson, *connectionScope) + "\n";
                requestInFlight = false;

                client.write (responseJson.toRawUTF8(),
                              static_cast<int> (responseJson.getNumBytesAsUTF8()));
                lastActivityMs = juce::Time::getMillisecondCounterHiRes();
            }
        }
        else if (ch != '\r')
        {
            if (lineBuffer.getSize() >= maxJsonFrameBytes)
            {
                const auto errJson = makeErrorResponse (juce::var(), -32600, "JSON-RPC frame exceeds 4 MiB limit") + "\n";
                client.write (errJson.toRawUTF8(), static_cast<int> (errJson.getNumBytesAsUTF8()));
                lineBuffer.reset();
                break;
            }

            lineBuffer.append (&ch, 1);
        }
    }
}

bool DawIpcServer::readFramedLine (juce::StreamingSocket& client, juce::String& outLine, double timeoutMs)
{
    juce::MemoryBlock lineBuffer;
    char ch = 0;
    const auto deadlineMs = juce::Time::getMillisecondCounterHiRes() + timeoutMs;

    while (! threadShouldExit() && client.isConnected())
    {
        const int ready = client.waitUntilReady (true, 200);

        if (threadShouldExit())
            return false;

        if (ready < 0)
            return false;

        if (ready == 0)
        {
            if (juce::Time::getMillisecondCounterHiRes() > deadlineMs)
                return false;

            continue;
        }

        if (client.read (&ch, 1, false) <= 0)
            return false;

        if (ch == '\n')
        {
            outLine = juce::String::fromUTF8 (
                static_cast<const char*> (lineBuffer.getData()),
                static_cast<int> (lineBuffer.getSize())).trim();
            return true;
        }

        if (ch != '\r')
        {
            if (lineBuffer.getSize() >= maxJsonFrameBytes)
                return false;

            lineBuffer.append (&ch, 1);
        }
    }

    return false;
}

std::optional<DawIpcServer::Scope> DawIpcServer::authenticateConnection (juce::StreamingSocket& client)
{
    const auto sendAuthFailure = [&client] (const juce::String& message)
    {
        const auto errJson = makeErrorResponse (juce::var(), -32001, message) + "\n";
        client.write (errJson.toRawUTF8(), static_cast<int> (errJson.getNumBytesAsUTF8()));
    };

    juce::String authLine;

    // The auth frame itself is subject to the idle timeout: a client that
    // connects and sends nothing is dropped after 30 s, not held forever.
    if (! readFramedLine (client, authLine, idleTimeoutMs))
        return std::nullopt;

    juce::var parsed;

    if (juce::JSON::parse (authLine, parsed).failed() || ! parsed.isObject())
    {
        sendAuthFailure ("IPC authentication failed: first frame must be a JSON object with an \"auth\" token");
        return std::nullopt;
    }

    const juce::String presented = parsed.getProperty ("auth", "").toString();

    if (presented.isEmpty() || presented != sessionToken)
    {
        sendAuthFailure ("IPC authentication failed: unknown or missing token");
        return std::nullopt;
    }

    const auto claimed = scopeFromName (parsed.getProperty ("scope", "read_only").toString());

    if (! claimed.has_value())
    {
        sendAuthFailure ("IPC authentication failed: unknown scope");
        return std::nullopt;
    }

    // Effective scope is the lesser of the issued scope and the claimed
    // scope: a client may always restrict itself, never escalate past what
    // the token was issued with.
    return static_cast<Scope> (std::min (static_cast<int> (*claimed),
                                          static_cast<int> (sessionScope)));
}

bool DawIpcServer::isReadOnlyIpcMethod (const juce::String& method)
{
    // Conservative allowlist: only methods verified to read state without
    // mutating the Edit, writing a file, or touching app settings. Anything
    // not listed here requires at least MUTATE scope.
    static const char* const readOnlyMethods[] = {
        "daw.get_state",
        "midi.get_notes",
        "rack.get_state",
        "recording.list_inputs",
        "automation.get_points",
        "audio.analyze_vo_specs",
        "audio.analyze_fx_chain",
        "audio.get_clip_info",
        "guitar.solve_tab",
        "ghost.ask",
        "ghost.get_state",
        "theory.get_catalog",
        "rpg.get_state",
        "drum808.get_pattern",
        "vo.get_script_state",
        "soundboard.get_state",
        "session.get_status",
        // Q-10: the health probe is a pure read; the wrapper answers it
        // before the scope check, and this entry documents it as read-only.
        "daw.ping",
    };

    for (const auto* name : readOnlyMethods)
        if (method == name)
            return true;

    return false;
}

juce::String DawIpcServer::enqueueAndWaitForMessageThread (const juce::String& rawJson, Scope connectionScope)
{
    auto promise = std::make_shared<std::promise<juce::String>>();
    auto future  = promise->get_future();

    {
        std::lock_guard<std::mutex> lock (queueMutex);
        pendingQueue.push_back ({ rawJson, promise, connectionScope });
    }

    // A-m4: the alive flag is captured BY VALUE as a shared_ptr (never reached
    // via `this`), and it is checked before any member is touched. This is
    // sound only together with the two ordering guarantees it rests on:
    // (1) startListening() never replaces the flag object, so no posted lambda
    // can hold a stale flag; (2) the destructor calls stopListening() — which
    // stores false into this same flag — before any member is destroyed, and
    // both the lambda and the destruction run on the message thread, so a
    // lambda that observed `true` cannot interleave with destruction.
    const auto flag = aliveFlag;
    juce::MessageManager::callAsync ([this, flag]
    {
        if (flag != nullptr && flag->load (std::memory_order_acquire))
            servicePendingRequestsOnMessageThread();
    });

    // Per-method wait: long-running audio operations (mixdown rendering and
    // synchronous YIN transcription on large stems) get extended budgets,
    // while every other method keeps the 2.5 s budget so a hung message
    // thread fails fast.
    int timeoutMs = 2500;

    {
        juce::var parsed;

        if (juce::JSON::parse (rawJson, parsed).wasOk())
        {
            const auto reqMethod = parsed.getProperty ("method", "").toString();

            if (reqMethod == "audio.export_wav")
                timeoutMs = 30000;
            else if (reqMethod == "audio.transcribe_to_midi")
                timeoutMs = 15000;
            else if (reqMethod == "mixer.auto_balance_lufs" || reqMethod == "arrangement.duplicate_section")
                timeoutMs = 10000;
            else if (reqMethod == "recording.comp_takes")
                timeoutMs = 15000;
            else if (reqMethod == "recording.punch_and_roll" || reqMethod == "recording.export_abc_audition")
                timeoutMs = 15000;
            // Audit A-m3: stem bounces and clip bounces render on the pool
            // with a 30 s handler-side wait, so they get the same synchronous
            // reply budget as exports (previously 2.5 s: the client timed
            // out while the render still ran).
            // Recon 6 (Q-07 / C-02): "ghost.ask" joins the 30 s budget.
            // C-02 is Glenn's documented decision: 30 s, not the 2.5 s
            // default the design document suggests. The Python side matches
            // (mcp/mcp_guards.py RPC_BUDGETS["ghost.ask"] == 30.0).
            else if (reqMethod == "track.bounce_to_stem" || reqMethod == "audio.process_clip"
                     || reqMethod == "ghost.ask")
                timeoutMs = 30000;
            else if (reqMethod == "game.forge_sfx_batch" || reqMethod == "audio.export_seamless_loop"
                     || reqMethod == "game.export_adaptive_stems" || reqMethod == "game.process_vox_barks"
                     || reqMethod == "game.export_godot_pack" || reqMethod == "midi.generate_song_arrangement"
                     || reqMethod == "mixcd.render_blend")
                timeoutMs = 30000;
            // Recon 6 (Q-07 Step 1, coordinator completion): the two analyze
            // legs were still at 2.5 s while the Python budget table already
            // granted them 15 s — the server errored before the client budget
            // ever mattered. 15 s here matches mcp/mcp_guards.py.
            else if (reqMethod == "audio.analyze_vo_specs" || reqMethod == "audio.analyze_fx_chain")
                timeoutMs = 15000;
        }
    }

    if (future.wait_for (std::chrono::milliseconds (timeoutMs)) == std::future_status::ready)
        return future.get();

    return makeErrorResponse (juce::var(), -32000, "DAW message thread timeout");
}

void DawIpcServer::servicePendingRequestsOnMessageThread()
{
    for (;;)
    {
        PendingRpcRequest req;

        {
            std::lock_guard<std::mutex> lock (queueMutex);

            if (pendingQueue.empty())
                break;

            req = std::move (pendingQueue.front());
            pendingQueue.pop_front();
        }

        req.responsePromise->set_value (executeJsonRpcOnMessageThread (req.rawJson, req.connectionScope));
    }
}

juce::String DawIpcServer::executeJsonRpcOnMessageThread (const juce::String& rawJson)
{
    // Trusted in-process callers (e.g. the --smoke-test) are the DAW itself,
    // not a socket client, so no scope applies.
    return executeJsonRpcOnMessageThread (rawJson, Scope::Destructive);
}

juce::String DawIpcServer::executeJsonRpcOnMessageThread (const juce::String& rawJson, Scope connectionScope)
{
    // Q-10: the ping fallback — a ping that reaches the message thread
    // (in-process callers, e.g. the --smoke-test, which call the public
    // overload directly) is answered here, before the edit gate. Socket
    // clients take the fast path in handleClient and never reach this.
    juce::var probe;
    if (juce::JSON::parse (rawJson, probe).wasOk() && probe.isObject()
        && probe.getProperty ("method", "").toString() == "daw.ping")
    {
        const auto response = buildPingResponse (probe.getProperty ("id", juce::var()));
        appendAuditLogLine ("daw.ping", "{}", "ok");
        return response;
    }

    const auto response = executeJsonRpcOnMessageThreadImpl (rawJson, connectionScope);

    // Q-09: one audit line per RPC. The method/params are re-read from the
    // frame (cheap parse, no Edit access); an unparsable frame logs as such.
    juce::var parsed;
    juce::String method;
    juce::String summary;
    if (juce::JSON::parse (rawJson, parsed).wasOk() && parsed.isObject())
    {
        method = parsed.getProperty ("method", "").toString();
        summary = auditParamsSummary (parsed.getProperty ("params", juce::var()));
    }
    appendAuditLogLine (method.isNotEmpty() ? method : "(unparsable)", summary, auditOutcome (response));
    return response;
}

juce::String DawIpcServer::executeJsonRpcOnMessageThreadImpl (const juce::String& rawJson, Scope connectionScope)
{
    juce::var parsed;

    const auto parseRes = juce::JSON::parse (rawJson, parsed);

    if (parseRes.failed() || ! parsed.isObject())
        return makeErrorResponse (juce::var(), -32700, "Parse error");

    const juce::var id        = parsed.getProperty ("id", juce::var());
    const juce::String method = parsed.getProperty ("method", "").toString();
    const juce::var params    = parsed.getProperty ("params", juce::var());

    if (method.isEmpty())
        return makeErrorResponse (id, -32600, "Invalid Request: missing method");

    // Q-01/P-01: the read-only line is enforced here, on the message thread,
    // from the scope the connection authenticated with — never from anything
    // the client claims per request.
    if (connectionScope == Scope::ReadOnly && ! isReadOnlyIpcMethod (method))
        return makeErrorResponse (id, -32001,
                                  "IPC scope 'read_only' does not permit method '" + method + "'");

    if (edit == nullptr)
        return makeErrorResponse (id, -32002, "No active Edit loaded");

    try
    {
        return dispatchMethod (id, method, params);
    }
    catch (const std::exception& e)
    {
        return makeErrorResponse (id, -32603, e.what());
    }
    catch (...)
    {
        return makeErrorResponse (id, -32603, "Internal RPC error");
    }
}

//==============================================================================
// Q-09 / Q-10: RPC audit log + daw.ping
//==============================================================================
juce::String DawIpcServer::buildPingResponse (const juce::var& id)
{
    int pending = 0;
    {
        std::lock_guard<std::mutex> lock (queueMutex);
        pending = static_cast<int> (pendingQueue.size());
    }

    // Q-10: the app version as the binary reports it
    // (JUCE_APPLICATION_VERSION_STRING, currently 0.1.0 — see W-02);
    // "unknown" when no app instance exists (never in the DAW itself).
    // JUCE_APPLICATION_VERSION_STRING is NOT used here: it is defined only
    // for the AIDAW target, and this file also compiles into tcs_core.
    juce::String version = "unknown";
    if (auto* app = juce::JUCEApplicationBase::getInstance())
        version = app->getApplicationVersion();

    auto* res = new juce::DynamicObject();
    res->setProperty ("ok", true);
    res->setProperty ("listening", isListening());
    res->setProperty ("edit_loaded", editLoaded.load (std::memory_order_acquire));
    res->setProperty ("pending_requests", pending);
    res->setProperty ("version", version);
    return makeResultResponse (id, juce::var (res));
}

juce::String DawIpcServer::auditParamsSummary (const juce::var& params)
{
    if (! params.isObject())
        return juce::JSON::toString (params).substring (0, 128);

    juce::StringArray parts;
    if (auto* obj = params.getDynamicObject())
    {
        for (const auto& prop : obj->getProperties())
        {
            const auto key = prop.name.toString();
            const auto lower = key.toLowerCase();
            // Q-09: never log a secret-bearing value. The DAW side takes no
            // API key today, but a future method (or a raw TCP caller) could
            // pass one — redact by key name, not by method.
            if (lower.contains ("key") || lower.contains ("token")
                || lower.contains ("secret") || lower.contains ("password"))
            {
                parts.add (key + "=<redacted>");
                continue;
            }
            auto value = juce::JSON::toString (prop.value);
            if (value.length() > 64)
                value = value.substring (0, 64) + "...";
            parts.add (key + "=" + value);
        }
    }
    return parts.joinIntoString (", ").substring (0, 512);
}

juce::String DawIpcServer::auditOutcome (const juce::String& responseJson)
{
    juce::var parsed;
    if (juce::JSON::parse (responseJson, parsed).failed() || ! parsed.isObject())
        return "unparsable";
    if (auto* err = parsed.getProperty ("error", juce::var()).getDynamicObject())
        return "error " + juce::String (static_cast<int> (err->getProperty ("code")));
    return parsed.hasProperty ("result") ? "ok" : "unknown";
}

void DawIpcServer::appendAuditLogLine (const juce::String& method, const juce::String& paramsSummary,
                                       const juce::String& outcome)
{
    if (! getAuditLogDirectoryCallback)
        return;

    const auto dir = getAuditLogDirectoryCallback();
    if (dir == juce::File())
        return;

    std::lock_guard<std::mutex> lock (auditLogMutex);
    dir.createDirectory();
    const auto logFile = dir.getChildFile ("ipc-audit.log");

    // Q-09: rotate at 1 MiB instead of growing unboundedly; the previous
    // generation is kept as ipc-audit.log.1, older generations are dropped.
    static constexpr juce::int64 maxAuditLogBytes = 1024 * 1024;
    if (logFile.existsAsFile() && logFile.getSize() > maxAuditLogBytes)
    {
        const auto rotated = dir.getChildFile ("ipc-audit.log.1");
        rotated.deleteFile();
        logFile.moveFileTo (rotated);
    }

    const auto line = juce::Time::getCurrentTime().toISO8601 (true) + " " + method
                    + (paramsSummary.isNotEmpty() ? " " + paramsSummary : juce::String())
                    + " -> " + outcome + "\n";
    logFile.appendText (line);
}

int DawIpcServer::getInsertIndexBeforeTerminalPlugins (te::AudioTrack& track)
{
    return AutomationManager::getInsertIndexBeforeTerminalPlugins (track);
}

// Live session snapshot for the Ghost LLM prompt, mirroring
// GhostTutorComponent::sessionSnapshot().
juce::String DawIpcServer::ghostSessionSnapshot() const
{
    if (edit == nullptr)
        return "No session loaded.";
    juce::String names;
    for (auto* track : te::getAudioTracks (*edit))
    {
        if (names.isNotEmpty())
            names << ", ";
        names << track->getName();
    }
    const double bpm = edit->tempoSequence.getTempo (0)->getBpm();
    return "tracks=" + juce::String (te::getAudioTracks (*edit).size()) + " [" + names
         + "] bpm=" + juce::String (bpm, 1);
}

namespace
{
// WO-040: finds the TR-808 on a track, whether it sits directly in the track's
// plugin list or inside one of its rack instances.
Tr808DrumPlugin* findTr808OnTrack (te::AudioTrack& track)
{
    for (auto* p : track.pluginList)
    {
        if (auto* drum = dynamic_cast<Tr808DrumPlugin*> (p))
            return drum;

        if (auto* rackInstance = dynamic_cast<te::RackInstance*> (p))
            if (rackInstance->type != nullptr)
                for (auto* rackPlugin : rackInstance->type->getPlugins())
                    if (auto* drum = dynamic_cast<Tr808DrumPlugin*> (rackPlugin))
                        return drum;
    }

    return nullptr;
}
} // namespace

juce::String DawIpcServer::dispatchMethod (const juce::var& id,
                                           const juce::String& method,
                                           const juce::var& params)
{
    // 1. daw.get_state (read-only)
    if (method == "daw.get_state")
    {
        auto* root = new juce::DynamicObject();

        const auto posTime   = edit->getTransport().getPosition();
        const auto loopRange = edit->getTransport().getLoopRange();

        root->setProperty ("bpm", edit->tempoSequence.getTempo (0)->getBpm());
        root->setProperty ("is_playing", edit->getTransport().isPlaying());
        root->setProperty ("is_recording", recordingManager.isRecording() || edit->getTransport().isRecording());
        root->setProperty ("position_seconds", posTime.inSeconds());
        root->setProperty ("position_beats", edit->tempoSequence.toBeats (posTime).inBeats());
        root->setProperty ("click_enabled", edit->clickTrackEnabled.get());
        root->setProperty ("count_in_bars", RecordingManager::getCountInBars (*edit));
        root->setProperty ("looping", edit->getTransport().looping.get());
        root->setProperty ("loop_start_beat", edit->tempoSequence.toBeats (loopRange.getStart()).inBeats());
        root->setProperty ("loop_end_beat", edit->tempoSequence.toBeats (loopRange.getEnd()).inBeats());
        root->setProperty ("rack_count", edit->getRackList().getTypes().size());

        juce::Array<juce::var> trackList;

        auto tracks = te::getAudioTracks (*edit);

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto* tObj = new juce::DynamicObject();

            tObj->setProperty ("index", i);
            tObj->setProperty ("name", tracks[i]->getName());
            tObj->setProperty ("mute", tracks[i]->isMuted (false));
            tObj->setProperty ("solo", tracks[i]->isSolo (false));
            tObj->setProperty ("armed", RecordingManager::isTrackArmed (*tracks[i]));
            tObj->setProperty ("input_device", RecordingManager::getTrackInputName (*tracks[i]));
            tObj->setProperty ("clip_count", tracks[i]->getClips().size());

            if (auto* vol = tracks[i]->getVolumePlugin())
            {
                tObj->setProperty ("volume_db", vol->getVolumeDb());
                tObj->setProperty ("pan", vol->getPan());
            }

            auto* eq = tracks[i]->getEqualiserPlugin();
            tObj->setProperty ("has_eq", eq != nullptr);
            tObj->setProperty ("eq_low_db",  eq != nullptr ? eq->loGainValue.get()   : 0.0f);
            tObj->setProperty ("eq_mid_db",  eq != nullptr ? eq->midGainValue1.get() : 0.0f);
            tObj->setProperty ("eq_high_db", eq != nullptr ? eq->hiGainValue.get()   : 0.0f);

            trackList.add (juce::var (tObj));
        }

        root->setProperty ("tracks", trackList);

        return makeResultResponse (id, juce::var (root));
    }

    // 2. track.create
    if (method == "track.create")
    {
        const juce::String name       = params.getProperty ("name", "AI Track").toString();
        const juce::String pluginType = params.getProperty ("plugin_type", "4osc").toString().toLowerCase();

        edit->getUndoManager().beginNewTransaction ("MCP Create Track");

        const int newCount = te::getAudioTracks (*edit).size() + 1;

        edit->ensureNumberOfAudioTracks (newCount);

        auto tracks = te::getAudioTracks (*edit);
        auto* newTrack = tracks.getLast();

        newTrack->setName (name);

        if (pluginType == "4osc" || pluginType == "tr808" || pluginType == "sampler"
            || pluginType == "tape")
        {
            const char* typeName = te::FourOscPlugin::xmlTypeName;

            if (pluginType == "tr808")   typeName = Tr808DrumPlugin::xmlTypeName;
            else if (pluginType == "sampler") typeName = VintageSamplerPlugin::xmlTypeName;
            else if (pluginType == "tape")    typeName = AnalogTapePlugin::xmlTypeName;

            if (auto synth = edit->getPluginCache().createNewPlugin (typeName, {}))
                newTrack->pluginList.insertPlugin (synth, getInsertIndexBeforeTerminalPlugins (*newTrack), nullptr);
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP created track: " + name);

        auto* res = new juce::DynamicObject();

        res->setProperty ("track_index", tracks.size() - 1);
        res->setProperty ("name", name);

        return makeResultResponse (id, juce::var (res));
    }

    // 3. midi.add_notes
    if (method == "midi.add_notes")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        const auto* notesArray = params.getProperty ("notes", juce::var()).getArray();

        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()) || notesArray == nullptr)
            return makeErrorResponse (id, -32602, "Invalid track_index or notes array");

        auto* track = tracks[trackIdx];
        const juce::String clipName = params.getProperty ("clip_name", "AI Pattern").toString();

        double maxEndBeat = 4.0;

        for (const auto& n : *notesArray)
        {
            const double endB = std::max (0.0, static_cast<double> (n.getProperty ("start_beat", 0.0)))
                              + std::max (0.0625, static_cast<double> (n.getProperty ("length_beats", 0.5)));

            maxEndBeat = std::max (maxEndBeat, std::ceil (endB / 4.0) * 4.0);
        }

        const tracktion::TimeRange clipRange {
            tracktion::TimePosition::fromSeconds (0.0),
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (maxEndBeat))
        };

        auto& um = edit->getUndoManager();

        um.beginNewTransaction ("MCP Add MIDI Notes");

        te::MidiClip* midiClip = nullptr;

        for (auto* c : track->getClips())
        {
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            {
                midiClip = mc;
                break;
            }
        }

        if (midiClip == nullptr)
        {
            midiClip = dynamic_cast<te::MidiClip*> (
                track->insertNewClip (te::TrackItem::Type::midi, clipName, clipRange, nullptr));
        }

        int addedCount = 0;

        if (midiClip != nullptr)
        {
            if (midiClip->getPosition().getEnd() < clipRange.getEnd())
                midiClip->setEnd (clipRange.getEnd(), true);

            auto& seq = midiClip->getSequence();

            for (const auto& n : *notesArray)
            {
                const int pitch     = juce::jlimit (0, 127, static_cast<int> (n.getProperty ("pitch", 60)));
                const double startB = std::max (0.0, static_cast<double> (n.getProperty ("start_beat", 0.0)));
                const double lenB   = std::max (0.0625, static_cast<double> (n.getProperty ("length_beats", 0.5)));
                const int vel       = juce::jlimit (1, 127, static_cast<int> (n.getProperty ("velocity", 100)));

                seq.addNote (pitch,
                             tracktion::BeatPosition::fromBeats (startB),
                             tracktion::BeatDuration::fromBeats (lenB),
                             vel,
                             0,
                             &um);

                ++addedCount;
            }
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP added " + juce::String (addedCount) + " MIDI notes");

        auto* res = new juce::DynamicObject();

        res->setProperty ("added", addedCount);
        res->setProperty ("clip_name", midiClip != nullptr ? midiClip->getName() : clipName);

        return makeResultResponse (id, juce::var (res));
    }

    // 4. midi.get_notes (read-only)
    if (method == "midi.get_notes")
    {
        const int trackIdx   = static_cast<int> (params.getProperty ("track_index", 0));
        const double minBeat = static_cast<double> (params.getProperty ("start_beat", 0.0));
        const double maxBeat = static_cast<double> (params.getProperty ("end_beat", 99999.0));

        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        juce::Array<juce::var> notesOut;

        for (auto* c : tracks[trackIdx]->getClips())
        {
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            {
                const double clipOffsetBeats = edit->tempoSequence.toBeats (mc->getPosition().getStart()).inBeats();

                for (auto* note : mc->getSequence().getNotes())
                {
                    const double absBeat = clipOffsetBeats + note->getStartBeat().inBeats();

                    if (absBeat >= minBeat && absBeat <= maxBeat)
                    {
                        auto* nObj = new juce::DynamicObject();

                        nObj->setProperty ("pitch", note->getNoteNumber());
                        nObj->setProperty ("start_beat", absBeat);
                        nObj->setProperty ("length_beats", note->getLengthBeats().inBeats());
                        nObj->setProperty ("velocity", note->getVelocity());

                        notesOut.add (juce::var (nObj));
                    }
                }
            }
        }

        auto* res = new juce::DynamicObject();

        res->setProperty ("track_index", trackIdx);
        res->setProperty ("notes", notesOut);

        return makeResultResponse (id, juce::var (res));
    }

    // 5. mixer.set_track
    if (method == "mixer.set_track")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));

        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        edit->getUndoManager().beginNewTransaction ("MCP Mixer Update");

        auto* track = tracks[trackIdx];

        if (params.hasProperty ("volume_db"))
        {
            const float db = juce::jlimit (-60.0f, 6.0f, static_cast<float> (params["volume_db"]));

            if (auto* vol = track->getVolumePlugin())
                vol->setVolumeDb (db);
        }

        if (params.hasProperty ("pan"))
        {
            const float pan = juce::jlimit (-1.0f, 1.0f, static_cast<float> (params["pan"]));

            if (auto* vol = track->getVolumePlugin())
                vol->setPan (pan);
        }

        if (params.hasProperty ("mute"))
            track->setMute (static_cast<bool> (params["mute"]));

        if (params.hasProperty ("solo"))
            track->setSolo (static_cast<bool> (params["solo"]));

        if (params.hasProperty ("input_device"))
            recordingManager.setTrackInputName (*edit, *track, params["input_device"].toString(), false);

        if (params.hasProperty ("armed"))
            RecordingManager::setTrackArmed (*edit, *track, static_cast<bool> (params["armed"]), false);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP updated mixer on track " + juce::String (trackIdx + 1));

        auto* res = new juce::DynamicObject();

        res->setProperty ("updated_track", trackIdx);

        if (auto* vol = track->getVolumePlugin())
        {
            res->setProperty ("volume_db", vol->getVolumeDb());
            res->setProperty ("pan", vol->getPan());
        }

        res->setProperty ("mute", track->isMuted (false));
        res->setProperty ("solo", track->isSolo (false));
        res->setProperty ("armed", RecordingManager::isTrackArmed (*track));
        res->setProperty ("input_device", RecordingManager::getTrackInputName (*track));

        return makeResultResponse (id, juce::var (res));
    }

    // 6. transport.control
    if (method == "transport.control")
    {
        const juce::String action = params.getProperty ("action", "").toString().toLowerCase();

        // Q-06: an unknown action used to silently return success (and still
        // fire the mutation hook below). Reject it before any mutation;
        // empty means "no transport action, other params only".
        if (action.isNotEmpty() && action != "play" && action != "record" && action != "stop")
            return makeErrorResponse (id, -32602, "Unknown transport action: " + action
                                          + " (expected play, record, or stop)");

        // T-13: tempo is Edit content, so a bpm change gets its own undo
        // transaction (this is the `tempo` handler — there is no separate
        // tempo method; tempo arrives here via transport.control). Position,
        // loop, click and count-in below are transient live/transport state,
        // not undoable content, and stay transaction-free on purpose.
        if (params.hasProperty ("bpm"))
        {
            const double newBpm = juce::jlimit (40.0, 240.0, static_cast<double> (params["bpm"]));
            edit->getUndoManager().beginNewTransaction ("MCP Set Tempo");
            edit->tempoSequence.getTempo (0)->setBpm (newBpm);
        }

        if (params.hasProperty ("beat"))
        {
            const double targetBeat = std::max (0.0, static_cast<double> (params["beat"]));

            edit->getTransport().setPosition (
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (targetBeat)));
        }

        if (params.hasProperty ("click"))
        {
            edit->clickTrackGain = 0.7f;
            edit->clickTrackEmphasiseBars = true;
            edit->clickTrackEnabled = static_cast<bool> (params["click"]);
        }

        if (params.hasProperty ("loop_start_beat") || params.hasProperty ("loop_end_beat"))
        {
            const auto existingLoop = edit->getTransport().getLoopRange();
            const double curStartB = existingLoop.isEmpty()
                                         ? 0.0
                                         : edit->tempoSequence.toBeats (existingLoop.getStart()).inBeats();
            const double curEndB   = existingLoop.isEmpty()
                                         ? 16.0
                                         : edit->tempoSequence.toBeats (existingLoop.getEnd()).inBeats();
            const double startB = std::max (0.0, static_cast<double> (params.getProperty ("loop_start_beat", curStartB)));
            const double endB   = std::max (startB + 1.0,
                                            static_cast<double> (params.getProperty ("loop_end_beat",
                                                                                     std::max (startB + 4.0, curEndB))));

            edit->getTransport().setLoopRange ({
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startB)),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endB))
            });
        }

        if (params.hasProperty ("loop"))
        {
            const bool loopOn = static_cast<bool> (params["loop"]);

            if (loopOn && edit->getTransport().getLoopRange().isEmpty())
            {
                edit->getTransport().setLoopRange ({
                    tracktion::TimePosition::fromSeconds (0.0),
                    edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (16.0))
                });
            }

            edit->getTransport().looping = loopOn;
        }

        if (params.hasProperty ("count_in_bars"))
            RecordingManager::setCountInBars (*edit, static_cast<int> (params["count_in_bars"]));

        if (action == "play")
        {
            edit->getTransport().play (false);
        }
        else if (action == "record")
        {
            const bool headless = juce::JUCEApplicationBase::getCommandLineParameters().contains ("--smoke-test");
            recordingManager.startRecording (headless);
        }
        else if (action == "stop")
        {
            if (recordingManager.isRecording())
                recordingManager.stopRecording();
            else
                edit->getTransport().stop (false, false);
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP transport update");

        auto* res = new juce::DynamicObject();
        const auto loopRange = edit->getTransport().getLoopRange();

        res->setProperty ("is_playing", edit->getTransport().isPlaying());
        res->setProperty ("is_recording", recordingManager.isRecording() || edit->getTransport().isRecording());
        res->setProperty ("bpm", edit->tempoSequence.getTempo (0)->getBpm());
        res->setProperty ("position_beats",
                          edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats());
        res->setProperty ("click_enabled", edit->clickTrackEnabled.get());
        res->setProperty ("count_in_bars", RecordingManager::getCountInBars (*edit));
        res->setProperty ("looping", edit->getTransport().looping.get());
        res->setProperty ("loop_start_beat", edit->tempoSequence.toBeats (loopRange.getStart()).inBeats());
        res->setProperty ("loop_end_beat", edit->tempoSequence.toBeats (loopRange.getEnd()).inBeats());

        return makeResultResponse (id, juce::var (res));
    }

    // 7. bgm.generate
    if (method == "bgm.generate")
    {
        if (riffLibrary.getRiffs().empty())
        {
            const auto libraryDir = RiffLibrary::getDefaultLibraryDirectory();

            if (! riffLibrary.ensureStarterPack (libraryDir))
                std::cerr << "[DAW_IPC] WARNING: could not create starter pack directory "
                          << libraryDir.getFullPathName() << std::endl;
        }

        BgmRequest req;

        req.genre            = params.getProperty ("genre", "Cyberpunk").toString();
        req.targetKeyLabel   = params.getProperty ("key", "Am").toString();
        req.targetPitchClass = RiffLibrary::parseKeyPitchClass (req.targetKeyLabel);
        req.targetEnergy     = juce::jlimit (1, 5, static_cast<int> (params.getProperty ("energy", 4)));
        req.totalBars        = juce::jlimit (4, 32, static_cast<int> (params.getProperty ("bars", 8)));
        req.scale            = params.getProperty ("scale", "").toString().trim().toLowerCase();
        req.seed             = static_cast<std::uint64_t> (juce::jmax (0,
            static_cast<int> (params.getProperty ("seed", 42))));
        req.complexity       = params.getProperty ("complexity", "standard").toString().trim().toLowerCase();
        req.timeSignature    = params.getProperty ("time_signature", "4/4").toString().trim();
        req.bpm              = static_cast<double> (params.getProperty ("bpm", 0.0));

        edit->getUndoManager().beginNewTransaction ("MCP Generate BGM");

        const int clipsCreated = BgmArrangementSolver::generateArrangement (*edit, riffLibrary, req);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP generated BGM (" + juce::String (clipsCreated) + " clips)");

        auto* res = new juce::DynamicObject();

        res->setProperty ("clips_created", clipsCreated);
        res->setProperty ("genre", req.genre);
        res->setProperty ("key", req.targetKeyLabel);
        res->setProperty ("scale", req.scale);
        res->setProperty ("seed", static_cast<juce::int64> (req.seed));
        res->setProperty ("bars", req.totalBars);
        res->setProperty ("complexity", req.complexity);
        res->setProperty ("time_signature", req.timeSignature);

        return makeResultResponse (id, juce::var (res));
    }

    // 8. audio.process_clip (non-destructive bounce-to-take DSP)
    if (method == "audio.process_clip")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        const int clipIdx  = static_cast<int> (params.getProperty ("clip_index", 0));

        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        int waveSeen = 0;
        te::WaveAudioClip* target = nullptr;

        for (auto* c : tracks[trackIdx]->getClips())
        {
            if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c))
            {
                if (waveSeen == clipIdx)
                {
                    target = wc;
                    break;
                }

                ++waveSeen;
            }
        }

        if (target == nullptr)
            return makeErrorResponse (id, -32602, "Invalid clip_index (no such WaveAudioClip)");

        const juce::String opName = params.getProperty ("operation", "silence").toString().toLowerCase();
        WaveformEditorComponent::DspOperation op {};

        if      (opName == "normalize") op = WaveformEditorComponent::DspOperation::normalize;
        else if (opName == "reverse")   op = WaveformEditorComponent::DspOperation::reverse;
        else if (opName == "fade_in")   op = WaveformEditorComponent::DspOperation::fadeIn;
        else if (opName == "fade_out")  op = WaveformEditorComponent::DspOperation::fadeOut;
        else if (opName == "silence")   op = WaveformEditorComponent::DspOperation::silence;
        else if (opName == "denoise")   op = WaveformEditorComponent::DspOperation::denoise;
        else return makeErrorResponse (id, -32602, "Invalid operation: " + opName);

        const double n0 = static_cast<double> (params.getProperty ("start_norm", 0.0));
        const double n1 = static_cast<double> (params.getProperty ("end_norm", 1.0));

        juce::File bouncedFile;

        // Takes go next to the session when the owner wired the callback
        // (MainComponent does); otherwise the Documents fallback applies.
        const juce::File takesDir = getTakesDirectoryCallback
                                      ? getTakesDirectoryCallback()
                                      : WaveformEditorComponent::getDefaultTakesDirectory (juce::File());

        // Audit A-m3: the bounce runs on the shared render pool with a 30 s
        // wait while the message loop pumps (UI stays live). On timeout or
        // job failure the same -32603 error shape is returned as before.
        MixdownExporter::RenderOptions ipcBounceOptions;
        ipcBounceOptions.timeoutMs = 30000;

        // T-13: the undo transaction lives inside applyBounceToTakeDsp
        // ("Bounce Audio Take"); the render itself mutates no Edit state.
        if (! WaveformEditorComponent::applyBounceToTakeDsp (
                *edit, target->itemID, op, n0, n1,
                takesDir,
                &bouncedFile, ipcBounceOptions))
        {
            return makeErrorResponse (id, -32603, "Bounce-to-take DSP failed");
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP processed audio clip: " + opName);

        auto* res = new juce::DynamicObject();

        res->setProperty ("bounced_file", bouncedFile.getFullPathName());
        res->setProperty ("file_name", bouncedFile.getFileName());

        return makeResultResponse (id, juce::var (res));
    }

    // 9. rack.get_state (read-only)
    if (method == "rack.get_state")
    {
        juce::Array<juce::var> racksOut;
        const auto& racks = edit->getRackList().getTypes();

        for (int r = 0; r < racks.size(); ++r)
        {
            auto* rack = racks[r];
            auto* rObj = new juce::DynamicObject();
            rObj->setProperty ("index", r);
            rObj->setProperty ("name", rack->rackName.get());

            juce::Array<juce::var> pluginsOut;

            for (auto* p : rack->getPlugins())
            {
                juce::StringArray ins, outs;
                p->getChannelNames (&ins, &outs);

                auto* pObj = new juce::DynamicObject();
                pObj->setProperty ("id", static_cast<juce::int64> (p->itemID.getRawID()));
                pObj->setProperty ("name", p->getName());
                pObj->setProperty ("type", p->getPluginType());

                juce::Array<juce::var> inArr, outArr;
                for (const auto& s : ins)  inArr.add (s);
                for (const auto& s : outs) outArr.add (s);
                pObj->setProperty ("inputs", inArr);
                pObj->setProperty ("outputs", outArr);
                pluginsOut.add (juce::var (pObj));
            }

            rObj->setProperty ("plugins", pluginsOut);

            juce::Array<juce::var> connsOut;

            for (auto* conn : rack->getConnections())
            {
                auto* cObj = new juce::DynamicObject();
                cObj->setProperty ("source_id",  static_cast<juce::int64> (conn->sourceID.get().getRawID()));
                cObj->setProperty ("source_pin", conn->sourcePin.get());
                cObj->setProperty ("dest_id",    static_cast<juce::int64> (conn->destID.get().getRawID()));
                cObj->setProperty ("dest_pin",   conn->destPin.get());
                connsOut.add (juce::var (cObj));
            }

            rObj->setProperty ("connections", connsOut);
            racksOut.add (juce::var (rObj));
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("racks", racksOut);
        return makeResultResponse (id, juce::var (res));
    }

    // 10. rack.patch (connect / disconnect virtual Audio, MIDI & CV cables)
    if (method == "rack.patch")
    {
        const int rackIdx = static_cast<int> (params.getProperty ("rack_index", 0));
        const juce::String action = params.getProperty ("action", "connect").toString().toLowerCase();

        if (action != "connect" && action != "disconnect")
            return makeErrorResponse (id, -32602, "Invalid rack.patch action: " + action);

        const auto& racks = edit->getRackList().getTypes();
        if (! juce::isPositiveAndBelow (rackIdx, racks.size()))
            return makeErrorResponse (id, -32602, "Invalid rack_index");

        const juce::int64 rawSrc = static_cast<juce::int64> (params.getProperty ("source_id", 0));
        const juce::int64 rawDst = static_cast<juce::int64> (params.getProperty ("dest_id", 0));
        const int srcPin = static_cast<int> (params.getProperty ("source_pin", 0));
        const int dstPin = static_cast<int> (params.getProperty ("dest_pin", 0));

        if (rawSrc < 0 || rawDst < 0 || srcPin < 0 || dstPin < 0)
            return makeErrorResponse (id, -32602, "Invalid negative ID or pin index");

        auto* rack = racks[rackIdx];
        const tracktion::EditItemID srcId = rawSrc > 0
                                               ? tracktion::EditItemID::fromRawID (static_cast<uint64_t> (rawSrc))
                                               : tracktion::EditItemID{};
        const tracktion::EditItemID dstId = rawDst > 0
                                               ? tracktion::EditItemID::fromRawID (static_cast<uint64_t> (rawDst))
                                               : tracktion::EditItemID{};

        edit->getUndoManager().beginNewTransaction ("MCP Rack Patch");

        const bool patched = (action == "disconnect")
                                 ? rack->removeConnection (srcId, srcPin, dstId, dstPin)
                                 : rack->addConnection (srcId, srcPin, dstId, dstPin);

        if (! patched)
            return makeErrorResponse (id, -32602, "Rack patch failed or connection was illegal/missing");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP rack " + action + " complete");

        auto* res = new juce::DynamicObject();
        res->setProperty ("rack_index", rackIdx);
        res->setProperty ("action", action);
        res->setProperty ("connection_count", rack->getConnections().size());
        return makeResultResponse (id, juce::var (res));
    }

    // WO-041: LAN companion allow-listed control surface. Every method here is
    // explicitly listed in mcp/lan_companion_server.py ALLOWED_RPC_METHODS; no
    // generic RPC passthrough, file access or shell is exposed.
    if (method == "transport.play" || method == "transport.stop" || method == "transport.record"
        || method == "vo.punch_and_roll" || method == "vo.trigger_adr_cue" || method == "vo.tag_take"
        || method == "vo.get_script_state" || method == "vo.step_script"
        || method == "soundboard.get_state" || method == "soundboard.trigger_pad"
        || method == "soundboard.stop_all" || method == "soundboard.set_master_gain"
        || method == "session.get_status")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const auto findBoard = [] (te::Edit& target) -> RpgSoundboardPlugin*
        {
            for (auto* track : te::getAudioTracks (target))
                if (auto* p = track->pluginList.findFirstPluginOfType<RpgSoundboardPlugin>())
                    return p;
            return nullptr;
        };

        if (method == "transport.play" || method == "transport.stop" || method == "transport.record")
        {
            const auto action = method.fromFirstOccurrenceOf (".", false, false);

            if (action == "play")
            {
                edit->getTransport().play (false);
            }
            else if (action == "record")
            {
                const bool headless = juce::JUCEApplicationBase::getCommandLineParameters().contains ("--smoke-test");
                recordingManager.startRecording (headless);
            }
            else
            {
                if (recordingManager.isRecording())
                    recordingManager.stopRecording();
                else
                    edit->getTransport().stop (false, false);
            }

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("Companion transport " + action);

            auto* res = new juce::DynamicObject();
            res->setProperty ("action", action);
            res->setProperty ("is_playing", edit->getTransport().isPlaying());
            res->setProperty ("is_recording", recordingManager.isRecording() || edit->getTransport().isRecording());
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "vo.get_script_state" || method == "vo.step_script")
        {
            const juce::Identifier voTreeName ("VOSCRIPT");
            auto tree = edit->state.getChildWithName (voTreeName);
            juce::StringArray lines;
            lines.addLines (tree.getProperty ("text", "").toString());

            if (lines.isEmpty())
                lines.add ("");

            int activeLine = juce::jlimit (0, lines.size() - 1,
                                           static_cast<int> (tree.getProperty ("activeLine", 0)));

            if (method == "vo.step_script")
            {
                const int delta = juce::jlimit (-16, 16, static_cast<int> (params.getProperty ("delta", 1)));
                const int next = juce::jlimit (0, lines.size() - 1, activeLine + delta);
                auto& um = edit->getUndoManager();
                um.beginNewTransaction ("VO Script Step");
                edit->state.getOrCreateChildWithName (voTreeName, &um)
                    .setProperty (juce::Identifier ("activeLine"), next, &um);
                activeLine = next;

                if (onEditMutatedByRpc)
                    onEditMutatedByRpc ("VO script line " + juce::String (activeLine + 1));
            }

            juce::Array<juce::var> linesArray;
            for (const auto& line : lines)
                linesArray.add (juce::var (line));

            auto* res = new juce::DynamicObject();
            res->setProperty ("title", tree.getProperty ("title", "").toString());
            res->setProperty ("active_line", activeLine);
            res->setProperty ("line_count", lines.size());
            res->setProperty ("lines", juce::var (linesArray));
            res->setProperty ("adr_enabled", static_cast<bool> (tree.getProperty ("adrEnabled", false)));
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "vo.trigger_adr_cue")
        {
            const juce::Identifier voTreeName ("VOSCRIPT");
            auto& um = edit->getUndoManager();
            um.beginNewTransaction ("VO ADR Cue");
            auto tree = edit->state.getOrCreateChildWithName (voTreeName, &um);
            tree.setProperty (juce::Identifier ("adrEnabled"), true, &um);
            tree.setProperty (juce::Identifier ("adrCueNonce"),
                              static_cast<int> (tree.getProperty ("adrCueNonce", 0)) + 1, &um);

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("ADR 3-beep cue triggered");

            auto* res = new juce::DynamicObject();
            res->setProperty ("adr_enabled", true);
            res->setProperty ("nonce", static_cast<int> (tree.getProperty ("adrCueNonce", 0)));
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "vo.tag_take")
        {
            const auto tag = params.getProperty ("tag", "A").toString().trim().toUpperCase();

            if (tag != "A" && tag != "B" && tag != "C")
                return makeErrorResponse (id, -32602, "tag must be A, B or C");

            auto tracks = te::getAudioTracks (*edit);
            int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));

            if (trackIdx < 0)
                for (int i = 0; i < tracks.size(); ++i)
                    if (! tracks[i]->getClips().isEmpty())
                    {
                        trackIdx = i;
                        break;
                    }

            if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
                return makeErrorResponse (id, -32602, "No track with a recorded take");

            te::Clip* newest = nullptr;
            for (auto* clip : tracks[trackIdx]->getClips())
                if (dynamic_cast<te::WaveAudioClip*> (clip) != nullptr
                    && (newest == nullptr || clip->getPosition().getStart() > newest->getPosition().getStart()))
                    newest = clip;

            if (newest == nullptr)
                return makeErrorResponse (id, -32603, "No wave take on that track");

            auto& um = edit->getUndoManager();
            um.beginNewTransaction ("VO Tag Take " + tag);
            newest->state.setProperty (juce::Identifier ("takeTag"), tag, &um);

            auto* res = new juce::DynamicObject();
            res->setProperty ("clip_name", newest->getName());
            res->setProperty ("tag", tag);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "vo.punch_and_roll")
        {
            juce::File prior (params.getProperty ("prior_wav", "").toString().trim());
            juce::File fresh (params.getProperty ("new_take_wav", "").toString().trim());
            const auto takesDir = getTakesDirectoryCallback
                                      ? getTakesDirectoryCallback()
                                      : juce::File::getSpecialLocation (juce::File::tempDirectory)
                                            .getChildFile ("tcs_punch_roll");

            if (! prior.existsAsFile() || ! fresh.existsAsFile())
            {
                auto takes = takesDir.findChildFiles (juce::File::findFiles, false, "*.wav");
                takes.sort();

                if (takes.size() < 2)
                    return makeErrorResponse (id, -32603,
                                              "Need two takes (or prior_wav/new_take_wav) for punch-and-roll");

                prior = takes[takes.size() - 2];
                fresh = takes.getLast();
            }

            auto tracks = te::getAudioTracks (*edit);
            if (tracks.isEmpty())
                return makeErrorResponse (id, -32603, "No audio track");

            const int trackIdx = juce::jlimit (0, tracks.size() - 1,
                                               static_cast<int> (params.getProperty ("track_index", 0)));
            const auto outWav = takesDir.getNonexistentChildFile ("PunchRoll", ".wav", false);
            const auto result = RecordingManager::executePunchAndRollSplice (
                *edit, *tracks[trackIdx], prior, fresh,
                RecordingManager::getPunchPreRollSeconds(), 15.0, outWav);

            if (! result.existsAsFile())
                return makeErrorResponse (id, -32603, "Punch-and-roll splice failed");

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("Punch-and-roll from companion");

            auto* res = new juce::DynamicObject();
            res->setProperty ("output_file", result.getFullPathName());
            res->setProperty ("prior_wav", prior.getFileName());
            res->setProperty ("new_take_wav", fresh.getFileName());
            res->setProperty ("track_index", trackIdx);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "soundboard.get_state")
        {
            auto* board = findBoard (*edit);
            juce::Array<juce::var> pads;

            for (int i = 0; i < 16; ++i)
            {
                const bool isBiome = i >= RpgSoundboardPlugin::numSfx;
                auto* pad = new juce::DynamicObject();
                pad->setProperty ("index", i);
                pad->setProperty ("label", isBiome
                                               ? juce::String (RpgSoundboardPlugin::biomeNames()[i - RpgSoundboardPlugin::numSfx])
                                               : juce::String (RpgSoundboardPlugin::sfxNames()[i]));
                pad->setProperty ("category", isBiome ? "ambience" : "sfx");
                pad->setProperty ("active", board != nullptr && board->getLastTriggeredPad() == i);
                pads.add (juce::var (pad));
            }

            float ambientLevel = 0.75f, sfxLevel = 0.85f;

            if (board != nullptr)
            {
                if (auto p = board->getAutomatableParameterByID ("ambientLevel"))
                    ambientLevel = p->getCurrentValue();
                if (auto p = board->getAutomatableParameterByID ("sfxLevel"))
                    sfxLevel = p->getCurrentValue();
            }

            auto* res = new juce::DynamicObject();
            res->setProperty ("active_biome", board != nullptr ? board->getActiveBiome() : juce::String ("none"));
            res->setProperty ("master_gain", static_cast<double> ((ambientLevel + sfxLevel) * 0.5f));
            res->setProperty ("ambient_level", static_cast<double> (ambientLevel));
            res->setProperty ("sfx_level", static_cast<double> (sfxLevel));
            res->setProperty ("pads", juce::var (pads));
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "soundboard.trigger_pad")
        {
            auto* board = findBoard (*edit);

            if (board == nullptr)
                return makeErrorResponse (id, -32603, "RPG Soundboard plugin unavailable");

            const int padIndex = juce::jlimit (0, 15, static_cast<int> (
                params.getProperty ("padIndex", params.getProperty ("pad_index", 0))));

            if (padIndex < RpgSoundboardPlugin::numSfx)
            {
                board->triggerPad (padIndex, juce::jlimit (0.0f, 1.0f, static_cast<float> (
                    static_cast<double> (params.getProperty ("velocity", 0.9)))));
            }
            else
            {
                edit->getUndoManager().beginNewTransaction ("Companion Set Ambience");
                board->setBiome (RpgSoundboardPlugin::biomeNames()[padIndex - RpgSoundboardPlugin::numSfx]);
            }

            auto* res = new juce::DynamicObject();
            res->setProperty ("padIndex", padIndex);
            res->setProperty ("triggered", true);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "soundboard.stop_all")
        {
            if (auto* board = findBoard (*edit))
                board->panic();

            auto* res = new juce::DynamicObject();
            res->setProperty ("stopped", true);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "soundboard.set_master_gain")
        {
            auto* board = findBoard (*edit);

            if (board == nullptr)
                return makeErrorResponse (id, -32603, "RPG Soundboard plugin unavailable");

            const float gain = juce::jlimit (0.0f, 1.0f, static_cast<float> (static_cast<double> (
                params.getProperty ("gain", params.getProperty ("master_gain", 0.75)))));
            edit->getUndoManager().beginNewTransaction ("Companion Master Gain");
            if (auto p = board->getAutomatableParameterByID ("ambientLevel"))
                p->setParameter (gain, juce::sendNotification);
            if (auto p = board->getAutomatableParameterByID ("sfxLevel"))
                p->setParameter (gain, juce::sendNotification);

            auto* res = new juce::DynamicObject();
            res->setProperty ("master_gain", static_cast<double> (gain));
            return makeResultResponse (id, juce::var (res));
        }

        // session.get_status
        auto* res = new juce::DynamicObject();
        res->setProperty ("is_playing", edit->getTransport().isPlaying());
        res->setProperty ("is_recording", recordingManager.isRecording() || edit->getTransport().isRecording());
        res->setProperty ("bpm", edit->tempoSequence.getTempo (0)->getBpm());
        res->setProperty ("position_seconds", edit->getTransport().getPosition().inSeconds());
        res->setProperty ("position_beats",
                          edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats());
        return makeResultResponse (id, juce::var (res));
    }

    // 10b. WO-040: TR-808 16-step sequencer control
    if (method == "drum808.get_pattern" || method == "drum808.set_step"
        || method == "drum808.apply_euclidean" || method == "drum808.bake_to_midi")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("trackIndex", 0));
        const int bank = juce::jlimit (0, tcs::Tr808SequencerState::kNumBanks - 1,
                                      static_cast<int> (params.getProperty ("bank", 0)));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid trackIndex");

        auto* track = tracks[trackIdx];
        auto* drum = findTr808OnTrack (*track);

        if (drum == nullptr)
            return makeErrorResponse (id, -32603, "No TR-808 Drum Synth on that track");

        auto& seq = drum->getSequencerState();

        if (method == "drum808.get_pattern")
        {
            auto* res = new juce::DynamicObject();
            res->setProperty ("enabled", drum->isInternalSequencerEnabled());
            res->setProperty ("activeBank", drum->getActiveBank());
            res->setProperty ("bank", bank);
            res->setProperty ("swing", static_cast<double> (seq.getSwing (bank)));
            res->setProperty ("accentBoost", seq.getAccentBoost (bank));

            juce::Array<juce::var> voicesOut;

            for (int voice = 0; voice < tcs::Tr808SequencerState::kNumVoices; ++voice)
            {
                auto* voiceObj = new juce::DynamicObject();
                voiceObj->setProperty ("index", voice);
                voiceObj->setProperty ("name", tcs::Tr808SequencerState::getVoiceName (voice));
                voiceObj->setProperty ("midiNote",
                                       static_cast<int> (tcs::Tr808SequencerState::kMidiNotes[static_cast<size_t> (voice)]));
                voiceObj->setProperty ("muted", seq.isVoiceMuted (bank, voice));

                juce::Array<juce::var> stepsOut;

                for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
                {
                    const auto s = seq.getStep (bank, voice, step);
                    auto* stepObj = new juce::DynamicObject();
                    stepObj->setProperty ("active", s.active);
                    stepObj->setProperty ("velocity", static_cast<int> (s.velocity));
                    stepObj->setProperty ("accent", s.accent);
                    stepObj->setProperty ("probability", static_cast<int> (s.probability));
                    stepsOut.add (juce::var (stepObj));
                }

                voiceObj->setProperty ("steps", stepsOut);
                voicesOut.add (juce::var (voiceObj));
            }

            res->setProperty ("voices", voicesOut);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "drum808.set_step")
        {
            const int voice = juce::jlimit (0, tcs::Tr808SequencerState::kNumVoices - 1,
                                            static_cast<int> (params.getProperty ("voice", 0)));
            const int step = juce::jlimit (0, tcs::Tr808SequencerState::kNumSteps - 1,
                                           static_cast<int> (params.getProperty ("step", 0)));

            auto s = seq.getStep (bank, voice, step);
            s.active = static_cast<bool> (params.getProperty ("active", true));
            s.velocity = static_cast<std::uint8_t> (
                juce::jlimit (1, 127, static_cast<int> (params.getProperty ("velocity", 100))));
            s.accent = static_cast<bool> (params.getProperty ("accent", false));
            s.probability = static_cast<std::uint8_t> (
                juce::jlimit (0, 100, static_cast<int> (params.getProperty ("probability", 100))));

            edit->getUndoManager().beginNewTransaction ("808 Set Step");
            seq.setStep (bank, voice, step, s);
            drum->persistSequencerState();

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("MCP 808 step updated");

            auto* res = new juce::DynamicObject();
            res->setProperty ("trackIndex", trackIdx);
            res->setProperty ("bank", bank);
            res->setProperty ("voice", voice);
            res->setProperty ("step", step);
            res->setProperty ("active", s.active);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "drum808.apply_euclidean")
        {
            const int voice = juce::jlimit (0, tcs::Tr808SequencerState::kNumVoices - 1,
                                            static_cast<int> (params.getProperty ("voice", 0)));
            const int pulses = juce::jlimit (0, tcs::Tr808SequencerState::kNumSteps,
                                             static_cast<int> (params.getProperty ("pulses", 5)));
            const int steps = juce::jlimit (1, tcs::Tr808SequencerState::kNumSteps,
                                            static_cast<int> (params.getProperty ("steps", 16)));
            const int rotation = static_cast<int> (params.getProperty ("rotation", 0));

            edit->getUndoManager().beginNewTransaction ("808 Euclidean Fill");
            seq.applyEuclidean (bank, voice, pulses, steps, rotation);

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("MCP 808 Euclidean fill");

            drum->persistSequencerState();

            int activeCount = 0;
            for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
                if (seq.isStepActive (bank, voice, step))
                    ++activeCount;

            auto* res = new juce::DynamicObject();
            res->setProperty ("trackIndex", trackIdx);
            res->setProperty ("bank", bank);
            res->setProperty ("voice", voice);
            res->setProperty ("pulses", pulses);
            res->setProperty ("steps", steps);
            res->setProperty ("rotation", rotation);
            res->setProperty ("activeSteps", activeCount);
            return makeResultResponse (id, juce::var (res));
        }

        // drum808.bake_to_midi
        const int bars = juce::jlimit (1, 16, static_cast<int> (params.getProperty ("bars", 4)));
        const int bakedNotes = drum->bakeBankToMidiClip (*track, bank, bars);

        if (bakedNotes <= 0)
            return makeErrorResponse (id, -32603, "Failed to bake 808 bank to MIDI");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP baked 808 bank to MIDI");

        auto* res = new juce::DynamicObject();
        res->setProperty ("bakedNotes", bakedNotes);
        res->setProperty ("clipName", "808 Bank " + juce::String::charToString (
            static_cast<juce::juce_wchar> ('A' + bank)));
        res->setProperty ("trackIndex", trackIdx);
        res->setProperty ("bank", bank);
        res->setProperty ("bars", bars);
        return makeResultResponse (id, juce::var (res));
    }

    // 11. audio.import_file (for external Arioso / Suno / ElevenLabs Python AI workers)
    if (method == "audio.import_file")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String rawPath = params.getProperty ("file_path", "").toString().trim();
        if (rawPath.isEmpty())
            return makeErrorResponse (id, -32602, "Missing file_path");

        const juce::File wavFile = juce::File::isAbsolutePath (rawPath)
                                       ? juce::File (rawPath)
                                       : juce::File::getCurrentWorkingDirectory().getChildFile (rawPath);

        if (! wavFile.existsAsFile())
            return makeErrorResponse (id, -32602, "Audio file does not exist: " + wavFile.getFullPathName());

        const double startBeat = std::max (0.0, static_cast<double> (params.getProperty ("start_beat", 0.0)));
        double lengthBeats = static_cast<double> (params.getProperty ("length_beats", 0.0));

        if (lengthBeats <= 0.0)
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();

            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wavFile));

            if (reader != nullptr)
            {
                if (reader->sampleRate > 0.0 && reader->lengthInSamples > 0)
                {
                    const double sec = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;
                    const double bpm = edit->tempoSequence.getTempo (0)->getBpm();
                    lengthBeats = std::max (1.0, sec * (bpm / 60.0));
                }
            }

            if (lengthBeats <= 0.0)
                lengthBeats = 4.0;
        }

        juce::String clipName = params.getProperty ("clip_name", "").toString().trim();
        if (clipName.isEmpty())
            clipName = wavFile.getFileNameWithoutExtension();

        const bool autoTempo   = static_cast<bool> (params.getProperty ("auto_tempo", false));
        const float pitchShift = static_cast<float> (static_cast<double> (params.getProperty ("pitch_shift", 0.0)));

        const tracktion::TimeRange clipRange {
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat)),
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat + lengthBeats))
        };
        const te::ClipPosition clipPos { clipRange, tracktion::TimeDuration::fromSeconds (0.0) };

        edit->getUndoManager().beginNewTransaction ("MCP Import Audio Stem");
        tracktion::EditItemID createdId;
        {
            if (auto waveClip = tracks[trackIdx]->insertWaveClip (clipName, wavFile, clipPos, false))
            {
                waveClip->getSourceFileReference().setToFile (
                    wavFile, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                waveClip->setAutoTempo (autoTempo);
                waveClip->setPitchChange (pitchShift);
                createdId = waveClip->itemID;
            }
        }

        if (! createdId.isValid())
            return makeErrorResponse (id, -32603, "Failed to insert WaveAudioClip");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP imported stem: " + clipName);

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("clip_id", static_cast<juce::int64> (createdId.getRawID()));
        res->setProperty ("clip_name", clipName);
        return makeResultResponse (id, juce::var (res));
    }

    // T-05: midi.import_clip — import a .mid/.midi file as a real MidiClip
    // with an explicit MidiList and channel. audio.import_file treats MIDI
    // files as a file-type branch of the generic insert and never builds a
    // MidiClip from the file's events; this handler does. Verified against
    // pinned Tracktion c629312: te::insertMIDIClip (ClipOwner&,
    // const juce::String& name, TimeRange) in tracktion_ClipOwner.h:183,
    // MidiList::addNote (int, BeatPosition, BeatDuration, int velocity,
    // int colourIndex, UndoManager*) in tracktion_MidiList.h:84,
    // MidiChannel (int 1-16) in tracktion_MidiChannel.h. Notes are placed
    // relative to the clip start (b0 - startBeat): the drag-drop path in
    // ArrangementView.cpp uses absolute beats, which misplaces notes when
    // dropping away from beat 0 — that path is left as-is here (UI-visible
    // behaviour change; follow-up). There is no per-clip program in
    // Tracktion (program lives on the track's instrument plugin), so no
    // program parameter is taken.
    if (method == "midi.import_clip")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String rawPath = params.getProperty ("file_path", "").toString().trim();
        if (rawPath.isEmpty())
            return makeErrorResponse (id, -32602, "Missing file_path");

        const juce::File midiFile = juce::File::isAbsolutePath (rawPath)
                                        ? juce::File (rawPath)
                                        : juce::File::getCurrentWorkingDirectory().getChildFile (rawPath);
        if (! midiFile.existsAsFile())
            return makeErrorResponse (id, -32602, "MIDI file does not exist: " + midiFile.getFullPathName());
        const auto ext = midiFile.getFileExtension().toLowerCase();
        if (ext != ".mid" && ext != ".midi")
            return makeErrorResponse (id, -32602, "file_path must be a .mid or .midi file");

        juce::MidiFile mf;
        {
            juce::FileInputStream fis (midiFile);
            if (! fis.openedOk() || ! mf.readFrom (fis))
                return makeErrorResponse (id, -32602, "Could not read MIDI file: " + midiFile.getFullPathName());
        }
        mf.convertTimestampTicksToSeconds();

        const double startBeat = std::max (0.0, static_cast<double> (params.getProperty ("start_beat", 0.0)));
        const int channel = juce::jlimit (1, 16, static_cast<int> (params.getProperty ("channel", 1)));
        juce::String clipName = params.getProperty ("clip_name", "").toString().trim();
        if (clipName.isEmpty())
            clipName = midiFile.getFileNameWithoutExtension();

        const double clipLengthSec = std::max (2.0, mf.getLastTimestamp() + 0.5);
        const auto startTime = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat));
        const auto endTime = startTime + tracktion::TimeDuration::fromSeconds (clipLengthSec);
        const tracktion::TimeRange clipRange { startTime, endTime };

        edit->getUndoManager().beginNewTransaction ("MCP Import MIDI Clip");
        tracktion::EditItemID createdId;
        int notesAdded = 0;
        {
            auto midiClip = te::insertMIDIClip (*tracks[trackIdx], clipName, clipRange);
            if (midiClip != nullptr)
            {
                auto& sequence = midiClip->getSequence();
                midiClip->setMidiChannel (tracktion::MidiChannel (channel));
                auto* um = &edit->getUndoManager();
                for (int t = 0; t < mf.getNumTracks(); ++t)
                {
                    const auto* seq = mf.getTrack (t);
                    for (int i = 0; i < seq->getNumEvents(); ++i)
                    {
                        const auto* ev = seq->getEventPointer (i);
                        if (ev->message.isNoteOn() && ev->noteOffObject != nullptr)
                        {
                            const double b0 = edit->tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (ev->message.getTimeStamp())).inBeats() - startBeat;
                            const double b1 = edit->tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (ev->noteOffObject->message.getTimeStamp())).inBeats() - startBeat;
                            if (sequence.addNote (ev->message.getNoteNumber(),
                                    tracktion::BeatPosition::fromBeats (std::max (0.0, b0)),
                                    tracktion::BeatDuration::fromBeats (std::max (0.125, b1 - b0)),
                                    ev->message.getVelocity(), 0, um) != nullptr)
                                ++notesAdded;
                        }
                    }
                }
                createdId = midiClip->itemID;
            }
        }

        if (! createdId.isValid())
            return makeErrorResponse (id, -32603, "Failed to insert MidiClip");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP imported MIDI clip: " + clipName);

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("clip_id", static_cast<juce::int64> (createdId.getRawID()));
        res->setProperty ("clip_name", clipName);
        res->setProperty ("channel", channel);
        res->setProperty ("notes_added", notesAdded);
        return makeResultResponse (id, juce::var (res));
    }

    // 12. audio.export_wav (master stereo mixdown via Tracktion Renderer)
    if (method == "audio.export_wav")
    {
        const juce::String rawOut = params.getProperty ("output_path", "").toString().trim();
        if (rawOut.isEmpty())
            return makeErrorResponse (id, -32602, "Missing output_path");

        // Recon6 Q-02: every export goes through the one choke point —
        // the open project file is never a valid target, only audio
        // extensions are allowed, and an RPC export must land under the
        // project directory or the session Takes directory.
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeOut = tcs::resolveSafeExportPath (
            juce::File (rawOut), projectFile,
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeOut.ok)
            return makeErrorResponse (id, -32602, safeOut.error);

        const juce::File outFile = safeOut.file;

        auto range = MixdownExporter::getDefaultExportRange (*edit);
        if (params.hasProperty ("start_beat") || params.hasProperty ("end_beat"))
        {
            const double startB = std::max (0.0, static_cast<double> (params.getProperty ("start_beat", 0.0)));
            const double endB   = std::max (startB + 1.0, static_cast<double> (params.getProperty ("end_beat", startB + 8.0)));
            range = tracktion::TimeRange {
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startB)),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endB))
            };
        }

        const juce::String fmtStr = params.getProperty ("format", "wav16").toString().trim().toLowerCase();
        MixdownExporter::ExportFormat expFmt = MixdownExporter::ExportFormat::wav16;
        if      (fmtStr == "wav24") expFmt = MixdownExporter::ExportFormat::wav24;
        else if (fmtStr == "flac")  expFmt = MixdownExporter::ExportFormat::flac24;
        else if (fmtStr == "ogg")   expFmt = MixdownExporter::ExportFormat::oggVorbis;

        // Audit A-m3: the mixdown renders on the shared pool with a 30 s
        // wait while the message loop pumps (UI stays live). On timeout or
        // job failure the same -32603 error shape is returned as before.
        // T-13: intentionally transaction-free — render/file output only, no
        // Edit mutation.
        MixdownExporter::RenderOptions ipcRenderOptions;
        ipcRenderOptions.timeoutMs = 30000;
        ipcRenderOptions.protectedFile = projectFile;

        // F-06/O-m16: the master render runs at the session (device) rate,
        // not a hardcoded 44100.0 — a 48 kHz session rendered a 44.1 kHz
        // master that drifted against the edit.
        if (! MixdownExporter::exportEditToFile (*edit, outFile, range, expFmt,
                std::max (8000.0, edit->engine.getDeviceManager().getSampleRate()), ipcRenderOptions))
            return makeErrorResponse (id, -32603, "Failed to render master mixdown (" + fmtStr + ")");

        auto* res = new juce::DynamicObject();
        res->setProperty ("output_path", outFile.getFullPathName());
        res->setProperty ("format", fmtStr);
        res->setProperty ("file_size_bytes", outFile.getSize());
        res->setProperty ("duration_seconds", range.getLength().inSeconds());
        return makeResultResponse (id, juce::var (res));
    }

    if (method == "track.bounce_to_stem")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String rawOut = params.getProperty ("output_path", "").toString().trim();
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        juce::File outFile;
        if (rawOut.isNotEmpty())
        {
            // Recon6 Q-02: a caller-chosen stem path goes through the same
            // choke point as audio.export_wav (see above).
            const auto safeOut = tcs::resolveSafeExportPath (
                juce::File (rawOut), projectFile,
                getRpcExportRoots (projectFile, getTakesDirectoryCallback));
            if (! safeOut.ok)
                return makeErrorResponse (id, -32602, safeOut.error);
            outFile = safeOut.file;
        }
        else
        {
            // Server-generated default in the system temp dir: never
            // caller-chosen, so it needs no guard (and must stay out of the
            // project directory — a bounce default must not land in the
            // session folder unasked).
            outFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getNonexistentChildFile ("stem_track_" + juce::String (trackIdx + 1), ".wav", false);
        }
        const bool importStem = static_cast<bool> (params.getProperty ("import_track", true));

        // Audit A-m3: see audio.export_wav above.
        // T-13: the stem import transacts inside renderTrackStem ("Bounce
        // Track to Stem"); the render itself mutates no Edit state.
        MixdownExporter::RenderOptions ipcStemOptions;
        ipcStemOptions.timeoutMs = 30000;
        ipcStemOptions.protectedFile = projectFile;

        if (! MixdownExporter::bounceTrackToStem (*edit, trackIdx, outFile, importStem, ipcStemOptions))
            return makeErrorResponse (id, -32603, "Failed to bounce track stem");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP bounced track " + juce::String (trackIdx + 1) + " to stem");

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("output_path", outFile.getFullPathName());
        res->setProperty ("file_size_bytes", outFile.getSize());
        return makeResultResponse (id, juce::var (res));
    }

    // 13. mixer.set_eq (insert or update 3-band EQ on a track)
    if (method == "mixer.set_eq")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        auto* track = tracks[trackIdx];
        edit->getUndoManager().beginNewTransaction ("MCP Set Track EQ");

        auto* eq = track->getEqualiserPlugin();

        if (eq == nullptr)
        {
            if (auto eqPlugin = edit->getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {}))
                track->pluginList.insertPlugin (eqPlugin, getInsertIndexBeforeTerminalPlugins (*track), nullptr);

            eq = track->getEqualiserPlugin();
        }

        if (eq == nullptr)
            return makeErrorResponse (id, -32603, "Failed to insert EqualiserPlugin");

        if (params.hasProperty ("low_db"))
        {
            eq->loGainValue = juce::jlimit (-18.0f, 18.0f, static_cast<float> (params["low_db"]));
            if (eq->loGain != nullptr) eq->loGain->updateFromAttachedValue();
        }

        if (params.hasProperty ("mid_db"))
        {
            eq->midGainValue1 = juce::jlimit (-18.0f, 18.0f, static_cast<float> (params["mid_db"]));
            if (eq->midGain1 != nullptr) eq->midGain1->updateFromAttachedValue();
        }

        if (params.hasProperty ("high_db"))
        {
            eq->hiGainValue = juce::jlimit (-18.0f, 18.0f, static_cast<float> (params["high_db"]));
            if (eq->hiGain != nullptr) eq->hiGain->updateFromAttachedValue();
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP updated 3-band EQ on track " + juce::String (trackIdx + 1));

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("has_eq", true);
        res->setProperty ("low_db",  eq->loGainValue.get());
        res->setProperty ("mid_db",  eq->midGainValue1.get());
        res->setProperty ("high_db", eq->hiGainValue.get());
        return makeResultResponse (id, juce::var (res));
    }

    // 14. recording.list_inputs (read-only enumeration of audio/MIDI inputs)
    if (method == "recording.list_inputs")
    {
        juce::Array<juce::var> audioIns, midiIns;

        for (const auto& name : recordingManager.getAvailableAudioInputNames())
            audioIns.add (name);

        for (const auto& name : recordingManager.getAvailableMidiInputNames())
            midiIns.add (name);

        auto* res = new juce::DynamicObject();
        res->setProperty ("audio_inputs", audioIns);
        res->setProperty ("midi_inputs", midiIns);
        return makeResultResponse (id, juce::var (res));
    }

    // 15. automation.set_points (write track automation curve points)
    if (method == "automation.set_points")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String paramName = params.getProperty ("parameter", "volume").toString().trim();
        const auto* ptsArray = params.getProperty ("points", juce::var()).getArray();

        if (ptsArray == nullptr)
            return makeErrorResponse (id, -32602, "Missing points array");

        auto* track = tracks[trackIdx];
        const juce::String lowerParam = paramName.toLowerCase();

        if ((lowerParam == "eq_low" || lowerParam == "eq_mid" || lowerParam == "eq_high")
            && track->getEqualiserPlugin() == nullptr)
        {
            edit->getUndoManager().beginNewTransaction ("Edit Track Automation");
            if (auto eqPlugin = edit->getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {}))
                track->pluginList.insertPlugin (eqPlugin, getInsertIndexBeforeTerminalPlugins (*track), nullptr);
        }

        std::vector<AutomationPointSpec> specs;
        specs.reserve (static_cast<size_t> (ptsArray->size()));

        for (const auto& item : *ptsArray)
        {
            AutomationPointSpec pt;
            pt.beat  = std::max (0.0, static_cast<double> (item.getProperty ("beat", 0.0)));
            pt.value = static_cast<float> (static_cast<double> (item.getProperty ("value", 0.0)));
            pt.curve = juce::jlimit (-1.0f, 1.0f,
                                     static_cast<float> (static_cast<double> (item.getProperty ("curve", 0.0))));
            specs.push_back (pt);
        }

        const bool clearExisting = static_cast<bool> (params.getProperty ("clear_existing", true));

        if (! AutomationManager::setAutomationPoints (*edit, *track, paramName, specs, clearExisting))
            return makeErrorResponse (id, -32602, "Unsupported or unavailable automation parameter: " + paramName);

        const auto updated = AutomationManager::getAutomationPoints (*edit, *track, paramName);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP edited " + paramName + " automation on track " + juce::String (trackIdx + 1));

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("parameter", lowerParam);
        res->setProperty ("point_count", static_cast<int> (updated.size()));
        return makeResultResponse (id, juce::var (res));
    }

    // 16. automation.get_points (read-only)
    if (method == "automation.get_points")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String paramName = params.getProperty ("parameter", "volume").toString().trim();

        if (AutomationManager::resolveTrackParameter (*tracks[trackIdx], paramName) == nullptr)
            return makeErrorResponse (id, -32602, "Unsupported or unavailable automation parameter: " + paramName);

        const auto pts = AutomationManager::getAutomationPoints (*edit, *tracks[trackIdx], paramName);
        juce::Array<juce::var> outArr;

        for (const auto& pt : pts)
        {
            auto* pObj = new juce::DynamicObject();
            pObj->setProperty ("beat", pt.beat);
            pObj->setProperty ("value", pt.value);
            pObj->setProperty ("curve", pt.curve);
            outArr.add (juce::var (pObj));
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("parameter", paramName.toLowerCase());
        res->setProperty ("points", outArr);
        return makeResultResponse (id, juce::var (res));
    }

    // 17. mixer.set_fx_send (configure Aux Send + shared FX Return Reverb/Delay bus)
    if (method == "mixer.set_fx_send")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const int busIdx       = juce::jlimit (0, 7, static_cast<int> (params.getProperty ("bus_index", 0)));
        const float sendDb     = static_cast<float> (static_cast<double> (params.getProperty ("send_db", -6.0)));
        const juce::String fx  = params.getProperty ("effect", "reverb").toString().trim().toLowerCase();
        const float wetLevel   = static_cast<float> (static_cast<double> (params.getProperty ("wet_level", 0.35)));

        // T-13: the undo transaction lives inside
        // AutomationManager::configureFxSend ("Configure FX Send Bus").
        const auto fxRes = AutomationManager::configureFxSend (
            *edit, *tracks[trackIdx], busIdx, sendDb, fx, wetLevel);

        if (! fxRes.success)
            return makeErrorResponse (id, -32603, "Failed to configure Aux FX send");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP routed track " + juce::String (trackIdx + 1) + " to FX bus " + juce::String (busIdx + 1));

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("bus_index", fxRes.busIndex);
        res->setProperty ("return_track_index", fxRes.returnTrackIndex);
        res->setProperty ("send_db", fxRes.sendDb);
        res->setProperty ("effect", fx == "delay" ? "delay" : "reverb");
        res->setProperty ("wet_level", fxRes.wetLevel);
        return makeResultResponse (id, juce::var (res));
    }

    // 18. audio.transcribe_to_midi (YIN monophonic pitch tracking -> MidiClip)
    if (method == "audio.transcribe_to_midi")
    {
        const int trackIdx       = static_cast<int> (params.getProperty ("track_index", 0));
        const int clipIdx        = static_cast<int> (params.getProperty ("clip_index", 0));
        const int targetTrackIdx = static_cast<int> (params.getProperty ("target_track_index", -1));

        auto tracks = te::getAudioTracks (*edit);

        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        tracktion::EditItemID waveClipID;
        int waveIdx = 0;

        for (auto* c : tracks[trackIdx]->getClips())
        {
            if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c))
            {
                if (waveIdx == clipIdx)
                {
                    waveClipID = wc->itemID;
                    break;
                }

                ++waveIdx;
            }
        }

        if (! waveClipID.isValid())
            return makeErrorResponse (id, -32602, "No WaveAudioClip found at track_index/clip_index");

        TranscriptionOptions opts;

        if (params.hasProperty ("quantize_beats"))
            opts.quantizeBeats = std::clamp (static_cast<double> (params["quantize_beats"]), 0.0, 2.0);

        if (params.hasProperty ("min_note_beats"))
            opts.minNoteBeats = std::clamp (static_cast<double> (params["min_note_beats"]), 0.03125, 2.0);

        const bool polyphonic = static_cast<bool> (params.getProperty ("polyphonic", false));
        const int maxVoices = juce::jlimit (1, 8,
            static_cast<int> (params.getProperty ("max_voices", 4)));

        // T-13: the undo transaction lives inside the transcriber
        // ("Transcribe Audio to MIDI" / "Transcribe Polyphonic Audio to MIDI").
        const auto res = polyphonic
            ? AudioToMidiTranscriber::transcribePolyphonicClipToMidi (
                  *edit, waveClipID, targetTrackIdx, maxVoices)
            : AudioToMidiTranscriber::transcribeClipToMidi (*edit, waveClipID, targetTrackIdx, opts);

        if (! res.success)
            return makeErrorResponse (id, -32603, res.errorMessage);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP transcribed " + juce::String (res.notes.size()) + " MIDI notes");

        juce::Array<juce::var> notesOut;

        for (const auto& n : res.notes)
        {
            auto* nObj = new juce::DynamicObject();
            nObj->setProperty ("pitch", n.pitch);
            nObj->setProperty ("start_beat", n.startBeat);
            nObj->setProperty ("length_beats", n.lengthBeats);
            nObj->setProperty ("velocity", n.velocity);
            notesOut.add (juce::var (nObj));
        }

        auto* out = new juce::DynamicObject();
        out->setProperty ("target_track_index", res.targetTrackIndex);
        out->setProperty ("clip_name", res.clipName);
        out->setProperty ("notes_transcribed", static_cast<int> (res.notes.size()));
        out->setProperty ("notes", notesOut);
        return makeResultResponse (id, juce::var (out));
    }

    // 19. plugin.set_preset (list or apply factory presets on non-terminal track plugins)
    if (method == "plugin.set_preset")
    {
        const int trackIdx  = static_cast<int> (params.getProperty ("track_index", 0));
        const int pluginIdx = static_cast<int> (params.getProperty ("plugin_index", 0));
        const juce::String presetName = params.getProperty ("preset_name", "").toString().trim();

        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        if (pluginIdx < 0)
            return makeErrorResponse (id, -32602, "Invalid plugin_index");

        juce::Array<te::Plugin*> nonTerminal;
        for (auto* p : tracks[trackIdx]->pluginList)
        {
            if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr
                && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
            {
                nonTerminal.add (p);
            }
        }

        if (! juce::isPositiveAndBelow (pluginIdx, nonTerminal.size()))
            return makeErrorResponse (id, -32602, "No plugin at track_index/plugin_index");

        auto* targetPlugin = nonTerminal.getUnchecked (pluginIdx);
        const auto available = PluginPresetManager::getFactoryPresetNames (*targetPlugin);

        juce::Array<juce::var> availArr;
        for (const auto& name : available)
            availArr.add (name);

        if (presetName.isNotEmpty())
        {
            // T-13: the undo transaction lives inside
            // PluginPresetManager::applyFactoryPreset ("Load Preset: ...").
            if (! PluginPresetManager::applyFactoryPreset (*targetPlugin, presetName))
                return makeErrorResponse (id, -32602, "Unknown preset_name for plugin: " + presetName);

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("MCP applied preset " + presetName + " to " + targetPlugin->getName());
        }

        auto* out = new juce::DynamicObject();
        out->setProperty ("track_index", trackIdx);
        out->setProperty ("plugin_index", pluginIdx);
        out->setProperty ("plugin_name", targetPlugin->getName());
        out->setProperty ("applied_preset", presetName);
        out->setProperty ("available_presets", availArr);
        return makeResultResponse (id, juce::var (out));
    }

    // 20. rack.add_machine (insert instrument, effect, or CV utility into a modular rack)
    if (method == "rack.add_machine")
    {
        const int rackIdx = static_cast<int> (params.getProperty ("rack_index", 0));
        const juce::String rawType = params.getProperty ("machine_type", "4osc").toString().trim().toLowerCase();

        if (rackIdx < 0)
            return makeErrorResponse (id, -32602, "Invalid rack_index");

        if (edit->getRackList().getTypes().isEmpty() && rackIdx == 0)
        {
            if (auto newRack = edit->getRackList().addNewRack())
                newRack->rackName = "Modular Studio Rack";
        }

        const auto& racks = edit->getRackList().getTypes();
        if (! juce::isPositiveAndBelow (rackIdx, racks.size()))
            return makeErrorResponse (id, -32602, "Invalid rack_index");

        juce::String xmlType;
        if (rawType == "4osc") xmlType = te::FourOscPlugin::xmlTypeName;
        else if (rawType == "sampler") xmlType = te::SamplerPlugin::xmlTypeName;
        else if (rawType == "compressor") xmlType = te::CompressorPlugin::xmlTypeName;
        else if (rawType == "chorus") xmlType = te::ChorusPlugin::xmlTypeName;
        else if (rawType == "phaser") xmlType = te::PhaserPlugin::xmlTypeName;
        else if (rawType == "lowpass") xmlType = te::LowPassPlugin::xmlTypeName;
        else if (rawType == "pitchshift") xmlType = te::PitchShiftPlugin::xmlTypeName;
        else if (rawType == "reverb") xmlType = te::ReverbPlugin::xmlTypeName;
        else if (rawType == "delay") xmlType = te::DelayPlugin::xmlTypeName;
        else if (rawType == "eq" || rawType == "equaliser") xmlType = te::EqualiserPlugin::xmlTypeName;
        else if (rawType == "tr808") xmlType = Tr808DrumPlugin::xmlTypeName;
        else if (rawType == "vintage_sampler") xmlType = VintageSamplerPlugin::xmlTypeName;
        else if (rawType == "tape") xmlType = AnalogTapePlugin::xmlTypeName;
        else if (rawType == "cv_lfo") xmlType = CvLfoPlugin::xmlTypeName;
        else if (rawType == "cv_wobble") xmlType = CvWobbleFilterPlugin::xmlTypeName;
        else if (rawType == "cv_splitter") xmlType = CvUtilityPlugin::xmlTypeName;
        else if (rawType == "cv_envelope" || rawType == "cv_envelope_follower") xmlType = CvEnvelopeFollowerPlugin::xmlTypeName;
        else if (rawType == "cv_step" || rawType == "cv_step_modulator") xmlType = CvStepModulatorPlugin::xmlTypeName;
        else if (rawType == "sidechain_comp") xmlType = SidechainCompressorPlugin::xmlTypeName;
        else if (rawType == "vocal_strip") xmlType = VocalChannelPlugin::xmlTypeName;
        else if (rawType == "auto_pitch") xmlType = AutoPitchPlugin::xmlTypeName;
        else if (rawType == "pedal_overdrive") xmlType = PedalOverdrivePlugin::xmlTypeName;
        else if (rawType == "pedal_chorus") xmlType = PedalChorusPlugin::xmlTypeName;
        else if (rawType == "pedal_delay") xmlType = PedalDelayPlugin::xmlTypeName;
        else if (rawType == "pedal_reverb") xmlType = PedalReverbPlugin::xmlTypeName;
        else if (rawType == "pedal_cabsim") xmlType = PedalCabSimPlugin::xmlTypeName;
        else if (rawType == "rpg_soundboard" || rawType == "rpg") xmlType = RpgSoundboardPlugin::xmlTypeName;
        else
            return makeErrorResponse (id, -32602, "Unsupported machine_type: " + rawType);

        auto* rack = racks[rackIdx];
        edit->getUndoManager().beginNewTransaction ("MCP Add Rack Machine");

        auto plugin = edit->getPluginCache().createNewPlugin (xmlType, {});
        if (plugin == nullptr)
            return makeErrorResponse (id, -32603, "Failed to instantiate plugin: " + xmlType);

        if (auto* sampler = dynamic_cast<te::SamplerPlugin*> (plugin.get()))
        {
            const auto kitDir = getTakesDirectoryCallback
                                    ? getTakesDirectoryCallback().getChildFile ("SamplerKit")
                                    : PluginPresetManager::getDefaultSamplerKitDirectory();
            PluginPresetManager::seedStarterSamplerKit (*sampler, kitDir);
        }

        const float count = static_cast<float> (rack->getPlugins().size());
        const float x = juce::jlimit (0.05f, 0.78f, 0.08f + 0.14f * std::fmod (count, 4.0f));
        const float y = juce::jlimit (0.08f, 0.72f, 0.12f + 0.22f * std::floor (count / 4.0f));

        if (! rack->addPlugin (plugin, { x, y }, false))
            return makeErrorResponse (id, -32603, "Failed to add machine into rack");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP added " + plugin->getName() + " to rack " + juce::String (rackIdx));

        juce::Array<juce::var> availPresets;
        for (const auto& presetName : PluginPresetManager::getFactoryPresetNames (*plugin))
            availPresets.add (presetName);

        auto* out = new juce::DynamicObject();
        out->setProperty ("rack_index", rackIdx);
        out->setProperty ("plugin_id", static_cast<juce::int64> (plugin->itemID.getRawID()));
        out->setProperty ("plugin_name", plugin->getName());
        out->setProperty ("machine_type", rawType);
        out->setProperty ("available_presets", availPresets);
        return makeResultResponse (id, juce::var (out));
    }

    // 21. rack.add_module (Reason-style CV / hardware module into a modular rack)
    if (method == "rack.add_module")
    {
        const int rackIdx = static_cast<int> (params.getProperty ("rack_index", 0));
        const juce::String rawType = params.getProperty ("module_type", "cv_lfo").toString().trim().toLowerCase();

        if (rackIdx < 0)
            return makeErrorResponse (id, -32602, "Invalid rack_index");

        if (edit->getRackList().getTypes().isEmpty() && rackIdx == 0)
        {
            if (auto newRack = edit->getRackList().addNewRack())
                newRack->rackName = "Modular Studio Rack";
        }

        const auto& racks = edit->getRackList().getTypes();

        if (! juce::isPositiveAndBelow (rackIdx, racks.size()))
            return makeErrorResponse (id, -32602, "Invalid rack_index");

        juce::String xmlType;

        if (rawType == "cv_lfo")                        xmlType = CvLfoPlugin::xmlTypeName;
        else if (rawType == "cv_filter" || rawType == "cv_wobble") xmlType = CvWobbleFilterPlugin::xmlTypeName;
        else if (rawType == "cv_splitter")               xmlType = CvUtilityPlugin::xmlTypeName;
        else if (rawType == "cv_envelope" || rawType == "cv_envelope_follower") xmlType = CvEnvelopeFollowerPlugin::xmlTypeName;
        else if (rawType == "cv_step" || rawType == "cv_step_modulator") xmlType = CvStepModulatorPlugin::xmlTypeName;
        else if (rawType == "tr808")                     xmlType = Tr808DrumPlugin::xmlTypeName;
        else if (rawType == "sampler")                   xmlType = VintageSamplerPlugin::xmlTypeName;
        else if (rawType == "tape")                      xmlType = AnalogTapePlugin::xmlTypeName;
        else if (rawType == "4osc")                      xmlType = te::FourOscPlugin::xmlTypeName;
        else if (rawType == "sidechain_comp")            xmlType = SidechainCompressorPlugin::xmlTypeName;
        else if (rawType == "vocal_strip")               xmlType = VocalChannelPlugin::xmlTypeName;
        else if (rawType == "auto_pitch")                xmlType = AutoPitchPlugin::xmlTypeName;
        else if (rawType == "rpg_soundboard" || rawType == "rpg") xmlType = RpgSoundboardPlugin::xmlTypeName;
        else if (rawType == "pedal_overdrive")           xmlType = PedalOverdrivePlugin::xmlTypeName;
        else if (rawType == "pedal_chorus")              xmlType = PedalChorusPlugin::xmlTypeName;
        else if (rawType == "pedal_delay")               xmlType = PedalDelayPlugin::xmlTypeName;
        else if (rawType == "pedal_reverb")              xmlType = PedalReverbPlugin::xmlTypeName;
        else if (rawType == "pedal_cabsim")              xmlType = PedalCabSimPlugin::xmlTypeName;
        else
            return makeErrorResponse (id, -32602, "Unsupported module_type: " + rawType);

        auto* rack = racks[rackIdx];
        edit->getUndoManager().beginNewTransaction ("MCP Add Rack Module");

        auto plugin = edit->getPluginCache().createNewPlugin (xmlType, {});

        if (plugin == nullptr)
            return makeErrorResponse (id, -32603, "Failed to instantiate module: " + xmlType);

        const float x = juce::jlimit (0.02f, 0.92f, static_cast<float> (params.getProperty ("x", 0.25)));
        const float y = juce::jlimit (0.02f, 0.92f, static_cast<float> (params.getProperty ("y", 0.5)));

        if (! rack->addPlugin (plugin, { x, y }, false))
            return makeErrorResponse (id, -32603, "Failed to add module into rack");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP added module " + plugin->getName() + " to rack " + juce::String (rackIdx));

        juce::StringArray ins, outs;
        plugin->getChannelNames (&ins, &outs);
        juce::Array<juce::var> inputs, outputs;

        for (const auto& name : ins)
            inputs.add (name);

        for (const auto& name : outs)
            outputs.add (name);

        auto* out = new juce::DynamicObject();
        out->setProperty ("rack_index", rackIdx);
        out->setProperty ("plugin_id", static_cast<juce::int64> (plugin->itemID.getRawID()));
        out->setProperty ("name", plugin->getName());
        out->setProperty ("inputs", inputs);
        out->setProperty ("outputs", outputs);
        return makeResultResponse (id, juce::var (out));
    }

    // 22. midi.generate_progression (Roman-numeral voice-led chord generator)
    if (method == "midi.generate_progression")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String keyName   = params.getProperty ("key", "C").toString().trim();
        const juce::String scaleName = params.getProperty ("scale", "minor").toString().trim().toLowerCase();
        auto scale = tcs::theory::MusicTheoryEngine::scaleIntervals (scaleName);
        if (scale.size() < 5)
            scale = getScaleIntervals (scaleName, false);
        if (scale.size() < 5)
            return makeErrorResponse (id, -32602, "Unsupported scale for chord generation: " + scaleName);

        const int keyPc = tcs::theory::MusicTheoryEngine::parseKey (keyName);
        const double startBeat     = std::max (0.0, static_cast<double> (params.getProperty ("start_beat", 0.0)));
        const double beatsPerChord = std::clamp (static_cast<double> (params.getProperty ("beats_per_chord", 4.0)), 0.25, 32.0);
        const int octave           = juce::jlimit (1, 7, static_cast<int> (params.getProperty ("octave", 4)));
        const int velocity         = juce::jlimit (1, 127, static_cast<int> (params.getProperty ("velocity", 96)));
        const bool voiceLead       = static_cast<bool> (params.getProperty ("voice_lead", true));

        juce::StringArray tokens;
        if (const auto* arr = params.getProperty ("progression", juce::var()).getArray())
        {
            for (const auto& item : *arr)
            {
                const auto tok = item.toString().trim();
                if (tok.isNotEmpty())
                    tokens.add (tok);
            }
        }
        if (tokens.isEmpty())
            tokens = juce::StringArray { "i", "VI", "III", "VII" };

        std::vector<std::vector<int>> chordPcsList;
        chordPcsList.reserve (static_cast<size_t> (tokens.size()));
        for (const auto& tok : tokens)
        {
            std::vector<int> pcs;
            if (! parseRomanChordToken (tok, keyPc, scale, pcs))
                return makeErrorResponse (id, -32602, "Invalid Roman chord token: " + tok);
            chordPcsList.push_back (std::move (pcs));
        }

        const double endBeat = startBeat + beatsPerChord * static_cast<double> (chordPcsList.size());
        const tracktion::TimeRange targetRange {
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat)),
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endBeat))
        };

        auto* track = tracks[trackIdx];
        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Generate Chord Progression");

        te::MidiClip* midiClip = nullptr;
        for (auto* c : track->getClips())
        {
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            {
                const double cStart = edit->tempoSequence.toBeats (mc->getPosition().getStart()).inBeats();
                const double cEnd   = edit->tempoSequence.toBeats (mc->getPosition().getEnd()).inBeats();
                if (cEnd > startBeat - 1e-4 && cStart <= startBeat + 1e-4)
                {
                    midiClip = mc;
                    break;
                }
            }
        }

        if (midiClip == nullptr)
        {
            midiClip = dynamic_cast<te::MidiClip*> (
                track->insertNewClip (te::TrackItem::Type::midi, "AI Chords", targetRange, nullptr));
        }
        else if (midiClip->getPosition().getEnd() < targetRange.getEnd())
        {
            midiClip->setEnd (targetRange.getEnd(), true);
        }

        if (midiClip == nullptr)
            return makeErrorResponse (id, -32603, "Failed to create or resolve MidiClip");

        const double clipOriginBeat = edit->tempoSequence.toBeats (midiClip->getPosition().getStart()).inBeats();
        auto& seq = midiClip->getSequence();
        const int baseOctaveMidi = (octave + 1) * 12;

        std::vector<int> prevVoicing;
        int notesWritten = 0;

        for (size_t cIdx = 0; cIdx < chordPcsList.size(); ++cIdx)
        {
            const auto voiced = buildVoicedChord (chordPcsList[cIdx], baseOctaveMidi, prevVoicing, voiceLead);
            const double localStartBeat = std::max (0.0, (startBeat + static_cast<double> (cIdx) * beatsPerChord) - clipOriginBeat);
            const double noteLenBeats = std::max (0.125, beatsPerChord * 0.95);

            for (int pitch : voiced)
            {
                seq.addNote (pitch,
                             tracktion::BeatPosition::fromBeats (localStartBeat),
                             tracktion::BeatDuration::fromBeats (noteLenBeats),
                             velocity,
                             0,
                             &um);
                ++notesWritten;
            }

            prevVoicing = voiced;
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP generated " + juce::String (chordPcsList.size()) + " chords on track " + juce::String (trackIdx + 1));

        auto* out = new juce::DynamicObject();
        out->setProperty ("track_index", trackIdx);
        out->setProperty ("chords_written", static_cast<int> (chordPcsList.size()));
        out->setProperty ("notes_written", notesWritten);
        out->setProperty ("start_beat", startBeat);
        out->setProperty ("end_beat", endBeat);
        out->setProperty ("scale", scaleName);
        out->setProperty ("seed", static_cast<juce::int64> (static_cast<int> (params.getProperty ("seed", 42))));
        out->setProperty ("bar_count", juce::jlimit (8, 64, static_cast<int> (params.getProperty ("bars", 8))));

        return makeResultResponse (id, juce::var (out));
    }

    // 23. midi.quantize_scale (snap MIDI pitch to key/scale and timing to beat grid)
    if (method == "midi.quantize_scale")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String keyName   = params.getProperty ("key", "C").toString().trim();
        const juce::String scaleName = params.getProperty ("scale", "minor").toString().trim().toLowerCase();
        const auto scale = getScaleIntervals (scaleName, true);
        if (scale.empty())
            return makeErrorResponse (id, -32602, "Unsupported scale: " + scaleName);

        const int keyPc        = RiffLibrary::parseKeyPitchClass (keyName);
        const double gridBeats = std::clamp (static_cast<double> (params.getProperty ("grid_beats", 0.25)), 0.03125, 4.0);
        const bool snapPitch   = static_cast<bool> (params.getProperty ("snap_pitch", true));
        const bool snapTiming  = static_cast<bool> (params.getProperty ("snap_timing", true));

        auto* track = tracks[trackIdx];
        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Scale & Timing Quantize");

        int notesChecked = 0;
        int pitchSnapped = 0;
        int timingSnapped = 0;

        for (auto* c : track->getClips())
        {
            auto* mc = dynamic_cast<te::MidiClip*> (c);
            if (mc == nullptr)
                continue;

            const double clipStartBeat = edit->tempoSequence.toBeats (mc->getPosition().getStart()).inBeats();
            const double clipEndBeat   = edit->tempoSequence.toBeats (mc->getPosition().getEnd()).inBeats();
            double maxNeededEndBeat = clipEndBeat;

            juce::Array<te::MidiNote*> notesCopy;
            for (auto* n : mc->getSequence().getNotes())
                notesCopy.add (n);

            for (auto* note : notesCopy)
            {
                if (note == nullptr)
                    continue;

                ++notesChecked;

                if (snapPitch)
                {
                    const int origPitch = note->getNoteNumber();
                    const int snapped   = snapMidiPitchToScale (origPitch, keyPc, scale);
                    if (snapped != origPitch)
                    {
                        note->setNoteNumber (snapped, &um);
                        ++pitchSnapped;
                    }
                }

                if (snapTiming)
                {
                    const double origLocal = note->getStartBeat().inBeats();
                    const double absBeat   = clipStartBeat + origLocal;
                    const double quantAbs  = std::max (clipStartBeat, std::round (absBeat / gridBeats) * gridBeats);
                    const double newLocal  = std::max (0.0, quantAbs - clipStartBeat);
                    const double lenBeats  = std::max (0.03125, note->getLengthBeats().inBeats());

                    if (std::abs (newLocal - origLocal) > 1e-4)
                    {
                        note->setStartAndLength (tracktion::BeatPosition::fromBeats (newLocal),
                                                 tracktion::BeatDuration::fromBeats (lenBeats),
                                                 &um);
                        ++timingSnapped;
                        maxNeededEndBeat = std::max (maxNeededEndBeat, clipStartBeat + newLocal + lenBeats);
                    }
                }
            }

            if (maxNeededEndBeat > clipEndBeat + 1e-4)
                mc->setEnd (edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (maxNeededEndBeat)), true);
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP quantized " + juce::String (notesChecked) + " MIDI notes to " + keyName + " " + scaleName);

        auto* out = new juce::DynamicObject();
        out->setProperty ("track_index", trackIdx);
        out->setProperty ("notes_checked", notesChecked);
        out->setProperty ("pitch_snapped", pitchSnapped);
        out->setProperty ("timing_snapped", timingSnapped);
        return makeResultResponse (id, juce::var (out));
    }

    // 24. mixer.auto_balance_lufs (gain-match non-muted tracks toward target_lufs)
    if (method == "mixer.auto_balance_lufs")
    {
        const float targetLufs = juce::jlimit (-40.0f, -3.0f, static_cast<float> (params.getProperty ("target_lufs", -14.0)));
        const float minGainDb  = juce::jlimit (-60.0f, 6.0f, static_cast<float> (params.getProperty ("min_gain_db", -18.0)));
        const float maxGainDb  = juce::jlimit (minGainDb, 6.0f, static_cast<float> (params.getProperty ("max_gain_db", 6.0)));
        // F-04: `headroom_db` is a SAMPLE-peak headroom (-1.0 dBFS default),
        // not a true-peak ceiling — see docs/LOUDNESS_TARGETS.md. The
        // pinned true-peak target is -1.0 dBTP (streaming) / -1.5 dBTP
        // (game SFX/VO); true peak is not measured anywhere yet.
        const float headroomDb = juce::jlimit (-12.0f, 0.0f, static_cast<float> (params.getProperty ("headroom_db", -1.0)));

        auto tracks = te::getAudioTracks (*edit);
        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Auto-Balance LUFS");

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();

        juce::Array<juce::var> adjustedArr;
        bool allMeasurementsComplete = true;

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto* track = tracks[i];
            if (track == nullptr || track->isMuted (false))
                continue;

            auto* vol = track->getVolumePlugin();
            if (vol == nullptr)
                continue;

            float measuredLufsDb = -18.0f;
            float measuredPeakDb = -6.0f;
            bool measuredFromAudio = false;

            float maxAbsPeak = 0.0f;
            std::unique_ptr<tcs::loudness::KWeightedLoudnessMeter> meter;
            // F-03: the old code measured only the first ~1.5 s of each clip
            // (a single 64 KiB read from offset 0), so a quiet-then-loud
            // clip was balanced on its intro and the response still claimed
            // "bs1770_k_weighted_gated". Now the whole clip is measured in
            // bounded 64 KiB chunks (the stride WaveformEditorComponent
            // already uses), with an early stop at 8 s of wall time so the
            // 10 s pooled wait (see the timeout table above) still holds on
            // a 10-minute clip. `measurement_complete` says whether the
            // whole clip was covered; when it is false the response labels
            // the measurement "..._truncated" instead of overstating it.
            bool measurementComplete = true;
            const auto measureStart = std::chrono::steady_clock::now();

            for (auto* c : track->getClips())
            {
                auto* wc = dynamic_cast<te::WaveAudioClip*> (c);
                if (wc == nullptr)
                    continue;

                const auto wavFile = wc->getSourceFileReference().getFile();
                if (! wavFile.existsAsFile())
                    continue;

                if (auto reader = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (wavFile)))
                {
                    if (reader->lengthInSamples > 0 && reader->numChannels > 0)
                    {
                        constexpr int chunkSize = 65536;
                        const int numCh  = std::min (2, static_cast<int> (reader->numChannels));
                        juce::AudioBuffer<float> tmp (numCh, chunkSize);
                        juce::int64 offset = 0;
                        while (offset < reader->lengthInSamples)
                        {
                            const int toRead = static_cast<int> (std::min<juce::int64> (chunkSize, reader->lengthInSamples - offset));
                            if (! reader->read (&tmp, 0, toRead, offset, true, numCh > 1))
                                break;
                            const float clipGain = wc->getGain();
                            if (meter == nullptr)
                                meter = std::make_unique<tcs::loudness::KWeightedLoudnessMeter> (reader->sampleRate, numCh);

                            const float* l = tmp.getReadPointer (0);
                            const float* r = numCh > 1 ? tmp.getReadPointer (1) : nullptr;
                            for (int s = 0; s < toRead; ++s)
                            {
                                const float lv = l[s] * clipGain;
                                const float rv = r != nullptr ? r[s] * clipGain : 0.0f;
                                maxAbsPeak = std::max (maxAbsPeak, std::max (std::abs (lv), std::abs (rv)));
                                meter->processFrame (lv, rv);
                            }
                            offset += toRead;

                            if (std::chrono::duration_cast<std::chrono::seconds> (
                                    std::chrono::steady_clock::now() - measureStart).count() >= 8)
                            {
                                measurementComplete = false;
                                break;
                            }
                        }
                        if (! measurementComplete)
                            break;
                    }
                }
            }

            if (meter != nullptr)
            {
                measuredLufsDb = juce::jlimit (-70.0f, 0.0f, static_cast<float> (meter->getLoudnessLufs()));
                measuredPeakDb = juce::jlimit (-60.0f, 0.0f, juce::Decibels::gainToDecibels (std::max (1.0e-4f, maxAbsPeak)));
                measuredFromAudio = true;
                if (! measurementComplete)
                    allMeasurementsComplete = false;
            }
            else if (auto* levelMeterPlugin = track->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>())
            {
                te::LevelMeasurer::Client tmpClient;
                levelMeterPlugin->measurer.addClient (tmpClient);
                const float lDb = tmpClient.getAndClearAudioLevel (0).dB;
                const float rDb = tmpClient.getAndClearAudioLevel (1).dB;
                levelMeterPlugin->measurer.removeClient (tmpClient);
                const float activeDb = std::max (lDb, rDb);
                if (std::isfinite (activeDb) && activeDb > -55.0f)
                {
                    measuredLufsDb  = juce::jlimit (-60.0f, 0.0f, activeDb - 0.691f);
                    measuredPeakDb = juce::jlimit (-60.0f, 0.0f, activeDb);
                    measuredFromAudio = true;
                }
            }

            if (! measuredFromAudio)
            {
                // MIDI/synth velocity density proxy when transport is idle
                double velSum = 0.0;
                int noteCnt = 0;
                for (auto* c : track->getClips())
                {
                    if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                    {
                        for (auto* n : mc->getSequence().getNotes())
                        {
                            velSum += static_cast<double> (n->getVelocity()) / 127.0;
                            ++noteCnt;
                        }
                    }
                }

                if (noteCnt > 0)
                {
                    const float avgVel = juce::jlimit (0.1f, 1.0f, static_cast<float> (velSum / noteCnt));
                    measuredLufsDb  = juce::jlimit (-36.0f, -6.0f, -20.0f + 12.0f * avgVel);
                    measuredPeakDb = measuredLufsDb + 6.0f;
                }
            }

            const float curVolDb     = std::isfinite (vol->getVolumeDb()) ? vol->getVolumeDb() : 0.0f;
            const float desiredGain  = targetLufs - measuredLufsDb;
            const float peakCapGain  = headroomDb - measuredPeakDb;
            const float safeApplied  = juce::jlimit (minGainDb, maxGainDb, std::min (desiredGain, peakCapGain));

            // F-01: safeApplied is a gain DELTA, not an absolute volume: the
            // track keeps its current level and moves by the delta.
            vol->setVolumeDb (curVolDb + safeApplied);

            auto* tObj = new juce::DynamicObject();
            tObj->setProperty ("track_index", i);
            tObj->setProperty ("name", track->getName());
            tObj->setProperty ("measured_db", measuredLufsDb);
            tObj->setProperty ("applied_db", safeApplied);
            tObj->setProperty ("previous_db", curVolDb);
            tObj->setProperty ("new_db", curVolDb + safeApplied);
            adjustedArr.add (juce::var (tObj));
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP auto-balanced " + juce::String (adjustedArr.size()) + " tracks toward " + juce::String (targetLufs, 1) + " LUFS");

        auto* out = new juce::DynamicObject();
        out->setProperty ("target_lufs", targetLufs);
        // F-03: the measurement string only claims a full-file gated
        // measurement when the whole clip was actually covered (see the
        // early-stop above); a truncated run says so explicitly.
        out->setProperty ("measurement", allMeasurementsComplete
            ? "bs1770_k_weighted_gated" : "bs1770_k_weighted_gated_truncated");
        out->setProperty ("measurement_complete", allMeasurementsComplete);
        out->setProperty ("tracks_adjusted", adjustedArr);
        return makeResultResponse (id, juce::var (out));
    }

    // 25. arrangement.duplicate_section (copy trimmed MIDI & audio regions to dest_beat)
    if (method == "arrangement.duplicate_section")
    {
        const double startBeat = static_cast<double> (params.getProperty ("start_beat", 0.0));
        const double endBeat   = static_cast<double> (params.getProperty ("end_beat", 0.0));
        const double destBeat  = static_cast<double> (params.getProperty ("dest_beat", 0.0));
        const bool muteDrums   = static_cast<bool> (params.getProperty ("mute_drums", false));

        if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || ! std::isfinite (destBeat)
            || startBeat < 0.0 || endBeat <= startBeat || destBeat < 0.0)
        {
            return makeErrorResponse (id, -32602, "Invalid start_beat/end_beat/dest_beat range");
        }

        auto allTracks = te::getAudioTracks (*edit);
        std::vector<int> targetIndices;

        if (const auto* idxArr = params.getProperty ("track_indices", juce::var()).getArray())
        {
            for (const auto& item : *idxArr)
            {
                const int idx = static_cast<int> (item);
                if (! juce::isPositiveAndBelow (idx, allTracks.size()))
                    return makeErrorResponse (id, -32602, "Invalid track index in track_indices");
                if (std::find (targetIndices.begin(), targetIndices.end(), idx) == targetIndices.end())
                    targetIndices.push_back (idx);
            }
        }
        else
        {
            for (int i = 0; i < allTracks.size(); ++i)
                targetIndices.push_back (i);
        }

        struct CapturedNote
        {
            int pitch = 60;
            double startBeat = 0.0;
            double lengthBeats = 0.25;
            int velocity = 100;
            int colourIdx = 0;
        };

        struct CapturedClip
        {
            te::AudioTrack* track = nullptr;
            bool isMidi = true;
            juce::String name;
            double segStartBeat = 0.0;
            double segEndBeat = 0.0;
            double clipStartBeat = 0.0;
            std::vector<CapturedNote> notes;
            juce::File wavFile;
            double existingOffsetSec = 0.0;
            bool autoTempo = false;
            bool autoPitch = false;
            float pitchChange = 0.0f;
            float gainDb = 0.0f;
            double loopBeats = 0.0;
        };

        std::vector<CapturedClip> snapshots;

        for (int tIdx : targetIndices)
        {
            auto* track = allTracks[tIdx];
            if (track == nullptr)
                continue;

            if (muteDrums)
            {
                const auto lowerName = track->getName().toLowerCase();
                if (lowerName.contains ("drum") || lowerName.contains ("808")
                    || track->pluginList.findFirstPluginOfType<Tr808DrumPlugin>() != nullptr)
                {
                    continue;
                }
            }

            for (auto* c : track->getClips())
            {
                const double cStart = edit->tempoSequence.toBeats (c->getPosition().getStart()).inBeats();
                const double cEnd   = edit->tempoSequence.toBeats (c->getPosition().getEnd()).inBeats();
                const double segStart = std::max (startBeat, cStart);
                const double segEnd   = std::min (endBeat, cEnd);

                if (segEnd <= segStart + 1e-4)
                    continue;

                if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                {
                    CapturedClip snap;
                    snap.track = track;
                    snap.isMidi = true;
                    snap.name = mc->getName();
                    snap.segStartBeat = segStart;
                    snap.segEndBeat = segEnd;
                    snap.clipStartBeat = cStart;

                    for (auto* note : mc->getSequence().getNotes())
                    {
                        const double absNoteStart = cStart + note->getStartBeat().inBeats();
                        const double absNoteEnd   = absNoteStart + note->getLengthBeats().inBeats();
                        if (absNoteEnd <= segStart + 1e-4 || absNoteStart >= segEnd - 1e-4)
                            continue;

                        const double clampedStart = std::max (absNoteStart, segStart);
                        const double clampedEnd   = std::min (absNoteEnd, segEnd);
                        if (clampedEnd <= clampedStart + 1e-4)
                            continue;

                        CapturedNote cn;
                        cn.pitch = note->getNoteNumber();
                        cn.startBeat = clampedStart - segStart;
                        cn.lengthBeats = std::max (0.03125, clampedEnd - clampedStart);
                        cn.velocity = note->getVelocity();
                        cn.colourIdx = note->getColour();
                        snap.notes.push_back (cn);
                    }

                    snapshots.push_back (std::move (snap));
                }
                else if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    const auto file = wc->getSourceFileReference().getFile();
                    if (! file.existsAsFile())
                        continue;

                    CapturedClip snap;
                    snap.track = track;
                    snap.isMidi = false;
                    snap.name = wc->getName();
                    snap.segStartBeat = segStart;
                    snap.segEndBeat = segEnd;
                    snap.clipStartBeat = cStart;
                    snap.wavFile = file;
                    snap.existingOffsetSec = wc->getPosition().getOffset().inSeconds();
                    snap.autoTempo = wc->getAutoTempo();
                    snap.autoPitch = wc->getAutoPitch();
                    snap.pitchChange = wc->getPitchChange();
                    snap.gainDb = wc->getGainDB();
                    snap.loopBeats = wc->getLoopInfo().getNumBeats();
                    snapshots.push_back (std::move (snap));
                }
            }
        }

        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Duplicate Arrangement Section");

        int clipsDuplicated = 0;

        for (const auto& snap : snapshots)
        {
            const double newStartBeat = destBeat + (snap.segStartBeat - startBeat);
            const double newEndBeat   = destBeat + (snap.segEndBeat - startBeat);
            const tracktion::TimeRange newRange {
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (newStartBeat)),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (newEndBeat))
            };

            if (snap.isMidi)
            {
                if (auto* newMc = dynamic_cast<te::MidiClip*> (
                        snap.track->insertNewClip (te::TrackItem::Type::midi, snap.name, newRange, nullptr)))
                {
                    auto& seq = newMc->getSequence();
                    for (const auto& cn : snap.notes)
                    {
                        seq.addNote (cn.pitch,
                                     tracktion::BeatPosition::fromBeats (cn.startBeat),
                                     tracktion::BeatDuration::fromBeats (cn.lengthBeats),
                                     cn.velocity,
                                     cn.colourIdx,
                                     &um);
                    }
                    ++clipsDuplicated;
                }
            }
            else
            {
                const double trimDeltaSec = (snap.segStartBeat - snap.clipStartBeat)
                                          * (60.0 / std::max (40.0, edit->tempoSequence.getTempo (0)->getBpm()));
                const te::ClipPosition clipPos {
                    newRange,
                    tracktion::TimeDuration::fromSeconds (std::max (0.0, snap.existingOffsetSec + trimDeltaSec))
                };

                if (auto newWc = snap.track->insertWaveClip (snap.name, snap.wavFile, clipPos, false))
                {
                    newWc->getSourceFileReference().setToFile (
                        snap.wavFile, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                    newWc->setAutoTempo (snap.autoTempo);
                    newWc->setAutoPitch (snap.autoPitch);
                    newWc->setPitchChange (snap.pitchChange);
                    newWc->setGainDB (snap.gainDb);
                    if (snap.loopBeats > 0.0)
                        newWc->getLoopInfo().setNumBeats (snap.loopBeats);
                    ++clipsDuplicated;
                }
            }
        }

        const double destEndBeat = destBeat + (endBeat - startBeat);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP duplicated " + juce::String (clipsDuplicated) + " clips to beat " + juce::String (destBeat, 1));

        auto* out = new juce::DynamicObject();
        out->setProperty ("clips_duplicated", clipsDuplicated);
        out->setProperty ("dest_start_beat", destBeat);
        out->setProperty ("dest_end_beat", destEndBeat);
        return makeResultResponse (id, juce::var (out));
    }

    // 26. recording.comp_takes (list / select / flatten multi-take loop comps)
    if (method == "recording.comp_takes")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        const juce::String action = params.getProperty ("action", "list").toString().trim().toLowerCase();
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        auto* track = tracks[trackIdx];

        if (action == "list")
        {
            juce::Array<juce::var> takesArr;
            for (const auto& info : RecordingManager::getTrackTakes (*track))
            {
                auto* t = new juce::DynamicObject();
                t->setProperty ("file", info.file);
                t->setProperty ("name", info.name);
                t->setProperty ("start_beat", info.startBeat);
                t->setProperty ("end_beat", info.endBeat);
                t->setProperty ("active", info.active);
                takesArr.add (juce::var (t));
            }

            auto* res = new juce::DynamicObject();
            res->setProperty ("track_index", trackIdx);
            res->setProperty ("takes", takesArr);
            return makeResultResponse (id, juce::var (res));
        }

        if (action == "select")
        {
            const int laneIdx = static_cast<int> (params.getProperty ("lane_index", 0));
            const int takeIdx = static_cast<int> (params.getProperty ("take_index", -1));
            // T-13: the undo transaction lives inside
            // RecordingManager::selectActiveTake ("Select Active Take").
            if (! RecordingManager::selectActiveTake (*edit, *track, laneIdx, takeIdx))
                return makeErrorResponse (id, -32602, "Invalid lane_index/take_index");

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("MCP selected take " + juce::String (takeIdx + 1)
                                    + " on track " + juce::String (trackIdx + 1));

            auto* res = new juce::DynamicObject();
            res->setProperty ("track_index", trackIdx);
            res->setProperty ("lane_index", laneIdx);
            res->setProperty ("take_index", takeIdx);
            res->setProperty ("selected", true);
            return makeResultResponse (id, juce::var (res));
        }

        if (action == "flatten")
        {
            const double startBeat = static_cast<double> (params.getProperty ("start_beat", 0.0));
            const double endBeat   = static_cast<double> (params.getProperty ("end_beat", 4.0));
            const double xfadeMs   = juce::jlimit (0.0, 2000.0,
                static_cast<double> (params.getProperty ("crossfade_ms", 10.0)));
            const int laneIdx      = static_cast<int> (params.getProperty ("lane_index", -1));

            if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || endBeat <= startBeat)
                return makeErrorResponse (id, -32602, "Invalid start_beat/end_beat range");

            // T-13: the undo transaction lives inside
            // RecordingManager::flattenCompToClip ("Flatten Take Comp").
            const juce::File compFile = RecordingManager::flattenCompToClip (
                *edit, *track, startBeat, endBeat, xfadeMs, laneIdx);
            if (! compFile.existsAsFile())
                return makeErrorResponse (id, -32603, "No active takes to flatten");

            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("MCP flattened take comp on track " + juce::String (trackIdx + 1));

            auto* res = new juce::DynamicObject();
            res->setProperty ("track_index", trackIdx);
            res->setProperty ("output_file", compFile.getFullPathName());
            res->setProperty ("start_beat", startBeat);
            res->setProperty ("end_beat", endBeat);
            res->setProperty ("crossfade_ms", xfadeMs);
            return makeResultResponse (id, juce::var (res));
        }

        return makeErrorResponse (id, -32602, "Invalid comp action: " + action);
    }

    // WO-021: audio.analyze_vo_specs — BS.1770 / ACX / audition spec analyzer
    if (method == "audio.analyze_vo_specs")
    {
        const juce::String profileRaw = params.getProperty ("profile", "acx").toString().trim().toLowerCase();
        const juce::String profile = (profileRaw == "audition") ? "audition" : "acx";
        juce::File wav;

        const juce::String rawPath = params.getProperty ("file_path", "").toString().trim();
        if (rawPath.isNotEmpty())
        {
            wav = juce::File::isAbsolutePath (rawPath) ? juce::File (rawPath)
                                                       : juce::File::getCurrentWorkingDirectory().getChildFile (rawPath);
        }
        else if (edit != nullptr)
        {
            const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
            const int clipIdx = static_cast<int> (params.getProperty ("clip_index", 0));
            auto tracks = te::getAudioTracks (*edit);
            if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
                return makeErrorResponse (id, -32602, "Invalid track_index");

            int seen = 0;
            for (auto* c : tracks[trackIdx]->getClips())
            {
                if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    if (seen++ == clipIdx)
                    {
                        wav = wc->getSourceFileReference().getFile();
                        break;
                    }
                }
            }
        }

        if (! wav.existsAsFile())
            return makeErrorResponse (id, -32602, "Missing or unreadable file_path / clip for spec analysis");

        const auto analysis = tcs::vo::VocalSpecAnalyzer::analyzeWavFile (wav, profile);
        juce::Array<juce::var> issues;
        for (const auto& issue : analysis.issues)
            issues.add (issue);

        auto* res = new juce::DynamicObject();
        res->setProperty ("passed", analysis.passed);
        res->setProperty ("profile", analysis.profile);
        res->setProperty ("measurement", analysis.measurement);
        res->setProperty ("file_path", wav.getFullPathName());
        res->setProperty ("lufs", analysis.lufs);
        res->setProperty ("rms_db", analysis.rmsDb);
        res->setProperty ("peak_db", analysis.peakDb);
        res->setProperty ("noise_floor_db", analysis.noiseFloorDb);
        res->setProperty ("head_silence_sec", analysis.headSilenceSec);
        res->setProperty ("tail_silence_sec", analysis.tailSilenceSec);
        res->setProperty ("sample_rate", analysis.sampleRate);
        res->setProperty ("num_channels", analysis.numChannels);
        res->setProperty ("duration_sec", analysis.durationSec);
        res->setProperty ("issues", juce::var (issues));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-021: recording.export_abc_audition — concatenate tagged takes with gaps
    if (method == "recording.export_abc_audition")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        std::vector<int> takeIndices;
        if (const auto* arr = params.getProperty ("take_indices", juce::var()).getArray())
            for (const auto& v : *arr)
                takeIndices.push_back (static_cast<int> (v));
        if (takeIndices.empty())
            takeIndices = { 0, 1, 2 };

        const double gapSeconds = juce::jlimit (0.0, 10.0,
            static_cast<double> (params.getProperty ("gap_seconds", 1.5)));
        const bool mono = static_cast<bool> (params.getProperty ("mono", true));

        juce::File outWav;
        const juce::String rawOut = params.getProperty ("output_path", "").toString().trim();
        if (rawOut.isNotEmpty())
            outWav = juce::File::isAbsolutePath (rawOut) ? juce::File (rawOut)
                                                        : juce::File::getCurrentWorkingDirectory().getChildFile (rawOut);
        else
        {
            const juce::File dir = getTakesDirectoryCallback ? getTakesDirectoryCallback()
                : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tcs_abc_audition");
            outWav = dir.getNonexistentChildFile ("ABC_Audition", ".wav", false);
        }

        // T-09: the audition file is written at the takes' own sample rate
        // (see RecordingManager::exportAbcAuditionString) and the response
        // reports it, so a 48 kHz take string is never mistaken for 44.1 kHz.
        double auditionSampleRate = 0.0;
        if (! RecordingManager::exportAbcAuditionString (*tracks[trackIdx], takeIndices, gapSeconds, outWav, mono, &auditionSampleRate))
            return makeErrorResponse (id, -32603, "Could not export A/B/C audition string");

        auto* res = new juce::DynamicObject();
        res->setProperty ("output_file", outWav.getFullPathName());
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("gap_seconds", gapSeconds);
        res->setProperty ("mono", mono);
        res->setProperty ("sample_rate", auditionSampleRate);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-021: recording.punch_and_roll — stitch prior take into a new take
    if (method == "recording.punch_and_roll")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const auto resolveFile = [] (const juce::String& raw) -> juce::File
        {
            const auto trimmed = raw.trim();
            return juce::File::isAbsolutePath (trimmed) ? juce::File (trimmed)
                                                        : juce::File::getCurrentWorkingDirectory().getChildFile (trimmed);
        };
        const juce::File priorWav = resolveFile (params.getProperty ("prior_wav", "").toString());
        const juce::File newWav = resolveFile (params.getProperty ("new_take_wav", "").toString());
        if (! priorWav.existsAsFile() || ! newWav.existsAsFile())
            return makeErrorResponse (id, -32602, "prior_wav / new_take_wav must exist");

        const double xfadeMs = juce::jlimit (5.0, 100.0,
            static_cast<double> (params.getProperty ("crossfade_ms", 15.0)));
        // N-04 (option b): the pre-roll statics were write-only — the
        // handler hardcoded 3.0 s and never read a `pre_roll_seconds`
        // param, so the walkthrough's {"pre_roll_seconds": 2.0} example
        // silently fell through to punch_seconds = 0.0 and failed, and a
        // menu preset ("1 s pre-roll") had no effect on the next punch.
        // The param now wins when present; else `punch_seconds` (legacy);
        // else the configured default from the in-app menu presets. The
        // resolved value is stored back via configurePunchAndRoll so the
        // statics are the live defaults, and echoed in the result.
        double preRollSeconds;
        if (params.hasProperty ("pre_roll_seconds"))
            preRollSeconds = static_cast<double> (params.getProperty ("pre_roll_seconds", 3.0));
        else if (params.hasProperty ("punch_seconds"))
            preRollSeconds = static_cast<double> (params.getProperty ("punch_seconds", 0.0));
        else
            preRollSeconds = RecordingManager::getPunchPreRollSeconds();
        RecordingManager::configurePunchAndRoll (preRollSeconds, xfadeMs);
        const double punchSeconds = RecordingManager::getPunchPreRollSeconds();

        juce::File outWav;
        const juce::String rawOut = params.getProperty ("output_path", "").toString().trim();
        if (rawOut.isNotEmpty())
            outWav = resolveFile (rawOut);
        else
        {
            const juce::File dir = getTakesDirectoryCallback ? getTakesDirectoryCallback()
                : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tcs_punch_roll");
            outWav = dir.getNonexistentChildFile ("PunchRoll", ".wav", false);
        }

        // T-13: the take import transacts inside
        // RecordingManager::executePunchAndRollSplice via addRecordedTake
        // ("Add Recorded Take"); the splice itself writes files only.
        const juce::File result = RecordingManager::executePunchAndRollSplice (
            *edit, *tracks[trackIdx], priorWav, newWav, punchSeconds, xfadeMs, outWav);
        if (! result.existsAsFile())
            return makeErrorResponse (id, -32603, "Punch-and-roll splice failed");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("Punch-and-roll splice at " + juce::String (punchSeconds, 2) + " s");

        auto* res = new juce::DynamicObject();
        res->setProperty ("output_file", result.getFullPathName());
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("punch_seconds", punchSeconds);
        res->setProperty ("pre_roll_seconds", punchSeconds);
        res->setProperty ("crossfade_ms", xfadeMs);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-022: vo.set_script — persist teleprompter copy in the Edit state
    if (method == "vo.set_script")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        if (! params.hasProperty ("text"))
            return makeErrorResponse (id, -32602, "Missing text");

        const juce::String title = params.getProperty ("title", "VO Script").toString();
        const juce::String text = params.getProperty ("text", "").toString();
        const int wpm = juce::jlimit (80, 220, static_cast<int> (params.getProperty ("wpm", 140)));
        const bool adrEnabled = static_cast<bool> (params.getProperty ("adr_enabled", false));
        const double adrLineSec = juce::jlimit (1.0, 15.0,
            static_cast<double> (params.getProperty ("adr_line_sec", 4.0)));

        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("VO Booth Script Update");
        auto tree = edit->state.getOrCreateChildWithName (juce::Identifier ("VOSCRIPT"), &um);
        tree.setProperty (juce::Identifier ("title"), title, &um);
        tree.setProperty (juce::Identifier ("text"), text, &um);
        tree.setProperty (juce::Identifier ("wpm"), wpm, &um);
        tree.setProperty (juce::Identifier ("adrEnabled"), adrEnabled, &um);
        tree.setProperty (juce::Identifier ("adrLineSec"), adrLineSec, &um);
        tree.setProperty (juce::Identifier ("fontSize"), tree.getProperty (juce::Identifier ("fontSize"), 18.0), &um);
        tree.setProperty (juce::Identifier ("adrBeepIntervalSec"),
                          tree.getProperty (juce::Identifier ("adrBeepIntervalSec"), 0.65), &um);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("VO script loaded: " + title);

        auto* res = new juce::DynamicObject();
        res->setProperty ("title", title);
        res->setProperty ("text", text);
        res->setProperty ("wpm", wpm);
        res->setProperty ("adr_enabled", adrEnabled);
        res->setProperty ("adr_line_sec", adrLineSec);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-022: vo.get_script — script state plus timeline cue markers
    if (method == "vo.get_script")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const auto tree = edit->state.getChildWithName (juce::Identifier ("VOSCRIPT"));
        juce::Array<juce::var> markers;
        for (auto* marker : edit->getMarkerManager().getMarkers())
        {
            if (marker == nullptr)
                continue;
            auto* m = new juce::DynamicObject();
            m->setProperty ("name", marker->getName());
            m->setProperty ("marker_id", marker->getMarkerID());
            m->setProperty ("time_seconds", marker->getPosition().getStart().inSeconds());
            markers.add (juce::var (m));
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("title", tree.getProperty (juce::Identifier ("title"), "").toString());
        res->setProperty ("text", tree.getProperty (juce::Identifier ("text"), "").toString());
        res->setProperty ("wpm", static_cast<int> (tree.getProperty (juce::Identifier ("wpm"), 140)));
        res->setProperty ("adr_enabled", static_cast<bool> (tree.getProperty (juce::Identifier ("adrEnabled"), false)));
        res->setProperty ("adr_line_sec", static_cast<double> (tree.getProperty (juce::Identifier ("adrLineSec"), 4.0)));
        res->setProperty ("markers", juce::var (markers));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-022: vo.build_demo_reel_layout — voice strip + ducked music bed
    if (method == "vo.build_demo_reel_layout")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        auto tracks = te::getAudioTracks (*edit);
        const int voiceIdx = static_cast<int> (params.getProperty ("voice_track_index", 0));
        const int bedIdx = static_cast<int> (params.getProperty ("bed_track_index", voiceIdx + 1));
        if (! juce::isPositiveAndBelow (voiceIdx, tracks.size())
            || ! juce::isPositiveAndBelow (bedIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid voice_track_index / bed_track_index");

        const double duckThreshold = juce::jlimit (-60.0, 0.0,
            static_cast<double> (params.getProperty ("duck_threshold_db", -20.0)));
        const double duckRatio = juce::jlimit (1.0, 20.0,
            static_cast<double> (params.getProperty ("duck_ratio", 6.0)));

        auto* voiceTrack = tracks[voiceIdx];
        auto* bedTrack = tracks[bedIdx];

        auto vocal = edit->getPluginCache().createNewPlugin (VocalChannelPlugin::xmlTypeName, {});
        if (vocal != nullptr)
            PluginPresetManager::applyFactoryPreset (*vocal, "ACX Audiobook");

        auto sidechain = edit->getPluginCache().createNewPlugin (SidechainCompressorPlugin::xmlTypeName, {});
        if (sidechain != nullptr)
        {
            PluginPresetManager::applyFactoryPreset (*sidechain, "Vocal Duck");
            if (auto p = sidechain->getAutomatableParameterByID ("thresholdDb"))
                p->setParameter (static_cast<float> (duckThreshold), juce::sendNotification);
            if (auto p = sidechain->getAutomatableParameterByID ("ratio"))
                p->setParameter (static_cast<float> (duckRatio), juce::sendNotification);
        }

        if (vocal == nullptr || sidechain == nullptr)
            return makeErrorResponse (id, -32603, "Could not create VO demo reel plugins");

        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("VO Demo Reel Layout");
        voiceTrack->pluginList.insertPlugin (vocal, getInsertIndexBeforeTerminalPlugins (*voiceTrack), nullptr);
        bedTrack->pluginList.insertPlugin (sidechain, getInsertIndexBeforeTerminalPlugins (*bedTrack), nullptr);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("VO demo reel layout wired on tracks " + juce::String (voiceIdx)
                                + " / " + juce::String (bedIdx));

        auto* res = new juce::DynamicObject();
        res->setProperty ("voice_track_index", voiceIdx);
        res->setProperty ("bed_track_index", bedIdx);
        res->setProperty ("vocal_plugin", VocalChannelPlugin::xmlTypeName);
        res->setProperty ("duck_plugin", SidechainCompressorPlugin::xmlTypeName);
        res->setProperty ("vocal_preset", "ACX Audiobook");
        res->setProperty ("duck_preset", "Vocal Duck");
        return makeResultResponse (id, juce::var (res));
    }

    // WO-023: game.forge_sfx_batch — deterministic procedural SFX variations
    if (method == "game.forge_sfx_batch")
    {
        const auto category = tcs::game::SfxForgeEngine::parseCategory (
            params.getProperty ("category", "gunshot_tactical").toString());
        const int count = juce::jlimit (1, 16, static_cast<int> (params.getProperty ("count", 6)));
        const std::uint64_t seed = static_cast<std::uint64_t> (
            juce::jlimit (0.0, 1.0e9, static_cast<double> (params.getProperty ("seed", 42))));
        const double durationSec = juce::jlimit (0.05, 10.0,
            static_cast<double> (params.getProperty ("duration_sec", 0.5)));
        const double peakDb = juce::jlimit (-60.0, 0.0,
            static_cast<double> (params.getProperty ("peak_db", -1.0)));
        // P5-02: "opus" writes `.opus` (lossy, opt-in); anything else is WAV.
        const juce::String format = params.getProperty ("format", "wav").toString().trim().toLowerCase();
        const juce::String prefixRaw = params.getProperty ("prefix", "").toString().trim();
        const juce::String prefix = prefixRaw.isNotEmpty()
            ? prefixRaw : tcs::game::SfxForgeEngine::categoryName (category);

        // Recon6 Q-03: the prefix is a filename fragment, never a path —
        // refuse `..` / `/` / `\` before it ever reaches getChildFile.
        if (! tcs::isSafeExportFileName (prefix))
            return makeErrorResponse (id, -32602, "Invalid prefix: must be a plain file name");

        juce::File outDir;
        const juce::String rawDir = params.getProperty ("output_dir", "").toString().trim();
        if (rawDir.isNotEmpty())
        {
            // Recon6 Q-02: a caller-chosen output directory must stay
            // under the project/export directory (see audio.export_wav).
            const auto projectFile = getRpcProjectFile (getProjectFileCallback);
            const auto safeDir = tcs::resolveSafeExportDirectory (
                juce::File (rawDir),
                getRpcExportRoots (projectFile, getTakesDirectoryCallback));
            if (! safeDir.ok)
                return makeErrorResponse (id, -32602, safeDir.error);
            outDir = safeDir.file;
        }
        else
            outDir = (getTakesDirectoryCallback ? getTakesDirectoryCallback() : juce::File::getSpecialLocation (juce::File::tempDirectory))
                         .getChildFile ("SfxForge");

        juce::Array<juce::File> files;
        const int written = tcs::game::SfxForgeEngine::generateSfxVariations (
            category, outDir, prefix, count, seed, durationSec, peakDb, &files, format);
        if (written <= 0)
            return makeErrorResponse (id, -32603, "SFX batch produced no files");

        juce::Array<juce::var> paths;
        for (const auto& file : files)
            paths.add (file.getFullPathName());

        const int importTrack = static_cast<int> (params.getProperty ("import_first_to_track", -1));
        if (importTrack >= 0 && edit != nullptr)
        {
            auto tracks = te::getAudioTracks (*edit);
            if (juce::isPositiveAndBelow (importTrack, tracks.size()))
            {
                const double endBeat = edit->tempoSequence
                    .toBeats (tracktion::TimePosition::fromSeconds (durationSec)).inBeats();
                // T-13: the optional import transacts inside
                // RecordingManager::addRecordedTake ("Add Recorded Take");
                // the pure-render path touches no Edit state.
                RecordingManager::addRecordedTake (*edit, *tracks[importTrack], files.getFirst(),
                                                   0.0, endBeat);
                if (onEditMutatedByRpc)
                    onEditMutatedByRpc ("Imported forged SFX take onto track " + juce::String (importTrack));
            }
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("category", tcs::game::SfxForgeEngine::categoryName (category));
        res->setProperty ("count", written);
        res->setProperty ("seed", static_cast<juce::int64> (seed));
        res->setProperty ("output_dir", outDir.getFullPathName());
        res->setProperty ("files", juce::var (paths));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-023: audio.export_seamless_loop — click-free tail-wrapped game loop
    if (method == "audio.export_seamless_loop")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const double startBeat = static_cast<double> (params.getProperty ("start_beat", 0.0));
        const double endBeat = static_cast<double> (params.getProperty ("end_beat", 8.0));
        if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || endBeat <= startBeat)
            return makeErrorResponse (id, -32602, "Invalid start_beat / end_beat");

        const juce::String rawOut = params.getProperty ("output_path", "").toString().trim();
        if (rawOut.isEmpty())
            return makeErrorResponse (id, -32602, "Missing output_path");

        // Recon6 Q-02: same choke point as audio.export_wav (see above).
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeOut = tcs::resolveSafeExportPath (
            juce::File (rawOut), projectFile,
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeOut.ok)
            return makeErrorResponse (id, -32602, safeOut.error);
        const juce::File outWav = safeOut.file;

        const double tailSeconds = juce::jlimit (0.1, 5.0,
            static_cast<double> (params.getProperty ("tail_seconds", 2.0)));
        const double targetLufs = juce::jlimit (-40.0, -3.0,
            static_cast<double> (params.getProperty ("target_lufs", -14.0)));
        // P5-02: "opus" writes `.opus` (lossy, opt-in — the caller supplies
        // the extension); anything else is WAV.
        const juce::String format = params.getProperty ("format", "wav").toString().trim().toLowerCase();
        // F-06: `sample_rate` <= 0 renders at the session (device) rate.
        const double sampleRate = static_cast<double> (params.getProperty ("sample_rate", 0.0));

        // Audit A-m3: see audio.export_wav above (30 s pooled wait).
        // T-13: intentionally transaction-free — render/file output only, no
        // Edit mutation.
        MixdownExporter::RenderOptions ipcLoopOptions;
        ipcLoopOptions.timeoutMs = 30000;
        ipcLoopOptions.protectedFile = projectFile;

        // Spec 02, rule 4: the result records whether the sample-peak
        // ceiling bound (`limited`) and the LUFS actually achieved —
        // a limited export reports limited, never silent success at
        // the target. The ceiling is labelled sample-peak (rule 6):
        // there is still no true-peak estimator.
        tcs::loudness::LoudnessApplyResult loopApply;
        if (! MixdownExporter::exportSeamlessLoopWav (*edit, startBeat, endBeat, outWav, targetLufs, tailSeconds, ipcLoopOptions, sampleRate, format, &loopApply))
            return makeErrorResponse (id, -32603, "Seamless loop render failed");

        const double actualRate = sampleRate > 0.0
            ? std::max (8000.0, sampleRate)
            : std::max (8000.0, edit->engine.getDeviceManager().getSampleRate());
        auto* res = new juce::DynamicObject();
        res->setProperty ("output_file", outWav.getFullPathName());
        res->setProperty ("start_beat", startBeat);
        res->setProperty ("end_beat", endBeat);
        res->setProperty ("tail_seconds", tailSeconds);
        res->setProperty ("target_lufs", targetLufs);
        res->setProperty ("achieved_lufs", loopApply.achievedLufs);
        res->setProperty ("limited", loopApply.limited);
        res->setProperty ("peak_ceiling", "sample-peak");
        res->setProperty ("sample_rate", actualRate);
        res->setProperty ("format", format);
        res->setProperty ("measurement", "bs1770_k_weighted_gated");
        return makeResultResponse (id, juce::var (res));
    }

    // WO-024: game.export_adaptive_stems — phase-locked intensity layers
    if (method == "game.export_adaptive_stems")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const double startBeat = static_cast<double> (params.getProperty ("start_beat", 0.0));
        const double endBeat = static_cast<double> (params.getProperty ("end_beat", 8.0));
        if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || endBeat <= startBeat)
            return makeErrorResponse (id, -32602, "Invalid start_beat / end_beat");

        const juce::String rawDir = params.getProperty ("output_dir", "").toString().trim();
        if (rawDir.isEmpty())
            return makeErrorResponse (id, -32602, "Missing output_dir");

        // Recon6 Q-02: a caller-chosen output directory must stay under
        // the project/export directory (see audio.export_wav).
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeDir = tcs::resolveSafeExportDirectory (
            juce::File (rawDir),
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeDir.ok)
            return makeErrorResponse (id, -32602, safeDir.error);
        const juce::File outDir = safeDir.file;
        const double targetLufs = juce::jlimit (-40.0, -3.0,
            static_cast<double> (params.getProperty ("target_lufs", -14.0)));
        // P5-02: "opus" writes `.opus` stems (lossy, opt-in); anything else
        // is WAV.
        const juce::String format = params.getProperty ("format", "wav").toString().trim().toLowerCase();
        // F-06/O-m16: `sample_rate` <= 0 renders at the session (device)
        // rate, and the silent stem uses the same rate (see
        // GameAssetExporter::exportAdaptiveBgmStems).
        const double sampleRate = static_cast<double> (params.getProperty ("sample_rate", 0.0));

        // T-13: intentionally transaction-free — render/file output only, no
        // Edit mutation.
        juce::Array<tcs::game::StemLayer> layers;
        const auto layersVar = params.getProperty ("layers", juce::var());
        if (auto* object = layersVar.getDynamicObject())
        {
            for (const auto& prop : object->getProperties())
            {
                tcs::game::StemLayer layer;
                layer.name = prop.name.toString().trim();
                if (layer.name.isEmpty())
                    continue;
                // Recon6 Q-03: a layer name is a filename fragment — refuse
                // `..` / `/` / `\` before it ever reaches getChildFile.
                if (! tcs::isSafeExportFileName (layer.name))
                    return makeErrorResponse (id, -32602, "Invalid layer name: must be a plain file name");
                if (auto* array = prop.value.getArray())
                {
                    for (const auto& v : *array)
                        layer.trackIndices.add (static_cast<int> (v));
                }
                else if (prop.value.isInt() || prop.value.isInt64() || prop.value.isDouble())
                    layer.trackIndices.add (static_cast<int> (prop.value));
                layers.add (layer);
            }
        }
        if (layers.isEmpty())
            return makeErrorResponse (id, -32602, "Missing layers map");

        juce::Array<juce::File> files;
        const int written = tcs::game::GameAssetExporter::exportAdaptiveBgmStems (
            *edit, startBeat, endBeat, outDir, layers, targetLufs, &files, sampleRate, format);
        if (written <= 0)
            return makeErrorResponse (id, -32603, "No adaptive stems were rendered");

        juce::Array<juce::var> paths;
        for (const auto& file : files)
            paths.add (file.getFullPathName());

        const double actualRate = sampleRate > 0.0
            ? std::max (8000.0, sampleRate)
            : std::max (8000.0, edit->engine.getDeviceManager().getSampleRate());
        auto* res = new juce::DynamicObject();
        res->setProperty ("count", written);
        res->setProperty ("output_dir", outDir.getFullPathName());
        res->setProperty ("start_beat", startBeat);
        res->setProperty ("end_beat", endBeat);
        res->setProperty ("target_lufs", targetLufs);
        res->setProperty ("sample_rate", actualRate);
        res->setProperty ("format", format);
        res->setProperty ("files", juce::var (paths));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-024: game.process_vox_barks — trim, fade and normalize VOX barks
    if (method == "game.process_vox_barks")
    {
        const juce::String rawDir = params.getProperty ("output_dir", "").toString().trim();
        if (rawDir.isEmpty())
            return makeErrorResponse (id, -32602, "Missing output_dir");

        // Recon6 Q-02: a caller-chosen output directory must stay under
        // the project/export directory (see audio.export_wav).
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeDir = tcs::resolveSafeExportDirectory (
            juce::File (rawDir),
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeDir.ok)
            return makeErrorResponse (id, -32602, safeDir.error);
        const juce::File outDir = safeDir.file;

        const juce::String prefix = params.getProperty ("prefix", "actor_bark").toString().trim();
        const auto split = prefix.indexOfChar ('_');
        const juce::String actor = split > 0 ? prefix.substring (0, split) : prefix;
        const juce::String action = split > 0 ? prefix.substring (split + 1) : "bark";

        // Recon6 Q-03: actor/action are filename fragments — refuse `..` /
        // `/` / `\` before they ever reach getChildFile.
        if (! tcs::isSafeExportFileName (actor) || ! tcs::isSafeExportFileName (action))
            return makeErrorResponse (id, -32602, "Invalid prefix: must be a plain file name");
        const double targetLufs = juce::jlimit (-60.0, 0.0,
            static_cast<double> (params.getProperty ("target_lufs", -16.0)));

        juce::Array<juce::File> inputs;
        if (auto* array = params.getProperty ("input_files", juce::var()).getArray())
        {
            for (const auto& v : *array)
            {
                const auto path = v.toString().trim();
                if (path.isNotEmpty())
                    inputs.add (juce::File (path));
            }
        }
        if (inputs.isEmpty())
            return makeErrorResponse (id, -32602, "Missing input_files");

        // T-13: intentionally transaction-free — render/file output only, no
        // Edit mutation.
        // Spec 02, rule 4: the result records, per written bark, whether
        // the sample-peak ceiling bound (`limited_count`, plus the
        // per-bark `achieved_lufs`) — a limited bark reports limited,
        // never silent success at the target. The ceiling is labelled
        // sample-peak (rule 6): there is still no true-peak estimator.
        juce::Array<juce::File> files;
        juce::Array<tcs::loudness::LoudnessApplyResult> applyResults;
        const int written = tcs::game::GameAssetExporter::processVoxBarkBatch (
            inputs, outDir, actor, action, targetLufs, &files, &applyResults);
        if (written <= 0)
            return makeErrorResponse (id, -32603, "No VOX barks were processed");

        juce::Array<juce::var> paths;
        for (const auto& file : files)
            paths.add (file.getFullPathName());

        int limitedCount = 0;
        juce::Array<juce::var> achievedLufs;
        for (const auto& apply : applyResults)
        {
            if (apply.limited)
                ++limitedCount;
            achievedLufs.add (apply.achievedLufs);
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("count", written);
        res->setProperty ("output_dir", outDir.getFullPathName());
        res->setProperty ("target_lufs", targetLufs);
        res->setProperty ("achieved_lufs", juce::var (achievedLufs));
        res->setProperty ("limited_count", limitedCount);
        res->setProperty ("peak_ceiling", "sample-peak");
        res->setProperty ("files", juce::var (paths));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-024: game.export_godot_pack — gather all WAVs and write audio_manifest.json
    if (method == "game.export_godot_pack")
    {
        const juce::String rawDir = params.getProperty ("output_dir", "").toString().trim();
        if (rawDir.isEmpty())
            return makeErrorResponse (id, -32602, "Missing output_dir");

        // Recon6 Q-02: a caller-chosen output directory must stay under
        // the project/export directory (see audio.export_wav).
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeDir = tcs::resolveSafeExportDirectory (
            juce::File (rawDir),
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeDir.ok)
            return makeErrorResponse (id, -32602, safeDir.error);
        const juce::File rootDir = safeDir.file;
        rootDir.createDirectory();

        // T-13: intentionally transaction-free — reads WAVs on disk and
        // writes a JSON manifest; no Edit mutation.
        juce::Array<tcs::game::ManifestAsset> assets;
        for (const auto* category : { "bgm", "sfx", "ambient", "vox" })
        {
            const auto dir = rootDir.getChildFile (category);
            if (! dir.isDirectory())
                continue;
            const auto wavs = dir.findChildFiles (juce::File::findFiles, false, "*.wav");
            for (const auto& wav : wavs)
            {
                const auto relative = juce::String (category) + "/" + wav.getFileName();
                auto asset = tcs::game::GameAssetExporter::analyseAsset (
                    wav, relative, category, juce::String (category) == "bgm", category);
                assets.add (asset);
            }
        }

        if (params.getProperty ("include_manifest", true))
            if (! tcs::game::GameAssetExporter::writeAudioManifestJson (
                    rootDir, static_cast<double> (params.getProperty ("bpm", 120.0)), assets))
                return makeErrorResponse (id, -32603, "Could not write audio_manifest.json");

        auto* res = new juce::DynamicObject();
        res->setProperty ("output_dir", rootDir.getFullPathName());
        res->setProperty ("asset_count", assets.size());
        res->setProperty ("manifest", rootDir.getChildFile ("audio_manifest.json").getFullPathName());
        return makeResultResponse (id, juce::var (res));
    }

    // WO-024B: theory.get_catalog — 12 keys, 16 scales, 14 genres, 5 time signatures
    if (method == "theory.get_catalog")
    {
        auto* res = new juce::DynamicObject();
        const auto toVarArray = [] (const juce::StringArray& source)
        {
            juce::Array<juce::var> out;
            for (const auto& item : source)
                out.add (item);
            return juce::var (out);
        };
        res->setProperty ("keys", toVarArray (tcs::theory::MusicTheoryEngine::keys()));
        res->setProperty ("scales", toVarArray (tcs::theory::MusicTheoryEngine::scales()));
        res->setProperty ("genres", toVarArray (tcs::theory::MusicTheoryEngine::genres()));
        res->setProperty ("time_signatures", toVarArray (tcs::theory::MusicTheoryEngine::timeSignatures()));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-024B: midi.generate_song_arrangement — multi-section song-form builder
    if (method == "midi.generate_song_arrangement")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const auto genre = params.getProperty ("genre", "ambient_cinematic").toString().trim().toLowerCase();
        auto profile = tcs::theory::MusicTheoryEngine::genreProfile (genre);
        const auto key = params.getProperty ("key", "C").toString().trim();
        auto scale = params.getProperty ("scale", "").toString().trim().toLowerCase();
        if (scale.isEmpty())
            scale = profile.signatureScale;
        const int bars = juce::jlimit (8, 64, static_cast<int> (params.getProperty ("bars", 16)));
        const double bpm = static_cast<double> (params.getProperty ("bpm", 0.0));
        const int seed = juce::jmax (0, static_cast<int> (params.getProperty ("seed", 42)));
        const auto complexity = params.getProperty ("complexity", "standard").toString().trim().toLowerCase();
        const bool withCounter = static_cast<bool> (params.getProperty ("include_counter_melody", true));

        auto plan = tcs::theory::MusicTheoryEngine::generateStructuredArrangement (
            genre, key, scale, bars, bpm, static_cast<std::uint64_t> (seed), complexity, withCounter);

        edit->ensureNumberOfAudioTracks (plan.trackNames.size());
        auto tracks = te::getAudioTracks (*edit);
        const double endBeat = static_cast<double> (plan.bars) * 4.0;
        const tracktion::TimeRange fullRange {
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (0.0)),
            edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endBeat))
        };

        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Generate Song Arrangement");

        juce::StringArray created;
        int totalNotes = 0;
        for (int ti = 0; ti < plan.trackNames.size() && ti < tracks.size(); ++ti)
        {
            auto* track = tracks[ti];
            track->setName (plan.trackNames[ti]);
            auto* clip = dynamic_cast<te::MidiClip*> (track->insertNewClip (
                te::TrackItem::Type::midi, plan.trackNames[ti], fullRange, nullptr));
            if (clip == nullptr)
                continue;

            auto& seq = clip->getSequence();
            int written = 0;
            for (const auto& note : plan.notes)
            {
                if (note.track != ti)
                    continue;
                seq.addNote (note.midi,
                             tracktion::BeatPosition::fromBeats (note.startBeat),
                             tracktion::BeatDuration::fromBeats (note.lengthBeats),
                             note.velocity, 0, &um);
                ++written;
            }
            totalNotes += written;
            created.add (plan.trackNames[ti]);
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP generated " + juce::String (totalNotes) + " notes across "
                                + juce::String (created.size()) + " arrangement tracks");

        auto* res = new juce::DynamicObject();
        res->setProperty ("genre", plan.genre);
        res->setProperty ("key", plan.key);
        res->setProperty ("scale", plan.scale);
        res->setProperty ("bpm", plan.bpm);
        res->setProperty ("bars", plan.bars);
        res->setProperty ("seed", plan.seed);
        res->setProperty ("complexity", plan.complexity);
        res->setProperty ("time_signature", plan.timeSignature);
        res->setProperty ("sections", juce::var (plan.sections));
        res->setProperty ("tracks_created", juce::var (created));
        res->setProperty ("total_notes", totalNotes);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-025: rpg.set_scene / rpg.trigger_sfx / rpg.get_state
    if (method == "rpg.set_scene" || method == "rpg.trigger_sfx" || method == "rpg.get_state")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const auto findSoundboard = [this] () -> RpgSoundboardPlugin*
        {
            for (auto* track : te::getAudioTracks (*edit))
                if (auto* p = track->pluginList.findFirstPluginOfType<RpgSoundboardPlugin>())
                    return p;
            return nullptr;
        };

        if (method == "rpg.get_state")
        {
            auto* board = findSoundboard();
            juce::Array<juce::var> biomes, effects;
            for (int i = 0; i < RpgSoundboardPlugin::numBiomes; ++i)
                biomes.add (RpgSoundboardPlugin::biomeNames()[i]);
            for (int i = 0; i < RpgSoundboardPlugin::numSfx; ++i)
                effects.add (RpgSoundboardPlugin::sfxNames()[i]);
            // Q-05: report the LIVE levels from the board, not the request
            // params — the caller sends no levels, so the params defaults
            // (0.75 / 0.85) used to be reported regardless of the real
            // levels. The params defaults are only the no-board fallback.
            float ambientLevel = static_cast<float> (params.getProperty ("ambient_level", 0.75));
            float sfxLevel = static_cast<float> (params.getProperty ("sfx_level", 0.85));
            if (board != nullptr)
            {
                if (auto p = board->getAutomatableParameterByID ("ambientLevel"))
                    ambientLevel = p->getCurrentValue();
                if (auto p = board->getAutomatableParameterByID ("sfxLevel"))
                    sfxLevel = p->getCurrentValue();
            }
            auto* res = new juce::DynamicObject();
            res->setProperty ("active_biome", board != nullptr ? board->getActiveBiome() : "none");
            res->setProperty ("mood_intensity", board != nullptr ? board->getMoodIntensity() : 0.0f);
            res->setProperty ("ambient_level", static_cast<double> (ambientLevel));
            res->setProperty ("sfx_level", static_cast<double> (sfxLevel));
            res->setProperty ("available_biomes", juce::var (biomes));
            res->setProperty ("available_sfx", juce::var (effects));
            return makeResultResponse (id, juce::var (res));
        }

        auto* board = findSoundboard();
        if (board == nullptr)
        {
            edit->ensureNumberOfAudioTracks (1);
            auto tracks = te::getAudioTracks (*edit);
            auto* track = tracks.getLast();
            track->setName ("RPG Soundboard");
            auto plugin = edit->getPluginCache().createNewPlugin (RpgSoundboardPlugin::xmlTypeName, {});
            if (plugin == nullptr)
                return makeErrorResponse (id, -32603, "Could not create RPG Soundboard plugin");
            edit->getUndoManager().beginNewTransaction ("Create RPG Soundboard");
            track->pluginList.insertPlugin (plugin, getInsertIndexBeforeTerminalPlugins (*track), nullptr);
            board = dynamic_cast<RpgSoundboardPlugin*> (plugin.get());
            if (onEditMutatedByRpc)
                onEditMutatedByRpc ("Created RPG Soundboard track");
        }
        if (board == nullptr)
            return makeErrorResponse (id, -32603, "RPG Soundboard plugin unavailable");

        if (method == "rpg.set_scene")
        {
            const auto biome = params.getProperty ("biome", "drowned_stars").toString().trim().toLowerCase();
            if (RpgSoundboardPlugin::parseBiome (biome) < 0)
                return makeErrorResponse (id, -32602, "Unknown biome: " + biome);
            // T-13: the scene change is Edit content (biome + automatable
            // parameters). The board-creation path above already opened its
            // own "Create RPG Soundboard" transaction; this one covers the
            // scene mutation on an existing board.
            edit->getUndoManager().beginNewTransaction ("MCP Set RPG Scene");
            board->setBiome (biome);
            const float mood = juce::jlimit (0.0f, 1.0f,
                static_cast<float> (params.getProperty ("mood_intensity", 0.35)));
            if (auto p = board->getAutomatableParameterByID ("moodIntensity"))
                p->setParameter (mood, juce::sendNotification);
            const float crossfade = juce::jlimit (0.5f, 5.0f,
                static_cast<float> (params.getProperty ("crossfade_sec", 2.0)));
            if (auto p = board->getAutomatableParameterByID ("crossfadeSec"))
                p->setParameter (crossfade, juce::sendNotification);
            // Q-05: only touch the levels when the caller sent them — an
            // omitted level used to silently reset to 0.75 / 0.85 on every
            // scene change, whatever the user had set.
            if (params.hasProperty ("ambient_level"))
                if (auto p = board->getAutomatableParameterByID ("ambientLevel"))
                    p->setParameter (juce::jlimit (0.0f, 1.0f,
                        static_cast<float> (params.getProperty ("ambient_level", 0.75))), juce::sendNotification);
            if (params.hasProperty ("sfx_level"))
                if (auto p = board->getAutomatableParameterByID ("sfxLevel"))
                    p->setParameter (juce::jlimit (0.0f, 1.0f,
                        static_cast<float> (params.getProperty ("sfx_level", 0.85))), juce::sendNotification);

            auto* res = new juce::DynamicObject();
            res->setProperty ("active_biome", board->getActiveBiome());
            res->setProperty ("mood_intensity", board->getMoodIntensity());
            res->setProperty ("crossfade_sec", crossfade);
            return makeResultResponse (id, juce::var (res));
        }

        const auto sfxName = params.getProperty ("sfx_name", "sword_clash").toString().trim().toLowerCase();
        const int pad = RpgSoundboardPlugin::parseSfx (sfxName);
        // P-20: an unknown SFX name is an error, not a silent trigger of pad 0.
        if (pad < 0)
            return makeErrorResponse (id, -32602, "Unknown sfx: " + sfxName);
        const float velocity = juce::jlimit (0.0f, 1.0f,
            static_cast<float> (params.getProperty ("velocity", 0.9)));
        // T-13: intentionally transaction-free — triggerPad writes lock-free
        // atomics only, no Edit state.
        board->triggerPad (pad, velocity);
        auto* res = new juce::DynamicObject();
        res->setProperty ("sfx_name", RpgSoundboardPlugin::sfxNames()[pad]);
        res->setProperty ("velocity", velocity);
        res->setProperty ("triggered", true);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-026: vo.apply_preset — instant GM character-voice swap
    if (method == "vo.apply_preset")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const auto preset = params.getProperty ("preset", "ACX Audiobook").toString().trim();
        int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));
        auto tracks = te::getAudioTracks (*edit);
        if (trackIdx < 0)
        {
            for (int i = 0; i < tracks.size(); ++i)
                if (tracks[i]->pluginList.findFirstPluginOfType<VocalChannelPlugin>() != nullptr)
                {
                    trackIdx = i;
                    break;
                }
        }
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "No VocalChannelPlugin track found");

        auto* vocal = tracks[trackIdx]->pluginList.findFirstPluginOfType<VocalChannelPlugin>();
        if (vocal == nullptr)
            return makeErrorResponse (id, -32602, "No VocalChannelPlugin on track");
        // T-13: the undo transaction lives inside
        // PluginPresetManager::applyFactoryPreset ("Load Preset: ...").
        if (! PluginPresetManager::applyFactoryPreset (*vocal, preset))
            return makeErrorResponse (id, -32602, "Unknown vocal preset: " + preset);

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("preset", preset);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-026: rpg.apply_encounter_cue — atomic tabletop encounter directive
    if (method == "rpg.apply_encounter_cue")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");

        const auto event = params.getProperty ("event", "exploration").toString().trim().toLowerCase();
        juce::String biome = params.getProperty ("biome", "").toString().trim().toLowerCase();
        juce::String sfxName = params.getProperty ("sfx_name", "").toString().trim().toLowerCase();
        float mood = 0.35f;
        juce::String gmVoice = params.getProperty ("gm_voice", "").toString().trim().toLowerCase();

        if (event == "boss_reveal")       { biome = "boss_altar"; mood = 1.0f; sfxName = "dragon_roar"; gmVoice = "heroic_narrator"; }
        else if (event == "cosmic_dread") { biome = "drowned_stars"; mood = 0.55f; sfxName = "eldritch_whisper"; gmVoice = "eldritch_monster"; }
        else if (event == "roll_initiative") { biome = "haunted_crypt"; mood = 0.65f; sfxName = "dice_roll"; }
        else if (event == "exploration")  { biome = "ancient_forest"; mood = 0.2f; }
        else if (event == "tavern_rest")  { biome = "rainy_tavern"; mood = 0.15f; sfxName = "healing_chime"; }
        else if (event == "critical_hit") { mood = 0.85f; sfxName = "critical_hit"; }
        else if (event == "spell_cast")   { mood = 0.6f; sfxName = "fireball_cast"; }
        else if (biome.isEmpty())         { biome = "stormy_sea"; }

        // P-20: the event table above only ever assigns valid names, so
        // these fire only on a caller-supplied biome/sfx — same shape as
        // rpg.set_scene / rpg.trigger_sfx, rejected the same way.
        if (RpgSoundboardPlugin::parseBiome (biome) < 0)
            return makeErrorResponse (id, -32602, "Unknown biome: " + biome);
        if (sfxName.isNotEmpty() && RpgSoundboardPlugin::parseSfx (sfxName) < 0)
            return makeErrorResponse (id, -32602, "Unknown sfx: " + sfxName);

        auto* board = [&] () -> RpgSoundboardPlugin*
        {
            for (auto* track : te::getAudioTracks (*edit))
                if (auto* p = track->pluginList.findFirstPluginOfType<RpgSoundboardPlugin>())
                    return p;
            return nullptr;
        }();
        if (board == nullptr)
            return makeErrorResponse (id, -32002, "No RPG Soundboard on the Edit");

        // T-13: the biome/mood change is Edit content (the optional voice
        // preset below opens its own transaction inside applyFactoryPreset).
        edit->getUndoManager().beginNewTransaction ("MCP Apply Encounter Cue");
        board->setBiome (biome);
        if (auto p = board->getAutomatableParameterByID ("moodIntensity"))
            p->setParameter (mood, juce::sendNotification);
        if (sfxName.isNotEmpty())
            board->triggerPad (RpgSoundboardPlugin::parseSfx (sfxName), 0.9f);

        juce::String appliedVoice;
        if (gmVoice.isNotEmpty())
        {
            static const std::pair<const char*, const char*> voiceModes[] {
                { "normal_gm", "ACX Audiobook" },
                { "eldritch_monster", "Deep Trailer / Villain" },
                { "radio_telepathy", "Commercial Bright" },
                { "heroic_narrator", "Anime / Cartoon Lead" }
            };
            for (const auto& mode : voiceModes)
                if (gmVoice == mode.first)
                {
                    for (auto* track : te::getAudioTracks (*edit))
                        if (auto* vocal = track->pluginList.findFirstPluginOfType<VocalChannelPlugin>())
                            if (PluginPresetManager::applyFactoryPreset (*vocal, mode.second))
                            {
                                appliedVoice = mode.second;
                                break;
                            }
                    break;
                }
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("event", event);
        res->setProperty ("biome", biome);
        res->setProperty ("mood_intensity", mood);
        res->setProperty ("sfx_name", sfxName);
        res->setProperty ("gm_voice_preset", appliedVoice);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-027: ghost.ask / ghost.get_state / ghost.set_proactive
    if (method == "ghost.ask" || method == "ghost.get_state" || method == "ghost.set_proactive")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        // Recon6-AUTH: reads must not mutate the Edit. getOrCreateChildWithName
        // inserts a GHOST_TUTOR node on first read, so only the writer
        // (ghost.set_proactive) creates it; the readers use getChildWithName
        // and treat a missing node as defaults. This is what makes ghost.ask
        // / ghost.get_state genuinely read-only methods.
        auto ghostState = (method == "ghost.set_proactive")
                              ? edit->state.getOrCreateChildWithName ("GHOST_TUTOR", nullptr)
                              : edit->state.getChildWithName ("GHOST_TUTOR");

        if (method == "ghost.set_proactive")
        {
            const bool enabled = static_cast<bool> (params.getProperty ("enabled", false));
            // T-13: intentionally transaction-free — the flag is written with
            // an explicit nullptr undo manager: it is UI preference state,
            // not undoable Edit content, so there is no transaction to open.
            ghostState.setProperty ("proactive", enabled, nullptr);
            auto* res = new juce::DynamicObject();
            res->setProperty ("proactive_enabled", enabled);
            return makeResultResponse (id, juce::var (res));
        }

        if (method == "ghost.get_state")
        {
            auto* res = new juce::DynamicObject();
            res->setProperty ("panel_open", static_cast<bool> (ghostState.getProperty ("panel_open", false)));
            res->setProperty ("proactive_enabled", static_cast<bool> (ghostState.getProperty ("proactive", false)));
            // Audit C-02: report the live brain state, not constants. Until
            // MainComponent wires the panel's brain (or Ollama was never
            // reached), this reports the same bundle defaults as before.
            res->setProperty ("ollama_reachable", ghostBrain != nullptr && ghostBrain->wasReachable());
            const auto model = ghostBrain != nullptr ? ghostBrain->getModel() : juce::String();
            res->setProperty ("model", model.isEmpty() ? "qwen2.5:3b" : model);
            const int walkthroughId = static_cast<int> (ghostState.getProperty ("walkthrough_id", -1));
            if (walkthroughId >= 0)
            {
                auto* walk = new juce::DynamicObject();
                walk->setProperty ("id", walkthroughId);
                walk->setProperty ("step", static_cast<int> (ghostState.getProperty ("walkthrough_step", 0)));
                res->setProperty ("walkthrough", juce::var (walk));
            }
            return makeResultResponse (id, juce::var (res));
        }

        const auto question = params.getProperty ("question", "").toString().trim();
        if (question.isEmpty())
            return makeErrorResponse (id, -32602, "Missing question");
        // Audit C-01: honour use_llm. When true, ask the same GhostBrain the
        // in-app panel uses (same prompt shape); the brain falls back to the
        // bundle itself when Ollama is unreachable, so source stays honest.
        const bool useLlm = static_cast<bool> (params.getProperty ("use_llm", true));
        const auto knowledge = GhostKnowledge::answer (question);

        juce::String answerText = knowledge.text;
        juce::String source = "bundle";
        if (useLlm && ghostBrain != nullptr)
        {
            const auto top = GhostKnowledge::topSectionIds (question, 2);
            const auto prompt = "You are Ghost, a dry but helpful tutor inside Toxic Creationz Studio. "
                                "Answer only from the built-in guide and the live session snapshot. "
                                "Never invent a button, menu or shortcut. Say 'Boo.' sparingly. "
                                "Relevant sections: " + top.joinIntoString (", ")
                                + ". Live session: " + ghostSessionSnapshot();
            // Synchronous by necessity: JSON-RPC replies are built on the
            // message thread, and GhostBrain's async callback is marshalled
            // back to that same thread, so waiting on requestAsync would
            // deadlock. askSync shares the attempt code; Ollama answers in
            // seconds on localhost, and a down Ollama fails fast on connect.
            const auto reply = ghostBrain->askSync (question, prompt, true);
            answerText = reply.text;
            if (reply.fromOllama)
                source = "llm";
        }

        auto* res = new juce::DynamicObject();
        res->setProperty ("answer", answerText);
        res->setProperty ("source", source);
        res->setProperty ("section", knowledge.sectionId);

        if (knowledge.actionMethod.isNotEmpty())
        {
            auto* action = new juce::DynamicObject();
            action->setProperty ("label", knowledge.actionLabel);
            action->setProperty ("method", knowledge.actionMethod);
            juce::var actionParams;
            if (juce::JSON::parse (knowledge.actionParamsJson, actionParams).wasOk())
                action->setProperty ("params", actionParams);
            juce::Array<juce::var> actions;
            actions.add (juce::var (action));
            res->setProperty ("actions", juce::var (actions));
        }
        return makeResultResponse (id, juce::var (res));
    }

    // WO-028: audio.get_clip_info — resolve a WaveAudioClip to its source file
    if (method == "audio.get_clip_info")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String clipName = params.getProperty ("clip_name", "").toString().trim();
        const int wantedIndex = static_cast<int> (params.getProperty ("clip_index", 0));
        int waveSeen = -1;
        te::WaveAudioClip* found = nullptr;
        for (auto* clip : tracks[trackIdx]->getClips())
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
            if (wave == nullptr)
                continue;
            ++waveSeen;
            if (clipName.isNotEmpty())
            {
                if (clip->getName() == clipName)
                {
                    found = wave;
                    break;
                }
            }
            else if (waveSeen == wantedIndex)
            {
                found = wave;
                break;
            }
        }
        if (found == nullptr)
            return makeErrorResponse (id, -32602, "WaveAudioClip not found");

        const auto pos = found->getPosition();
        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("clip_name", found->getName());
        res->setProperty ("file_path", found->getSourceFileReference().getFile().getFullPathName());
        res->setProperty ("start_beat", edit->tempoSequence.toBeats (pos.getStart()).inBeats());
        res->setProperty ("duration_sec", pos.time.getLength().inSeconds());
        res->setProperty ("bpm", edit->tempoSequence.getTempo (0)->getBpm());
        return makeResultResponse (id, juce::var (res));
    }

    // WO-028: audio.import_arrangement — one undo for all imported stems
    if (method == "audio.import_arrangement")
    {
        if (edit == nullptr)
            return makeErrorResponse (id, -32002, "No active Edit");
        const auto* stems = params.getProperty ("stems", juce::var()).getArray();
        if (stems == nullptr || stems->isEmpty())
            return makeErrorResponse (id, -32602, "Missing stems array");

        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("MCP Import Arrangement");
        const int baseTrackCount = te::getAudioTracks (*edit).size();
        edit->ensureNumberOfAudioTracks (baseTrackCount + stems->size());
        auto tracks = te::getAudioTracks (*edit);

        juce::Array<int> createdIndices;
        int clipsImported = 0;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();

        for (int i = 0; i < stems->size() && i < tracks.size(); ++i)
        {
            const auto& item = stems->getReference (i);
            if (! item.isObject())
                continue;
            const auto name = item.getProperty ("name", "Stem " + juce::String (i + 1)).toString();
            const auto path = item.getProperty ("file_path", "").toString();
            const auto file = juce::File (path);
            if (! file.existsAsFile())
                continue;

            double duration = 4.0;
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
            if (reader != nullptr && reader->sampleRate > 0.0)
                duration = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;

            const double startBeat = juce::jmax (0.0, static_cast<double> (item.getProperty ("start_beat", 0.0)));
            const auto start = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat));
            const auto end = tracktion::TimePosition::fromSeconds (start.inSeconds() + duration);
            const tracktion::TimeRange range { start, end };
            const te::ClipPosition clipPos { range, tracktion::TimeDuration::fromSeconds (0.0) };

            auto* track = tracks[baseTrackCount + i];
            track->setName (name);
            auto clip = track->insertWaveClip (name, file, clipPos, false);
            if (clip != nullptr)
            {
                clip->getSourceFileReference().setToFile (
                    file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                ++clipsImported;
            }
            createdIndices.add (baseTrackCount + i);
        }

        if (clipsImported == 0)
            return makeErrorResponse (id, -32603, "No arrangement clips were imported");

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP imported " + juce::String (clipsImported) + " arrangement stems");

        auto* res = new juce::DynamicObject();
        res->setProperty ("tracks_created", createdIndices.size());
        res->setProperty ("clips_imported", clipsImported);
        juce::Array<juce::var> indexVars;
        for (int index : createdIndices)
            indexVars.add (index);
        res->setProperty ("track_indices", juce::var (indexVars));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-030: sfx.render_ui_bank / sfx.set_ui_sounds
    if (method == "sfx.render_ui_bank" || method == "sfx.set_ui_sounds")
    {
        auto* service = tcs::ui::UiSoundService::instance();
        if (service == nullptr)
            return makeErrorResponse (id, -32002, "UI sound service unavailable");

        if (method == "sfx.set_ui_sounds")
        {
            const bool enabled = static_cast<bool> (params.getProperty ("enabled", true));
            const double volumeDb = juce::jlimit (-60.0, 0.0,
                static_cast<double> (params.getProperty ("volume_db", -18.0)));
            // T-13: intentionally transaction-free — UiSoundService settings,
            // not Edit state.
            service->setEnabled (enabled);
            service->setVolumeDb (volumeDb);
            auto* res = new juce::DynamicObject();
            res->setProperty ("enabled", enabled);
            res->setProperty ("volume_db", volumeDb);
            return makeResultResponse (id, juce::var (res));
        }

        const int seed = juce::jmax (0, static_cast<int> (params.getProperty ("seed", 42)));
        service->renderBank (seed);
        juce::Array<juce::var> sounds;
        for (const auto& name : tcs::ui::UiSoundService::soundNames())
        {
            auto* item = new juce::DynamicObject();
            item->setProperty ("name", name);
            item->setProperty ("duration_ms", tcs::ui::UiSoundService::durationMs (name));
            sounds.add (juce::var (item));
        }
        auto* res = new juce::DynamicObject();
        res->setProperty ("seed", seed);
        res->setProperty ("sounds", juce::var (sounds));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-033: guitar.solve_tab / guitar.build_pedalboard
    if (method == "guitar.solve_tab")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));
        const int clipIdx  = static_cast<int> (params.getProperty ("clip_index", -1));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        std::vector<tcs::TabNoteInput> inputs;
        const auto& clips = tracks[trackIdx]->getClips();
        for (int cIdx = 0; cIdx < clips.size(); ++cIdx)
        {
            if (clipIdx >= 0 && cIdx != clipIdx)
                continue;
            if (auto* midiClip = dynamic_cast<te::MidiClip*> (clips[cIdx]))
            {
                const double offset = edit->tempoSequence
                    .toBeats (midiClip->getPosition().getStart()).inBeats();
                for (auto* note : midiClip->getSequence().getNotes())
                    inputs.push_back ({ note->getNoteNumber(),
                                        offset + note->getStartBeat().inBeats(),
                                        note->getLengthBeats().inBeats(),
                                        note->getVelocity() });
            }
        }

        const auto tuning = tcs::GuitarTabSolver::findTuningByName (
            params.getProperty ("tuning", "Standard E").toString().toStdString());
        const auto solved = tcs::GuitarTabSolver::solveMidiToTab (inputs, tuning);
        const auto ascii = tcs::GuitarTabSolver::renderAsciiTab (solved, tuning);

        juce::Array<juce::var> notes;
        for (const auto& n : solved)
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("string", n.stringIndex);
            obj->setProperty ("fret", n.fret);
            obj->setProperty ("midi", n.midiNote);
            obj->setProperty ("start_beat", n.startBeat);
            obj->setProperty ("duration_beats", n.durationBeats);
            notes.add (juce::var (obj));
        }
        auto* res = new juce::DynamicObject();
        res->setProperty ("tuning", juce::String (tuning.name));
        res->setProperty ("notes", juce::var (notes));
        res->setProperty ("ascii_tab", juce::String (ascii));
        return makeResultResponse (id, juce::var (res));
    }

    if (method == "guitar.build_pedalboard")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const juce::String preset = params.getProperty ("preset", "vintage_crunch").toString().trim().toLowerCase();
        const char* types[5] = {
            PedalOverdrivePlugin::xmlTypeName, PedalChorusPlugin::xmlTypeName,
            PedalDelayPlugin::xmlTypeName, PedalReverbPlugin::xmlTypeName,
            PedalCabSimPlugin::xmlTypeName
        };

        int count[5] = { 1, 0, 1, 1, 1 }; // default: vintage_crunch
        if (preset == "vintage_crunch")
        {
            // keep the defaults above
        }
        else if (preset == "clean_ambient")
        {
            count[0] = 0; count[1] = 1; count[2] = 1; count[3] = 1; count[4] = 1;
        }
        else if (preset == "metal_high_gain")
        {
            count[0] = 1; count[1] = 0; count[2] = 0; count[3] = 1; count[4] = 1;
        }
        else if (preset == "full_board")
        {
            count[0] = 1; count[1] = 1; count[2] = 1; count[3] = 1; count[4] = 1;
        }
        // Q-06: an unknown preset used to silently fall through to the
        // vintage_crunch counts. Reject it before the undo transaction.
        else
        {
            return makeErrorResponse (id, -32602, "Unknown pedalboard preset: " + preset
                                          + " (expected vintage_crunch, clean_ambient, metal_high_gain, or full_board)");
        }

        auto* track = tracks[trackIdx];
        edit->getUndoManager().beginNewTransaction ("MCP Build Guitar Pedalboard");
        const auto setParam = [] (te::Plugin& p, const char* pid, float val)
        {
            if (auto ap = p.getAutomatableParameterByID (pid))
                ap->setParameter (val, juce::sendNotification);
        };

        int inserted = 0;
        for (int i = 0; i < 5; ++i)
        {
            for (int k = 0; k < count[i]; ++k)
            {
                if (auto plugin = edit->getPluginCache().createNewPlugin (types[i], {}))
                {
                    if (i == 0 && preset == "metal_high_gain")
                    {
                        setParam (*plugin, "drive", 14.5f);
                        setParam (*plugin, "tone", 4200.0f);
                        setParam (*plugin, "level", 0.85f);
                    }
                    else if (i == 0)
                    {
                        setParam (*plugin, "drive", 5.5f);
                        setParam (*plugin, "tone", 3200.0f);
                        setParam (*plugin, "level", 0.78f);
                    }
                    else if (i == 3 && preset == "clean_ambient")
                    {
                        setParam (*plugin, "roomSize", 0.78f);
                        setParam (*plugin, "mix", 0.45f);
                    }
                    track->pluginList.insertPlugin (plugin,
                        getInsertIndexBeforeTerminalPlugins (*track), nullptr);
                    ++inserted;
                }
            }
        }
        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP built " + preset + " guitar pedalboard");

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("preset", preset);
        res->setProperty ("plugins_inserted", inserted);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-034: audio.analyze_fx_chain / audio.replicate_fx_chain
    if (method == "audio.analyze_fx_chain")
    {
        juce::File targetFile;
        const juce::String rawPath = params.getProperty ("file_path", "").toString().trim();
        if (rawPath.isNotEmpty())
        {
            targetFile = juce::File (rawPath);
        }
        else
        {
            const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
            const int clipIdx  = static_cast<int> (params.getProperty ("clip_index", 0));
            auto tracks = te::getAudioTracks (*edit);
            if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
                return makeErrorResponse (id, -32602, "Invalid track_index");
            int seen = 0;
            for (auto* clip : tracks[trackIdx]->getClips())
            {
                if (auto* wc = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    if (seen == clipIdx)
                    {
                        targetFile = wc->getSourceFileReference().getFile();
                        break;
                    }
                    ++seen;
                }
            }
        }

        if (! targetFile.existsAsFile())
            return makeErrorResponse (id, -32602, "Audio file not found for FX analysis");

        const auto fx = tcs::FxFingerprintAnalyzer::analyzeWavFile (targetFile);
        juce::Array<juce::var> suggested;
        for (const auto& s : fx.suggestedPlugins)
            suggested.add (juce::String (s));

        auto* res = new juce::DynamicObject();
        res->setProperty ("valid", fx.valid);
        res->setProperty ("sample_rate", fx.sampleRate);
        res->setProperty ("duration_sec", fx.durationSec);
        res->setProperty ("rms_db", static_cast<double> (fx.rmsDb));
        res->setProperty ("peak_db", static_cast<double> (fx.peakDb));
        res->setProperty ("crest_factor_db", static_cast<double> (fx.crestFactorDb));
        res->setProperty ("stereo_width", static_cast<double> (fx.stereoWidth));
        res->setProperty ("low_energy_ratio", static_cast<double> (fx.lowEnergyRatio));
        res->setProperty ("mid_energy_ratio", static_cast<double> (fx.midEnergyRatio));
        res->setProperty ("high_energy_ratio", static_cast<double> (fx.highEnergyRatio));
        res->setProperty ("saturation_index", static_cast<double> (fx.saturationIndex));
        res->setProperty ("estimated_rt60_sec", static_cast<double> (fx.estimatedRt60Sec));
        res->setProperty ("detected_delay_ms", static_cast<double> (fx.detectedDelayMs));
        res->setProperty ("delay_confidence", static_cast<double> (fx.delayConfidence));
        res->setProperty ("suggested_plugins", juce::var (suggested));
        return makeResultResponse (id, juce::var (res));
    }

    if (method == "audio.replicate_fx_chain")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const auto* chainArr = params.getProperty ("chain", juce::var()).getArray();
        if (chainArr == nullptr || chainArr->isEmpty())
            return makeErrorResponse (id, -32602, "chain array is required");

        auto* track = tracks[trackIdx];
        edit->getUndoManager().beginNewTransaction ("MCP Replicate FX Chain");
        int inserted = 0;

        for (const auto& entry : *chainArr)
        {
            const juce::String ptype = entry.getProperty ("plugin_type", "").toString().trim();
            if (ptype.isEmpty())
                continue;
            if (auto plugin = edit->getPluginCache().createNewPlugin (ptype, {}))
            {
                if (const auto* paramObj = entry.getProperty ("params", juce::var()).getDynamicObject())
                {
                    for (const auto& kv : paramObj->getProperties())
                    {
                        if (auto ap = plugin->getAutomatableParameterByID (kv.name.toString()))
                            ap->setParameter (static_cast<float> (static_cast<double> (kv.value)), juce::sendNotification);
                    }
                }
                track->pluginList.insertPlugin (plugin,
                    getInsertIndexBeforeTerminalPlugins (*track), nullptr);
                ++inserted;
            }
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("MCP replicated FX chain (" + juce::String (inserted) + " plugins)");

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("plugins_inserted", inserted);
        return makeResultResponse (id, juce::var (res));
    }

    // WO-035: mixcd.render_blend
    if (method == "mixcd.render_blend")
    {
        const auto* arr = params.getProperty ("tracks", juce::var()).getArray();
        const juce::String outPath = params.getProperty ("output_path", "").toString().trim();
        if (arr == nullptr || arr->isEmpty() || outPath.isEmpty())
            return makeErrorResponse (id, -32602, "tracks array and output_path are required");

        // Recon6 Q-02: same choke point as audio.export_wav (see above).
        const auto projectFile = getRpcProjectFile (getProjectFileCallback);
        const auto safeOut = tcs::resolveSafeExportPath (
            juce::File (outPath), projectFile,
            getRpcExportRoots (projectFile, getTakesDirectoryCallback));
        if (! safeOut.ok)
            return makeErrorResponse (id, -32602, safeOut.error);

        std::vector<tcs::MixTrackEntry> tracksIn;
        tracksIn.reserve (static_cast<size_t> (arr->size()));
        for (const auto& item : *arr)
        {
            tcs::MixTrackEntry e;
            e.wavFile = juce::File (item.getProperty ("file_path", "").toString());
            e.bpm     = static_cast<double> (item.getProperty ("bpm", 120.0));
            e.keyName = item.getProperty ("key", "C").toString().toStdString();
            e.isMajor = static_cast<bool> (item.getProperty ("is_major", true));
            tracksIn.push_back (std::move (e));
        }
        const double xfade = static_cast<double> (params.getProperty ("crossfade_sec", 4.0));
        const bool reorder = static_cast<bool> (params.getProperty ("harmonic_reorder", true));
        // F-06: `sample_rate` <= 0 keeps the old behaviour (first file's
        // rate); pass the session rate to pin the blend rate.
        const double blendRate = static_cast<double> (params.getProperty ("sample_rate", 0.0));
        // T-13: intentionally transaction-free — renders a WAV on disk; no
        // Edit mutation.
        const auto blended = tcs::MixCdBlender::renderSeamlessMixCd (
            tracksIn, safeOut.file, xfade, reorder, blendRate);
        if (! blended.success)
            return makeErrorResponse (id, -32603, "Failed to render seamless Mix-CD blend");

        auto* res = new juce::DynamicObject();
        res->setProperty ("success", true);
        res->setProperty ("output_path", blended.outputFile.getFullPathName());
        res->setProperty ("tracks_blended", blended.tracksBlended);
        res->setProperty ("total_duration_sec", blended.totalDurationSec);
        res->setProperty ("peak_db", static_cast<double> (blended.peakDb));
        return makeResultResponse (id, juce::var (res));
    }

    // WO-037: midi.write_step_pattern / recording.capture_retrospective
    if (method == "midi.write_step_pattern")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", 0));
        auto tracks = te::getAudioTracks (*edit);
        if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
            return makeErrorResponse (id, -32602, "Invalid track_index");

        const double startBeat = std::max (0.0, static_cast<double> (params.getProperty ("start_beat", 0.0)));
        const int bars = juce::jlimit (1, 8, static_cast<int> (params.getProperty ("bars", 1)));
        const double swing = juce::jlimit (0.0, 0.75, static_cast<double> (params.getProperty ("swing", 0.0)));
        const auto* rowsArr = params.getProperty ("rows", juce::var()).getArray();
        if (rowsArr == nullptr)
            return makeErrorResponse (id, -32602, "rows array is required");

        auto* track = tracks[trackIdx];
        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("Write 16-Step Drum Pattern");

        const auto startTime = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat));
        const auto endTime   = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat + static_cast<double> (bars) * 4.0));
        auto* clip = dynamic_cast<te::MidiClip*> (
            track->insertNewClip (te::TrackItem::Type::midi, "Step Pattern", { startTime, endTime }, nullptr));
        if (clip == nullptr)
            return makeErrorResponse (id, -32603, "Failed to create MIDI clip for step pattern");

        int notesWritten = 0;
        for (const auto& rowVar : *rowsArr)
        {
            const int pitch = juce::jlimit (0, 127, static_cast<int> (rowVar.getProperty ("pitch", 36)));
            const auto* steps = rowVar.getProperty ("steps", juce::var()).getArray();
            if (steps == nullptr) continue;

            for (int b = 0; b < bars; ++b)
            {
                for (int s = 0; s < steps->size(); ++s)
                {
                    const int vel = static_cast<int> ((*steps)[s]);
                    if (vel <= 0) continue;
                    const double oddSwing = (s % 2 == 1) ? (swing * 0.125) : 0.0;
                    const double relBeat = static_cast<double> (b) * 4.0 + static_cast<double> (s) * 0.25 + oddSwing;
                    if (clip->getSequence().addNote (pitch,
                                                     tracktion::BeatPosition::fromBeats (relBeat),
                                                     tracktion::BeatDuration::fromBeats (0.20),
                                                     juce::jlimit (1, 127, vel), 0, &um) != nullptr)
                        ++notesWritten;
                }
            }
        }

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("Wrote " + juce::String (notesWritten) + " step notes");

        auto* res = new juce::DynamicObject();
        res->setProperty ("track_index", trackIdx);
        res->setProperty ("notes_written", notesWritten);
        return makeResultResponse (id, juce::var (res));
    }

    if (method == "recording.capture_retrospective")
    {
        const int trackIdx = static_cast<int> (params.getProperty ("track_index", -1));
        // T-13: the undo transaction lives inside
        // RecordingManager::commitRetrospectiveMidi ("Capture Retrospective MIDI").
        const int written = recordingManager.commitRetrospectiveMidi (*edit, trackIdx);
        if (written > 0 && onEditMutatedByRpc)
            onEditMutatedByRpc ("Captured " + juce::String (written) + " retrospective MIDI notes");

        auto* res = new juce::DynamicObject();
        res->setProperty ("notes_written", written);
        return makeResultResponse (id, juce::var (res));
    }

    if (method == "mixer.apply_mastering")
    {
        const juce::String preset = params.getProperty ("preset", "Streaming -14 LUFS").toString();
        // T-13: the undo transaction lives inside
        // MixerComponent::applyMasteringPreset ("Apply Mastering Preset: ...").
        if (! MixerComponent::applyMasteringPreset (*edit, preset))
            return makeErrorResponse (id, -32602, "Unsupported mastering preset: " + preset);

        if (onEditMutatedByRpc)
            onEditMutatedByRpc ("Applied mastering preset: " + preset);

        juce::Array<juce::var> masterPlugins;
        for (auto* p : edit->getMasterPluginList().getPlugins())
            if (p != nullptr)
                masterPlugins.add (p->getName());

        auto* res = new juce::DynamicObject();
        res->setProperty ("preset", preset);
        res->setProperty ("master_plugins", masterPlugins);
        return makeResultResponse (id, juce::var (res));
    }

    return makeErrorResponse (id, -32601, "Method not found: " + method);
}

juce::String DawIpcServer::makeResultResponse (const juce::var& id, const juce::var& result)
{
    auto* obj = new juce::DynamicObject();

    obj->setProperty ("jsonrpc", "2.0");
    obj->setProperty ("id", id);
    obj->setProperty ("result", result);

    return juce::JSON::toString (juce::var (obj), true);
}

juce::String DawIpcServer::makeErrorResponse (const juce::var& id, int code, const juce::String& msg)
{
    auto* err = new juce::DynamicObject();

    err->setProperty ("code", code);
    err->setProperty ("message", msg);

    auto* obj = new juce::DynamicObject();

    obj->setProperty ("jsonrpc", "2.0");
    obj->setProperty ("id", id);
    obj->setProperty ("error", juce::var (err));

    return juce::JSON::toString (juce::var (obj), true);
}
