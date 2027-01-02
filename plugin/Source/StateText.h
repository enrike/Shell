// WireSampler — the long pieces of the plugin state, kept as text from one state to the next: the movements (of the shapes and of the scenes) and
// the sessions of the list. The state is made every second on the message thread, and nearly all of it is the same as the one before
// (docs/AUDIT.md, 11). While it is made, a mark takes the place of each piece; `finish` puts the pieces in.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <JuceHeader.h>

#include <string>

#include "dsp/ShellEngine.h"
#include "ixi/session/SessionStore.h"

namespace shell
{

class StateText
{
public:
    void begin()
    {
        inState.clear();
        for (auto& p : paths) p->used = false;
    }

    /** In place of make (p) in the session's JSON. */
    template <typename Make>
    juce::var path (const PathData& p, Make&& make)
    {
        if (! p.valid()) return {};
        for (auto& known : paths)
            if (same (known->path, p)) { known->used = true; return mark (known->text, true); }
        paths.push_back (std::make_unique<Path> (Path { p, escaped (juce::JSON::toString (make (p), true)), true }));
        return mark (paths.back()->text, true);
    }

    /** As store.toState (v). */
    void sessions (const ixi::SessionStore& store, juce::ValueTree& v)
    {
        std::vector<Listed> now;
        juce::String selected;
        {
            const juce::ScopedLock sl (store.lock);
            for (auto& [key, e] : store.sessions) now.push_back ({ key, e.file, e.data, e.preset });
            selected = store.selected;
        }
        if (! listKnown || ! std::equal (now.begin(), now.end(), list.begin(), list.end()))
        {
            juce::ValueTree all ("MODEL");
            store.toState (all);
            listText = escaped (all["sessions"].toString());
            removedPresets = all["removedPresets"].toString();
            list = std::move (now);
            listKnown = true;
        }
        v.setProperty ("sessions", mark (listText, false), nullptr);
        v.setProperty ("selectedSession", selected, nullptr);
        v.setProperty ("removedPresets", removedPresets, nullptr);
    }

    /** `state`, as copyXmlToBinary has written it, with the pieces in their places. */
    void finish (juce::MemoryBlock& state)
    {
        paths.erase (std::remove_if (paths.begin(), paths.end(), [] (const auto& p) { return ! p->used; }), paths.end());
        size_t total = state.getSize();
        for (auto& piece : inState) total += piece.text->size();
        juce::MemoryBlock whole;
        {
            juce::MemoryOutputStream out (whole, false);
            out.preallocate (total);
            const char *at = static_cast<const char*> (state.getData()), *const end = at + state.getSize();
            const std::string sign = prefix.toStdString(), quote = "&quot;";
            for (;;)
            {
                const char* m = std::search (at, end, sign.begin(), sign.end());
                if ((size_t) (end - m) < sign.size() + DIGITS) break;
                const auto n = (size_t) juce::String (m + sign.size(), DIGITS).getHexValue32();
                jassert (n < inState.size());
                const size_t q = n < inState.size() && inState[n].quoted ? quote.size() : 0;
                out.write (at, (size_t) (m - at) - q);
                if (n < inState.size()) out.write (inState[n].text->data(), inState[n].text->size());
                at = m + sign.size() + DIGITS + q;
            }
            out.write (at, (size_t) (end - at));
        }
        // the length of the text, as copyXmlToBinary writes it: without the two numbers before it and the zero after it
        if (whole.getSize() > 9) static_cast<juce::uint32*> (whole.getData())[1] = juce::ByteOrder::swapIfBigEndian ((juce::uint32) whole.getSize() - 9);
        state = std::move (whole);
    }

private:
    static constexpr size_t DIGITS = 8;
    struct Path { PathData path; std::string text; bool used; };
    /** `data` is never changed once it is in the list: the same object is the same session (kept here, so that no other one gets its address). */
    struct Listed
    {
        juce::String key;
        juce::File file;
        juce::var data;
        bool preset;
        bool operator== (const Listed& o) const { return key == o.key && file == o.file && data.getObject() == o.data.getObject() && preset == o.preset; }
    };

    static bool same (const PathData& a, const PathData& b)
    {
        return juce::exactlyEqual (a.duration, b.duration) && a.x == b.x && a.y == b.y && a.t == b.t;
    }
    /** As it is written inside an attribute. */
    static std::string escaped (const juce::String& text)
    {
        juce::XmlElement e ("a");
        e.setAttribute ("v", text);
        const auto xml = e.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()).toStdString();
        const auto from = xml.find ('"') + 1, to = xml.rfind ('"');
        return xml.substr (from, to - from);
    }
    /** `quoted`: the mark is a text in the JSON, and the piece takes the place of its quotes too. */
    juce::String mark (const std::string& piece, bool quoted)
    {
        inState.push_back ({ &piece, quoted });
        return prefix + juce::String::toHexString ((juce::int64) (inState.size() - 1)).paddedLeft ('0', (int) DIGITS);
    }

    const juce::String prefix { juce::Uuid().toString() };   // nothing that the user has written is like it
    std::vector<std::unique_ptr<Path>> paths;
    struct Used { const std::string* text; bool quoted; };
    std::vector<Used> inState;
    std::vector<Listed> list;
    std::string listText;
    juce::String removedPresets;
    bool listKnown = false;
};

} // namespace shell
