// SPDX-License-Identifier: AGPL-3.0-only
#include "PerformanceShaper.h"

#include <algorithm>
#include <cmath>

void PerformanceShaper::beginBlock(PerformanceSettings settings, double sampleRate,
                                   std::optional<PerformanceBeat> transportBeat)
{
    amount = std::clamp(settings.strength, 0, 100) / 100.0;
    rate = sampleRate;
    beat = transportBeat;
}

void PerformanceShaper::setFamily(InstrumentFamily instrumentFamily)
{
    family = instrumentFamily;
    reset();
}

void PerformanceShaper::reset()
{
    channels = {};
    delayedCount = 0;
    position = 0;
}

void PerformanceShaper::beginChord(int channel, int low, int high, int sample)
{
    auto& history = channels[static_cast<size_t>(channel)];
    history.low = low;
    history.high = high;
    if (strumsChords() && high > low)
    {
        const bool afterRest = history.heldCount == 0 && history.lastOff >= 0
            && position + sample - history.lastOff > 0.5 * rate;
        history.descending = afterRest ? false : !history.descending;
    }
}

std::optional<PerformanceShaper::NoteOn> PerformanceShaper::noteOn(int sample, int channel, int pitch, int velocity)
{
    const auto when = position + sample;
    if (amount == 0.0 || family == InstrumentFamily::other)
        return NoteOn { when, channel, pitch, velocity };

    auto& history = channels[static_cast<size_t>(channel)];
    const auto gap = history.lastOn < 0 ? 10.0 : static_cast<double>(when - history.lastOn) / rate;
    const auto rest = history.lastOff < 0 ? 10.0 : static_cast<double>(when - history.lastOff) / rate;
    const auto interval = std::abs(pitch - history.lastPitch);
    const auto connected = history.heldCount > 0 || rest < 0.045;
    int change = 0;

    const bool chord = history.high > history.low;
    switch (family)
    {
        case InstrumentFamily::piano:
            break;
        case InstrumentFamily::strings:
            if (chord) break;
            change = connected && history.lastPitch >= 0 && interval > 0 && interval <= 7 ? -9 : gap > 0.45 ? 4 : 0;
            break;
        case InstrumentFamily::winds:
            if (chord) break;
            change = history.heldCount == 0 && rest > 0.25 ? 6 : connected && history.lastPitch >= 0 && interval <= 5 ? -7 : 0;
            break;
        case InstrumentFamily::guitar:
            change = pitch == history.low && history.high > history.low ? 5 : 0;
            break;
        case InstrumentFamily::synthLead:
        case InstrumentFamily::other:
            break;
    }

    history.lastOn = when;
    history.lastPitch = chord ? -1 : pitch;
    auto& held = history.held[static_cast<size_t>(pitch)];
    if (!held)
    {
        held = true;
        ++history.heldCount;
    }
    double adjustment = change * amount;
    if ((family == InstrumentFamily::strings || family == InstrumentFamily::winds) && amount > 0.5)
    {
        const double extra = change < 0 ? -5.0 : change > 0 ? 2.0 : 0.0;
        adjustment += extra * (2.0 * amount - 1.0);
    }
    const auto shaped = std::clamp(velocity + static_cast<int>(std::lround(adjustment)), 1, 127);
    const NoteOn note { when, channel, pitch, shaped };
    if (!strumsChords() || history.high <= history.low || delayedCount == delayed.size())
        return note;

    const auto distance = history.descending ? history.high - pitch : pitch - history.low;
    const auto chordPosition = static_cast<double>(distance) / (history.high - history.low);
    const auto delay = static_cast<int64_t>(std::lround(0.014 * amount * chordPosition * rate));
    if (delay <= 0)
        return note;

    const auto start = delayed.begin();
    const auto end = start + static_cast<std::ptrdiff_t>(delayedCount);
    const auto due = when + delay;
    // Earliest notes come off the back. Insert before ties so they play in arrival order.
    const auto slot = std::lower_bound(start, end, due, [](const NoteOn& entry, int64_t time)
    {
        return entry.when > time;
    });
    std::move_backward(slot, end, end + 1);
    *slot = { due, channel, pitch, shaped };
    ++delayedCount;
    return std::nullopt;
}

void PerformanceShaper::noteOff(int sample, int channel, int pitch)
{
    auto& history = channels[static_cast<size_t>(channel)];
    auto& held = history.held[static_cast<size_t>(pitch)];
    if (held)
    {
        held = false;
        --history.heldCount;
        history.lastOff = position + sample;
    }

    const auto begin = delayed.begin();
    const auto end = begin + static_cast<std::ptrdiff_t>(delayedCount);
    delayedCount = static_cast<size_t>(std::remove_if(begin, end, [=](const NoteOn& note)
    {
        return note.channel == channel && note.pitch == pitch;
    }) - begin);
}

void PerformanceShaper::clearChannel(int channel)
{
    channels[static_cast<size_t>(channel)] = {};
    const auto begin = delayed.begin();
    const auto end = begin + static_cast<std::ptrdiff_t>(delayedCount);
    delayedCount = static_cast<size_t>(std::remove_if(begin, end, [channel](const NoteOn& note)
    {
        return note.channel == channel;
    }) - begin);
}

std::optional<PerformanceShaper::NoteOn> PerformanceShaper::takeBefore(int sample)
{
    if (delayedCount == 0 || delayed[delayedCount - 1].when >= position + sample)
        return std::nullopt;

    return delayed[--delayedCount];
}

int PerformanceShaper::sampleOffset(const NoteOn& note) const
{
    return static_cast<int>(std::max<int64_t>(note.when - position, 0));
}
