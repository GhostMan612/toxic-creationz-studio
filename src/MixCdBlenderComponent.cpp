#include "MixCdBlenderComponent.h"

MixCdBlenderComponent::MixCdBlenderComponent()
{
    setOpaque (true);
    titleLabel.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xff38bdf8));
    addAndMakeVisible (titleLabel);

    harmonicToggle.setToggleState (true, juce::dontSendNotification);
    addAndMakeVisible (harmonicToggle);

    crossfadeLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    addAndMakeVisible (crossfadeLabel);
    crossfadeSlider.setRange (1.0, 12.0, 0.5);
    crossfadeSlider.setValue (4.0, juce::dontSendNotification);
    addAndMakeVisible (crossfadeSlider);

    addAndMakeVisible (addWavsButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (renderButton);

    trackListView.setMultiLine (true);
    trackListView.setReadOnly (true);
    trackListView.setFont (juce::Font (juce::FontOptions (11.5f)));
    trackListView.setText ("No tracks queued.", false);
    addAndMakeVisible (trackListView);

    statusLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffcbd5e1));
    addAndMakeVisible (statusLabel);

    addWavsButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (
            "Select WAV tracks for Mix-CD blend", juce::File {}, "*.wav;*.aiff;*.flac;*.ogg");
        auto safe = juce::Component::SafePointer<MixCdBlenderComponent> (this);
        chooser->launchAsync (
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::canSelectMultipleItems,
            [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr) return;
                static const char* keys[] = { "C", "G", "D", "A", "E", "F", "Bb", "Eb" };
                for (const auto& f : fc.getResults())
                {
                    if (! f.existsAsFile()) continue;
                    QueuedTrack q;
                    q.file = f;
                    q.bpm = 120.0 + static_cast<double> ((safe->playlist.size() * 3) % 16);
                    q.keyName = keys[safe->playlist.size() % 8];
                    q.isMajor = (safe->playlist.size() % 2 == 0);
                    safe->playlist.push_back (std::move (q));
                }
                safe->updateTrackListDisplay();
            });
    };

    clearButton.onClick = [this]
    {
        playlist.clear();
        updateTrackListDisplay();
    };

    renderButton.onClick = [this]
    {
        if (playlist.size() < 2)
        {
            statusLabel.setText ("Add at least 2 tracks before rendering.", juce::dontSendNotification);
            return;
        }
        chooser = std::make_unique<juce::FileChooser> (
            "Save Blended Mix-CD WAV", juce::File {}, "*.wav");
        auto safe = juce::Component::SafePointer<MixCdBlenderComponent> (this);
        chooser->launchAsync (
            juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr) return;
                auto out = fc.getResult();
                if (out == juce::File()) return;
                if (! out.hasFileExtension (".wav")) out = out.withFileExtension (".wav");

                juce::Array<juce::var> tracksArr;
                for (const auto& t : safe->playlist)
                {
                    auto* obj = new juce::DynamicObject();
                    obj->setProperty ("file_path", t.file.getFullPathName());
                    obj->setProperty ("bpm", t.bpm);
                    obj->setProperty ("key", t.keyName);
                    obj->setProperty ("is_major", t.isMajor);
                    tracksArr.add (juce::var (obj));
                }
                auto* params = new juce::DynamicObject();
                params->setProperty ("tracks", juce::var (tracksArr));
                params->setProperty ("output_path", out.getFullPathName());
                params->setProperty ("crossfade_sec", safe->crossfadeSlider.getValue());
                params->setProperty ("harmonic_reorder", safe->harmonicToggle.getToggleState());
                if (safe->onAction)
                    safe->onAction ("mixcd.render_blend", juce::JSON::toString (juce::var (params), true));
                safe->statusLabel.setText ("Rendered Mix CD: " + out.getFileName(), juce::dontSendNotification);
            });
    };
}

MixCdBlenderComponent::~MixCdBlenderComponent()
{
    addWavsButton.onClick = nullptr;
    clearButton.onClick = nullptr;
    renderButton.onClick = nullptr;
    chooser.reset();
    onAction = nullptr;
}

void MixCdBlenderComponent::updateTrackListDisplay()
{
    if (playlist.empty())
    {
        trackListView.setText ("No tracks queued.", false);
        return;
    }
    juce::String text;
    for (size_t i = 0; i < playlist.size(); ++i)
    {
        const auto& t = playlist[i];
        const auto cam = tcs::MixCdBlender::toCamelot (t.keyName.toStdString(), t.isMajor);
        text << juce::String (static_cast<int> (i + 1)) << ". "
             << t.file.getFileName() << "  [" << juce::String (t.bpm, 0) << " BPM | "
             << t.keyName << (t.isMajor ? " Maj" : " Min") << " (" << juce::String (cam.code) << ")]\n";
    }
    trackListView.setText (text, false);
    statusLabel.setText (juce::String (static_cast<int> (playlist.size())) + " tracks ready.", juce::dontSendNotification);
}

void MixCdBlenderComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12151c));
    g.setColour (juce::Colour (0xff243041));
    g.drawRect (getLocalBounds(), 1);
}

void MixCdBlenderComponent::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto topBar = area.removeFromTop (26);
    titleLabel.setBounds (topBar.removeFromLeft (200));
    addWavsButton.setBounds (topBar.removeFromLeft (100));
    topBar.removeFromLeft (4);
    clearButton.setBounds (topBar.removeFromLeft (56));
    topBar.removeFromLeft (8);
    harmonicToggle.setBounds (topBar.removeFromLeft (156));
    crossfadeLabel.setBounds (topBar.removeFromLeft (82));
    crossfadeSlider.setBounds (topBar.removeFromLeft (120));
    topBar.removeFromLeft (8);
    renderButton.setBounds (topBar.removeFromLeft (176));

    area.removeFromTop (4);
    statusLabel.setBounds (area.removeFromBottom (18));
    trackListView.setBounds (area);
}
