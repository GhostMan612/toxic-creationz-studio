#pragma once

//==============================================================================
// Export path guard (recon6 batch B-EXPORT: Q-02 + F-02 + Q-03).
//
// One choke point for every export / bounce / game-asset write in the app:
// path validation (`resolveSafeExportPath` / `resolveSafeExportDirectory`),
// filename validation (`isSafeExportFileName`) and atomic file replacement
// (`tempSiblingFor` + `atomicReplaceFile`, `writeWavAtomic`).
//
// The core invariant is "protecting user project data": no export may ever
// delete or overwrite the open project file, and a failed or cancelled
// export must leave the previous good file exactly as it was. Every writer
// below renders into a `.tmp` sibling and only replaces the destination with
// an atomic rename once the new file is complete; on any failure only the
// `.tmp` is deleted, never the destination.
//
// Header-only and GUI-free (juce_core / juce_audio_* only) so it can be
// used from tcs_core as well as the desktop target.
//==============================================================================

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <cctype>
#include <filesystem>
#include <memory>
#include <system_error>

namespace tcs
{

//==============================================================================
// GUARD SHAPE — GLENN'S CALL (recon6 Q-02, batch B-EXPORT).
//
// The safest default is implemented here; widen it only by changing what
// DawIpcServer passes as `allowedRoots` — one line, no other code changes.
//
//   1. The currently-open project/edit file is NEVER a valid export target,
//      on any path (RPC or GUI). An export aimed at it is refused outright.
//   2. Only audio extensions are valid targets: .wav, .flac, .ogg. Anything
//      else (including the project's own .tracktionedit) is refused.
//   3. RPC (non-GUI) exports must land under the project directory or the
//      session Takes directory — the project/export directory. A
//      caller-chosen path anywhere else on disk is refused, so a remote
//      caller can never spray WAVs over (or clobber audio in) other folders.
//      GUI-picked paths (file dialog) skip the location check — the user
//      chose the file — but checks 1 and 2 still apply.
//   4. No export ever deletes its destination first. Every writer renders
//      to a `.tmp` sibling and atomically renames it into place; on failure
//      or cancel only the `.tmp` is removed. The pooled-render cancel path
//      in MixdownExporter relies on this: Tracktion deletes the render
//      destination itself on cancel, and that destination is now the `.tmp`,
//      so a cancel can never eat the previous good file.
//
// If a wider export root is wanted (e.g. the whole
// `Documents/Toxic Creationz Studio` tree, or an explicit export folder),
// add it to the allowedRoots array DawIpcServer builds — nothing else
// needs to change.
//==============================================================================

// The only extensions an export may ever produce.
inline bool isAudioExportExtension (const juce::String& extensionLowerCase)
{
    return extensionLowerCase == ".wav" || extensionLowerCase == ".flac"
           || extensionLowerCase == ".ogg";
}

// A filename fragment (SFX prefix, stem-layer name, vox actor/action) is
// only safe if it is a single plain name: no separators, no parent
// traversal, no absolute path, no NUL, no drive/ADS colon. Anything else
// is refused at the RPC boundary and skipped inside the engines.
inline bool isSafeExportFileName (const juce::String& name)
{
    if (name.isEmpty() || name == "." || name == "..")
        return false;

    if (juce::File::isAbsolutePath (name))
        return false;

    for (int i = 0; i < name.length(); ++i)
    {
        const auto c = name[i];
        if (c == '/' || c == '\\' || c == ':' || c == '\0')
            return false;
    }

    return true;
}

// std::filesystem path for a juce::File. Wide on Windows so non-ASCII paths
// survive the conversion (a narrow UTF-8 string would be read in the ANSI
// code page); narrow elsewhere.
inline std::filesystem::path toStdPath (const juce::File& file)
{
#if JUCE_WINDOWS
    return std::filesystem::path (file.getFullPathName().toWideCharPointer());
#else
    return std::filesystem::path (file.getFullPathName().toStdString());
#endif
}

// Absolute, lexically-normalised path: `..` / `.` segments are folded
// WITHOUT touching the filesystem, so it works for destinations that do
// not exist yet. This is what every comparison below is done on.
inline std::filesystem::path canonicalExportPath (const juce::File& file)
{
    const juce::File absolute = juce::File::isAbsolutePath (file.getFullPathName())
        ? file
        : juce::File::getCurrentWorkingDirectory().getChildFile (file.getFullPathName());

    return toStdPath (absolute).lexically_normal();
}

inline bool sameCanonicalFile (const juce::File& a, const juce::File& b)
{
    const auto pa = canonicalExportPath (a);
    const auto pb = canonicalExportPath (b);

#if JUCE_WINDOWS
    // Windows paths are case-insensitive; compare folded so `Projects` and
    // `projects` cannot smuggle a path past the protected-file check.
    const auto fold = [] (const std::filesystem::path& p)
    {
        auto s = p.generic_string();
        for (auto& c : s)
            c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
        return s;
    };
    return fold (pa) == fold (pb);
#else
    return pa == pb;
#endif
}

// True when `file` is the directory itself or lives underneath it, after
// canonicalisation. The `..`-free check is the C++ side of the
// `resolve()` + `is_relative_to()` pattern the Python workers use.
inline bool isFileUnderDirectory (const juce::File& file, const juce::File& dir)
{
    const auto child = canonicalExportPath (file);
    const auto parent = canonicalExportPath (dir);

#if JUCE_WINDOWS
    const auto fold = [] (const std::filesystem::path& p)
    {
        auto s = p.generic_string();
        for (auto& c : s)
            c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
        return std::filesystem::path (s);
    };
    const auto rel = fold (child).lexically_relative (fold (parent));
#else
    const auto rel = child.lexically_relative (parent);
#endif

    if (rel.empty())
        return false;

    if (rel == std::filesystem::path ("."))
        return true; // file IS the directory (valid for an output_dir)

    return *rel.begin() != std::filesystem::path ("..");
}

// Result of the export-path choke point. `ok == false` means "refuse the
// export and report `error`"; the destination file is untouched.
struct SafeExportPath
{
    bool ok = false;
    juce::File file;
    juce::String error;
};

// The choke point. `requested` may be relative (resolved against the
// working directory, as before). `protectedFile` is the currently-open
// project/edit file — never a valid target; pass an empty File when no
// project is open. `allowedRoots` confines the destination: when it is
// non-empty (the RPC path) the destination must sit under one of the
// roots; when it is empty (a GUI file-dialog pick) only the protected-file
// and extension checks apply.
inline SafeExportPath resolveSafeExportPath (const juce::File& requested,
                                            const juce::File& protectedFile,
                                            const juce::Array<juce::File>& allowedRoots)
{
    if (requested == juce::File() || requested.isDirectory())
        return { false, juce::File(), "Invalid output_path" };

    if (! isAudioExportExtension (requested.getFileExtension().toLowerCase()))
        return { false, juce::File(), "Only .wav, .flac and .ogg exports are allowed" };

    const juce::File dest = juce::File::isAbsolutePath (requested.getFullPathName())
        ? requested
        : juce::File::getCurrentWorkingDirectory().getChildFile (requested.getFullPathName());

    if (protectedFile != juce::File() && sameCanonicalFile (dest, protectedFile))
        return { false, juce::File(), "Refusing to overwrite the open project file" };

    if (! allowedRoots.isEmpty())
    {
        bool underRoot = false;
        for (const auto& root : allowedRoots)
        {
            if (root != juce::File() && isFileUnderDirectory (dest, root))
            {
                underRoot = true;
                break;
            }
        }

        if (! underRoot)
            return { false, juce::File(), "Export path is outside the project/export directory" };
    }

    return { true, dest, {} };
}

// Same containment rule for a caller-chosen output directory. A directory
// equal to a root is allowed.
inline SafeExportPath resolveSafeExportDirectory (const juce::File& requested,
                                                 const juce::Array<juce::File>& allowedRoots)
{
    if (requested == juce::File())
        return { false, juce::File(), "Invalid output_dir" };

    const juce::File dest = juce::File::isAbsolutePath (requested.getFullPathName())
        ? requested
        : juce::File::getCurrentWorkingDirectory().getChildFile (requested.getFullPathName());

    if (! allowedRoots.isEmpty())
    {
        bool underRoot = false;
        for (const auto& root : allowedRoots)
        {
            if (root != juce::File() && isFileUnderDirectory (dest, root))
            {
                underRoot = true;
                break;
            }
        }

        if (! underRoot)
            return { false, juce::File(), "Export directory is outside the project/export directory" };
    }

    return { true, dest, {} };
}

// The `.tmp` sibling a destination is rendered into. Same directory (so the
// rename below stays on one filesystem), ours to delete on failure.
inline juce::File tempSiblingFor (const juce::File& dest)
{
    return dest.getSiblingFile (dest.getFileName() + ".tmp");
}

// Atomically replaces `dest` with the finished `.tmp` file. POSIX rename
// (2) and MSVC's std::filesystem::rename (MoveFileEx with
// MOVEFILE_REPLACE_EXISTING) both replace the destination atomically; on
// any failure this returns false and the destination is left untouched —
// the caller must then delete only the `.tmp`, never the destination.
inline bool atomicReplaceFile (const juce::File& tmpFile, const juce::File& dest)
{
    if (! tmpFile.existsAsFile())
        return false;

    std::error_code ec;
    std::filesystem::rename (toStdPath (tmpFile), toStdPath (dest), ec);
    return ! ec;
}

// Writes an in-memory buffer to `file` as 16-bit PCM WAV, atomically: the
// bytes go to a `.tmp` sibling and are renamed into place only once the
// writer is closed. A failed write deletes the `.tmp` and leaves any
// previous file at `file` byte-identical. Shared by the SFX forge, the
// game-asset exporter and the seamless-loop tail writer.
inline bool writeWavAtomic (const juce::AudioBuffer<float>& buffer, const juce::File& file,
                            double sampleRate = 44100.0, int channels = 2)
{
    file.getParentDirectory().createDirectory();

    const auto tmpFile = tempSiblingFor (file);
    tmpFile.deleteFile(); // stale .tmp from a crashed write is ours to remove

    // The writer (and with it the stream) must be destroyed — flushing and
    // closing the file — before the rename below; Windows cannot rename an
    // open file, and a delete of an open file silently fails. Scope them so
    // the rename and the failure cleanup only ever see a closed file.
    bool written = false;
    {
        juce::WavAudioFormat wavFormat;
        auto stream = std::make_unique<juce::FileOutputStream> (tmpFile);
        if (stream->openedOk())
        {
            std::unique_ptr<juce::OutputStream> os (stream.release());
            const auto options = juce::AudioFormatWriterOptions{}
                                     .withSampleRate (sampleRate).withNumChannels (channels).withBitsPerSample (16);
            auto writer = std::unique_ptr<juce::AudioFormatWriter> (wavFormat.createWriterFor (os, options));
            written = writer != nullptr
                && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        }
    }

    if (! written)
    {
        tmpFile.deleteFile();
        return false;
    }

    if (! atomicReplaceFile (tmpFile, file))
    {
        tmpFile.deleteFile();
        return false;
    }

    return true;
}

// P5-02: the Vorbis-order channel set for 1-8 channels — the exact sets
// juce::OpusAudioFormat::isChannelLayoutSupported accepts (JUCE 9, pinned
// d60b7a7, getOpusChannels in juce_OpusAudioFormat.cpp).
// juce::AudioChannelSet::canonicalChannelSet is NOT the same set for 7
// channels (its 7.0 has no LFE; Opus 7ch is 6.1 with LFE), so the set is
// built explicitly. Out-of-range counts fall back to the canonical set,
// which the layout check in writeOpusAtomic refuses.
inline juce::AudioChannelSet opusChannelSet (int channels)
{
    using CT = juce::AudioChannelSet::ChannelType;

    switch (channels)
    {
        case 1:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::centre });
        case 2:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::right });
        case 3:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::centre, CT::right });
        case 4:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::right, CT::leftSurround, CT::rightSurround });
        case 5:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::centre, CT::right, CT::leftSurround, CT::rightSurround });
        case 6:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::centre, CT::right, CT::leftSurround, CT::rightSurround, CT::LFE });
        case 7:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::centre, CT::right, CT::leftSurround, CT::rightSurround, CT::centreSurround, CT::LFE });
        case 8:  return juce::AudioChannelSet::channelSetWithChannels ({ CT::left, CT::centre, CT::right, CT::leftSurroundSide, CT::rightSurroundSide, CT::leftSurroundRear, CT::rightSurroundRear, CT::LFE });
        default: return juce::AudioChannelSet::canonicalChannelSet (channels);
    }
}

// P5-02: atomic Opus write, same `.tmp` sibling + rename contract as
// writeWavAtomic. Opus is lossy and opt-in only (SFX Forge variations
// and Game Forge stems); mixdown/master stays WAV. The writer is
// juce::OpusAudioFormat (JUCE 9, pinned d60b7a7): createWriterFor exists,
// getPossibleSampleRates includes 44100/48000, and isChannelLayoutSupported
// accepts 1-8 channels in Vorbis order. The encoder always runs at
// 48 kHz internally (libopusenc resamples from the buffer's rate), so the
// sampleRate argument is the buffer's rate, not 48000 — the decoded file
// reports 48000. Returns false when the writer cannot be created (e.g. an
// unsupported channel layout) without touching the destination.
inline bool writeOpusAtomic (const juce::AudioBuffer<float>& buffer, const juce::File& file,
                             double sampleRate = 44100.0, int channels = 1)
{
    file.getParentDirectory().createDirectory();

    const auto tmpFile = tempSiblingFor (file);
    tmpFile.deleteFile(); // stale .tmp from a crashed write is ours to remove

    // Same scoping rule as writeWavAtomic: the writer (and with it the
    // stream) must be destroyed — flushing and closing the file — before
    // the rename below; Windows cannot rename an open file.
    bool written = false;
    {
        juce::OpusAudioFormat opusFormat;
        if (! opusFormat.isChannelLayoutSupported (opusChannelSet (channels)))
            return false;

        auto stream = std::make_unique<juce::FileOutputStream> (tmpFile);
        if (stream->openedOk())
        {
            std::unique_ptr<juce::OutputStream> os (stream.release());
            const auto options = juce::AudioFormatWriterOptions{}
                                     .withSampleRate (sampleRate).withNumChannels (channels).withBitsPerSample (16);
            auto writer = std::unique_ptr<juce::AudioFormatWriter> (opusFormat.createWriterFor (os, options));
            written = writer != nullptr
                && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        }
    }

    if (! written)
    {
        tmpFile.deleteFile();
        return false;
    }

    if (! atomicReplaceFile (tmpFile, file))
    {
        tmpFile.deleteFile();
        return false;
    }

    return true;
}

} // namespace tcs
