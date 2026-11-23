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

int packPerformance(PerformanceSettings settings)
{
    return (settings.enabled ? 0x100 : 0) | juce::jlimit(0, 100, settings.strength);
}
}

SoundFontProcessor::SoundFontProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      worker([this] { loadOnWorker(); }),
      localPipe(std::make_unique<LocalPipe>(*this))
{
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
            std::optional<PerformanceBeat> beat;
            if (settings.enabled && settings.strength > 0)
            {
                if (auto* transport = getPlayHead())
                    if (const auto position = transport->getPosition())
                    {
                        const auto ppq = position->getPpqPosition();
                        const auto bpm = position->getBpm();
                        if (ppq && bpm && std::isfinite(*ppq) && std::isfinite(*bpm) && *bpm > 0.0)
                            beat = PerformanceBeat { *ppq, *bpm / (60.0 * playbackRate) };
                    }
            }
            active->render(audio, midi, settings, beat);
        }
    }
    midi.clear();
}

void SoundFontProcessor::openSoundFont(const juce::File& file)
{
    std::lock_guard lock(controlMutex);
    requestedPath = file.getFullPathName();
    requestedPreset.reset();
    restoring = false;
    notifyOnLoad = true;
    scheduleLoad();
}

SoundFontProcessor::SoundFontStatus SoundFontProcessor::getSoundFontStatus() const
{
    std::lock_guard lock(controlMutex);
    return status;
}

bool SoundFontProcessor::requestPreset(uint32_t generation, uint32_t key)
{
    {
        std::lock_guard lock(controlMutex);
        if (status.loading || status.generation() != generation || status.presets == nullptr
            || std::none_of(status.presets->begin(), status.presets->end(),
                            [key](const auto& preset) { return preset.key() == key; }))
            return false;

        if (status.presetKey() == key)
            return true;

        savedPreset = requestedPreset = key;
        status.selection = selectionFor(generation, key);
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

PerformanceSettings SoundFontProcessor::getPerformanceSettings() const
{
    const auto options = performanceOptions.load(std::memory_order_relaxed);
    return { (options & 0x100) != 0, options & 0xff };
}

void SoundFontProcessor::setPerformanceSettings(PerformanceSettings settings)
{
    const auto options = packPerformance(settings);
    if (performanceOptions.exchange(options, std::memory_order_relaxed) != options)
        triggerAsyncUpdate();
}

void SoundFontProcessor::scheduleLoad()
{
    ++requestedVersion;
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
            status.presets = engine->presets;
            engine->generation = ++nextGeneration;
            status.selection = engine->presets ? selectionFor(engine->generation, engine->selectedKey) : 0;
            if (engine->presets)
                savedPreset = engine->selectedKey;
            else if (fromProject)
                savedPreset = preferredPreset;
            else if (path.isEmpty())
                savedPreset.reset();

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
    state.setAttribute("version", 3);
    const auto performance = getPerformanceSettings();
    state.setAttribute("performanceEnabled", performance.enabled);
    state.setAttribute("performanceStrength", performance.strength);
    {
        std::lock_guard lock(controlMutex);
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
    if (version < 1 || version > 3)
        return;

    const auto path = state->getStringAttribute("soundFontPath");
    if (path.isNotEmpty() && !juce::File::isAbsolutePath(path))
        return;

    std::optional<uint32_t> preset;
    const auto bank = state->getIntAttribute("bank", -1);
    const auto program = state->getIntAttribute("program", -1);
    if (version >= 2 && juce::isPositiveAndBelow(bank, 65536) && juce::isPositiveAndBelow(program, 128))
        preset = SoundFontPreset { bank, program, {} }.key();

    const auto performance = version >= 3
        ? PerformanceSettings { state->getBoolAttribute("performanceEnabled", false),
                                state->getIntAttribute("performanceStrength", 50) }
        : PerformanceSettings {};
    performanceOptions.store(packPerformance(performance), std::memory_order_relaxed);

    // Host state restore may immediately precede offline rendering.
    std::unique_lock lock(controlMutex);
    requestedPath = path;
    requestedPreset = preset;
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
