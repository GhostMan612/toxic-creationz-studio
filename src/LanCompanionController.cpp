#include "LanCompanionController.h"

#include <algorithm>

//==============================================================================
LanCompanionController::LanCompanionController (juce::File statusFileToUse,
                                                int portToUse,
                                                bool headlessForTest)
    : statusFile (std::move (statusFileToUse)),
      port (portToUse),
      headless (headlessForTest)
{
}

LanCompanionController::~LanCompanionController()
{
    stop();
}

juce::String LanCompanionController::getPythonExecutable()
{
    const auto configured = juce::SystemStats::getEnvironmentVariable ("TCS_PYTHON", "").trim();
    return configured.isNotEmpty() ? configured : juce::String ("python");
}

juce::File LanCompanionController::findServerScript()
{
    const auto besideExe = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory().getChildFile ("mcp/lan_companion_server.py");
    if (besideExe.existsAsFile())
        return besideExe;

    return juce::File::getCurrentWorkingDirectory().getChildFile ("mcp/lan_companion_server.py");
}

bool LanCompanionController::start()
{
    // Never spawn a listener from the headless regression harness.
    if (headless)
        return false;

    if (isRunning())
        return true;

    const auto script = findServerScript();
    if (! script.existsAsFile())
        return false;

    statusFile.deleteFile();

    juce::StringArray command;
    command.add (getPythonExecutable());
    command.add (script.getFullPathName());
    command.add ("--host");        command.add ("0.0.0.0");
    command.add ("--port");        command.add (juce::String (port));
    command.add ("--rpc-url");     command.add ("http://127.0.0.1:9450");
    command.add ("--status-file"); command.add (statusFile.getFullPathName());
    command.add ("--quiet");

    child = std::make_unique<juce::ChildProcess>();

    // No stdout/stderr pipe: --quiet suppresses the PIN, and an unread pipe
    // could eventually block the child.
    if (! child->start (command, 0))
    {
        child.reset();
        return false;
    }

    refreshStatus();
    return true;
}

void LanCompanionController::stop()
{
    if (child != nullptr)
    {
        (void) child->kill();
        (void) child->waitForProcessToFinish (3000);
        child.reset();
    }

    statusFile.deleteFile();
    pin.clear();
    urls.clear();
}

bool LanCompanionController::restartWithNewPin()
{
    stop();
    return start();
}

bool LanCompanionController::isRunning() const
{
    return child != nullptr && child->isRunning();
}

void LanCompanionController::refreshStatus()
{
    pin.clear();
    urls.clear();

    if (! statusFile.existsAsFile())
        return;

    const auto json = statusFile.loadFileAsString();
    const auto parsed = juce::JSON::parse (json);

    if (! parsed.isObject())
        return;

    pin = parsed.getProperty ("pin", "").toString();

    if (const auto* list = parsed.getProperty ("urls", {}).getArray())
        for (const auto& item : *list)
            if (item.isString())
                urls.add (item.toString());
}

//==============================================================================
LanCompanionDialog::LanCompanionDialog (LanCompanionController& controllerToUse)
    : controller (controllerToUse)
{
    addAndMakeVisible (titleLabel);
    titleLabel.setText ("LAN Companion", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));

    addAndMakeVisible (urlLabel);
    addAndMakeVisible (pinLabel);
    addAndMakeVisible (stateLabel);
    stateLabel.setColour (juce::Label::textColourId, juce::Colour (0xff94a3b8));
    urlLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    pinLabel.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));

    addAndMakeVisible (startStopButton);
    addAndMakeVisible (rotateButton);
    addAndMakeVisible (copyButton);
    addAndMakeVisible (stopButton);

    startStopButton.onClick = [this]
    {
        if (controller.isRunning())
            controller.stop();
        else
            controller.start();
        refresh();
    };

    rotateButton.onClick = [this]
    {
        controller.restartWithNewPin();
        refresh();
    };

    copyButton.onClick = [this]
    {
        const auto url = controller.getPrimaryUrl();
        if (url.isNotEmpty())
            juce::SystemClipboard::copyTextToClipboard (url);
    };

    stopButton.onClick = [this]
    {
        controller.stop();
        refresh();
    };

    refresh();
    startTimerHz (2);
    setSize (480, 200);
}

LanCompanionDialog::~LanCompanionDialog()
{
    stopTimer();
    startStopButton.onClick = nullptr;
    rotateButton.onClick = nullptr;
    copyButton.onClick = nullptr;
    stopButton.onClick = nullptr;
}

void LanCompanionDialog::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1e2128));
}

void LanCompanionDialog::resized()
{
    auto area = getLocalBounds().reduced (14);
    titleLabel.setBounds (area.removeFromTop (24));
    area.removeFromTop (6);
    stateLabel.setBounds (area.removeFromTop (20));
    urlLabel.setBounds (area.removeFromTop (22));
    pinLabel.setBounds (area.removeFromTop (34));
    area.removeFromTop (8);

    auto row = area.removeFromTop (30);
    const int gap = 6;
    const int width = (row.getWidth() - gap * 3) / 4;
    startStopButton.setBounds (row.removeFromLeft (width)); row.removeFromLeft (gap);
    rotateButton.setBounds (row.removeFromLeft (width));    row.removeFromLeft (gap);
    copyButton.setBounds (row.removeFromLeft (width));      row.removeFromLeft (gap);
    stopButton.setBounds (row);
}

void LanCompanionDialog::timerCallback()
{
    refresh();
}

void LanCompanionDialog::refresh()
{
    controller.refreshStatus();

    const bool running = controller.isRunning();
    startStopButton.setButtonText (running ? "Stop Server" : "Start Server");
    stateLabel.setText (running ? "Server running \u2014 open one of these URLs on your phone or tablet"
                                : "Server stopped. Start it to control the booth from the LAN.",
                        juce::dontSendNotification);
    urlLabel.setText (controller.getUrls().isEmpty()
                          ? juce::String ("URL: (starting...)")
                          : "URL: " + controller.getUrls().joinIntoString ("   "),
                      juce::dontSendNotification);
    pinLabel.setText (controller.getPin().isEmpty()
                          ? juce::String ("PIN: -----")
                          : "PIN: " + controller.getPin(),
                      juce::dontSendNotification);

    rotateButton.setEnabled (running);
    copyButton.setEnabled (running && ! controller.getUrls().isEmpty());
    stopButton.setEnabled (running);
}
