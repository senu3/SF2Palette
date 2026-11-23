// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <thread>

class SoundFontProcessor;

class LocalPipe
{
public:
    explicit LocalPipe(SoundFontProcessor& processor);
    ~LocalPipe();

    const juce::String instanceId { juce::Uuid().toString() };
    std::atomic<bool> available { false };
    std::atomic<uint32_t> lastRequest { 0 };

private:
    void run();
    juce::var dispatch(const juce::var& request);

    SoundFontProcessor& instrument;
    void* stopEvent = nullptr;
    std::thread worker;
};
