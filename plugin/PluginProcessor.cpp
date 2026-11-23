// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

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
}

SoundFontProcessor::SoundFontProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      worker([this] { loadOnWorker(); })
{
}

SoundFontProcessor::~SoundFontProcessor()
{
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
        if (resetRequested.exchange(false, std::memory_order_relaxed))
            active->reset();
        if (audio.getNumSamples() > 0)
            active->render(audio, midi);
    }
    midi.clear();
}

void SoundFontProcessor::openSoundFont(const juce::File& file)
{
    std::lock_guard lock(controlMutex);
    requestedPath = file.getFullPathName();
    restoring = false;
    notifyOnLoad = true;
    scheduleLoad();
}

SoundFontProcessor::SoundFontStatus SoundFontProcessor::getSoundFontStatus() const
{
    std::lock_guard lock(controlMutex);
    return status;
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
        const auto rate = requestedRate;
        const auto fromProject = restoring;
        lock.unlock();

        auto engine = std::make_unique<SoundFontEngine>(rate);
        juce::String error;
        const juce::File file(path);
        const bool loaded = path.isNotEmpty() && engine->load(file, error);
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
                if (engine->load(previousFile, fallbackError))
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
            status.presetName = engine->presetName;
            status.detail = activeFile == juce::File() ? juce::String()
                : "Bank " + juce::String(engine->bank) + "  /  Program " + juce::String(engine->program);
            superseded = pending.exchange(engine.release(), std::memory_order_acq_rel);
            publishedRate = rate;
        }

        if (loaded || fromProject || path.isEmpty())
            savedPath = path;
        const bool changedInEditor = loaded && notifyOnLoad;
        requestedPath = savedPath;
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
    state.setAttribute("version", 1);
    {
        std::lock_guard lock(controlMutex);
        state.setAttribute("soundFontPath", savedPath);
    }
    copyXmlToBinary(state, destination);
}

void SoundFontProcessor::setStateInformation(const void* data, int length)
{
    const auto state = getXmlFromBinary(data, length);
    if (state == nullptr || !state->hasTagName("SoundFontMCP") || state->getIntAttribute("version") != 1)
        return;

    const auto path = state->getStringAttribute("soundFontPath");
    if (path.isNotEmpty() && !juce::File::isAbsolutePath(path))
        return;

    // Host state restore may immediately precede offline rendering.
    std::unique_lock lock(controlMutex);
    requestedPath = path;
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
