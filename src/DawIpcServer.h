#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <tracktion_engine/tracktion_engine.h>

#include "RiffLibrary.h"
#include "RecordingManager.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>

namespace te = tracktion::engine;

//==============================================================================
// Localhost JSON-RPC 2.0 bridge for the AI co-producer.
//
// A reader thread accepts newline-delimited UTF-8 frames and queues them; the
// JUCE message thread drains the queue and applies every Edit read/mutation,
// so no engine state is ever touched from the socket thread. In GUI mode the
// drain is triggered with MessageManager::callAsync; --smoke-test pumps
// servicePendingRequestsOnMessageThread() directly.
//
// Recon6-AUTH (Q-01/P-01): the bridge is authenticated. Every connection
// must open with a first frame {"auth": "<token>", "scope": "<scope>"}.
// The token is generated per listen session (never persisted to disk) and
// printed once on stdout as the [DAW_IPC] handshake line; the Python bridge
// reads it from TCS_DAW_IPC_TOKEN. A connection that sends nothing for 30 s
// is dropped. The token carries a scope (read_only by default); read-only
// connections may only call the read-only RPC methods listed in
// isReadOnlyIpcMethod(). The MUTATE/DESTRUCTIVE line is enforced in the
// MCP bridge (mcp/daw_mcp_server.py); the DAW enforces the read-only line
// because that is the boundary a raw loopback client must not cross.
//==============================================================================
class GhostBrain;

class DawIpcServer : private juce::Thread
{
public:
    // Per-connection privilege. Ordering matters: a higher scope satisfies
    // every lower requirement.
    enum class Scope
    {
        ReadOnly = 0,
        Mutate = 1,
        Destructive = 2
    };

    DawIpcServer (RiffLibrary& targetRiffLibrary, RecordingManager& targetRecordingManager);
    ~DawIpcServer() override;

    void setEdit (te::Edit* newEdit);

    // Starts listening on 127.0.0.1. sessionScope, when given, is the scope
    // the per-launch token is issued with; when omitted it comes from
    // TCS_DAW_IPC_SCOPE (read_only/mutate/destructive), defaulting to
    // read_only. An explicit scope always wins over the environment so the
    // --smoke-test can request a destructive token deterministically.
    bool startListening (int listenPort = 9450, std::optional<Scope> sessionScope = std::nullopt);
    void stopListening();

    bool isListening() const noexcept { return listening.load (std::memory_order_acquire); }
    int getBoundPort() const noexcept { return boundPort.load (std::memory_order_acquire); }

    // Smoke-test seam (A-05): number of TCP requests queued but not yet
    // drained by the message thread. Lets the shutdown-drain test wait until
    // the request is provably queued before calling stopListening(), instead
    // of sleeping and hoping the listener thread got there.
    int getPendingRequestCount()
    {
        std::lock_guard<std::mutex> lock (queueMutex);
        return static_cast<int> (pendingQueue.size());
    }

    // The per-launch loopback token (empty while not listening). The token
    // is generated in startListening and cleared in stopListening; it is
    // stable while the listener thread runs, so concurrent reads are safe.
    juce::String getSessionToken() const { return sessionToken; }
    Scope getSessionScope() const noexcept { return sessionScope; }

    // Executes a single JSON-RPC 2.0 payload. Call on the JUCE message thread.
    // The public overload is for trusted in-process callers (e.g. the
    // --smoke-test); socket requests go through the scoped overload below so
    // the read-only line is enforced.
    juce::String executeJsonRpcOnMessageThread (const juce::String& rawJson);

    // Drains queued TCP requests on the JUCE message thread.
    void servicePendingRequestsOnMessageThread();

    // Smoke-test seam (A-05): enqueue a request from a worker thread and
    // wait for the message-thread drain, exactly as a socket client does.
    // Public so the --smoke-test can drive the stop-during-posted-callback
    // case; trusted in-process callers only, like the unscoped
    // executeJsonRpcOnMessageThread above — socket requests still go through
    // handleClient and the scope check.
    juce::String enqueueAndWaitForMessageThread (const juce::String& rawJson, Scope connectionScope);

    std::function<void (const juce::String& /*summary*/)> onEditMutatedByRpc;

    // Where bounce-to-take files go for RPC processing. MainComponent sets
    // this to the session's Takes directory (same as the waveform editor's
    // own callback); unset, takes fall back to Documents. Set by the owner,
    // read only on the message thread inside dispatchMethod.
    std::function<juce::File()> getTakesDirectoryCallback;

    // The currently-open project/edit file. MainComponent sets this to its
    // live currentEditFile; the export guard (recon6 Q-02, see
    // ExportPathGuard.h) reads it through here, mirroring the Takes
    // callback above, and refuses any RPC export aimed at the project
    // file itself or outside the project/export directory. Unset, the
    // guard falls back to extension + project-file checks only.
    std::function<juce::File()> getProjectFileCallback;

    // Q-09: append-only RPC audit log. MainComponent wires
    // getAuditLogDirectoryCallback to the studio root dir (Documents/Toxic
    // Creationz Studio, or the smoke-test scratch dir in --smoke-test);
    // unset, the log is disabled and no file is created.
    std::function<juce::File()> getAuditLogDirectoryCallback;

    // The GhostBrain owned by GhostTutorComponent. MainComponent wires it
    // here so ghost.ask / ghost.get_state use and report the same brain as
    // the in-app panel instead of a second Ollama client. Null until wired;
    // the ghost handlers fall back to the knowledge bundle / bundle
    // defaults while it is null. Set by the owner, read only on the message
    // thread inside dispatchMethod.
    void setGhostBrain (GhostBrain* brain) noexcept { ghostBrain = brain; }

private:
    struct PendingRpcRequest
    {
        juce::String rawJson;
        std::shared_ptr<std::promise<juce::String>> responsePromise;
        // Scope the connection was authenticated with. The message thread
        // enforces the read-only line per method from this, never from a
        // client-supplied claim.
        Scope connectionScope = Scope::ReadOnly;
    };

    void run() override;
    void handleClient (juce::StreamingSocket& client);

    // Q-01: reads and validates the {"auth": ..., "scope": ...} first frame.
    // Returns the effective scope (lesser of issued and claimed) or
    // std::nullopt when the connection must be dropped; on failure it writes
    // one -32001 error frame before returning.
    std::optional<Scope> authenticateConnection (juce::StreamingSocket& client);

    // Reads one newline-terminated frame, giving up after idleTimeoutMs with
    // no bytes. Returns false on timeout, disconnect, or thread exit.
    bool readFramedLine (juce::StreamingSocket& client, juce::String& outLine, double idleTimeoutMs);

    juce::String executeJsonRpcOnMessageThread (const juce::String& rawJson, Scope connectionScope);

    // Q-09/Q-10: the pre-audit-rename implementation of the scoped overload
    // above (parse, scope check, edit gate, dispatch). The wrapper answers
    // daw.ping and appends the audit line around this call.
    juce::String executeJsonRpcOnMessageThreadImpl (const juce::String& rawJson, Scope connectionScope);

    // Q-01/P-01: allowlist of RPC methods a read-only connection may call.
    // Conservative by design: anything not positively identified as a pure
    // read (no Edit mutation, no file write) is refused for read-only
    // connections. The MUTATE/DESTRUCTIVE line lives in the MCP bridge.
    static bool isReadOnlyIpcMethod (const juce::String& method);

    juce::String dispatchMethod (const juce::var& id,
                                 const juce::String& method,
                                 const juce::var& params);

    // Q-10: the ping payload, shared by the socket-thread fast path in
    // handleClient and the message-thread fallback in
    // executeJsonRpcOnMessageThread. Reads only atomics + the queue size;
    // never touches the Edit, so it answers with no Edit loaded and while
    // a render holds the message thread.
    juce::String buildPingResponse (const juce::var& id);

    // Q-09: one audit line per RPC (timestamp, method, params summary,
    // outcome). Called on the message thread from
    // executeJsonRpcOnMessageThread and on the socket thread from the
    // daw.ping fast path in handleClient; the mutex serialises both.
    // Rotates at 1 MiB (ipc-audit.log.1) instead of growing unboundedly.
    void appendAuditLogLine (const juce::String& method, const juce::String& paramsSummary,
                             const juce::String& outcome);
    static juce::String auditParamsSummary (const juce::var& params);
    static juce::String auditOutcome (const juce::String& responseJson);

    static int getInsertIndexBeforeTerminalPlugins (te::AudioTrack& track);
    static juce::String makeResultResponse (const juce::var& id, const juce::var& result);
    static juce::String makeErrorResponse (const juce::var& id, int code, const juce::String& msg);

    // Live session snapshot for the Ghost LLM prompt, mirroring
    // GhostTutorComponent::sessionSnapshot().
    juce::String ghostSessionSnapshot() const;

    RiffLibrary& riffLibrary;
    RecordingManager& recordingManager;
    te::Edit* edit = nullptr;
    GhostBrain* ghostBrain = nullptr;

    juce::StreamingSocket serverSocket;

    std::atomic<bool> listening { false };
    std::atomic<int> boundPort { 0 };
    std::shared_ptr<std::atomic<bool>> aliveFlag { std::make_shared<std::atomic<bool>> (true) };

    // Q-01: per-listen-session loopback token and the scope it was issued
    // with. Set in startListening() before the listener thread starts and
    // cleared in stopListening() after the thread has joined, so the socket
    // thread only ever reads a stable value. Never persisted to disk.
    juce::String sessionToken;
    Scope sessionScope = Scope::ReadOnly;

    static constexpr size_t maxJsonFrameBytes = 4 * 1024 * 1024;

    // Q-01: a connection that sends nothing for this long is dropped.
    static constexpr double idleTimeoutMs = 30000.0;

    std::mutex queueMutex;
    std::deque<PendingRpcRequest> pendingQueue;

    // Q-09: serialises the audit-log appends (message thread + the
    // socket-thread ping fast path).
    std::mutex auditLogMutex;

    // Q-10: atomic mirror of `edit != nullptr`, maintained in setEdit() so
    // the socket-thread ping can answer edit_loaded without touching the
    // Edit pointer (owned by the message thread).
    std::atomic<bool> editLoaded { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DawIpcServer)
};
