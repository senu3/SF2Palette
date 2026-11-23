// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "SoundFontEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <tuple>

class SoundFontProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    struct SoundFontStatus
    {
        juce::String fileName, presetName, detail, error;
        bool loading = false;

        bool operator==(const SoundFontStatus& other) const
        {
            return std::tie(fileName, presetName, detail, error, loading)
                == std::tie(other.fileName, other.presetName, other.detail, other.error, other.loading);
        }
    };

    SoundFontProcessor();
    ~SoundFontProcessor() override;

    void openSoundFont(const juce::File& file);
    SoundFontStatus getSoundFontStatus() const;

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    const juce::String getProgramName(int) override { return {}; }
    void setCurrentProgram(int) override {}
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    bool isBusesLayoutSupported(const BusesLayout& layout) const override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override { reset(); }
    void reset() override { resetRequested.store(true, std::memory_order_relaxed); }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int length) override;

private:
    void loadOnWorker();
    void scheduleLoad();
    void waitForLoad(std::unique_lock<std::mutex>& lock);
    void handleAsyncUpdate() override;

    // These pointers transfer exclusive ownership. Only the audio thread uses active.
    std::atomic<SoundFontEngine*> pending { nullptr }, retired { nullptr };
    SoundFontEngine* active = nullptr;
    std::atomic<bool> resetRequested { false };
    double playbackRate = 44100.0;

    mutable std::mutex controlMutex;
    std::condition_variable workChanged;
    SoundFontStatus status;
    juce::String savedPath, requestedPath;
    double requestedRate = 44100.0;
    size_t requestedVersion = 0, finishedVersion = 0;
    bool restoring = false, notifyOnLoad = false, stopping = false;
    std::thread worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFontProcessor)
};
