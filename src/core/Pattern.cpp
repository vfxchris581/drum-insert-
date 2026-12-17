#include "Pattern.h"

#include <algorithm>

#include <cstdio>
#include <cstdlib>

namespace di
{

juce::var exactDouble (double v)
{
    char buf[40];
    std::snprintf (buf, sizeof (buf), "%.17g", v);
    return juce::String (buf);
}

double readExactDouble (const juce::var& v, double fallback)
{
    if (v.isVoid())
        return fallback;
    if (v.isDouble() || v.isInt() || v.isInt64())
        return (double) v;
    const auto text = v.toString();
    return text.isEmpty() ? fallback : std::strtod (text.toRawUTF8(), nullptr);
}

void Pattern::setLengthPpq (double newLength)
{
    lengthPpq = std::clamp (newLength, 0.25, 4096.0);
    normalise();
}

void Pattern::addNote (PatternNote n)
{
    notes.push_back (n);
    normalise();
}

void Pattern::normalise()
{
    notes.erase (std::remove_if (notes.begin(), notes.end(), [this] (const PatternNote& n)
                 {
                     return ! (n.startPpq >= 0.0 && n.startPpq < lengthPpq) || n.slot < 0;
                 }),
                 notes.end());

    for (auto& n : notes)
    {
        n.note = std::clamp (n.note, 0, 127);
        n.velocity = std::clamp (n.velocity, 1, 127);
        n.lengthPpq = std::clamp (n.lengthPpq, minNoteLengthPpq, lengthPpq);
    }

    std::stable_sort (notes.begin(), notes.end(), [] (const PatternNote& a, const PatternNote& b)
                      {
                          return a.startPpq < b.startPpq;
                      });
}

size_t Pattern::lowerBound (double ppq) const noexcept
{
    return (size_t) std::distance (notes.begin(),
                                   std::lower_bound (notes.begin(), notes.end(), ppq,
                                                     [] (const PatternNote& n, double p) { return n.startPpq < p; }));
}

juce::ValueTree Pattern::toValueTree() const
{
    juce::ValueTree tree ("PATTERN");
    tree.setProperty ("length", exactDouble (lengthPpq), nullptr);

    for (const auto& n : notes)
    {
        juce::ValueTree child ("NOTE");
        child.setProperty ("start", exactDouble (n.startPpq), nullptr);
        child.setProperty ("len", exactDouble (n.lengthPpq), nullptr);
        child.setProperty ("slot", n.slot, nullptr);
        child.setProperty ("note", n.note, nullptr);
        child.setProperty ("vel", n.velocity, nullptr);
        tree.appendChild (child, nullptr);
    }

    return tree;
}

Pattern Pattern::fromValueTree (const juce::ValueTree& tree)
{
    Pattern p;

    if (! tree.hasType ("PATTERN"))
        return p;

    p.lengthPpq = std::clamp (readExactDouble (tree.getProperty ("length"), 16.0), 0.25, 4096.0);

    for (const auto& child : tree)
    {
        if (! child.hasType ("NOTE"))
            continue;

        PatternNote n;
        n.startPpq = readExactDouble (child.getProperty ("start"), 0.0);
        n.lengthPpq = readExactDouble (child.getProperty ("len"), 0.25);
        n.slot = child.getProperty ("slot", 0);
        n.note = child.getProperty ("note", 36);
        n.velocity = child.getProperty ("vel", 100);
        p.notes.push_back (n);
    }

    p.normalise();
    return p;
}

} // namespace di
