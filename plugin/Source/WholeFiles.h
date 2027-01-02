// WireSampler — files that are there whole, or not at all: written beside their place as `<name>.part`, looked at, and only then given their
// name. JUCE's replaceWithText and its WAV writer do not say that the disk is full (docs/AUDIT.md, 3).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>

namespace shell::whole
{

/** `write` gets the stream of the new file; false = it could not. Nothing is left behind, and what had that name stays. */
template <typename Write>
bool writeFile (const juce::File& f, Write&& write)
{
    const auto part = f.getSiblingFile (f.getFileName() + ".part");
    part.deleteFile();
    const bool ok = part.getParentDirectory().createDirectory().wasOk() && write (part) && part.replaceFileIn (f);
    if (! ok) part.deleteFile();
    return ok;
}

inline bool writeText (const juce::File& f, const juce::String& text)
{
    const auto bytes = text.toRawUTF8();
    const size_t size = text.getNumBytesAsUTF8();
    return writeFile (f, [&] (const juce::File& part)
    {
        {
            juce::FileOutputStream out (part);
            if (out.failedToOpen() || ! out.write (bytes, size)) return false;
            out.flush();
            if (out.getStatus().failed()) return false;
        }
        return part.getSize() == (juce::int64) size;
    });
}

/** How many frames a WAV says that it has; 0 = it cannot be read. */
inline juce::int64 framesIn (const juce::File& f)
{
    auto in = f.createInputStream();
    if (in == nullptr) return 0;
    std::unique_ptr<juce::AudioFormatReader> reader (juce::WavAudioFormat().createReaderFor (in.release(), true));
    return reader != nullptr ? reader->lengthInSamples : 0;
}

/** Stereo, in floating point: exactly the samples. */
inline bool writeWav (const juce::File& f, const float* l, const float* r, int len, double sampleRate)
{
    if (len <= 0) return false;
    return writeFile (f, [&] (const juce::File& part)
    {
        {
            auto file = std::make_unique<juce::FileOutputStream> (part);
            if (file->failedToOpen()) return false;
            const auto* status = file.get();   // the writer has it from here on
            std::unique_ptr<juce::OutputStream> stream (std::move (file));
            using Options = juce::AudioFormatWriterOptions;
            auto writer = juce::WavAudioFormat().createWriterFor (stream, Options {}.withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (32)
                                                                                    .withSampleFormat (Options::SampleFormat::floatingPoint));
            if (writer == nullptr) return false;
            const float* chans[2] = { l, r };
            if (! writer->writeFromFloatArrays (chans, 2, len) || ! writer->flush() || status->getStatus().failed()) return false;
        }
        return part.getSize() >= (juce::int64) len * 8 && framesIn (part) == len;   // closing it can fail too
    });
}

/** A WAV of `bytesPerFrame` whose end could not be written says that it has no sound, or less than it has: it gets the length that is in the file. */
inline void mendWav (const juce::File& f, int bytesPerFrame)
{
    juce::int64 at = 12, size = f.getSize();
    {
        juce::FileInputStream in (f);
        if (in.failedToOpen() || size < 44) return;
        for (;;)
        {
            char id[4];
            if (at + 8 > size || ! in.setPosition (at) || in.read (id, 4) != 4) return;
            const auto length = (juce::uint32) in.readInt();
            if (std::memcmp (id, "data", 4) == 0) break;
            at += 8 + (juce::int64) length + (length & 1);
        }
    }
    const juce::int64 data = (size - at - 8) / bytesPerFrame * bytesPerFrame;
    if (data <= 0 || data > 0xffffff00LL) return;
    juce::FileOutputStream out (f);
    if (out.failedToOpen()) return;
    out.setPosition (4);
    out.writeInt ((int) (juce::uint32) (at + data));
    out.setPosition (at + 4);
    out.writeInt ((int) (juce::uint32) data);
}

} // namespace shell::whole
