// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

enum class InstrumentFamily
{
    other,
    piano,
    strings,
    winds,
    guitar,
    synthLead
};

struct PerformanceSettings
{
    int strength = 0;
    int brightness = 0, release = 0, volumeDb = 0;
    int attack = 0, decay = 0, sustain = 0;
    int profile = 0; // Auto, then InstrumentFamily + 1.
    InstrumentFamily familyFor(InstrumentFamily detected) const
    {
        return profile == 0 ? detected : static_cast<InstrumentFamily>(profile - 1);
    }
};

inline int pianoHoldSamples(double rate, PerformanceSettings settings)
{
    return static_cast<int>(rate * 0.003 * settings.strength + 0.5);
}

inline constexpr float leadAttackSeconds = 0.09f;
inline float leadAttackShape(float progress, int strength)
{
    const float remaining = 1.0f - progress;
    const float amount = strength / 100.0f;
    return remaining * (2.0f - remaining) * amount * (0.5f + 0.5f * amount);
}

namespace AssistExample
{
struct Note { int pitch, start, end; const char* label; };
inline constexpr std::array<Note, 5> strings {{{60,0,140,"Start"}, {62,240,410,"Detached"}, {60,540,810,"Detached"},
                                               {62,780,1040,"Legato"}, {74,1020,1200,"Leap"}}};
inline constexpr std::array<Note, 5> winds {{{60,0,230,"Start"}, {62,220,450,"Legato"}, {64,440,670,"Legato"},
                                             {72,660,810,"Leap"}, {67,1190,1330,"After rest"}}};
inline constexpr std::array<int, 6> guitar {40, 47, 52, 56, 59, 64};
}

struct PerformanceBeat
{
    double quarterNotes;
    double quarterNotesPerSample;
};

class PerformanceShaper
{
public:
    struct NoteOn
    {
        int64_t when;
        int channel, pitch, velocity;
    };

    void beginBlock(PerformanceSettings settings, double sampleRate, std::optional<PerformanceBeat> beat);
    void endBlock(int samples) { position += samples; }
    void setFamily(InstrumentFamily instrumentFamily);
    void reset();

    bool analysesChords() const { return amount > 0.0 && family != InstrumentFamily::other && family != InstrumentFamily::synthLead; }
    bool strumsChords() const { return amount > 0.0 && family == InstrumentFamily::guitar; }
    void beginChord(int channel, int low, int high, int sample);
    std::optional<NoteOn> noteOn(int sample, int channel, int pitch, int velocity);
    void noteOff(int sample, int channel, int pitch);
    void clearChannel(int channel);
    std::optional<NoteOn> takeBefore(int sample);
    int sampleOffset(const NoteOn& note) const;

private:
    struct Channel
    {
        int64_t lastOn = -1, lastOff = -1;
        int lastPitch = -1;

        int low = 128, high = -1;
        bool descending = true;
        std::array<bool, 128> held {};
        int heldCount = 0;
    };

    InstrumentFamily family = InstrumentFamily::other;
    std::array<Channel, 16> channels {};
    std::array<NoteOn, 256> delayed {};
    size_t delayedCount = 0;
    double rate = 44100.0, amount = 0.0;
    int64_t position = 0;
    std::optional<PerformanceBeat> beat;
};
