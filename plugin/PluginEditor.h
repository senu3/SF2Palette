// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

class SoundFontEditor final : public juce::AudioProcessorEditor, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit SoundFontEditor(SoundFontProcessor& processor);
    void paint(juce::Graphics& graphics) override;
    void resized() override;

private:
    void timerCallback() override;
    int getNumRows() override;
    juce::String getNameForRow(int row) override;
    void paintListBoxItem(int row, juce::Graphics& graphics, int width, int height, bool selected) override;
    void selectedRowsChanged(int row) override;
    void browse();
    void paintPreview(juce::Graphics&, juce::Rectangle<int>);
    juce::ComboBox previewSource;
    PerformanceSettings previewSettings;
    void refresh();
    void rebuildGroups();
    void rebuildPrograms();
    void filterPresets();
    void syncSelectedRow();
    void syncPerformanceControls();
    const SoundFontPreset* presetAt(int row) const;

    SoundFontProcessor& instrument;
    SoundFontProcessor::SoundFontStatus status;
    juce::TextButton browseButton { "Browse..." };
    juce::TextButton copyIdButton { "Copy ID" };
    juce::ToggleButton performanceToggle { "Performance shaping" };
    juce::Slider strength;
    juce::Label filename, preset, address, message, loadState, connection, strengthLabel;
    juce::ComboBox groupFilter, programFilter;
    juce::TextEditor search;
    std::vector<size_t> filteredRows;
    bool syncingSelection = false;
    juce::ListBox presetList { "Presets", this };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFontEditor)
};
