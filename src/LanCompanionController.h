#pragma once

// WO-041: desktop lifecycle for the opt-in Python LAN companion plus its
// compact control dialog. Desktop-only (AIDAW target); the HTTP server itself
// is mcp/lan_companion_server.py and never runs in tcs_core.

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

class LanCompanionController
{
public:
    explicit LanCompanionController (juce::File statusFileToUse,
                                     int portToUse = 9460,
                                     bool headlessForTest = false);
    ~LanCompanionController();

    bool start();
    void stop();
    bool restartWithNewPin();

    bool isRunning() const;
    void refreshStatus();
    juce::String getPin() const { return pin; }
    juce::StringArray getUrls() const { return urls; }
    juce::String getPrimaryUrl() const { return urls.isEmpty() ? juce::String() : urls[0]; }
    juce::File getStatusFile() const { return statusFile; }

    static juce::String getPythonExecutable();
    static juce::File findServerScript();

private:
    juce::File statusFile;
    int port;
    bool headless;
    std::unique_ptr<juce::ChildProcess> child;
    juce::String pin;
    juce::StringArray urls;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LanCompanionController)
};

//==============================================================================
class LanCompanionDialog : public juce::Component,
                           private juce::Timer
{
public:
    explicit LanCompanionDialog (LanCompanionController& controllerToUse);
    ~LanCompanionDialog() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void refresh();

    LanCompanionController& controller;
    juce::Label titleLabel;
    juce::Label urlLabel;
    juce::Label pinLabel;
    juce::Label stateLabel;
    juce::TextButton startStopButton { "Start Server" };
    juce::TextButton rotateButton { "Rotate PIN" };
    juce::TextButton copyButton { "Copy URL" };
    juce::TextButton stopButton { "Stop Server" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LanCompanionDialog)
};
