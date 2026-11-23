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
    for (auto* label : { &filename, &preset, &address, &message, &loadState })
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

    setResizable(true, true);
    setResizeLimits(440, 330, 1100, 540);
    setSize(570, 330);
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

    if (status.error.isEmpty())
        graphics.drawText("MIDI channels 1-16  /  Stereo output", 25, getHeight() - 35,
                          width, 20, juce::Justification::centredLeft);
}

void SoundFontEditor::resized()
{
    const auto width = getWidth();
    loadState.setBounds(width - 176, 30, 152, 25);
    filename.setBounds(40, 129, width - 186, 35);
    browseButton.setBounds(width - 126, 131, 88, 31);
    preset.setBounds(40, 215, width - 80, 24);
    address.setBounds(40, 239, width - 80, 20);
    message.setBounds(25, 272, width - 50, 50);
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
}

void SoundFontEditor::refresh()
{
    status = instrument.getSoundFontStatus();
    filename.setText(status.fileName.isEmpty() ? "No SoundFont selected" : status.fileName, juce::dontSendNotification);
    preset.setText(status.presetName.isEmpty() ? juce::String(juce::CharPointer_UTF8("—")) : status.presetName,
                   juce::dontSendNotification);
    address.setText(status.detail, juce::dontSendNotification);
    message.setText(status.error, juce::dontSendNotification);
    const auto state = status.loading ? "Loading..."
        : status.error.isNotEmpty() ? "Load failed"
        : status.fileName.isNotEmpty() ? "Ready" : "Waiting for file";
    loadState.setText(state, juce::dontSendNotification);
    loadState.setColour(juce::Label::textColourId,
        status.error.isNotEmpty() ? errorColour : status.fileName.isNotEmpty() ? accent : muted);
    repaint();
}
