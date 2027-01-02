// WireSampler — test host (from the ixi template): loads the built VST3 and LV2 binaries and exercises them like a
// DAW would: configuration changes, parameters, a state with a shape and a sound by path, the host's transport
// (Sync to Host) and Play / Stop as an automated parameter, the editor in a real window.
// Usage: shell_host_tests <path/WireSampler.vst3> <path/WireSampler.lv2>
// SPDX-License-Identifier: GPL-3.0-or-later
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cctype>
#include <string>

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  [ok]   " : "  [FAIL] ") << what.toStdString() << std::endl;
    if (! ok) ++failures;
}

static File makeTone (const File& dir)
{
    auto f = dir.getChildFile ("host_tone.wav");
    f.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (f);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (1).withBitsPerSample (16));
    AudioBuffer<float> b (1, 22050);
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * std::sin (0.0627f * (float) i));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

// Minimal state: shape 1 high on the field (loud) playing the WAV by path, the other seven without a buffer
// (same format as the plugin's getStateInformation)
static MemoryBlock makeState (const File& wavFile)
{
    auto session = std::make_unique<DynamicObject>();
    session->setProperty ("app", "WireSampler");
    session->setProperty ("version", 1);
    Array<var> shapes;
    for (int i = 0; i < 8; ++i)
    {
        auto o = std::make_unique<DynamicObject>();
        o->setProperty ("x", 0.1 + 0.1 * i);
        o->setProperty ("y", i == 0 ? 0.9 : 0.5);
        if (i == 0)
        {
            auto buf = std::make_unique<DynamicObject>();
            buf->setProperty ("path", wavFile.getFullPathName());
            buf->setProperty ("name", wavFile.getFileName());
            o->setProperty ("buffer", var (buf.release()));
        }
        shapes.add (var (o.release()));
    }
    session->setProperty ("shapes", shapes);
    ValueTree root ("SHELLSTATE");
    ValueTree model ("MODEL");
    model.setProperty ("session", JSON::toString (var (session.release())), nullptr);
    root.appendChild (model, nullptr);
    MemoryBlock mb;
    AudioProcessor::copyXmlToBinary (*root.createXml(), mb);
    return mb;
}

// A host transport: playing at 120 BPM from a position given in beats
struct TestPlayHead : AudioPlayHead
{
    double ppq = 0, bpm = 120;
    bool playing = true;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        // what an LV2 host sends (JUCE's LV2 wrapper passes the frame, not the beat); 48 kHz in these tests
        p.setTimeInSamples ((int64_t) std::llround (ppq * 60.0 / bpm * 48000.0));
        p.setIsPlaying (playing);
        return p;
    }
};

// The host wraps the plugin blob (copyXmlToBinary: "VC2!"...) in JUCE base64 ("size.data"),
// inside XML (VST3) or Turtle (LV2). Replaces that blob with another one, keeping whatever follows it.
static String replaceBlobInText (const String& juceText, const MemoryBlock& newBlob)
{
    // std::string: juce::String is UTF-8, so operator[] and length() walk from the start (O(n²) on big states)
    const std::string text = juceText.toStdString();
    const size_t p = text.find ("VMjLg");                 // "VC2!" in JUCE base64
    if (p == std::string::npos || p == 0 || text[p - 1] != '.') return {};
    size_t a = p - 1;
    while (a > 0 && std::isdigit ((unsigned char) text[a - 1])) --a;
    const size_t b = text.find_first_not_of (".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+", p);
    const size_t end = b == std::string::npos ? text.size() : b;
    MemoryBlock old;
    if (! old.fromBase64Encoding (String (text.substr (a, end - a)))) return {};
    const auto* d = static_cast<const uint8*> (old.getData());
    const size_t oldLen = 8 + (size_t) ByteOrder::littleEndianInt (d + 4);
    MemoryBlock repl (newBlob);
    if (old.getSize() > oldLen) repl.append (d + oldLen, old.getSize() - oldLen);   // the wrapper's private data
    return String (text.substr (0, a)) + repl.toBase64Encoding() + String (text.substr (end));
}

static MemoryBlock injectState (const MemoryBlock& hosted, const MemoryBlock& newBlob)
{
    if (auto xml = AudioProcessor::getXmlFromBinary (hosted.getData(), (int) hosted.getSize()))
    {
        for (auto* e : xml->getChildIterator())
        {
            const String r = replaceBlobInText (e->getAllSubText(), newBlob);
            if (r.isEmpty()) continue;
            e->deleteAllTextElements();
            e->addTextElement (r);
            MemoryBlock out;
            AudioProcessor::copyXmlToBinary (*xml, out);
            return out;
        }
        return {};
    }
    const String r = replaceBlobInText (hosted.toString(), newBlob);
    if (r.isEmpty()) return {};
    MemoryBlock out (r.toRawUTF8(), r.getNumBytesAsUTF8());
    return out;
}

struct Runner : private Timer
{
    AudioPluginFormatManager formats;
    StringArray paths;
    int current = -1, step = 0, waited = 0;
    std::unique_ptr<AudioPluginInstance> inst;
    std::unique_ptr<DocumentWindow> window;
    File tone;
    std::function<void()> onDone;

    TestPlayHead head;
    double rate = 48000;
    AudioProcessorParameter* findParam (const String& name)
    {
        for (auto* p : inst->getParameters()) if (p->getName (64) == name) return p;
        return nullptr;
    }
    float run (int blocks, int bs, MidiBuffer* first = nullptr, bool* finite = nullptr, std::vector<float>* out = nullptr)
    {
        AudioBuffer<float> buf (std::max (2, inst->getTotalNumOutputChannels()), bs);
        double sum = 0; int n = 0;
        for (int b = 0; b < blocks; ++b)
        {
            MidiBuffer midi;
            if (b == 0 && first != nullptr) midi = *first;
            buf.clear();
            inst->processBlock (buf, midi);
            if (out != nullptr) for (int i = 0; i < bs; ++i) out->push_back (buf.getSample (0, i));
            head.ppq += bs * head.bpm / 60.0 / rate;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bs; ++i)
                {
                    const float v = buf.getSample (ch, i);
                    if (finite != nullptr && ! std::isfinite (v)) *finite = false;
                    sum += v * v; ++n;
                }
        }
        return (float) std::sqrt (sum / std::max (1, n));
    }

    void start()
    {
        addDefaultFormatsToManager (formats);
        tone = makeTone (File::getSpecialLocation (File::tempDirectory));
        next();
    }

    void next()
    {
        inst.reset();
        if (++current >= paths.size()) { stopTimer(); if (onDone) onDone(); return; }
        step = 0;
        std::cout << "== " << paths[current].toStdString() << std::endl;
        OwnedArray<PluginDescription> types;
        for (auto* f : formats.getFormats())
        {
            if (! f->fileMightContainThisPluginType (paths[current])) continue;
            f->findAllTypesForFile (types, paths[current]);
            if (! types.isEmpty()) break;
        }
        check (types.size() == 1, "the binary contains one plugin");
        if (types.isEmpty()) { next(); return; }
        const auto& d = *types[0];
        // JUCE's LV2 host only infers the plugin class when the LV2 core spec is installed (not on
        // Windows/macOS runners), so for LV2 the bundle's own declaration also counts.
        const bool instrument = d.isInstrument
            || (d.pluginFormatName == "LV2"
                && File (paths[current]).getChildFile ("dsp.ttl").loadFileAsString().contains ("InstrumentPlugin"));
        check (d.name == "WireSampler" && ! instrument, "name '" + d.name + "', an effect, not an instrument (" + d.pluginFormatName + ")");
        String err;
        inst = formats.createPluginInstance (d, 48000, 512, err);
        if (inst != nullptr) { head = {}; head.playing = false; inst->setPlayHead (&head); }
        check (inst != nullptr, "instance created " + err);
        if (inst == nullptr) { next(); return; }
        startTimer (20);
    }

    void timerCallback() override
    {
        switch (step)
        {
            case 0:
            {
                check (inst->acceptsMidi(), "accepts MIDI");
                check (inst->getTotalNumOutputChannels() == 2, "stereo output");
                check (inst->getTotalNumInputChannels() >= 1, "an audio input (sampling)");
                check (inst->getParameters().size() >= 4, String (inst->getParameters().size()) + " parameters exposed");
                bool finite = true;
                for (double sr : { 44100.0, 96000.0, 48000.0 })
                    for (int bs : { 64, 1023, 512 })
                    {
                        inst->releaseResources();   // like a DAW changing the configuration
                        inst->setRateAndBufferSizeDetails (sr, bs);
                        inst->prepareToPlay (sr, bs);
                        rate = sr;
                        run (8, bs, nullptr, &finite);
                    }
                check (finite, "silence without NaN at 44.1/96/48 kHz and blocks 64/1023/512");
                // parameters through the host
                for (auto* p : inst->getParameters()) { p->setValueNotifyingHost (1.0f); p->setValueNotifyingHost (p->getDefaultValue()); }
                MemoryBlock hosted;
                inst->getStateInformation (hosted);
                MemoryBlock st = injectState (hosted, makeState (tone));
                check (st.getSize() > 0, "host-wrapped state located (" + inst->getPluginDescription().pluginFormatName + ")");
                inst->setStateInformation (st.getData(), (int) st.getSize());
                ++step; return;
            }
            case 1:
            {
                // Sync to Host (default on): the host's transport plays and stops it, not the Play parameter
                head.playing = true;
                head.ppq = 0;
                // the sound loads in the background: retry until the shape sounds
                const float r = run (6, 512);
                if (r < 0.01f && ++waited < 300) return;
                waited = 0;
                check (r > 0.01f, "state with a shape and a sound by path, the host plays -> it sounds (rms " + String (r, 3) + ")");
                MemoryBlock saved;
                inst->getStateInformation (saved);
                check (saved.getSize() > 100, "getStateInformation returns " + String ((int) saved.getSize()) + " bytes");
                inst->setStateInformation (saved.getData(), (int) saved.getSize());
                ++step; return;
            }
            case 2:
            {
                if (++waited < 10) { run (1, 512); return; }   // the restored state settles
                waited = 0;
                const float r = run (20, 512);
                check (r > 0.01f, "the restored state still sounds (rms " + String (r, 3) + ")");
                head.playing = false;
                run (20, 512);   // the cut under 20 Hz rings for a moment
                const float s0 = run (10, 512);
                check (s0 < 1.0e-6f, "the host stops: silence (rms " + String (s0, 7) + ")");
                // Sync to Host off: Play is a parameter (automatable)
                auto* sync = findParam ("Sync to Host");
                auto* play = findParam ("Play");
                check (sync != nullptr && play != nullptr, "Sync to Host and Play parameters");
                if (sync != nullptr && play != nullptr)
                {
                    sync->setValueNotifyingHost (0.0f);
                    play->setValueNotifyingHost (1.0f);
                    const float r2 = run (20, 512);
                    check (r2 > 0.01f, "Sync off, Play on from the host: it sounds (rms " + String (r2, 3) + ")");
                    play->setValueNotifyingHost (0.0f);
                    run (20, 512);   // the cut under 20 Hz rings for a moment
                    const float s1 = run (10, 512);
                    check (s1 < 1.0e-6f, "Play off from the host: silence (rms " + String (s1, 7) + ")");
                    sync->setValueNotifyingHost (1.0f);
                }
                ++step; return;
            }
            case 3:
            {
                // Editor in a real window
                auto* ed = inst->createEditorAndMakeActive();
                check (ed != nullptr, "editor created");
                if (ed != nullptr)
                {
                    window = std::make_unique<DocumentWindow> ("host", Colours::black, 0);
                    window->setContentNonOwned (ed, true);
                    window->setVisible (true);
                    check (ed->getWidth() >= 820 && ed->getHeight() >= 560, "editor size " + String (ed->getWidth()) + "x" + String (ed->getHeight()));
                }
                ++step; return;
            }
            case 4:
            {
                if (++waited < 25) { run (1, 512); return; }  // ~0.5 s with the editor open and audio
                waited = 0;
                if (window != nullptr)
                {
                    auto* ed = dynamic_cast<AudioProcessorEditor*> (window->getContentComponent());
                    window->clearContentComponent();
                    window.reset();
                    delete ed;
                }
                check (true, "editor closed");
                inst->releaseResources();
                stopTimer();
                next();
                return;
            }
            default: return;
        }
    }
};

class HostApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "shell_host_tests"; }
    const String getApplicationVersion() override { return "1"; }
    void initialise (const String&) override
    {
        for (auto& a : getCommandLineParameterArray())   // absolute: JUCE's LV2 host needs a full bundle path
            runner.paths.add (File::getCurrentWorkingDirectory().getChildFile (a).getFullPathName());
        runner.onDone = [this]
        {
            std::cout << (failures == 0 ? String ("ALL OK") : String (failures) + " FAILURES").toStdString() << std::endl;
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
        };
        runner.start();
    }
    void shutdown() override {}
private:
    Runner runner;
};

START_JUCE_APPLICATION (HostApp)
