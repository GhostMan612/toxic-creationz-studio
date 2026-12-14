#include "PluginScanController.h"

#include "MainComponent.h"

#include <tracktion_engine/plugins/tracktion_PluginScanHelpers.h>

#include <functional>
#include <iostream>

//==============================================================================
// Owned, interruptible background VST3 scanner (cooperative cancellation).
//
// B-M1: the scan runs through Tracktion's out-of-process path. The thread, the
// generation guard, the cancel semantics and the never-publish-partial rule are
// unchanged from the MainComponent version; the thread now reports status and
// results through callbacks instead of reaching into MainComponent itself.
//==============================================================================
class PluginScanController::ScanThread : public juce::Thread
{
public:
    ScanThread (te::Engine& engineToUse,
                std::function<void (const juce::String&)> reportStatus,
                std::function<void (juce::XmlElement*, int, int)> publishResults,
                int generationToUse,
                juce::StringArray blacklistedFilesToInherit,
                juce::File pedalFileToUse)
        : juce::Thread ("Vst3ScanThread"),
          engine (engineToUse),
          onStatus (std::move (reportStatus)),
          onPublish (std::move (publishResults)),
          generation (generationToUse),
          inheritedBlacklist (std::move (blacklistedFilesToInherit)),
          pedalFile (std::move (pedalFileToUse))
    {
    }

    ~ScanThread() override
    {
        onStatus = nullptr;
        onPublish = nullptr;
    }

    void run() override
    {
        struct FinishGuard
        {
            explicit FinishGuard (std::atomic<bool>& f) : flag (f) { flag.store (false); }
            ~FinishGuard() { flag.store (true); }
            std::atomic<bool>& flag;
        } finishGuard (scanFinished);

        juce::VST3PluginFormat vst3Format;
        const juce::FileSearchPath searchPaths = vst3Format.getDefaultLocationsToSearch();

        juce::KnownPluginList threadLocalList;

        // The OOP scan driver for this list, plus the leftover-pedal adoption
        // (a file the app died on is blacklisted before the scan starts).
        threadLocalList.setCustomScanner (
            std::make_unique<tracktion::PluginScanHelpers::CustomScanner> (engine));

        for (const auto& f : inheritedBlacklist)
            threadLocalList.addToBlacklist (f);

        juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (threadLocalList, pedalFile);

        juce::PluginDirectoryScanner scanner (
            threadLocalList,
            vst3Format,
            searchPaths,
            true,
            pedalFile);

        juce::String currentPlugin;
        int skippedBlacklisted = 0;

        while (! threadShouldExit())
        {
            const auto nextFile = scanner.getNextPluginFileThatWillBeScanned();

            if (nextFile.isNotEmpty() && threadLocalList.getBlacklistedFiles().contains (nextFile))
            {
                ++skippedBlacklisted;
                if (! scanner.skipNextFile())
                    break;
                continue;
            }

            if (! scanner.scanNextFile (true, currentPlugin))
                break;

            if (onStatus != nullptr)
            {
                auto callback = onStatus;
                juce::MessageManager::callAsync ([callback, name = currentPlugin]
                {
                    callback (name);
                });
            }
        }

        // Cancelled: never publish a partial list or write the cache file.
        if (threadShouldExit())
            return;

        threadLocalList.scanFinished();
        auto xmlSnapshot = threadLocalList.createXml();

        if (onPublish != nullptr)
        {
            auto callback = onPublish;
            juce::MessageManager::callAsync (
                [callback, xml = std::move (xmlSnapshot), gen = generation, skipped = skippedBlacklisted]() mutable
                {
                    callback (xml.release(), gen, skipped);
                });
        }
    }

    bool isFinished() const noexcept { return scanFinished.load(); }

private:
    te::Engine& engine;
    std::function<void (const juce::String&)> onStatus;
    std::function<void (juce::XmlElement*, int, int)> onPublish;
    const int generation;
    const juce::StringArray inheritedBlacklist;
    const juce::File pedalFile;
    std::atomic<bool> scanFinished { false };
};

//==============================================================================
PluginScanController::PluginScanController (MainComponent& ownerComponent)
    : owner (ownerComponent)
{
}

PluginScanController::~PluginScanController()
{
    stopScan (3000);

    // Release any still-hung vendor DLL thread instead of triggering ~Thread().
    for (auto& retired : retiredScanThreads)
    {
        if (retired == nullptr)
            continue;

        retired->signalThreadShouldExit();

        if (! retired->stopThread (500))
            retired.release();
    }

    retiredScanThreads.clear();
}

juce::File PluginScanController::getPedalFile() const
{
    return owner.getStudioRootDir().getChildFile ("known_vst3_scan_in_progress.txt");
}

void PluginScanController::adoptLeftoverPedal()
{
    const auto pedalFile = getPedalFile();

    if (! pedalFile.existsAsFile())
        return;

    juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (
        owner.engine.getPluginManager().knownPluginList, pedalFile);
    pedalFile.deleteFile();
}

void PluginScanController::loadCachedPlugins()
{
    const auto cacheFile = owner.getPluginCacheFile();

    adoptLeftoverPedal();

    if (! cacheFile.existsAsFile())
        return;

    if (auto xml = juce::XmlDocument::parse (cacheFile))
    {
        auto& knownList = owner.engine.getPluginManager().knownPluginList;
        knownList.clear();
        knownList.recreateFromXml (*xml);

        owner.statusLabel.setText ("Loaded " + juce::String (knownList.getNumTypes()) + " cached VST3 plugins.",
                                   juce::dontSendNotification);
    }
}

void PluginScanController::saveCachedPlugins()
{
    if (auto xml = owner.engine.getPluginManager().knownPluginList.createXml())
        xml->writeTo (owner.getPluginCacheFile());
}

void PluginScanController::startScan()
{
    stopScan();

    scanAbortRequested.store (false, std::memory_order_release);
    const int generation = ++scanGeneration;
    owner.scanPluginsButton.setEnabled (false);
    owner.statusLabel.setText ("Scanning VST3 directories...", juce::dontSendNotification);

    adoptLeftoverPedal();
    const juce::StringArray blacklistToInherit =
        owner.engine.getPluginManager().knownPluginList.getBlacklistedFiles();

    juce::Component::SafePointer<MainComponent> safeOwner (&owner);

    auto reportStatus = [safeOwner] (const juce::String& pluginName)
    {
        if (safeOwner != nullptr)
            safeOwner->statusLabel.setText ("Scanning: " + pluginName, juce::dontSendNotification);
    };

    auto publishResults = [safeOwner, this] (juce::XmlElement* xml, int scanGenerationUsed, int skipped)
    {
        const std::unique_ptr<juce::XmlElement> ownedXml (xml);

        if (safeOwner == nullptr)
            return; // MainComponent (and this controller) is gone

        if (isAbortRequested() || scanGenerationUsed != getGeneration())
            return;

        auto& knownList = safeOwner->engine.getPluginManager().knownPluginList;
        knownList.clear();

        if (ownedXml != nullptr)
            knownList.recreateFromXml (*ownedXml);

        saveCachedPlugins();
        safeOwner->mixerComponent.rebuildStrips();
        safeOwner->modularRackComponent.refresh();

        safeOwner->scanPluginsButton.setEnabled (true);
        auto status = "VST3 Scan Complete. Found " + juce::String (knownList.getNumTypes()) + " plugins.";

        if (skipped > 0)
            status += " Skipped " + juce::String (skipped) + " blacklisted.";

        safeOwner->statusLabel.setText (status, juce::dontSendNotification);
    };

    scanThread = std::make_unique<ScanThread> (owner.engine,
                                               std::move (reportStatus),
                                               std::move (publishResults),
                                               generation,
                                               blacklistToInherit,
                                               getPedalFile());
    scanThread->startThread();
}

void PluginScanController::stopScan (int timeoutMs)
{
    if (scanThread == nullptr)
        return;

    scanAbortRequested.store (true, std::memory_order_release);
    scanThread->signalThreadShouldExit();
    const bool joined = scanThread->stopThread (timeoutMs);

    if (joined)
        scanThread.reset();
    else
        retiredScanThreads.push_back (std::move (scanThread)); // never destroy a running thread

    owner.scanPluginsButton.setEnabled (true);
}

void PluginScanController::reapRetiredThreads()
{
    for (auto it = retiredScanThreads.begin(); it != retiredScanThreads.end();)
    {
        auto& retired = *it;

        if (retired != nullptr && retired->isFinished() && retired->stopThread (0))
            it = retiredScanThreads.erase (it);
        else
            ++it;
    }
}

bool PluginScanController::isRunning() const
{
    return scanThread != nullptr || ! retiredScanThreads.empty();
}
