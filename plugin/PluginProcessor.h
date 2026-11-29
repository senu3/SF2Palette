// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "SoundFontEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <condition_variable>
#include <mutex>
#include <map>
#include <thread>
#include <tuple>

struct PerformanceParameter
{
    int PerformanceSettings::*member;
    const char* hostId;
    const char* name;
    const char* pipeName;
    int minimum, maximum;
    const char* unit;
};

// Declaration order is the host automation parameter order.
inline constexpr PerformanceParameter performanceParameters[] = {
    { &PerformanceSettings::strength, "autoFeel", "Auto feel", "auto_feel", 0, 100, "%" },
    { &PerformanceSettings::brightness, "brightness", "Brightness", "brightness", -100, 100, "%" },
    { &PerformanceSettings::release, "release", "Release", "release", -100, 100, "%" },
    { &PerformanceSettings::volumeDb, "volume", "Volume", "volume_db", -24, 12, "dB" },
    { &PerformanceSettings::attack, "attack", "Attack", "attack", -100, 100, "%" },
    { &PerformanceSettings::decay, "decay", "Decay", "decay", -100, 100, "%" },
    { &PerformanceSettings::sustain, "sustain", "Sustain", "sustain", -100, 100, "%" }
};

struct PerformancePatch
{
    std::array<std::optional<int>, std::size(performanceParameters)> values {};
    std::optional<int> profile;
};

class LocalPipe;

class SoundFontProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    struct SoundFontStatus
    {
        juce::String fileName, filePath, trackName, error;
        size_t loadId = 0;
        std::shared_ptr<const std::vector<SoundFontPreset>> presets;
        uint64_t selection = 0;
        bool loading = false, needsLocate = false;

        uint32_t generation() const { return static_cast<uint32_t>(selection >> 32); }
        uint32_t presetKey() const { return static_cast<uint32_t>(selection); }

        bool operator==(const SoundFontStatus& other) const
        {
            return std::tie(fileName, error, presets, selection, loading, needsLocate)
                == std::tie(other.fileName, other.error, other.presets, other.selection, other.loading, other.needsLocate);
        }
    };

    SoundFontProcessor();
    ~SoundFontProcessor() override;

    void updateTrackProperties(const TrackProperties&) override;
    size_t openSoundFont(const juce::File& file, bool locate = false);
    std::atomic<bool> autoAudition { true };
    void audition(uint64_t selection) { auditionRequest.store(selection); }
    SoundFontStatus getSoundFontStatus(PerformanceSettings* saved = nullptr, PerformanceSettings* effective = nullptr) const;
    bool patchPerformance(uint64_t selection, const PerformancePatch& patch, bool fromEditor = false);
    void autoPreview(uint64_t selection, bool assist = false)
    {
        if (selection && autoAudition.load() && !transportPlaying.load())
            automaticRequest.store(selection | (assist ? assistFlag : 0));
    }
    bool requestAudition(uint64_t selection);
    bool requestPreset(uint32_t generation, uint32_t key);
    bool hasAppliedSelection(uint64_t selection) const;
    juce::String getInstanceId() const;
    juce::String getConnectionStatus() const;
    PerformanceSettings getPerformanceSettings() const;
    void parameterGesture(int PerformanceSettings::*member, bool starting);
    void setPerformanceSettings(PerformanceSettings settings, uint64_t selection, bool strengthOnly);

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
    struct HostParameter;
    std::array<HostParameter*, std::size(performanceParameters)> hostParameters {};
    std::atomic<bool> transportPlaying { false };
    PerformanceSettings savedSettings() const;
    void rememberPresetSettings(const PerformanceSettings& settings);
    void publishSettings(PerformanceSettings settings);
    void loadOnWorker();
    void scheduleLoad();
    void recallPresetSettings(const juce::String& path);
    void waitForLoad(std::unique_lock<std::mutex>& lock);
    void handleAsyncUpdate() override;

    // These pointers transfer exclusive ownership. Only the audio thread uses active.
    std::atomic<SoundFontEngine*> pending { nullptr }, retired { nullptr };
    std::atomic<uint64_t> wantedSelection { 0 }, appliedSelection { 0 };
    std::atomic<uint64_t> performanceOptions { (100 << 8) | (100 << 16) | (24 << 24) | (100ull << 32) | (100ull << 40) | (100ull << 48) };
    SoundFontEngine* active = nullptr;
    // Program occupies only bits 0..6 of the packed bank/program key.
    static constexpr uint64_t assistFlag = 1ull << 8;
    std::atomic<uint64_t> automaticRequest { 0 };
    bool automaticVoice = false;
    std::atomic<uint64_t> auditionRequest { 0 };
    bool relinking = false;
    std::atomic<bool> resetRequested { false };
    double playbackRate = 44100.0;

    mutable std::mutex controlMutex;
    std::condition_variable workChanged;
    SoundFontStatus status;
    std::map<std::pair<juce::String, uint32_t>, PerformanceSettings> presetSettings;
    juce::String savedPath, requestedPath;
    std::optional<uint32_t> savedPreset, requestedPreset;
    uint32_t nextGeneration = 0;
    double requestedRate = 44100.0;
    size_t requestedVersion = 0, finishedVersion = 0;
    bool restoring = false, notifyOnLoad = false, stopping = false;
    std::thread worker;
    std::unique_ptr<LocalPipe> localPipe;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFontProcessor)
};
