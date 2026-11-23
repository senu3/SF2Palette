// SPDX-License-Identifier: AGPL-3.0-only
#include "PerformanceShaper.h"

#include <algorithm>
#include <cmath>

void PerformanceShaper::beginBlock(PerformanceSettings settings, double sampleRate,
                                   std::optional<PerformanceBeat> transportBeat)
{
    amount = settings.enabled ? std::clamp(settings.strength, 0, 100) / 100.0 : 0.0;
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

void PerformanceShaper::beginChord(int channel, int low, int high)
{
    auto& history = channels[static_cast<size_t>(channel)];
    history.low = low;
    history.high = high;
    if (high > low)
        history.descending = !history.descending;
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

    switch (family)
    {
        case InstrumentFamily::piano:
            if (beat)
            {
                const auto atNote = beat->quarterNotes + sample * beat->quarterNotesPerSample;
                if (std::abs(atNote - std::round(atNote)) < 0.08)
                    change += 6;
            }
            if (gap > 0.5)
                change += 3;
            if (gap < 0.15 && interval == 0)
                change -= 6;
            break;
        case InstrumentFamily::strings:
            change = connected && interval > 0 && interval <= 7 ? -9 : gap > 0.45 ? 4 : 0;
            break;
        case InstrumentFamily::winds:
            change = history.heldCount == 0 && rest > 0.25 ? 6 : connected && interval <= 5 ? -7 : 0;
            break;
        case InstrumentFamily::guitar:
            change = pitch == history.low && history.high > history.low ? 5 : 0;
            break;
        case InstrumentFamily::other:
            break;
    }

    history.lastOn = when;
    history.lastPitch = pitch;
    auto& held = history.held[static_cast<size_t>(pitch)];
    if (!held)
    {
        held = true;
        ++history.heldCount;
    }
    const auto shaped = std::clamp(velocity + static_cast<int>(std::lround(change * amount)), 1, 127);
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
    const auto slot = std::upper_bound(start, end, due, [](int64_t time, const NoteOn& entry)
    {
        return time < entry.when;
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
    if (delayedCount == 0 || delayed.front().when >= position + sample)
        return std::nullopt;

    const auto note = delayed.front();
    std::move(delayed.begin() + 1, delayed.begin() + static_cast<std::ptrdiff_t>(delayedCount), delayed.begin());
    --delayedCount;
    return note;
}

int PerformanceShaper::sampleOffset(const NoteOn& note) const
{
    return static_cast<int>(std::max<int64_t>(note.when - position, 0));
}
