// Shell — which file holds a recording, when it is written and what is believed of it (docs/AUDIT.md, 1 to 6 and 11).
// Part of the plugin tests. It runs on a thread of its own, so that each check reads from top to bottom: `on` does something
// on the message thread, `until` lets the message loop run until something has happened.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>
#include <thread>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "WholeFiles.h"

#if JUCE_LINUX
 #include <csignal>
 #include <sys/resource.h>
#endif

class RecordingTests : private juce::Thread
{
public:
    using Check = std::function<void (bool, const juce::String&)>;
    RecordingTests (const juce::File& folder, Check c) : Thread ("recording tests"), dir (folder), check (std::move (c)) { dir.createDirectory(); startThread(); }
    ~RecordingTests() override { stopThread (60000); }
    bool finished() const { return ! isThreadRunning(); }

private:
    using File = juce::File;
    using String = juce::String;
    using var = juce::var;
    using State = juce::MemoryBlock;

    const File dir;
    const Check check;

    static void on (std::function<void()> f)
    {
        juce::MessageManager::getInstance()->callFunctionOnMessageThread ([] (void* p) -> void* { (*static_cast<std::function<void()>*> (p))(); return nullptr; }, &f);
    }
    bool until (std::function<bool()> cond, int ms = 8000)
    {
        for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end && ! threadShouldExit(); sleep (10))
        {
            bool ok = false;
            on ([&] { ok = cond(); });
            if (ok) return true;
        }
        return false;
    }

    /** One Shell. Its functions are for the message thread, but for its making and its end. */
    struct Shell : shell::Model::Listener
    {
        explicit Shell (const File& stateDir)
        {
            on ([&]
            {
                proc = std::make_unique<ShellProcessor>();
                proc->model.stateDir = stateDir;
                proc->model.addListener (this);
                proc->prepareToPlay (48000, 512);
            });
        }
        ~Shell() override { close(); }
        void close() { on ([&] { if (proc != nullptr) proc->model.removeListener (this); proc.reset(); }); }
        shell::Model& m() { return proc->model; }
        void toast (const String& t, bool isError) override { if (isError) errors.add (t); else told.add (t); }
        State state() { State s; proc->getStateInformation (s); return s; }
        void set (const State& s) { proc->setStateInformation (s.getData(), (int) s.getSize()); }

        void render (int blocks, double hz)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float v = 0.3f * (float) std::sin (phase);
                    phase += juce::MathConstants<double>::twoPi * hz / 48000.0;
                    for (int c = 0; c < 2; ++c) buffer.setSample (c, i, v);
                }
                proc->processBlock (buffer, midi);
            }
        }
        /** A beat of a sine into shape n, by the sampler. */
        void record (int n, double hz)
        {
            auto& md = m();
            std::array<bool, shell::NUM_SHAPES> was {};
            for (int i = 0; i < shell::NUM_SHAPES; ++i) { was[(size_t) i] = md.shapes[(size_t) i].lock; md.setBeats (i, 1); }
            md.setLock (n, false);
            for (int i = 0; i < shell::NUM_SHAPES; ++i) if (i != n) md.setLock (i, true);
            md.setRecSource (shell::RecSource::Input12);
            const auto before = md.placed (n);
            md.setSampling (true);
            for (int k = 0; k < 400 && md.placed (n) == before; ++k) { md.lookAtRecordings(); render (1, hz); }
            md.setPlaying (false);
            render (20, hz);
            md.lookAtRecordings();
            for (int i = 0; i < shell::NUM_SHAPES; ++i) md.setLock (i, was[(size_t) i]);
        }
        /** The pitch of what shape n has, in Hz; 0 = nothing. */
        int tone (int n)
        {
            const auto* b = m().pool.bufferOf (n);
            const int len = b != nullptr ? b->len.load() : 0;
            if (len < 1000) return 0;
            int ups = 0;
            for (int i = 1; i < len; ++i) if (b->L[(size_t) i - 1] < 0 && b->L[(size_t) i] >= 0) ++ups;
            return (int) std::lround (ups * b->sr / len / 10.0) * 10;
        }
        std::unique_ptr<ShellProcessor> proc;
        juce::StringArray errors, told;
        juce::AudioBuffer<float> buffer { 2, 512 };
        juce::MidiBuffer midi;
        double phase = 0;
    };

    /** Opens a state in another Shell and waits for its sounds. */
    void open (Shell& s, const State& state)
    {
        on ([&] { s.set (state); });
        until ([&] { return ! s.m().isLoading(); });
    }
    int toneOf (Shell& s, int n) { int t = 0; on ([&] { t = s.tone (n); }); return t; }
    int toneIn (const State& state, int n) { Shell s (dir.getChildFile ("other")); open (s, state); return toneOf (s, n); }
    static var sessionIn (const State& state)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        auto* model = xml != nullptr ? xml->getChildByName ("MODEL") : nullptr;
        return model != nullptr ? juce::JSON::parse (model->getStringAttribute ("session")) : var();
    }
    static String pathIn (const var& session, int n) { return session["shapes"][n]["buffer"]["path"].toString(); }
    static int wavs (const File& folder) { return folder.findChildFiles (File::findFiles, true, "*.wav").size(); }
    static String twoTones (int a, int b) { return " (" + String (a) + ", " + String (b) + " Hz)"; }

    /** While it lives no file gets longer than this, as in a disk that is full. Nothing is to be printed meanwhile. */
    struct FullDisk
    {
       #if JUCE_LINUX
        explicit FullDisk (juce::int64 bytes) { std::signal (SIGXFSZ, SIG_IGN); getrlimit (RLIMIT_FSIZE, &was); auto now = was; now.rlim_cur = (rlim_t) bytes; setrlimit (RLIMIT_FSIZE, &now); }
        ~FullDisk() { setrlimit (RLIMIT_FSIZE, &was); }
        rlimit was {};
       #endif
    };

    void run() override
    {
        for (auto part : { &RecordingTests::overTheSoundsInside, &RecordingTests::filesNotWrittenOver, &RecordingTests::filesDoNotPileUp, &RecordingTests::diskFull, &RecordingTests::soundsNotThere,
                           &RecordingTests::tidied, &RecordingTests::inOneFile, &RecordingTests::oldPoints, &RecordingTests::noInput, &RecordingTests::presetKeepsProtect, &RecordingTests::stateIsQuick })
            if (! threadShouldExit()) (this->*part)();
    }

    // ---------------------------------------------------------------- 1
    void overTheSoundsInside()
    {
        Shell a (dir.getChildFile ("one"));
        State first, second;
        on ([&] { a.record (0, 440); first = a.state(); second = a.state(); });
        const int t1 = toneIn (first, 0), t2 = toneIn (second, 0);
        check (t1 == 440 && t2 == 440, "recorded over a sound inside the app: it comes back, whatever the number of states written since" + twoTones (t1, t2));
        const auto f = dir.getChildFile ("sessions").getChildFile ("twice.json");
        f.getParentDirectory().createDirectory();
        String p1, p2;
        on ([&]
        {
            a.record (1, 660);
            a.m().saveSessionTo (f); p1 = pathIn (juce::JSON::parse (f), 1);
            a.m().saveSessionTo (f); p2 = pathIn (juce::JSON::parse (f), 1);
        });
        check (File::isAbsolutePath (p1) && p1 == p2 && File (p1).existsAsFile(), "the same in a session saved twice (" + p2.fromLastOccurrenceOf ("/", false, false) + ")");
    }

    // ---------------------------------------------------------------- 2
    void filesNotWrittenOver()
    {
        {
            Shell a (dir.getChildFile ("two-a"));
            State s;
            on ([&] { a.m().clearAllBuffers(); a.record (0, 440); a.state(); });
            until ([&] { return wavs (dir.getChildFile ("two-a")) == 1; });
            on ([&] { a.m().copySound (0, 1); a.record (0, 880); s = a.state(); });
            Shell b (dir.getChildFile ("other"));
            open (b, s);
            const int t0 = toneOf (b, 0), t1 = toneOf (b, 1);
            check (t0 == 880 && t1 == 440, "a copied sound stays when the shape that it came from records again" + twoTones (t0, t1));
        }
        {
            State saved;
            {
                Shell a (dir.getChildFile ("two-b"));
                on ([&] { a.record (0, 440); saved = a.state(); a.record (0, 880); a.proc->refreshStateCache(); });
            }
            const int t = toneIn (saved, 0);
            check (t == 440, "a project closed without saving opens with the sounds that it was saved with (" + String (t) + " Hz)");
        }
        {
            Shell a (dir.getChildFile ("two-c")), b (dir.getChildFile ("two-c"));
            State s;
            on ([&] { a.record (0, 440); s = a.state(); });
            open (b, s);
            on ([&] { a.record (0, 880); a.state(); s = b.state(); });
            const int t = toneIn (s, 0);
            check (t == 440, "a duplicated track keeps its sound when the first one records again (" + String (t) + " Hz)");
        }
        {
            // the host asks from another thread while the message thread is busy: it gets the state of the last second
            State saved;
            {
                Shell a (dir.getChildFile ("two-e"));
                on ([&]
                {
                    a.record (0, 440);
                    a.proc->refreshStateCache();
                    std::thread host ([&] { saved = a.state(); });
                    host.join();
                    for (int k = 0; k < 3; ++k) { a.record (0, 880 + 10 * k); a.proc->refreshStateCache(); }
                });
            }
            const int t = toneIn (saved, 0);
            check (t == 440, "a state that the host took from another thread keeps its recordings too (" + String (t) + " Hz)");
        }
        {
            Shell a (dir.getChildFile ("two-d")), b (dir.getChildFile ("other"));
            const auto folder = dir.getChildFile ("two-d-sessions");
            folder.createDirectory();
            const auto fa = folder.getChildFile ("A.json"), fb = folder.getChildFile ("B.json");
            on ([&] { a.record (0, 440); a.m().saveSessionTo (fa); a.m().saveSessionTo (fb); a.record (0, 880); a.m().saveSessionTo (fa); });
            on ([&] { b.m().applySessionJson (juce::JSON::parse (fb), fb); });
            until ([&] { return ! b.m().isLoading(); });
            const int tb = toneOf (b, 0);
            on ([&] { b.m().applySessionJson (juce::JSON::parse (fa), fa); });
            until ([&] { return ! b.m().isLoading(); });
            const int ta = toneOf (b, 0);
            check (tb == 440 && ta == 880, "a session keeps its sounds when the one that it was saved from is saved again" + twoTones (tb, ta));
        }
    }

    void filesDoNotPileUp()
    {
        const auto folder = dir.getChildFile ("pile");
        State given;
        int most = 0;
        {
            Shell a (folder);
            on ([&] { a.m().clearAllBuffers(); });
            for (int k = 0; k < 12; ++k)
            {
                on ([&] { a.record (0, 440 + 10 * k); a.proc->refreshStateCache(); if (k == 3) given = a.state(); });
                sleep (30);
                most = std::max (most, wavs (folder));
            }
            on ([&] { a.proc->refreshStateCache(); });
            until ([&] { return wavs (folder) <= 2; });
        }
        const int left = wavs (folder), t = toneIn (given, 0);
        check (left == 2 && most <= 4, "twelve recordings in the same shape: only the files that a project or a shape has are left (" + String (left) + ", at most " + String (most) + ")");
        check (t == 470, "the one that a project has is among them (" + String (t) + " Hz)");
        Shell a (folder);
        State undone;
        on ([&] { a.m().clearAllBuffers(); a.record (0, 440); a.proc->refreshStateCache(); a.record (0, 880); a.proc->refreshStateCache(); });
        sleep (100);
        on ([&] { a.m().undoRecording(); a.render (5, 440); undone = a.state(); });
        const int u = toneIn (undone, 0);
        check (u == 440, "a recording undone: the state has the sound of before (" + String (u) + " Hz)");
    }

    // ---------------------------------------------------------------- 3
    void diskFull()
    {
        const auto folder = dir.getChildFile ("full");
        folder.createDirectory();
        // a folder that cannot be made (there is a file in its place): any system
        {
            const auto wall = folder.getChildFile ("wall");
            wall.create();
            Shell a (wall.getChildFile ("state"));
            State s;
            on ([&] { a.record (0, 440); s = a.state(); });
            until ([&] { return ! a.errors.isEmpty(); }, 3000);
            String all;
            on ([&] { all = a.errors.joinIntoString (" | "); a.proc->refreshStateCache(); a.proc->refreshStateCache(); });
            sleep (150);
            int times = 0;
            on ([&] { times = a.errors.size(); });
            check (all.contains ("recording") && times == 1, "recordings that cannot be written for the project are told, once (" + all + ")");
            // and when there is room again, the same state has them
            wall.deleteFile();
            on ([&] { a.state(); });
            until ([&] { return wavs (wall) > 0; }, 3000);
            const int t = toneIn (s, 0);
            check (t == 440, "written later, when it is possible: also for the state given before (" + String (t) + " Hz)");
        }
       #if JUCE_LINUX
        {
            // a good session, and then the disk fills up
            Shell a (dir.getChildFile ("full-state"));
            const auto f = folder.getChildFile ("live.json");
            String toast, before, after;
            bool isError = false;
            on ([&] { a.record (0, 440); a.m().saveSessionTo (f); before = f.loadFileAsString(); });
            on ([&] { const FullDisk full (1000); toast = a.m().saveSessionTo (f); isError = a.m().store.messageIsError; });
            after = f.loadFileAsString();
            check (isError && before.length() > 1000 && after == before, "disk full: a session that cannot be saved says so, and the one that was there stays (" + toast + ")");
            const int had = wavs (folder);
            on ([&] { a.record (0, 880); });
            on ([&] { const FullDisk full (60000); toast = a.m().saveSessionTo (f); isError = a.m().store.messageIsError; });
            after = f.loadFileAsString();
            check (isError && after == before && wavs (folder) == had && folder.findChildFiles (File::findFiles, false, "*.part").isEmpty(),
                   "disk full: nor when it is a sound that does not fit; nothing is left half written (" + toast + ")");
            on ([&] { toast = a.m().saveSessionTo (f); isError = a.m().store.messageIsError; });
            Shell b (dir.getChildFile ("other"));
            on ([&] { b.m().applySessionJson (juce::JSON::parse (f), f); });
            until ([&] { return ! b.m().isLoading(); });
            const int t = toneOf (b, 0);
            check (! isError && t == 880, "with room again it is saved, with the last recording (" + String (t) + " Hz)");
        }
        {
            // the plugin state: the recording before was written, this one is not
            const auto where = dir.getChildFile ("full-plugin");
            Shell a (where);
            State s;
            on ([&] { a.record (0, 440); a.state(); });
            until ([&] { return wavs (where) == 1; });
            on ([&] { a.record (0, 880); });
            {
                const FullDisk full (60000);
                on ([&] { s = a.state(); });
                until ([&] { return ! a.errors.isEmpty(); }, 3000);
            }
            const int whileFull = toneIn (s, 0);
            check (whileFull == 0 && a.errors.size() == 1 && where.findChildFiles (File::findFiles, true, "*.part").isEmpty(),
                   "disk full: the recording of before is not taken for the new one (" + String (whileFull) + " Hz), and it is told");
            on ([&] { s = a.state(); });
            const int t = toneIn (s, 0);
            check (t == 880, "and the next state writes it (" + String (t) + " Hz)");
        }
        {
            // Rec WAV: what was written is kept, and can be read
            Shell a (dir.getChildFile ("other"));
            File out;
            String err;
            juce::int64 frames = 0, inFile = -1;
            on ([&] { a.proc->recordDir = folder; a.proc->startRecording (out, err); });
            {
                const FullDisk full (300000);
                on ([&] { a.render (200, 440); });
                until ([&] { return ! a.proc->isRecording(); }, 4000);   // it ends by itself
            }
            check (! a.proc->isRecording() && a.errors.joinIntoString (" ").contains ("Only the first 1."), "disk full: Rec WAV ends and says so (" + a.errors.joinIntoString (" | ") + ")");
            on ([&] { frames = shell::whole::framesIn (out); });
            on ([&] { std::unique_ptr<juce::AudioFormatReader> rd (a.m().formats.createReaderFor (out)); if (rd != nullptr) inFile = rd->lengthInSamples; });
            check (inFile == frames && frames > 40000 && frames <= 50000, "disk full: Rec WAV keeps what was written (" + String (frames) + " frames, " + String (inFile) + " in the file)");
        }
       #endif
    }

    // ---------------------------------------------------------------- 4
    void soundsNotThere()
    {
        const auto disk = dir.getChildFile ("disk"), away = dir.getChildFile ("disk-away");
        disk.createDirectory();
        const auto wav = disk.getChildFile ("kick.wav");
        File (SHELL_TEST_DATA).getChildFile ("newset0_0.wav").copyFileTo (wav);
        State s, s2, s3;
        {
            Shell a (dir.getChildFile ("four"));
            on ([&] { a.m().importInto ({ 0 }, wav); });
            until ([&] { return ! a.m().isLoading(); });
            on ([&] { a.record (1, 440); s = a.state(); });
        }
        disk.moveFileTo (away);
        {
            Shell b (dir.getChildFile ("four"));
            open (b, s);
            String all;
            on ([&] { b.proc->refreshStateCache(); s2 = b.state(); all = b.errors.joinIntoString (" | "); });
            check (all.contains ("kick.wav"), "a project whose sounds are not there says which (" + all + ")");
            String later;
            on ([&]
            {
                // the app opens with its last state before there is a window to tell it in
                b.m().removeListener (&b);
                b.set (s2);
                std::unique_ptr<juce::AudioProcessorEditor> ed (b.proc->createEditor());
                later = static_cast<ShellEditor*> (ed.get())->getToast().text;
                b.m().addListener (&b);
            });
            check (later.contains ("kick.wav"), "also when the window comes later (" + later + ")");
            // something else in that shape: the link goes
            on ([&] { b.record (0, 880); s3 = b.state(); });
        }
        away.moveFileTo (disk);
        {
            Shell c (dir.getChildFile ("four"));
            open (c, s2);
            double secs = 0;
            on ([&] { secs = c.m().bufferSeconds (0); });
            check (std::abs (secs - 2.5) < 0.01, "and when they are back, they sound again (" + String (secs, 2) + " s)");
        }
        const int t = toneIn (s3, 0);
        check (t == 880, "recorded over, the shape has the recording (" + String (t) + " Hz)");
        // a file that is there and cannot be read: the same
        const juce::MemoryBlock good = [&] { juce::MemoryBlock b; wav.loadFileAsData (b); return b; }();
        wav.replaceWithText ("not a sound");
        {
            Shell d (dir.getChildFile ("four"));
            open (d, s);
            on ([&] { s2 = d.state(); });
        }
        wav.replaceWithData (good.getData(), good.getSize());
        Shell e (dir.getChildFile ("four"));
        open (e, s2);
        double secs = 0;
        on ([&] { secs = e.m().bufferSeconds (0); });
        check (std::abs (secs - 2.5) < 0.01, "a file that could not be read keeps its link too (" + String (secs, 2) + " s)");
    }

    // ---------------------------------------------------------------- what is no longer used goes to the trash
    void tidied()
    {
        const auto folder = dir.getChildFile ("tidy"), own = folder.getChildFile ("standalone"), trash = dir.getChildFile ("trash");
        trash.createDirectory();
        auto alone = [&] (Shell& s) { on ([&] { s.m().toTrash = [trash] (const File& f) { return f.moveFileTo (trash.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".wav")); }; s.m().setStandalone(); }); };
        State first, last, inHost;
        { Shell h (folder); on ([&] { h.record (0, 330); inHost = h.state(); }); }   // a project of a host, in the same place
        {
            Shell a (folder);
            alone (a);
            on ([&] { a.record (0, 440); a.record (1, 550); first = a.state(); a.record (0, 880); last = a.state(); });
        }
        const int before = wavs (own);
        {
            Shell open1 (folder);   // another Shell that is open meanwhile
            alone (open1);
            on ([&] { open1.record (2, 660); open1.state(); });
            until ([&] { return wavs (own) == before + 1; });
            Shell b (folder);
            alone (b);
            on ([&] { b.set (juce::MemoryBlock ("nonsense", 8)); });
            sleep (200);
            const int untouched = wavs (own);
            open (b, last);
            until ([&] { return wavs (own) < before + 1; }, 3000);
            sleep (200);
            const int t0 = toneOf (b, 0), t1 = toneOf (b, 1);
            check (before == 3 && untouched == 4 && wavs (own) == 3 && wavs (trash) == 1 && t0 == 880 && t1 == 550,
                   "Shell on its own: as it opens, the recordings that its last state does not name go to the trash, not those of another that is open (" + String (wavs (own)) + " left, " + String (wavs (trash)) + " in the trash)");
        }
        check (toneIn (inHost, 0) == 330, "and nothing of a host's projects");
        // sessions
        const auto there = dir.getChildFile ("tidy-sessions");
        there.createDirectory();
        const auto live = there.getChildFile ("live.json"), copy = there.getChildFile ("copy.json");
        for (const bool standalone : { false, true })
        {
            there.deleteRecursively();
            there.createDirectory();
            Shell s (folder);
            if (standalone) alone (s);
            const int had = wavs (trash);
            String said;
            on ([&]
            {
                auto& m = s.m();
                s.record (0, 440); m.saveSessionTo (live);       // 440: only in live, replaced below
                s.record (0, 550); m.saveSessionTo (live);       // 550: copy names it too
                m.saveSessionTo (copy);
                s.record (0, 660); said = m.saveSessionTo (live);
            });
            check (wavs (there) == (standalone ? 2 : 3) && wavs (trash) - had == (standalone ? 1 : 0), String (standalone ? "on its own: a session saved over itself sends what it has replaced to the trash, but for what another one uses"
                                                                                                                  : "in a host: nothing of the sessions is touched") + " (" + String (wavs (there)) + " left; " + said + ")");
            Shell o (dir.getChildFile ("other"));
            on ([&] { o.m().applySessionJson (juce::JSON::parse (copy), copy); });
            until ([&] { return ! o.m().isLoading(); });
            check (toneOf (o, 0) == 550, "and the other session sounds as it did");
        }
        Shell d (folder);
        on ([&] { d.m().saveSessionTo (there.getChildFile ("live 1.2")); d.m().saveSessionTo (there.getChildFile ("live 1.3")); });
        check (there.getChildFile ("live 1.2.json").existsAsFile() && there.getChildFile ("live 1.3.json").existsAsFile(), "two sessions whose names have a dot are two files");
    }

    // ---------------------------------------------------------------- a session in one file with its sounds
    void inOneFile()
    {
        const auto from = dir.getChildFile ("here"), to = dir.getChildFile ("another computer");
        from.createDirectory();
        to.createDirectory();
        const auto kick = from.getChildFile ("kick.wav"), f = from.getChildFile ("live 1.2");
        File (SHELL_TEST_DATA).getChildFile ("newset0_0.wav").copyFileTo (kick);
        juce::StringArray told;
        juce::var before;
        bool saved = false;
        {
            Shell a (from.getChildFile ("state"));
            on ([&] { a.m().importInto ({ 2 }, kick); });
            until ([&] { return ! a.m().isLoading(); });
            on ([&]
            {
                a.record (0, 440);
                a.record (1, 880);
                auto loud = std::make_unique<shell::BufferData> (48000, 48000.0);   // over 0 dBFS: not for FLAC
                for (int i = 0; i < 48000; ++i) loud->L[(size_t) i] = loud->R[(size_t) i] = 2.5f * (float) std::sin (i * 0.05);
                loud->len = 48000;
                a.m().publishBuffer (3, std::move (loud), "recorded", {});
                a.m().movePoint (0, 0, 99.5f, 40.0f);
                a.m().store.saveWithSounds (f, [&] (const String& msg) { told.add (msg); saved = told.size() == 2 && ! a.m().store.messageIsError; });
                a.record (0, 660);   // while it is written: the file has the one before
                a.proc->refreshStateCache();
            });
            until ([&] { return told.size() == 2; }, 20000);
            on ([&] { before = a.m().toSessionJson(); });
        }
        const auto package = from.getChildFile ("live 1.2.ixisession"), there = to.getChildFile ("live 1.2.ixisession");
        check (saved && package.existsAsFile(), "save with sounds: one file (" + told.joinIntoString (" | ") + ")");
        package.copyFileTo (there);
        from.deleteRecursively();
        Shell b (to.getChildFile ("state"));
        int index = -1;
        on ([&]
        {
            b.m().store.unpackedFolder = to.getChildFile ("sessions");
            b.m().store.importFiles ({ there }, index);
            b.m().selectSession (index);
        });
        until ([&] { return ! b.m().isLoading(); });
        const int t0 = toneOf (b, 0), t1 = toneOf (b, 1);
        float peak = 0;
        double secs = 0;
        bool point = false, inside = false;
        String name;
        on ([&]
        {
            const auto* loud = b.m().pool.bufferOf (3);
            for (int i = 0; loud != nullptr && i < loud->len.load(); ++i) peak = std::max (peak, std::abs (loud->L[(size_t) i]));
            secs = b.m().bufferSeconds (2);
            point = b.m().shapes[0].on[0];
            inside = b.m().bufferIsBuiltIn (5);
            name = b.m().info[0].name;
        });
        check (index >= 0 && t0 == 440 && t1 == 880 && std::abs (secs - 2.5) < 0.01 && std::abs (peak - 2.5f) < 0.01f && point && inside && name == "recorded",
               "opened in another computer, it has everything: recordings, an imported sound, a loud one as it was, the sounds inside the app" + twoTones (t0, t1));
        const int flacs = to.getChildFile ("sessions").findChildFiles (File::findFiles, true, "*.flac").size();
        check (flacs == 3 && wavs (to.getChildFile ("sessions")) == 1, "FLAC where nothing is lost (" + String (flacs) + "), WAV for the one over 0 dBFS");
        // its sounds deleted there: picking it again brings them back
        to.getChildFile ("sessions").deleteRecursively();
        on ([&] { b.m().newSession(); b.m().selectSession (index); });
        until ([&] { return ! b.m().isLoading(); });
        const int again = toneOf (b, 1);
        check (again == 880, "its sounds are written again if they are deleted (" + String (again) + " Hz)");
        // and by the window: the button is there, and it can be dropped
        bool button = false, takes = false;
        on ([&]
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (b.proc->createEditor());
            auto* se = static_cast<ShellEditor*> (ed.get());
            for (auto* c : se->getInspector().content.sessionRow.getChildren()) if (auto* bt = dynamic_cast<juce::Button*> (c)) button = button || (bt->getButtonText() == "save with sounds" && bt->isVisible());
            takes = se->isInterestedInFileDrag ({ there.getFullPathName() }) && se->dropTargetsAt ({ there.getFullPathName() }, 400, 500).empty();
            b.m().newSession();
            se->openFiles ({ there });
        });
        until ([&] { return ! b.m().isLoading(); });
        check (button && takes && toneOf (b, 0) == 440, "the button is in the card, and the file can be dropped on the window");
    }

    /** Sessions from before the points' window measured the sound: 0 to 2 beats across. They sound as they did. */
    void oldPoints()
    {
        Shell a (dir.getChildFile ("old")), b (dir.getChildFile ("old"));
        on ([&] { a.m().importInto ({ 0, 1 }, File (SHELL_TEST_DATA).getChildFile ("newset0_0.wav")); });   // 2.5 s: 5 beats
        until ([&] { return ! a.m().isLoading(); });
        var js;
        on ([&]
        {
            auto& m = a.m();
            m.setParam ("bpm", 120);
            m.moveShapes ({ { 0, { 0.5f, 0.5f } }, { 1, { 0.5f, 1.0f } } });   // 0 and +12 st
            for (int i : { 0, 1 }) { m.setRotation (i, 0); m.setPoints (i, { shell::EDIT_SIZE * 0.5f, 60, shell::EDIT_SIZE, 90, 0, 0, 0, 0 }, { true, true, false, false }); }
            m.saveScene (0);
            js = juce::JSON::parse (juce::JSON::toString (m.toSessionJson()));
        });
        float x[4] {}, now = 0, scene = 0;
        bool said = false;
        for (const bool old : { true, false })
        {
            on ([&] { if (old) js.getDynamicObject()->removeProperty ("pointsAcross"); else js.getDynamicObject()->setProperty ("pointsAcross", "sound"); b.m().applySessionJson (js, {}); });
            until ([&] { return ! b.m().isLoading(); });
            on ([&]
            {
                auto at = [&] (const shell::Shape& s, size_t k) { return s.quad[2 * k] / shell::EDIT_SIZE; };
                const auto& s = b.m().shapes;
                if (! old) { now = at (s[0], 0); return; }
                x[0] = at (s[0], 0); x[1] = at (s[0], 1); x[2] = at (s[1], 0); x[3] = at (s[1], 1);
                scene = at (b.m().scenes[0].shapes[0], 0);
                said = b.m().toSessionJson()["pointsAcross"].toString() == "sound";
            });
        }
        auto is = [] (float v, float w) { return std::abs (v - w) < 1e-3f; };
        check (is (x[0], 0.2f) && is (x[1], 0.4f) && is (x[2], 0.4f) && is (x[3], 0.8f) && is (scene, 0.2f) && said,
               "an older session: 1 and 2 beats late, in a sound of 5 and an octave up in the same (" + String (x[0], 2) + ", " + String (x[1], 2) + "; " + String (x[2], 2) + ", " + String (x[3], 2) + "), its scenes too");
        check (is (now, 0.5f), "a session of now: as it says");
    }

    // ---------------------------------------------------------------- 5
    void noInput()
    {
        Shell a (dir.getChildFile ("other"));
        bool on1 = true, onOutput = false, onLost = true;
        float peak = 0;
        uint64_t before = 0, after = 0;
        on ([&]
        {
            auto layout = a.proc->getBusesLayout();
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::disabled();
            a.proc->setBusesLayout (layout);
            a.proc->prepareToPlay (48000, 512);
            auto& m = a.m();
            for (int i = 0; i < shell::NUM_SHAPES; ++i) m.setBeats (i, 1);
            m.setRecSource (shell::RecSource::Input12);
            m.setPlaying (true);
            a.render (10, 440);
            for (int i = 0; i < shell::NUM_SHAPES; ++i) before += m.bufferId (i);
            m.setSampling (true);
            on1 = m.isSampling();
            m.setParam ("sampling", 1.0f);   // a host's automation
            for (int k = 0; k < 600; ++k) { a.render (1, 440); if (k > 500) peak = std::max (peak, a.buffer.getMagnitude (0, 512)); if (k % 8 == 0) m.lookAtRecordings(); }
            for (int i = 0; i < shell::NUM_SHAPES; ++i) after += m.bufferId (i);
        });
        onLost = ! until ([&] { return ! a.m().isSampling(); }, 2000);
        on ([&]
        {
            auto& m = a.m();
            m.setRecSource (shell::RecSource::Output);
            m.setSampling (true);
            onOutput = m.isSampling();
        });
        check (! on1 && a.errors.size() >= 1, "no audio input: R says so and does not sample");
        check (before == after && peak > 0.01f && ! onLost, "no audio input: nothing takes the place of the loops, also when a host switches it on (peak " + String (peak, 3) + ")");
        check (onOutput, "no audio input: Shell's output can be sampled");
    }

    // ---------------------------------------------------------------- 6
    void presetKeepsProtect()
    {
        Shell a (dir.getChildFile ("other"));
        bool kept = false, others = true, session = true;
        on ([&]
        {
            auto& m = a.m();
            m.setLock (2, true);
            m.selectSession (m.store.displayNames().indexOf ("2 Rhythm"));
            kept = m.store.selected == "2 Rhythm.json" && m.shapes[2].lock && a.proc->engine.shapes.locked[2].load() != 0;
            for (int i = 0; i < shell::NUM_SHAPES; ++i) others = others && (i == 2 || ! m.shapes[(size_t) i].lock);
            const auto js = m.toSessionJson();
            m.setLock (2, false);
            m.setLock (3, true);
            m.applySessionJson (js, {});
            session = m.shapes[2].lock && ! m.shapes[3].lock;
        });
        check (kept && others, "a preset leaves Protect as it is");
        check (session, "a session brings its own");
    }

    // ---------------------------------------------------------------- 11
    void stateIsQuick()
    {
        Shell a (dir.getChildFile ("eleven"));
        double first = 0, cached = 1e9;
        bool same = false;
        int size = 0;
        String wrong;
        on ([&]
        {
            auto& m = a.m();
            for (int i = 0; i < shell::NUM_SHAPES; ++i)
            {
                shell::PathData p;
                for (int k = 0; k < 1200; ++k)
                {
                    p.t.push_back ((float) k / 60.0f);
                    p.x.push_back (0.5f + 0.3f * (float) std::sin (k * 0.01 * (i + 1)));
                    p.y.push_back (0.5f + 0.3f * (float) std::cos (k * 0.013));
                }
                p.duration = 20.0;
                m.setMovePath (i, p);
            }
            for (int n = 0; n < shell::NUM_SCENES; ++n) m.saveScene (n);
            for (int n = 0; n < 4; ++n) dir.getChildFile ("eleven-sessions-" + String (n)).createDirectory();
            for (int n = 0; n < 4; ++n) m.saveSessionTo (dir.getChildFile ("eleven-sessions-" + String (n)).getChildFile ("quick & '" + String (n) + "'.json"));
            for (int k = 0; k < 6; ++k)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                a.proc->refreshStateCache();
                const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                if (k == 0) first = ms; else cached = std::min (cached, ms);
                m.setVolume (0, 0.1f * (float) k);   // something changes each time
            }
            const auto s = a.state();
            size = (int) s.getSize();
            auto xml = juce::AudioProcessor::getXmlFromBinary (s.getData(), (int) s.getSize());
            auto* md = xml != nullptr ? xml->getChildByName ("MODEL") : nullptr;
            if (md == nullptr) { wrong = "no MODEL"; return; }
            // the same as what is written in the long way
            auto plain = [] (var v) { v.getDynamicObject()->removeProperty ("savedAt"); return juce::JSON::toString (v, true); };
            auto now = m.toSessionJson();
            if (plain (juce::JSON::parse (md->getStringAttribute ("session"))) != plain (juce::JSON::parse (juce::JSON::toString (now)))) wrong << " session";
            juce::ValueTree v ("MODEL");
            m.store.toState (v);
            for (const char* key : { "sessions", "selectedSession", "removedPresets" }) if (md->getStringAttribute (key) != v[key].toString()) wrong << " " << key;
            same = wrong.isEmpty();
        });
        check (same, "the state says the same as the session and the list of sessions" + wrong);
        check (cached * 10 < first, "long movements, eight scenes and four sessions: the state of every second takes " + String (cached, 1) + " ms (the first one " + String (first, 0) + ", " + String (size / 1000) + " kB)");
        // and it is taken up again
        Shell b (dir.getChildFile ("other"));
        State s;
        on ([&] { s = a.state(); });
        open (b, s);
        bool back = false;
        on ([&] { back = b.m().scenes[7].used && b.m().scenes[7].shapes[3].movePath.t.size() == 1200 && b.m().store.sessions.count ("quick & '2'.json") == 1 && b.m().shapes[5].movePath.x.size() == 1200; });
        check (back, "and another Shell opens it with everything");
    }
};
