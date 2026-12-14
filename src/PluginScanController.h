#pragma once

// WP-02: owns the VST3 scan lifecycle - the background scan thread, the
// generation guard, cooperative cancellation, dead-man's-pedal adoption and
// the plugin cache. UI updates stay on the message thread through callbacks.

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <vector>

class MainComponent;

class PluginScanController
{
public:
    explicit PluginScanController (MainComponent& ownerComponent);
    ~PluginScanController();

    void loadCachedPlugins();
    void saveCachedPlugins();

    void startScan();
    void stopScan (int timeoutMs = 3000);
    void reapRetiredThreads();

    bool isRunning() const;
    bool isAbortRequested() const noexcept { return scanAbortRequested.load (std::memory_order_acquire); }
    int getGeneration() const noexcept { return scanGeneration.load (std::memory_order_acquire); }

    juce::File getPedalFile() const;
    void adoptLeftoverPedal();

private:
    class ScanThread;

    MainComponent& owner;
    std::unique_ptr<ScanThread> scanThread;
    std::vector<std::unique_ptr<ScanThread>> retiredScanThreads;
    std::atomic<bool> scanAbortRequested { false };
    std::atomic<int> scanGeneration { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanController)
};
