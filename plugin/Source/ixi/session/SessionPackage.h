/*
    ixi audio — a session in one file, with its sounds. SPDX-License-Identifier: GPL-3.0-or-later

    "<name>.ixisession" is a zip:
        session.json            the session as Save writes it, plus "package": 1; the "path" of each file that is inside says where: "sounds/kick.flac"
        sounds/, images/        the files

    - A link is any object of the session with a text "path" (samples, the sound of an item, the background image). So each app keeps its own format and nothing is
      listed twice. "name" stays as it was: kick.wav is still called so. "builtin:..." is left alone: the sound is in the app.
    - WAV and AIFF go in as FLAC: 16 bits stay 16, the rest become 24. A floating-point file that goes over 0 dBFS, or that FLAC cannot hold or does not make smaller, goes in as it
      is, so no app has to put a level back. What is already compressed (mp3, ogg, flac, png...) also goes as it is. A file used twice goes in once.
    - To open it, the files are written once to a folder of their own (SessionStore::unpackedFolder) and the session gets their paths: from there on it is a session like any other.
      The folder's name has a number made from the content: another file with the same name does not touch those sounds, and opening the same one again writes nothing.

    write() and unpack() can run on any thread; they do not touch the app. Use them through SessionStore.
*/
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <map>
#include <set>

namespace ixi
{
struct SessionPackage
{
    static constexpr const char* kExtension = "ixisession";
    static constexpr int kVersion = 1;
    static constexpr juce::int64 kMaxBytes = 2000000000;   // JUCE's zip has no zip64, and keeps each file in memory while it writes it
    static constexpr const char* kSoundFiles = "wav;aif;aiff;flac;ogg;mp3;m4a;aac;opus;webm";
    static constexpr const char* kImageFiles = "png;jpg;jpeg";

    static bool isPackage (const juce::File& f) { return f.hasFileExtension (kExtension); }

    /** Calls fn (juce::DynamicObject&) for each object with a link to a file. */
    template <typename Fn>
    static void forEachLink (const juce::var& v, Fn&& fn)
    {
        if (const auto* list = v.getArray())
        {
            for (const auto& item : *list) forEachLink (item, fn);
        }
        else if (auto* o = v.getDynamicObject())
        {
            const auto path = o->getProperty ("path");
            if (path.isString() && ! path.toString().startsWith ("builtin:") && (path.toString().isNotEmpty() || o->getProperty ("name").toString().isNotEmpty())) fn (*o);
            const auto inside = o->getProperties();   // a copy: fn may have changed the object
            for (const auto& p : inside) forEachLink (p.value, fn);
        }
    }

    /** Is any of its files not where the session says? */
    static bool anyMissing (const juce::var& session)
    {
        bool missing = false;
        forEachLink (session, [&] (juce::DynamicObject& o)
        {
            const auto path = o.getProperty ("path").toString();
            missing = missing || ! juce::File::isAbsolutePath (path) || ! juce::File (path).existsAsFile();
        });
        return missing;
    }

    struct Written
    {
        juce::String error;            // empty = done
        juce::StringArray missing;     // files of the session that were not found: they are not inside
        int files = 0;
        juce::int64 bytes = 0;         // of the whole file
    };

    /** `json` is the session as text, so that the app can go on changing its own. The target is only replaced once all of it is written. */
    static Written write (const juce::String& json, const juce::File& target, const std::atomic<bool>* cancel = nullptr)
    {
        Written w;
        const auto stop = [cancel] { return cancel != nullptr && cancel->load(); };
        const auto session = juce::JSON::parse (json);
        auto* root = session.getDynamicObject();
        if (root == nullptr) { w.error = "There is no session to save."; return w; }

        const TempFolder temp;
        juce::ZipFile::Builder zip;
        std::map<juce::String, juce::String> done;   // full path -> where it is inside
        std::set<juce::String> taken;                // lower case
        juce::int64 total = 0;

        forEachLink (session, [&] (juce::DynamicObject& o)
        {
            if (w.error.isNotEmpty() || stop()) return;
            const auto path = o.getProperty ("path").toString();
            auto f = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
            const bool sound = f.hasFileExtension (kSoundFiles);
            auto name = o.getProperty ("name").toString();
            if (name.isEmpty()) name = lastPart (path);
            if (! f.existsAsFile() || ! (sound || f.hasFileExtension (kImageFiles))) { w.missing.addIfNotAlreadyThere (name); return; }

            auto& inside = done[f.getFullPathName()];
            if (inside.isEmpty())
            {
                const auto original = f;
                for (int i = 0; i < 8 && f.isSymbolicLink(); ++i) f = f.getLinkedTarget();   // the zip would keep the link, not the file
                const auto flac = temp.folder.getChildFile (juce::String (done.size()) + ".flac");
                const bool smaller = f.hasFileExtension ("wav;aif;aiff") && makeFlac (f, flac, stop) && flac.getSize() < f.getSize();
                if (stop()) return;
                const auto source = smaller ? flac : f;
                inside = (sound ? "sounds/" : "images/")
                           + freeName (original.getFileNameWithoutExtension(), smaller ? juce::String (".flac") : original.getFileExtension(), taken);
                total += source.getSize();
                if (total > kMaxBytes) { w.error = "The sounds are too big for one file (2 GB at the most)."; return; }
                zip.addFile (source, 0, inside);
                ++w.files;
            }
            if (o.getProperty ("name").toString().isEmpty()) o.setProperty ("name", name);
            o.setProperty ("path", inside);
        });
        if (stop()) { w.error = "Not saved."; return w; }
        if (w.error.isNotEmpty()) return w;

        root->setProperty ("package", kVersion);
        const auto text = juce::JSON::toString (session);
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, "session.json", juce::Time::getCurrentTime());

        juce::TemporaryFile out (target);
        bool ok = false;
        {
            juce::FileOutputStream stream (out.getFile());
            if (stream.openedOk())
            {
                ok = zip.writeToStream (stream, nullptr);
                stream.flush();
                ok = ok && stream.getStatus().wasOk();
            }
        }
        ok = ok && juce::ZipFile (out.getFile()).getNumEntries() == w.files + 1;
        if (stop()) { w.error = "Not saved."; return w; }
        if (! ok || ! out.overwriteTargetFileWithTemporary()) { w.error = "Could not write \"" + target.getFileName() + "\"."; return w; }
        w.bytes = target.getSize();
        return w;
    }

    /** The session inside, with the paths of its files, which are written in a folder of their own in `where`. Void if it is not one, or if they cannot be written: see `error`.
        Nothing is written for a session that `accept` refuses (another app's): it comes back as it is. */
    static juce::var unpack (const juce::File& package, const juce::File& where, juce::String& error, const std::function<bool (const juce::var&)>& accept = {})
    {
        error = {};
        juce::ZipFile zip (package);
        juce::var session;
        if (const auto* e = zip.getEntry ("session.json"); e != nullptr && e->uncompressedSize <= 64000000)
            if (const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*e)); in != nullptr)
            {
                juce::MemoryBlock text;
                in->readIntoMemoryBlock (text, 64000000);
                session = juce::JSON::parse (text.toString());
            }
        auto* root = session.getDynamicObject();
        if (root == nullptr) { error = "\"" + package.getFileName() + "\" is not a session, or it is damaged."; return {}; }
        if ((int) root->getProperty ("package") > kVersion) { error = "\"" + package.getFileName() + "\" was saved by a newer version."; return {}; }
        root->removeProperty ("package");
        if (accept != nullptr && ! accept (session)) return session;

        const auto folder = where.getChildFile (legal (package.getFileNameWithoutExtension()).substring (0, 60) + "-" + contentNumber (package));
        std::map<juce::String, juce::File> done;   // where it is inside -> the file
        std::set<juce::String> taken;
        juce::int64 total = 0;
        forEachLink (session, [&] (juce::DynamicObject& o)
        {
            if (error.isNotEmpty()) return;
            const auto inside = o.getProperty ("path").toString();
            const int index = zip.getIndexOfFileName (inside);
            if (index < 0) return;   // not found when it was saved: the app says so
            auto& f = done[inside];
            if (f == juce::File())
            {
                const auto& e = *zip.getEntry (index);
                const auto name = lastPart (inside);   // the name only: nothing is written out of the folder
                f = folder.getChildFile (freeName (name.upToLastOccurrenceOf (".", false, false), "." + name.fromLastOccurrenceOf (".", false, false), taken));
                total += juce::jmax ((juce::int64) 0, e.uncompressedSize);
                if (e.isSymbolicLink || total > kMaxBytes || ! f.hasFileExtension (juce::String (kSoundFiles) + ";" + kImageFiles))
                    { error = "\"" + package.getFileName() + "\" is damaged."; return; }
                if (! f.existsAsFile() || f.getSize() != e.uncompressedSize)
                    if (! extract (zip, index, e.uncompressedSize, f, error, package.getFileName())) return;
            }
            o.setProperty ("path", f.getFullPathName());
        });
        if (error.isNotEmpty()) return {};
        return session;
    }

private:
    struct TempFolder
    {
        const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ixi-session-" + juce::Uuid().toString());
        TempFolder()  { folder.createDirectory(); }
        ~TempFolder() { folder.deleteRecursively(); }
        JUCE_DECLARE_NON_COPYABLE (TempFolder)
    };

    static juce::String lastPart (const juce::String& path) { return path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false); }

    /** A name that Windows, macOS and Linux accept. */
    static juce::String legal (const juce::String& name)
    {
        juce::String clean;
        for (auto c : juce::File::createLegalFileName (name)) if (c >= 32) clean += c;
        clean = clean.trim().trimCharactersAtEnd (". ").trimCharactersAtStart (".");
        return clean.isEmpty() || juce::StringArray { "con", "prn", "aux", "nul" }.contains (clean, true) ? "sound" + clean : clean;
    }

    /** "kick.flac", "kick 2.flac"... also where upper and lower case are the same. */
    static juce::String freeName (const juce::String& stem, const juce::String& extension, std::set<juce::String>& taken)
    {
        const auto base = legal (stem).substring (0, 100);
        const auto ext = extension.toLowerCase();
        auto name = base + ext;
        for (int i = 2; ! taken.insert (name.toLowerCase()).second; ++i) name = base + " " + juce::String (i) + ext;
        return name;
    }

    static std::unique_ptr<juce::AudioFormatReader> openSound (const juce::File& f)
    {
        juce::WavAudioFormat wav;
        juce::AiffAudioFormat aiff;
        juce::FlacAudioFormat flac;
        auto stream = f.createInputStream();
        if (stream == nullptr) return {};
        juce::AudioFormat& format = f.hasFileExtension ("wav") ? (juce::AudioFormat&) wav : f.hasFileExtension ("flac") ? (juce::AudioFormat&) flac : (juce::AudioFormat&) aiff;
        return std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (stream.release(), true));
    }

    static bool makeFlac (const juce::File& from, const juce::File& to, const std::function<bool()>& stop)
    {
        const auto reader = openSound (from);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels < 1 || reader->numChannels > 8) return false;

        constexpr int block = 65536;
        const int channels = (int) reader->numChannels;
        if (reader->usesFloatingPointData)
        {
            juce::AudioBuffer<float> b (channels, block);
            for (juce::int64 at = 0; at < reader->lengthInSamples; at += block)
            {
                const int n = (int) juce::jmin ((juce::int64) block, reader->lengthInSamples - at);
                if (stop() || ! reader->read (&b, 0, n, at, true, true)) return false;
                for (int c = 0; c < channels; ++c)
                    for (const auto* p = b.getReadPointer (c), *end = p + n; p != end; ++p)
                        if (! (std::abs (*p) <= 1.0f)) return false;   // over 0 dBFS, or not a number: FLAC would cut it
            }
        }

        {
            std::unique_ptr<juce::OutputStream> out = to.createOutputStream();
            if (out == nullptr) return false;
            const auto writer = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions()
                                                                                  .withSampleRate (reader->sampleRate)
                                                                                  .withNumChannels (channels)
                                                                                  .withBitsPerSample (reader->bitsPerSample <= 16 ? 16 : 24)
                                                                                  .withQualityOptionIndex (5));
            if (writer == nullptr) return false;
            for (juce::int64 at = 0; at < reader->lengthInSamples; at += block)
                if (stop() || ! writer->writeFromAudioReader (*reader, at, juce::jmin ((juce::int64) block, reader->lengthInSamples - at))) return false;
        }
        // the writer does not say whether its end was written (a full disk): ask the file
        const auto back = openSound (to);
        if (back == nullptr || back->lengthInSamples != reader->lengthInSamples || back->numChannels != reader->numChannels
            || ! juce::exactlyEqual (back->sampleRate, reader->sampleRate)) return false;
        const int tail = (int) juce::jmin ((juce::int64) block, back->lengthInSamples);
        juce::AudioBuffer<float> a (channels, tail), b (channels, tail);
        if (! reader->read (&a, 0, tail, reader->lengthInSamples - tail, true, true) || ! back->read (&b, 0, tail, back->lengthInSamples - tail, true, true)) return false;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < tail; ++i)
                if (std::abs (a.getSample (c, i) - b.getSample (c, i)) > 1.0e-6f) return false;
        return true;
    }

    static bool extract (juce::ZipFile& zip, int index, juce::int64 size, const juce::File& to, juce::String& error, const juce::String& packageName)
    {
        const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (index));
        if (! to.getParentDirectory().createDirectory()) { error = "Could not write in \"" + to.getParentDirectory().getFullPathName() + "\"."; return false; }
        juce::TemporaryFile temp (to);
        bool whole = false, written = false;
        {
            juce::FileOutputStream out (temp.getFile());
            if (in != nullptr && out.openedOk())
            {
                char more = 0;
                whole = out.writeFromInputStream (*in, size) == size && in->read (&more, 1) <= 0;
                out.flush();
                written = out.getStatus().wasOk();
            }
        }
        if (written && ! whole) { error = "\"" + packageName + "\" is damaged."; return false; }
        if (! written || ! temp.overwriteTargetFileWithTemporary()) { error = "Could not write in \"" + to.getParentDirectory().getFullPathName() + "\"."; return false; }
        return true;
    }

    /** FNV-1a of the whole file: only to tell one from another. */
    static juce::String contentNumber (const juce::File& f)
    {
        juce::uint64 h = 14695981039346656037ull;
        juce::FileInputStream in (f);
        juce::HeapBlock<juce::uint8> b (65536);
        for (int n; in.openedOk() && (n = in.read (b, 65536)) > 0;)
            for (int i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
        return juce::String::toHexString ((juce::int64) h).paddedLeft ('0', 16);
    }
};
} // namespace ixi
