// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "LocalPipe.h"

namespace
{
void deleteRetiredEngines(SoundFontEngine* engine)
{
    while (engine != nullptr)
    {
        auto* next = engine->nextRetired;
        delete engine;
        engine = next;
    }
}

uint64_t selectionFor(uint32_t generation, uint32_t key)
{
    return (static_cast<uint64_t>(generation) << 32) | key;
}

uint64_t packPerformance(PerformanceSettings settings)
{
    return juce::jlimit(0, 100, settings.strength)
        | ((juce::jlimit(-100, 100, settings.brightness) + 100) << 8)
        | ((juce::jlimit(-100, 100, settings.release) + 100) << 16)
        | ((juce::jlimit(-24, 12, settings.volumeDb) + 24) << 24)
        | (uint64_t(juce::jlimit(-100, 100, settings.attack) + 100) << 32)
        | (uint64_t(juce::jlimit(-100, 100, settings.decay) + 100) << 40)
        | (uint64_t(juce::jlimit(-100, 100, settings.sustain) + 100) << 48) | (uint64_t(settings.profile) << 56);
}
}

struct SoundFontProcessor::HostParameter final : juce::AudioParameterInt
{
    using AudioParameterInt::AudioParameterInt;
    static constexpr int idle = -1000;
    std::atomic<int> base { 0 }, incoming { idle };

    int effective() const
    {
        const int host = incoming.load();
        return host != idle ? host : base.load();
    }
    float getValue() const override { return convertTo0to1(static_cast<float>(effective())); }
    void setValue(float normalised) override { incoming.store(juce::roundToInt(convertFrom0to1(normalised))); }
};

SoundFontProcessor::SoundFontProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      worker([this] { loadOnWorker(); })
{
    for (size_t i = 0; i < hostParameters.size(); ++i)
    {
        const auto& field = performanceParameters[i];
        auto* parameter = new HostParameter({ field.hostId, 1 }, field.name, field.minimum, field.maximum,
            0, juce::AudioParameterIntAttributes().withLabel(field.unit));
        addParameter(parameter);
        hostParameters[i] = parameter;
    }
    localPipe = std::make_unique<LocalPipe>(*this);
}

SoundFontProcessor::~SoundFontProcessor()
{
    localPipe.reset();
    {
        std::lock_guard lock(controlMutex);
        stopping = true;
    }
    workChanged.notify_all();
    worker.join();
    cancelPendingUpdate();
    delete pending.exchange(nullptr);
    deleteRetiredEngines(retired.exchange(nullptr));
    delete active;
}

bool SoundFontProcessor::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SoundFontProcessor::prepareToPlay(double sampleRate, int)
{
    playbackRate = sampleRate;
    reset();

    std::unique_lock lock(controlMutex);
    if (requestedRate != sampleRate)
    {
        requestedRate = sampleRate;
        if (requestedPath.isNotEmpty() || savedPath.isNotEmpty())
        {
            scheduleLoad();
            waitForLoad(lock);
        }
    }
}

void SoundFontProcessor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    audio.clear();
    bool playing = isNonRealtime();
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition()) playing |= pos->getIsPlaying();
    if (transportPlaying.exchange(playing) && !playing)
        for (auto* parameter : hostParameters) parameter->incoming.store(HostParameter::idle);

    if (auto* next = pending.exchange(nullptr, std::memory_order_acq_rel))
    {
        if (auto* previous = std::exchange(active, next))
        {
            // The worker can only empty the list; only this callback adds to it.
            auto* head = retired.load(std::memory_order_relaxed);
            do
            {
                previous->nextRetired = head;
            }
            while (!retired.compare_exchange_strong(head, previous,
                         std::memory_order_release, std::memory_order_relaxed));
        }
    }

    if (active != nullptr && audio.getNumChannels() >= 2 && active->sampleRate == playbackRate)
    {
        const auto wanted = wantedSelection.load(std::memory_order_acquire);
        if (active->presets && (wanted >> 32) == active->generation
            && appliedSelection.load(std::memory_order_relaxed) != wanted)
        {
            const auto key = static_cast<uint32_t>(wanted);
            if (active->selectedKey == key || active->selectPreset(key))
                appliedSelection.store(wanted, std::memory_order_release);
        }
        if (resetRequested.exchange(false, std::memory_order_relaxed))
            active->reset();
        if (audio.getNumSamples() > 0)
        {
            const auto settings = getPerformanceSettings();
            const auto audition = auditionRequest.exchange(0);
            const auto automatic = automaticRequest.exchange(0);
            const bool allowAutomatic = autoAudition.load() && !playing;
            if (automaticVoice && !allowAutomatic)
            {
                active->stopAudition();
                automaticVoice = false;
            }
            if (appliedSelection.load() == wanted && wanted)
            {
                if (audition == wanted)
                {
                    active->audition(false, settings);
                    automaticVoice = false;
                }
                else if (allowAutomatic && (automatic & ~assistFlag) == wanted)
                {
                    active->audition((automatic & assistFlag) != 0, settings);
                    automaticVoice = true;
                }
            }
            active->render(audio, midi, settings, std::nullopt);
        }
    }
    midi.clear();
}

void SoundFontProcessor::updateTrackProperties(const TrackProperties& properties)
{
    std::lock_guard lock(controlMutex);
    status.trackName = properties.name.value_or(juce::String());
}

size_t SoundFontProcessor::openSoundFont(const juce::File& file, bool locate)
{
    std::lock_guard lock(controlMutex);
    if (locate && !status.needsLocate) return 0;
    relinking = locate;
    requestedPath = file.getFullPathName();
    requestedPreset = locate ? savedPreset : std::nullopt;
    restoring = false;
    notifyOnLoad = true;
    scheduleLoad();
    return status.loadId;
}

SoundFontProcessor::SoundFontStatus SoundFontProcessor::getSoundFontStatus(PerformanceSettings* saved, PerformanceSettings* effective) const
{
    std::lock_guard lock(controlMutex);
    if (saved) *saved = savedSettings();
    if (effective) *effective = getPerformanceSettings();
    return status;
}

bool SoundFontProcessor::requestPreset(uint32_t generation, uint32_t key)
{
    {
        std::lock_guard lock(controlMutex);
        if (status.loading || status.generation() != generation || status.presets == nullptr
            || findPreset(*status.presets, key) == nullptr)
            return false;

        if (status.presetKey() == key)
            return true;

        savedPreset = requestedPreset = key;
        status.selection = selectionFor(generation, key);
        recallPresetSettings(savedPath);
        wantedSelection.store(status.selection, std::memory_order_release);
    }

    triggerAsyncUpdate();
    return true;
}

bool SoundFontProcessor::hasAppliedSelection(uint64_t selection) const
{
    return selection != 0 && appliedSelection.load(std::memory_order_acquire) == selection;
}

juce::String SoundFontProcessor::getInstanceId() const
{
    return localPipe->instanceId;
}

juce::String SoundFontProcessor::getConnectionStatus() const
{
    if (!localPipe->available.load())
        return "Unavailable";
    const auto lastRequest = localPipe->lastRequest.load();
    return lastRequest != 0 && juce::Time::getMillisecondCounter() - lastRequest < 5000
        ? "Active" : "Available";
}

void SoundFontProcessor::parameterGesture(int PerformanceSettings::*member, bool starting)
{
    for (size_t i = 0; i < hostParameters.size(); ++i)
        if (performanceParameters[i].member == member)
        {
            if (starting) hostParameters[i]->beginChangeGesture();
            else hostParameters[i]->endChangeGesture();
            return;
        }
    jassertfalse;
}

PerformanceSettings SoundFontProcessor::getPerformanceSettings() const
{
    auto settings = savedSettings();
    for (size_t i = 0; i < hostParameters.size(); ++i)
        settings.*performanceParameters[i].member = hostParameters[i]->effective();
    return settings;
}

void SoundFontProcessor::publishSettings(PerformanceSettings settings)
{
    performanceOptions.store(packPerformance(settings));
    for (size_t i = 0; i < hostParameters.size(); ++i)
    {
        auto* parameter = hostParameters[i];
        parameter->base.store(settings.*performanceParameters[i].member);
        if (!transportPlaying.load()) parameter->incoming.store(HostParameter::idle);
    }
}

PerformanceSettings SoundFontProcessor::savedSettings() const
{
    const auto options = performanceOptions.load(std::memory_order_relaxed);
    const auto byte = [options](int shift) { return static_cast<int>((options >> shift) & 255); };
    return { byte(0), byte(8)-100, byte(16)-100, byte(24)-24, byte(32)-100, byte(40)-100, byte(48)-100, byte(56) };
}

void SoundFontProcessor::recallPresetSettings(const juce::String& path)
{
    const auto entry = presetSettings.find({ path, status.presetKey() });
    auto settings = status.presets && entry != presetSettings.end() ? entry->second : PerformanceSettings {};
    settings.strength = savedSettings().strength;
    publishSettings(settings);
}

void SoundFontProcessor::setPerformanceSettings(PerformanceSettings settings, uint64_t selection, bool strengthOnly)
{
    std::lock_guard lock(controlMutex);
    const auto effective = getPerformanceSettings();
    const auto original = savedSettings();
    auto edited = original;
    if (!strengthOnly && (!status.presets || status.loading || status.selection != selection)) return;
    for (size_t i = 0; i < hostParameters.size(); ++i)
    {
        if ((performanceParameters[i].member == &PerformanceSettings::strength) != strengthOnly || settings.*performanceParameters[i].member == effective.*performanceParameters[i].member) continue;
        auto* parameter = hostParameters[i];
        edited.*performanceParameters[i].member = settings.*performanceParameters[i].member;
        parameter->base.store(settings.*performanceParameters[i].member);
        parameter->incoming.store(HostParameter::idle);
        parameter->sendValueChangedMessageToListeners(parameter->getValue());
    }
    if (!strengthOnly)
    {
        edited.profile = settings.profile;
        rememberPresetSettings(edited);
    }
    const auto options = packPerformance(edited);
    if (performanceOptions.exchange(options, std::memory_order_relaxed) != options)
        triggerAsyncUpdate();
}

void SoundFontProcessor::rememberPresetSettings(const PerformanceSettings& settings)
{
    const auto key = std::make_pair(savedPath, status.presetKey());
    if (settings.brightness || settings.release || settings.volumeDb || settings.attack || settings.decay || settings.sustain || settings.profile)
        presetSettings[key] = settings;
    else
        presetSettings.erase(key);
}

bool SoundFontProcessor::requestAudition(uint64_t selection)
{
    std::lock_guard lock(controlMutex);
    if (status.loading || !status.presets || selection != status.selection) return false;
    audition(selection);
    return true;
}

bool SoundFontProcessor::patchPerformance(uint64_t selection, const PerformancePatch& patch, bool fromEditor)
{
    std::lock_guard lock(controlMutex);
    if (status.loading || !status.presets || selection != status.selection) return false;
    auto edited = savedSettings();
    for (size_t i = 0; i < hostParameters.size(); ++i)
    {
        if (!patch.values[i]) continue;
        const auto member = performanceParameters[i].member;
        const int value = *patch.values[i];
        auto* parameter = hostParameters[i];
        const bool notifyHost = fromEditor && (edited.*member != value || parameter->effective() != value);
        if (notifyHost) parameter->beginChangeGesture();
        edited.*member = value;
        parameter->base.store(value);
        if (fromEditor || !transportPlaying.load()) parameter->incoming.store(HostParameter::idle);
        if (notifyHost)
        {
            parameter->sendValueChangedMessageToListeners(parameter->convertTo0to1(static_cast<float>(value)));
            parameter->endChangeGesture();
        }
    }
    if (patch.profile) edited.profile = *patch.profile;
    rememberPresetSettings(edited);
    const auto options = packPerformance(edited);
    if (performanceOptions.exchange(options) != options)
        triggerAsyncUpdate();
    return true;
}

void SoundFontProcessor::scheduleLoad()
{
    status.loadId = ++requestedVersion;
    status.loading = true;
    status.error.clear();
    workChanged.notify_all();
}

void SoundFontProcessor::waitForLoad(std::unique_lock<std::mutex>& lock)
{
    workChanged.wait(lock, [this] { return stopping || requestedVersion == finishedVersion; });
}

void SoundFontProcessor::loadOnWorker()
{
    std::unique_lock lock(controlMutex);
    auto publishedRate = requestedRate;

    while (!stopping)
    {
        // Poll the retirement slot so the audio callback never has to wake a thread.
        lock.unlock();
        deleteRetiredEngines(retired.exchange(nullptr, std::memory_order_acq_rel));
        lock.lock();
        workChanged.wait_for(lock, std::chrono::milliseconds(20),
            [this] { return stopping || requestedVersion != finishedVersion; });

        if (stopping || requestedVersion == finishedVersion)
            continue;

        const auto version = requestedVersion;
        const auto path = requestedPath;
        const auto previousPath = savedPath;
        const auto preferredPreset = requestedPreset;
        const auto previousPreset = savedPreset;
        const auto rate = requestedRate;
        const auto fromProject = restoring;
        lock.unlock();

        auto engine = std::make_unique<SoundFontEngine>(rate);
        juce::String error;
        const juce::File file(path);
        const bool loaded = path.isNotEmpty() && engine->load(file, preferredPreset, error);
        auto activeFile = loaded ? file : juce::File();

        if (!loaded)
        {
            engine.reset();
            if (fromProject || path.isEmpty() || rate != publishedRate)
                engine = std::make_unique<SoundFontEngine>(rate);

            if (engine && !fromProject && previousPath.isNotEmpty() && previousPath != path)
            {
                juce::String fallbackError;
                const juce::File previousFile(previousPath);
                if (engine->load(previousFile, previousPreset, fallbackError))
                    activeFile = previousFile;
                else
                    engine = std::make_unique<SoundFontEngine>(rate);
            }
        }

        lock.lock();
        if (stopping || version != requestedVersion)
        {
            lock.unlock();
            engine.reset();
            lock.lock();
            continue;
        }

        SoundFontEngine* superseded = nullptr;
        if (engine)
        {
            status.fileName = activeFile.getFileName();
            status.filePath = activeFile.getFullPathName();
            status.presets = engine->presets;
            engine->generation = ++nextGeneration;
            status.selection = engine->presets ? selectionFor(engine->generation, engine->selectedKey) : 0;
            if (engine->presets)
                savedPreset = engine->selectedKey;
            else if (fromProject)
                savedPreset = preferredPreset;
            else if (path.isEmpty())
                savedPreset.reset();

            if (loaded && relinking && previousPath != path)
            {
                for (auto it = presetSettings.begin(); it != presetSettings.end();)
                {
                    if (it->first.first != previousPath) { ++it; continue; }
                    presetSettings[{ path, it->first.second }] = it->second;
                    it = presetSettings.erase(it);
                }
            }
            recallPresetSettings(activeFile.getFullPathName());
            wantedSelection.store(status.selection, std::memory_order_release);
            superseded = pending.exchange(engine.release(), std::memory_order_acq_rel);
            publishedRate = rate;
        }

        if (loaded || fromProject || path.isEmpty())
            savedPath = path;
        const bool changedInEditor = loaded && notifyOnLoad;
        requestedPath = savedPath;
        requestedPreset = savedPreset;
        restoring = false;
        notifyOnLoad = false;
        status.error = error.isEmpty() ? juce::String() : file.getFileName() + ": " + error;
        if (loaded || fromProject)
            status.needsLocate = !loaded && path.isNotEmpty();
        if (status.needsLocate) status.fileName = juce::File(savedPath).getFileName();
        relinking = false;
        status.loading = false;
        finishedVersion = version;
        workChanged.notify_all();

        lock.unlock();
        if (changedInEditor)
            triggerAsyncUpdate();
        delete superseded;
        lock.lock();
    }
}

void SoundFontProcessor::handleAsyncUpdate()
{
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

void SoundFontProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    juce::XmlElement state("SoundFontMCP");
    state.setAttribute("version", 5);
    // Read by REAPER from a live FX chunk. Never restore a previous instance ID.
    state.setAttribute("sf2paletteInstanceId", getInstanceId());
    {
        std::lock_guard lock(controlMutex);
        state.setAttribute("performanceStrength", savedSettings().strength);
        for (const auto& [key, settings] : presetSettings)
        {
            auto* entry = state.createNewChildElement("PresetTone");
            entry->setAttribute("file", key.first);
            entry->setAttribute("bank", static_cast<int>(key.second >> 16));
            entry->setAttribute("program", static_cast<int>(key.second & 0xffff));
            entry->setAttribute("brightness", settings.brightness);
            entry->setAttribute("release", settings.release);
            entry->setAttribute("attack", settings.attack);
            entry->setAttribute("decay", settings.decay);
            entry->setAttribute("profile", settings.profile);
            entry->setAttribute("sustain", settings.sustain);
            entry->setAttribute("volumeDb", settings.volumeDb);
        }
        state.setAttribute("soundFontPath", savedPath);
        if (savedPreset)
        {
            state.setAttribute("bank", static_cast<int>(*savedPreset >> 16));
            state.setAttribute("program", static_cast<int>(*savedPreset & 0xffff));
        }
    }
    copyXmlToBinary(state, destination);
}

void SoundFontProcessor::setStateInformation(const void* data, int length)
{
    const auto state = getXmlFromBinary(data, length);
    if (state == nullptr || !state->hasTagName("SoundFontMCP"))
        return;

    const auto version = state->getIntAttribute("version");
    if (version != 5)
        return;

    const auto path = state->getStringAttribute("soundFontPath");
    if (path.isNotEmpty() && !juce::File::isAbsolutePath(path))
        return;

    std::optional<uint32_t> preset;
    const auto bank = state->getIntAttribute("bank", -1);
    const auto program = state->getIntAttribute("program", -1);
    if (juce::isPositiveAndBelow(bank, 65536) && juce::isPositiveAndBelow(program, 128))
        preset = SoundFontPreset { bank, program, {} }.key();

    decltype(presetSettings) restored;
    for (const auto* entry : state->getChildWithTagNameIterator("PresetTone"))
    {
        const auto file = entry->getStringAttribute("file");
        const int entryBank = entry->getIntAttribute("bank", -1);
        const int entryProgram = entry->getIntAttribute("program", -1);
        if (!juce::File::isAbsolutePath(file) || !juce::isPositiveAndBelow(entryBank, 65536)
            || !juce::isPositiveAndBelow(entryProgram, 128))
            continue;
        restored[{ file, SoundFontPreset { entryBank, entryProgram, {} }.key() }] = {
            0, juce::jlimit(-100, 100, entry->getIntAttribute("brightness")),
            juce::jlimit(-100, 100, entry->getIntAttribute("release")),
            juce::jlimit(-24, 12, entry->getIntAttribute("volumeDb")),
            juce::jlimit(-100, 100, entry->getIntAttribute("attack")),
            juce::jlimit(-100, 100, entry->getIntAttribute("decay")),
            juce::jlimit(-100, 100, entry->getIntAttribute("sustain")), juce::jlimit(0, 6, entry->getIntAttribute("profile")) };
    }

    std::unique_lock lock(controlMutex);
    presetSettings.swap(restored);
    publishSettings({ juce::jlimit(0, 100, state->getIntAttribute("performanceStrength")) });
    requestedPath = path;
    requestedPreset = preset;
    relinking = false;
    restoring = true;
    notifyOnLoad = false;
    scheduleLoad();
    waitForLoad(lock);
}

juce::AudioProcessorEditor* SoundFontProcessor::createEditor()
{
    return new SoundFontEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SoundFontProcessor();
}
