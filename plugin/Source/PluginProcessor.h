// WireSampler — AudioProcessor: parameters, the engine, the model, WAV recording and the plugin state.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>

#include "dsp/ShellEngine.h"
#include "Model.h"
#include "ixi/snippets/TimedMessageLock.h"

class ShellProcessor : public juce::AudioProcessor,
                       private juce::AsyncUpdater,
                       private juce::Timer
{
public:
    ShellProcessor();
    ~ShellProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    /** Host bypass = silence: JUCE's default leaves the input in the buffer, which would pass it through (guide §6). */
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { b.clear(); m.clear(); }
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "WireSampler"; }
    bool acceptsMidi() const override { return true; }     // declared, unused in v0.1.0 (a MIDI pedal may start sampling later)
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }   // the fade of Stop and the 20 Hz cut after it

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void refreshStateCache();   // message thread; the timer does it every second

    // ---- Rec WAV (top bar) ----
    bool startRecording (juce::File& fileOut, juce::String& error);
    /** Stops Rec WAV; returns the frames that the file has. With none (the engine was suspended) the empty file is deleted. */
    juce::int64 stopRecording();
    juce::String recordingProblem() const { return recordProblem; }   // of the last one that has stopped: what could not be written; empty = it is whole
    bool isRecording() const { return recording.load(); }
    double recordingSeconds() const;
    juce::File recordDir;                    // empty = Music/WireSampler (tests use another)

    // Declared first so that it is released after every other member (see TimedMessageLock.h)
    std::unique_ptr<ixi::TimedMessageLock> destructionLock;

    shell::ShellEngine engine;
    juce::AudioProcessorValueTreeState apvts;
    shell::Model model { engine, apvts };

private:
    static BusesProperties makeBuses();

    void writeState (juce::MemoryBlock&, bool forHost);
    void readState (const void* data, int size);
    void handleAsyncUpdate() override;
    void timerCallback() override;
    juce::CriticalSection stateCacheLock;
    juce::MemoryBlock stateCache, pendingState;
    std::atomic<bool> recordFailed { false };      // the disk took no more of Rec WAV (writerThread)
    juce::String recordProblem;
    bool cacheGiven = false;                       // the host has stateCache (under stateCacheLock)
    juce::StringArray cacheFiles;                  // the recordings that it names (message thread, as stateText)
    shell::StateText stateText;
    bool hasPendingState = false;
    juce::uint32 stateCounter = 0;                 // one more with every setState (all under stateCacheLock)
    void forgetPendingState (juce::uint32 applied);

    std::atomic<float>* pPlay = nullptr;
    std::atomic<float>* pSampling = nullptr;
    std::atomic<float>* pMaster = nullptr;
    std::atomic<float>* pBpm = nullptr;
    std::atomic<float>* pSync = nullptr;
    std::atomic<float>* pPitchMin = nullptr;
    std::atomic<float>* pPitchMax = nullptr;
    std::atomic<float>* pPitchGrid = nullptr;
    std::atomic<float>* pScale = nullptr;
    std::atomic<float>* pPitchOn = nullptr;
    std::atomic<float>* pLimiter = nullptr;
    std::atomic<float>* pSmoothLoops = nullptr;
    std::atomic<float>* pOverdub = nullptr;

    double currentSampleRate = 44100.0;
    // LV2 beat counting (JUCE's LV2 wrapper gives no beats; audio thread only)
    double lv2Beats = 0;
    juce::int64 lv2NextSample = -1;
    bool lv2Playing = false;
    juce::AudioBuffer<float> inScratch, outScratch;

    juce::TimeSliceThread writerThread { "WireSampler recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threadedWriter;
    juce::SpinLock writerLock;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> recordedSamples { 0 };
    juce::File recordFile;                         // the file Rec WAV writes (message thread)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShellProcessor)
};
