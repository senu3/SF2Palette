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
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    uint64_t pendingAudition = 0;
    double auditionDue = 0;
    void selectedRowsChanged(int row) override;
    void browse();
    juce::Rectangle<int> previewBounds() const;
    void paintPreview(juce::Graphics&, juce::Rectangle<int>);
    juce::ComboBox feelProfile;
    struct AuditionButton final : juce::TextButton
    {
        AuditionButton() : TextButton("Auto Audition") {}
        void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    } auditionButton;
    juce::TextButton previewTab { "Assist preview" }, envelopeTab { "ADSR" };
    juce::TextButton resetEnvelopeButton { "Reset" };
    juce::Rectangle<float> envelopePlot() const;
    std::array<juce::Point<float>, 4> envelopePoints(float* delayEnd = nullptr, float* holdEnd = nullptr) const;
    void paintEnvelope(juce::Graphics&);
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void envelopeGesture(bool starting);
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    uint64_t knobSelection = 0;
    bool knobChanged = false, envelopeChanged = false;
    int draggedPoint = -1;
    uint64_t draggedSelection = 0;
    PerformanceSettings previewSettings, dragStartSettings;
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
    std::array<juce::Slider, 4> knobs;
    std::array<juce::Label, 4> knobLabels;
    juce::Label filename, preset, address, message, connection;
    juce::ComboBox groupFilter, programFilter;
    juce::TextEditor search;
    std::vector<size_t> filteredRows;
    bool syncingSelection = false;
    juce::ListBox presetList { "Presets", this };
    std::unique_ptr<juce::FileChooser> chooser;

    juce::TooltipWindow tooltips { this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundFontEditor)
};
