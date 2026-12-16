#if JucePlugin_Build_Standalone

#include <memory>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace {

class Sequencer8StandaloneApp final : public juce::JUCEApplication {
public:
    Sequencer8StandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = JucePlugin_Name;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #endif
        properties_.setStorageParameters(options);
    }

    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String&) override
    {
        auto* settings = properties_.getUserSettings();
        juce::XmlElement jackSetup("DEVICESETUP");
        jackSetup.setAttribute("deviceType", "JACK");
        jackSetup.setAttribute("audioInputDeviceName", "groovebox");
        jackSetup.setAttribute("audioOutputDeviceName", "groovebox");
        jackSetup.setAttribute("audioDeviceInChans", "0");
        jackSetup.setAttribute("audioDeviceOutChans", "11");
        settings->setValue("audioSetup", &jackSetup);

        constexpr juce::StandalonePluginHolder::PluginInOuts channels[] {{0, 2}};
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig(
            channels, juce::numElementsInArray(channels));
        holder_ = std::make_unique<juce::StandalonePluginHolder>(
            settings, false, juce::String{}, nullptr, channelConfig, false);
    }

    void shutdown() override
    {
        holder_ = nullptr;
        properties_.saveIfNeeded();
    }

    void systemRequestedQuit() override { quit(); }

private:
    juce::ApplicationProperties properties_;
    std::unique_ptr<juce::StandalonePluginHolder> holder_;
};

} // namespace

JUCE_CREATE_APPLICATION_DEFINE(Sequencer8StandaloneApp)

#endif
