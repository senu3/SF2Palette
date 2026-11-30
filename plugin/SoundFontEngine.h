// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PerformanceShaper.h"
#include <juce_audio_basics/juce_audio_basics.h>

inline constexpr int auditionKey = 60, auditionVelocity = 80;

struct VolumeEnvelope
{
    // SoundFont generator units: timecents for durations, centibels for sustain.
    float delay, attack, hold, decay, sustain, release;
};

struct SoundFontPreset
{
    int bank, program;
    juce::String name;
    InstrumentFamily family = InstrumentFamily::other;
    bool drumKit = false;
    std::optional<VolumeEnvelope> envelope;

    uint32_t key() const { return (static_cast<uint32_t>(bank) << 16) | static_cast<uint32_t>(program); }
    juce::String address() const { return "Bank " + juce::String(bank) + " / Program " + juce::String(program); }
};

const SoundFontPreset* findPreset(const std::vector<SoundFontPreset>& presets, uint32_t key);

class SoundFontEngine
{
public:
    explicit SoundFontEngine(double sampleRateToUse);
    ~SoundFontEngine();

    bool load(const juce::File& file, std::optional<uint32_t> preferredPreset, juce::String& error);
    bool selectPreset(uint32_t key);
    void render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi,
                PerformanceSettings settings, std::optional<PerformanceBeat> beat);
    void reset();
    void audition(bool assist, PerformanceSettings settings);
    void stopAudition();

    const double sampleRate;
    std::shared_ptr<const std::vector<SoundFontPreset>> presets;
    uint32_t selectedKey = 0;
    uint32_t generation = 0;
    SoundFontEngine* nextRetired = nullptr;

private:
    struct Pedal
    {
        bool manual = false, down = false;
        int64_t release = -1;
    };
    std::array<Pedal, 16> pedals {};
    int64_t pedalClock = 0;
    InstrumentFamily activeFamily = InstrumentFamily::other;
    int lastAttack = 0, lastDecay = 0, lastSustain = 0;
    int lastBrightness = 0, lastRelease = 0;
    float outputGain = 1.0f;
    struct PreviewEvent { int sample, pitch, velocity; };
    std::array<PreviewEvent, 12> previewEvents {};
    int previewCount = 0, previewIndex = 0, previewPosition = 0;
    InstrumentFamily detectedFamily = InstrumentFamily::other;
    int holdSamples = 0;
    void releasePedal(int channel);
    void handleMidi(const juce::MidiMessageMetadata& event, int sample);
    void analyseChords(juce::MidiBufferIterator cursor, juce::MidiBufferIterator end, int sample);

    struct Synth;
    std::unique_ptr<Synth> synth;
    PerformanceShaper performance;
};
