// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

class SoundFontEngine
{
public:
    explicit SoundFontEngine(double sampleRateToUse);
    ~SoundFontEngine();

    bool load(const juce::File& file, juce::String& error);
    void render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi);
    void reset();

    const double sampleRate;
    juce::String presetName;
    int bank = 0;
    int program = 0;
    SoundFontEngine* nextRetired = nullptr;

private:
    void handleMidi(const juce::MidiMessageMetadata& event);

    struct Synth;
    std::unique_ptr<Synth> synth;
};
