// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

class SoundFontEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SoundFontEditor(SoundFontProcessor& processor);
    void paint(juce::Graphics& graphics) override;
    void resized() override;

private:
    void timerCallback() override;
    void browse();
    void refresh();

    SoundFontProcessor& instrument;
    SoundFontProcessor::SoundFontStatus status;
    juce::TextButton browseButton { "Browse..." };
    juce::Label filename, preset, address, message, loadState;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFontEditor)
};
