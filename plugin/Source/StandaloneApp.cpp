/*
    ixi audio — custom standalone app for the JUCE plugins (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

    JUCE's StandaloneFilterApp with one change: the window's "Options" menu only offers
    "Audio/MIDI Settings...". Saving, loading and resetting the state is done in the app's own
    Session section. Copy as-is into Source/ and, in CMakeLists.txt:
        target_compile_definitions(<App> PUBLIC JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    The window reopens with the state it was closed with (the settings file).
    Add the maximise button from the editor: see standalone/MaximiseButton.h.
    Linux: JACK (README §4). Add to CMakeLists.txt:
        if(UNIX AND NOT APPLE) target_compile_definitions(<App> PUBLIC JUCE_JACK=1) endif()
    On the first run (flag jackChecked) the standalone switches to JACK if a server answers.
*/

#include <JuceHeader.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "ixi/standalone/FullScreen.h"

namespace
{
class IxiStandaloneWindow final : public juce::StandaloneFilterWindow
{
public:
    using StandaloneFilterWindow::StandaloneFilterWindow;
    ~IxiStandaloneWindow() override { ixi::leaveFullScreen (*this); }   // closed in full screen: normal bounds first

private:
    // Replaces JUCE's menu (Audio/MIDI settings, save / load / reset state).
    void buttonClicked (juce::Button* button) override
    {
        juce::PopupMenu menu;
        menu.addItem (1, TRANS ("Audio/MIDI Settings..."));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button),
                            [safe = juce::Component::SafePointer<IxiStandaloneWindow> (this)] (int result)
                            {
                                if (safe != nullptr && result == 1)
                                    safe->pluginHolder->showAudioSettingsDialog();
                            });
    }
};

class IxiStandaloneApp final : public juce::JUCEApplication
{
public:
    IxiStandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName          = "~/.config";
       #else
        options.folderName          = "";
       #endif
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override           { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override        { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override                 { return true; }
    void anotherInstanceStarted (const juce::String&) override {}

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            pluginHolder = createPluginHolder();   // no display: run without a window
            return;
        }
        mainWindow = std::make_unique<IxiStandaloneWindow> (
            getApplicationName(),
            juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
            createPluginHolder());
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (pluginHolder != nullptr)
            pluginHolder->savePluginState();
        if (mainWindow != nullptr)
            mainWindow->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay (100, []
            {
                if (auto* app = juce::JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

private:
    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
       #ifdef JucePlugin_PreferredChannelConfigurations
        constexpr juce::StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig (channels, juce::numElementsInArray (channels));
       #else
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig;
       #endif
        auto* settings = appProperties.getUserSettings();
        const bool jackChecked = settings->getBoolValue ("jackChecked", false);
        auto holder = std::make_unique<juce::StandalonePluginHolder> (settings, false, juce::String{},
                                                                      nullptr, channelConfig, false);
       #if JUCE_LINUX && JUCE_JACK
        // Once on Linux (also over a setup saved by an older version): if a JACK server answers (jackd, or
        // PipeWire's pipewire-jack), use it, so the app is one client in qpwgraph / Helvum / Carla. Otherwise
        // ALSA as before; a device chosen later in Audio/MIDI Settings is saved and always wins.
        if (! jackChecked)
        {
            preferJack (holder->deviceManager);
            holder->saveAudioDeviceState();   // keep the switch even if this run does not quit cleanly
            settings->setValue ("jackChecked", true);
            settings->saveIfNeeded();
        }
       #else
        juce::ignoreUnused (jackChecked);
       #endif
        // Apps whose input never reaches the output (no feedback loop) can keep it open:
        holder->getMuteInputValue().setValue (false);   // Shell: the input only feeds the sampler
        return holder;
    }

   #if JUCE_LINUX && JUCE_JACK
    static void preferJack (juce::AudioDeviceManager& dm)
    {
        for (auto* type : dm.getAvailableDeviceTypes())
        {
            if (type->getTypeName() != "JACK") continue;
            type->scanForDevices();   // never starts a server
            if (type->getDeviceNames (false).isEmpty()) return;
            dm.setCurrentAudioDeviceType ("JACK", true);
            auto setup = dm.getAudioDeviceSetup();
            setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
            dm.setAudioDeviceSetup (setup, true);
            return;
        }
    }
   #endif

    juce::ApplicationProperties appProperties;
    std::unique_ptr<IxiStandaloneWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
};
} // namespace

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new IxiStandaloneApp(); }

#endif
