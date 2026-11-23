// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff171b22 };
const juce::Colour panel { 0xff222832 };
const juce::Colour foreground { 0xffeff3f8 };
const juce::Colour muted { 0xffaeb9c9 };
const juce::Colour accent { 0xff96e6ce };
const juce::Colour errorColour { 0xffffb7ad };

juce::Font type(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}
}

SoundFontEditor::SoundFontEditor(SoundFontProcessor& processor)
    : AudioProcessorEditor(processor), instrument(processor)
{
    setOpaque(true);
    for (auto* label : { &filename, &preset, &address, &message, &loadState, &connection, &strengthLabel })
    {
        label->setColour(juce::Label::textColourId, foreground);
        label->setFont(type(14.0f));
        label->setMinimumHorizontalScale(1.0f);
        label->setBorderSize(juce::BorderSize<int>());
        addAndMakeVisible(*label);
    }
    filename.setFont(type(17.0f, juce::Font::bold));
    preset.setFont(type(17.0f, juce::Font::bold));
    address.setColour(juce::Label::textColourId, muted);
    message.setColour(juce::Label::textColourId, errorColour);
    loadState.setJustificationType(juce::Justification::centredRight);
    browseButton.setColour(juce::TextButton::buttonColourId, accent);
    browseButton.setColour(juce::TextButton::textColourOffId, background);
    browseButton.onClick = [this] { browse(); };
    addAndMakeVisible(browseButton);
    copyIdButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard(instrument.getInstanceId());
    };
    addAndMakeVisible(copyIdButton);
    connection.setColour(juce::Label::textColourId, muted);

    performanceToggle.setColour(juce::ToggleButton::textColourId, foreground);
    strengthLabel.setText("Strength", juce::dontSendNotification);
    strengthLabel.setColour(juce::Label::textColourId, muted);
    strength.setTitle("Performance strength");
    strength.setSliderStyle(juce::Slider::LinearHorizontal);
    strength.setRange(0.0, 100.0, 1.0);
    strength.setTextBoxStyle(juce::Slider::TextBoxRight, false, 54, 24);
    strength.setTextValueSuffix("%");
    const auto updatePerformance = [this]
    {
        instrument.setPerformanceSettings({ performanceToggle.getToggleState(),
                                            static_cast<int>(strength.getValue()) });
        syncPerformanceControls();
    };
    performanceToggle.onClick = updatePerformance;
    strength.onValueChange = updatePerformance;
    addAndMakeVisible(performanceToggle);
    addAndMakeVisible(strength);
    syncPerformanceControls();

    search.setTitle("Search presets");
    search.setTextToShowWhenEmpty("Search presets...", muted);
    search.setColour(juce::TextEditor::backgroundColourId, panel);
    search.setColour(juce::TextEditor::textColourId, foreground);
    search.onTextChange = [this] { filterPresets(); };
    addAndMakeVisible(search);
    presetList.setRowHeight(34);
    presetList.setColour(juce::ListBox::backgroundColourId, panel);
    addAndMakeVisible(presetList);

    setResizable(true, true);
    setResizeLimits(480, 490, 1100, 880);
    setSize(570, 568);
    refresh();
    startTimerHz(12);
}

void SoundFontEditor::paint(juce::Graphics& graphics)
{
    graphics.fillAll(background);
    const auto width = getWidth() - 48;

    graphics.setColour(panel);
    graphics.fillRoundedRectangle(24.0f, 118.0f, static_cast<float>(width), 57.0f, 8.0f);
    graphics.fillRoundedRectangle(24.0f, 210.0f, static_cast<float>(width), 56.0f, 8.0f);

    graphics.setColour(foreground);
    graphics.setFont(type(25.0f, juce::Font::bold));
    graphics.drawText("SoundFont MCP", 24, 19, width, 34, juce::Justification::centredLeft);

    graphics.setColour(muted);
    graphics.setFont(type(13.0f));
    graphics.drawText("VST3 Instrument", 25, 53, width, 20, juce::Justification::centredLeft);
    graphics.drawText("SoundFont", 25, 92, width, 20, juce::Justification::centredLeft);
    graphics.drawText("Preset", 25, 184, width, 20, juce::Justification::centredLeft);
    graphics.drawHorizontalLine(81, 24.0f, static_cast<float>(getWidth() - 24));

    graphics.setColour(panel);
    graphics.drawHorizontalLine(getHeight() - 44, 24.0f, static_cast<float>(getWidth() - 24));
}

void SoundFontEditor::resized()
{
    const auto width = getWidth();
    loadState.setBounds(width - 176, 30, 152, 25);
    filename.setBounds(40, 129, width - 186, 35);
    browseButton.setBounds(width - 126, 131, 88, 31);
    preset.setBounds(40, 215, width - 80, 24);
    address.setBounds(40, 239, width - 80, 20);
    search.setBounds(24, 282, width - 48, 32);
    presetList.setBounds(24, 322, width - 48, getHeight() - 446);
    performanceToggle.setBounds(24, getHeight() - 116, 180, 27);
    strengthLabel.setBounds(214, getHeight() - 116, 62, 27);
    strength.setBounds(278, getHeight() - 116, width - 302, 27);
    message.setBounds(25, getHeight() - 80, width - 50, 32);
    connection.setBounds(25, getHeight() - 38, width - 145, 28);
    copyIdButton.setBounds(width - 110, getHeight() - 36, 86, 26);
}

void SoundFontEditor::browse()
{
    chooser = std::make_unique<juce::FileChooser>("Open a SoundFont", juce::File(), "*.sf2;*.sf3");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeEditor = juce::Component::SafePointer<SoundFontEditor>(this)](const juce::FileChooser& dialog)
        {
            if (safeEditor != nullptr && dialog.getResult() != juce::File())
            {
                safeEditor->instrument.openSoundFont(dialog.getResult());
                safeEditor->refresh();
            }
        });
}

void SoundFontEditor::timerCallback()
{
    if (!(status == instrument.getSoundFontStatus()))
        refresh();
    const auto connectionText = "MCP: " + instrument.getConnectionStatus();
    if (connection.getText() != connectionText)
        connection.setText(connectionText, juce::dontSendNotification);
    syncPerformanceControls();
}

void SoundFontEditor::syncPerformanceControls()
{
    const auto settings = instrument.getPerformanceSettings();
    performanceToggle.setToggleState(settings.enabled, juce::dontSendNotification);
    strength.setValue(settings.strength, juce::dontSendNotification);
    strength.setEnabled(settings.enabled);
}

void SoundFontEditor::refresh()
{
    const auto oldPresets = status.presets;
    status = instrument.getSoundFontStatus();
    filename.setText(status.fileName.isEmpty() ? "No SoundFont selected" : status.fileName, juce::dontSendNotification);
    const SoundFontPreset* selected = nullptr;
    if (status.presets)
    {
        const auto it = std::find_if(status.presets->begin(), status.presets->end(),
                                    [this](const auto& entry) { return entry.key() == status.presetKey(); });
        if (it != status.presets->end())
            selected = &*it;
    }
    preset.setText(selected ? selected->name : "-", juce::dontSendNotification);
    address.setText(selected ? selected->address() : juce::String(), juce::dontSendNotification);
    presetList.setEnabled(!status.loading && status.presets != nullptr);
    if (status.presets != oldPresets)
        filterPresets();
    else
        syncSelectedRow();
    message.setText(status.error, juce::dontSendNotification);
    const auto state = status.loading ? "Loading..."
        : status.error.isNotEmpty() ? "Load failed"
        : status.fileName.isNotEmpty() ? "Ready" : "Waiting for file";
    loadState.setText(state, juce::dontSendNotification);
    loadState.setColour(juce::Label::textColourId,
        status.error.isNotEmpty() ? errorColour : status.fileName.isNotEmpty() ? accent : muted);
    repaint();
}

void SoundFontEditor::filterPresets()
{
    const juce::ScopedValueSetter<bool> syncing(syncingSelection, true);
    filteredRows.clear();
    if (status.presets)
    {
        const auto query = search.getText().trim();
        for (size_t i = 0; i < status.presets->size(); ++i)
        {
            const auto& entry = (*status.presets)[i];
            if (query.isEmpty() || entry.name.containsIgnoreCase(query) || entry.address().containsIgnoreCase(query))
                filteredRows.push_back(i);
        }
    }
    presetList.updateContent();
    syncSelectedRow();
}

void SoundFontEditor::syncSelectedRow()
{
    const juce::ScopedValueSetter<bool> syncing(syncingSelection, true);
    for (int row = 0; row < getNumRows(); ++row)
    {
        if (presetAt(row)->key() == status.presetKey())
        {
            presetList.selectRow(row, false);
            return;
        }
    }
    presetList.deselectAllRows();
}

int SoundFontEditor::getNumRows()
{
    return static_cast<int>(filteredRows.size());
}

const SoundFontPreset* SoundFontEditor::presetAt(int row) const
{
    return status.presets && juce::isPositiveAndBelow(row, static_cast<int>(filteredRows.size()))
        ? &(*status.presets)[filteredRows[static_cast<size_t>(row)]] : nullptr;
}

juce::String SoundFontEditor::getNameForRow(int row)
{
    if (const auto* entry = presetAt(row))
        return entry->name + ", " + entry->address();
    return {};
}

void SoundFontEditor::paintListBoxItem(int row, juce::Graphics& graphics, int width, int height, bool selected)
{
    if (const auto* entry = presetAt(row))
    {
        graphics.fillAll(selected ? juce::Colour(0xff344a4d) : panel);
        graphics.setColour(foreground);
        graphics.setFont(type(14.0f, selected ? juce::Font::bold : juce::Font::plain));
        graphics.drawText(entry->name, 12, 0, width - 152, height, juce::Justification::centredLeft);
        graphics.setColour(muted);
        graphics.setFont(type(12.0f));
        graphics.drawText(entry->address(), width - 136, 0, 124, height, juce::Justification::centredRight);
    }
}

void SoundFontEditor::selectedRowsChanged(int row)
{
    if (!syncingSelection)
        if (const auto* entry = presetAt(row))
        {
            instrument.requestPreset(status.generation(), entry->key());
            refresh();
        }
}
