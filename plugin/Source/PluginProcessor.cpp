// WireSampler — AudioProcessor. SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "WholeFiles.h"

using namespace juce;

// An audio effect (docs/DESIGN.md §1): stereo in, stereo out. The input is what the sampler records; it is never
// sent to the output (what you hear is the loops).
AudioProcessor::BusesProperties ShellProcessor::makeBuses()
{
    return BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                            .withOutput ("Output", AudioChannelSet::stereo(), true);
}

ShellProcessor::ShellProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "PARAMS", shell::createParameterLayout())
{
    pPlay = apvts.getRawParameterValue ("play");
    pSampling = apvts.getRawParameterValue ("sampling");
    pMaster = apvts.getRawParameterValue ("masterVolume");
    pBpm = apvts.getRawParameterValue ("bpm");
    pSync = apvts.getRawParameterValue ("syncToHost");
    pPitchMin = apvts.getRawParameterValue ("pitchMin");
    pPitchMax = apvts.getRawParameterValue ("pitchMax");
    pPitchGrid = apvts.getRawParameterValue ("pitchGrid");
    pScale = apvts.getRawParameterValue ("scale");
    pPitchOn = apvts.getRawParameterValue ("pitchOn");
    pLimiter = apvts.getRawParameterValue ("limiter");
    pSmoothLoops = apvts.getRawParameterValue ("smoothLoops");
    pOverdub = apvts.getRawParameterValue ("overdub");
    if (wrapperType == wrapperType_Standalone) model.setStandalone();
    writerThread.startThread();
    if (auto* mm = MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
        refreshStateCache();
    else
        triggerAsyncUpdate();
    startTimer (1000);
}

ShellProcessor::~ShellProcessor()
{
    destructionLock = ixi::TimedMessageLock::ifNeeded();
    stopTimer();
    cancelPendingUpdate();
    stopRecording();
    writerThread.stopThread (2000);
}

void ShellProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (! (sampleRate > 0)) sampleRate = 44100.0;
    // another rate (the sound card was changed): what is being recorded ends, or it would go on at another pitch (guide §6)
    const bool wavCut = isRecording() && std::abs (sampleRate - currentSampleRate) > 0.5;
    if (wavCut) stopRecording();
    currentSampleRate = sampleRate;
    inScratch.setSize (2, std::max (1, samplesPerBlock) * 2, false, true, false);
    outScratch.setSize (2, std::max (1, samplesPerBlock) * 2, false, true, false);
    const bool slotCut = engine.prepare (sampleRate);
    setLatencySamples (engine.latency());
    if (wavCut || slotCut) model.recordingCut.fetch_or ((wavCut ? 1 : 0) | (slotCut ? 2 : 0));   // told by the model's timer
}

bool ShellProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    return (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono())
        && (in.isDisabled() || in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
}

void ShellProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    midi.clear();
    if (n > inScratch.getNumSamples()) { buffer.clear(); return; }   // bigger block than announced: no allocation here

    // the input (kept apart: the output is written into the same buffer)
    const int numIn = jlimit (0, 2, std::min (getTotalNumInputChannels(), buffer.getNumChannels()));
    for (int ch = 0; ch < numIn; ++ch) inScratch.copyFrom (ch, 0, buffer, ch, 0, n);
    model.numInputs.store (numIn, std::memory_order_relaxed);

    auto ld = [] (std::atomic<float>* p) { return p->load (std::memory_order_relaxed); };
    shell::Params p;
    p.play = ld (pPlay) >= 0.5f;
    p.sampling = ld (pSampling) >= 0.5f;
    p.bpm = ld (pBpm);
    p.syncToHost = ld (pSync) >= 0.5f;
    p.masterDb = ld (pMaster);
    p.pitchMin = ld (pPitchMin);
    p.pitchMax = std::max (ld (pPitchMax), p.pitchMin + 1.0f);
    p.pitchGrid = shell::pitchGridFromIndex ((int) std::lround (ld (pPitchGrid)));
    p.scale = shell::clampScale ((int) std::lround (ld (pScale)));
    p.pitchOn = ld (pPitchOn) >= 0.5f;
    p.limiter = ld (pLimiter) >= 0.5f;
    p.smoothLoops = ld (pSmoothLoops) >= 0.5f;
    p.overdub = ld (pOverdub) >= 0.5f;
    p.source = (shell::RecSource) jlimit (0, shell::kNumRecSources - 1, model.source.load (std::memory_order_relaxed));
    p.recGainDb = model.recGains[(size_t) p.source].load (std::memory_order_relaxed);
    p.numInputs = numIn;

    // the host's tempo, position and transport (Sync to host; the Standalone has no play head)
    if (wrapperType != wrapperType_Standalone)
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
            {
                const auto bpm = pos->getBpm();
                auto ppq = pos->getPpqPosition();
                // JUCE's LV2 wrapper gives the frame, not the beat (guide §6): while the song plays on, add the
                // beats up block by block at each block's tempo; samples x tempo only after a start, seek or loop
                if (! ppq.hasValue() && bpm.hasValue() && *bpm > 0)
                    if (const auto t = pos->getTimeInSamples())
                    {
                        const bool on = pos->getIsPlaying();
                        const double beats = on && lv2Playing && *t == lv2NextSample ? lv2Beats
                                                                                     : (double) *t / currentSampleRate * *bpm / 60.0;
                        ppq = beats;
                        lv2Beats = beats + (on ? (double) n / currentSampleRate * *bpm / 60.0 : 0.0);
                        lv2NextSample = *t + (on ? n : 0);
                        lv2Playing = on;
                    }
                if (bpm.hasValue() && *bpm > 0 && ppq.hasValue())
                {
                    p.hostValid = true;
                    p.hostBpm = *bpm;
                    p.hostPpq = *ppq;
                    p.hostPlaying = pos->getIsPlaying();
                }
            }

    const float* inL = numIn > 0 ? inScratch.getReadPointer (0) : nullptr;
    const float* inR = numIn > 1 ? inScratch.getReadPointer (1) : inL;
    // the output channels come from the output bus, not the buffer (it has max (in, out) channels): with a mono
    // output and a stereo input the host hears channel 0, which gets the mono downmix (guide §6)
    const int numOut = jlimit (1, 2, std::min (buffer.getNumChannels(), getTotalNumOutputChannels()));
    p.monoOut = numOut == 1;
    float* L = buffer.getWritePointer (0);
    float* R = numOut > 1 ? buffer.getWritePointer (1) : outScratch.getWritePointer (1);
    engine.process (inL, inR, L, R, n, p);
    for (int ch = numOut; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);

    if (recording.load (std::memory_order_relaxed))
    {
        const SpinLock::ScopedTryLockType lock (writerLock);
        if (lock.isLocked() && threadedWriter != nullptr)
        {
            const float* chans[2] = { L, numOut > 1 ? R : L };   // a mono output goes to both channels
            if (threadedWriter->write (chans, n)) recordedSamples.fetch_add (n, std::memory_order_relaxed);
        }
    }
}

// ---------------------------------------------------------------- Rec WAV
/** JUCE's ThreadedWriter does not say that the disk is full: this tells it. */
struct CheckedWriter : AudioFormatWriter
{
    CheckedWriter (std::unique_ptr<AudioFormatWriter> w, std::atomic<bool>& f)
        : AudioFormatWriter (nullptr, w->getFormatName(), w->getSampleRate(), (unsigned) w->getNumChannels(), (unsigned) w->getBitsPerSample()), to (std::move (w)), failed (f) {}
    bool write (const int** data, int n) override { const bool ok = to->write (data, n); if (! ok) failed = true; return ok; }
    bool flush() override { return to->flush(); }
    std::unique_ptr<AudioFormatWriter> to;
    std::atomic<bool>& failed;
};

bool ShellProcessor::startRecording (File& fileOut, String& error)
{
    stopRecording();
    auto dir = recordDir != File() ? recordDir : File::getSpecialLocation (File::userMusicDirectory).getChildFile ("WireSampler");
    if (! dir.createDirectory()) { error = "Cannot create " + dir.getFullPathName(); return false; }
    fileOut = dir.getChildFile ("wiresampler_" + Time::getCurrentTime().formatted ("%Y_%m_%d_%H_%M_%S") + ".wav").getNonexistentSibling();
    std::unique_ptr<OutputStream> stream = std::make_unique<FileOutputStream> (fileOut);
    if (static_cast<FileOutputStream*> (stream.get())->failedToOpen()) { error = "Cannot write " + fileOut.getFullPathName(); return false; }
    WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, AudioFormatWriterOptions {}
                                                   .withSampleRate (currentSampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer == nullptr) { error = "Cannot create the WAV writer"; return false; }
    recordFailed = false;
    recordProblem = {};
    auto tw = std::make_unique<AudioFormatWriter::ThreadedWriter> (new CheckedWriter (std::move (writer), recordFailed), writerThread, 65536);
    {
        const SpinLock::ScopedLockType lock (writerLock);
        threadedWriter = std::move (tw);
    }
    recordedSamples = 0;
    recordFile = fileOut;
    recording = true;
    return true;
}

int64 ShellProcessor::stopRecording()
{
    recording = false;
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> old;
    {
        const SpinLock::ScopedLockType lock (writerLock);
        old = std::move (threadedWriter);
    }
    if (old == nullptr) return 0;
    old.reset();   // flushes and closes the file
    // what the file has, which is not all if the disk is full: then its length has to be put right too
    const int64 wanted = recordedSamples.load();
    int64 frames = wanted > 0 ? shell::whole::framesIn (recordFile) : 0;
    if (frames < wanted) { shell::whole::mendWav (recordFile, 6); frames = shell::whole::framesIn (recordFile); }
    if (frames < wanted)
        recordProblem = (frames > 0 ? "Only the first " + String ((double) frames / currentSampleRate, 1) + " s could be written in " + recordFile.getFullPathName()
                                    : "Nothing could be written in " + recordFile.getParentDirectory().getFullPathName()) + ". Is the disk full?";
    // nothing written (the engine was suspended): no empty file left behind (a WAV header alone is ~100 bytes)
    if (frames == 0) recordFile.deleteFile();
    return frames;
}

void ShellProcessor::timerCallback()
{
    if (isRecording() && recordFailed)   // nothing more goes into the file
    {
        stopRecording();
        model.notifyProblem ("Rec WAV ended. " + recordProblem);
    }
    refreshStateCache();
}

double ShellProcessor::recordingSeconds() const { return (double) recordedSamples.load() / currentSampleRate; }

// ---------------------------------------------------------------- state (ixi-juce-guide §6, TimedMessageLock.h)
void ShellProcessor::writeState (MemoryBlock& destData, bool forHost)
{
    stateText.begin();
    ValueTree root ("SHELLSTATE");
    root.setProperty ("version", 1, nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (model.toValueTree (stateText, forHost), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary (*xml, destData);
    stateText.finish (destData);
}

void ShellProcessor::readState (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto root = ValueTree::fromXml (*xml);
    if (! root.hasType ("SHELLSTATE")) return;
    auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid()) apvts.replaceState (params);
    auto m = root.getChildWithName ("MODEL");
    if (m.isValid()) model.fromValueTree (m);
}

void ShellProcessor::refreshStateCache()
{
    MemoryBlock mb;
    writeState (mb, false);
    bool given;
    {
        const ScopedLock sl (stateCacheLock);
        stateCache = std::move (mb);
        given = std::exchange (cacheGiven, false);
    }
    // the recordings of the one before: if the host has it, their files stay; if not, the replaced ones are of no use to anyone
    if (given) model.keepFiles (cacheFiles);
    cacheFiles = model.filesInState();
    model.dropFiles (cacheFiles);
}

void ShellProcessor::getStateInformation (MemoryBlock& destData)
{
    const auto mm = ixi::TimedMessageLock::ifNeeded();
    if (mm == nullptr || mm->isLocked())
    {
        {
            const ScopedLock sl (stateCacheLock);
            if (hasPendingState) { destData = pendingState; return; }
        }
        writeState (destData, true);
        model.keepFiles (model.filesInState());
        return;
    }
    const ScopedLock sl (stateCacheLock);
    destData = hasPendingState ? pendingState : stateCache;
    cacheGiven = cacheGiven || ! hasPendingState;
}

void ShellProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto mm = ixi::TimedMessageLock::ifNeeded();
    if (mm == nullptr || mm->isLocked())
    {
        uint32 mine;
        {   // pending while it is applied, here too: another thread that asks meanwhile must not get the old cache
            const ScopedLock sl (stateCacheLock);
            mine = ++stateCounter;
            pendingState.replaceAll (data, (size_t) sizeInBytes);
            hasPendingState = true;
        }
        readState (data, sizeInBytes);
        refreshStateCache();
        forgetPendingState (mine);
        return;
    }
    { const ScopedLock sl (stateCacheLock); ++stateCounter; pendingState.replaceAll (data, (size_t) sizeInBytes); hasPendingState = true; }
    triggerAsyncUpdate();
}

void ShellProcessor::handleAsyncUpdate()
{
    MemoryBlock mb;   // a copy: until the cache is new, getState needs the pending one
    uint32 mine;
    {
        const ScopedLock sl (stateCacheLock);
        if (hasPendingState) mb = pendingState;
        mine = stateCounter;
    }
    if (mb.getSize() > 0) readState (mb.getData(), (int) mb.getSize());
    refreshStateCache();
    forgetPendingState (mine);
}

void ShellProcessor::forgetPendingState (uint32 applied)   // only after refreshStateCache()
{
    const ScopedLock sl (stateCacheLock);
    if (applied != stateCounter) return;   // another state came meanwhile, with its own async update
    hasPendingState = false;
    pendingState.reset();
}

AudioProcessorEditor* ShellProcessor::createEditor() { return new ShellEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ShellProcessor(); }
