// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

struct SoundFontPreset
{
    int bank, program;
    juce::String name;

    uint32_t key() const { return (static_cast<uint32_t>(bank) << 16) | static_cast<uint32_t>(program); }
    juce::String address() const { return "Bank " + juce::String(bank) + " / Program " + juce::String(program); }
};

class SoundFontEngine
{
public:
    explicit SoundFontEngine(double sampleRateToUse);
    ~SoundFontEngine();

    bool load(const juce::File& file, std::optional<uint32_t> preferredPreset, juce::String& error);
    bool selectPreset(uint32_t key);
    void render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi);
    void reset();

    const double sampleRate;
    std::shared_ptr<const std::vector<SoundFontPreset>> presets;
    uint32_t selectedKey = 0;
    uint32_t generation = 0;
    SoundFontEngine* nextRetired = nullptr;

private:
    void handleMidi(const juce::MidiMessageMetadata& event);

    struct Synth;
    std::unique_ptr<Synth> synth;
};
