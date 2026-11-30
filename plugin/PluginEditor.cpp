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

constexpr const char* groupNames[] = { "Piano", "Chromatic percussion", "Organ", "Guitar",
    "Bass", "Strings", "Ensemble", "Brass", "Reed", "Pipe", "Synth lead", "Synth pad",
    "Synth effects", "Ethnic", "Percussive", "Sound effects", "Drum kits" };

struct EnvelopeAxis
{
    float origin, scale;
    float position(int value) const { return origin + scale * value; }
    int valueAt(float position) const { return juce::jlimit(-100, 100, juce::roundToInt((position - origin) / scale)); }
};

constexpr EnvelopeAxis attackAxis { 0.13f, 0.001f }, decayFromPeak { 0.22f, 0.0017f };
constexpr EnvelopeAxis sustainAxis { 0.5f, -0.004f }, releaseFromOff { 0.17f, 0.0013f };
constexpr float noteOffPosition = 0.68f;
constexpr int profileWidth = 128;
constexpr int panelHeaderInset = 9;

int presetGroup(const SoundFontPreset& entry)
{
    return entry.drumKit ? 16 : entry.program / 8;
}

juce::String programNumber(int zeroBased)
{
    return juce::String(zeroBased + 1).paddedLeft('0', 3);
}

juce::Font type(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}
}

void SoundFontEditor::AuditionButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto& look = getLookAndFeel();
    const bool on = getToggleState();
    if (highlighted || down || hasKeyboardFocus(true))
    {
        g.setColour(muted.withAlpha(down ? 0.20f : 0.12f));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    }
    g.setFont(look.getTextButtonFont(*this, getHeight()));
    g.setColour(findColour(on ? textColourOnId : textColourOffId).withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    g.drawText(getButtonText(), getLocalBounds().withTrimmedLeft(26).withTrimmedRight(5),
               juce::Justification::centred);
    juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::translation(8.0f, getHeight() * 0.5f - 8.0f));
    juce::Path icon;
    icon.startNewSubPath(1, 6);
    icon.lineTo(4, 6); icon.lineTo(8, 3); icon.lineTo(8, 13);
    icon.lineTo(4, 10); icon.lineTo(1, 10); icon.closeSubPath();
    if (on)
    {
        icon.startNewSubPath(11, 5); icon.quadraticTo(14, 8, 11, 11);
        icon.startNewSubPath(13, 2.5f); icon.quadraticTo(18, 8, 13, 13.5f);
    }
    else
    {
        icon.startNewSubPath(2, 1.5f); icon.lineTo(14, 14.5f);
    }
    g.setColour(juce::Colours::white.withAlpha(isEnabled() ? 1.0f : 0.5f));
    g.strokePath(icon, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

SoundFontEditor::SoundFontEditor(SoundFontProcessor& processor)
    : AudioProcessorEditor(processor), instrument(processor)
{
    setOpaque(true);
    for (auto* label : { &filename, &preset, &address, &message, &connection })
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


    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto& field = performanceParameters[i];
        auto& knob = knobs[i];
        knob.setTitle(i == 0 ? "Assist Amount" : field.name);
        knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setRange(field.minimum, field.maximum, 1);
        knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 21);
        if (i != 0) knob.setTextValueSuffix(i == 3 ? " dB" : "%");
        if (i == 0)
        {
            knob.textFromValueFunction = [](double value) -> juce::String
            {
                return value == 0 ? juce::String("Off") : juce::String(juce::roundToInt(value)) + "%";
            };
            knob.setTooltip("Automatically adjusts pedal, strum or note attack for the instrument.");
            knob.updateText();
        }
        knob.setDoubleClickReturnValue(true, 0);
        knob.setColour(juce::Slider::rotarySliderFillColourId, accent);
        knob.onDragStart = [this, i]
        {
            knobSelection = status.selection;
            knobChanged = false;
            instrument.parameterGesture(performanceParameters[i].member, true);
        };
        knob.onDragEnd = [this, i]
        {
            instrument.parameterGesture(performanceParameters[i].member, false);
            if (knobChanged) instrument.autoPreview(knobSelection, i == 0);
            knobSelection = 0;
            knobChanged = false;
        };
        knob.onValueChange = [this, i]
        {
            auto settings = instrument.getPerformanceSettings();
            const int value = static_cast<int>(knobs[i].getValue());
            const auto member = performanceParameters[i].member;
            const bool preview = settings.*member != value
                && (member == &PerformanceSettings::strength || member == &PerformanceSettings::release);
            settings.*member = value;
            instrument.setPerformanceSettings(settings, status.selection, member == &PerformanceSettings::strength);
            if (preview)
            {
                if (knobSelection) knobChanged = true;
                else instrument.autoPreview(status.selection, i == 0);
            }
            syncPerformanceControls();
        };
        auto& label = knobLabels[i];
        label.setText(i == 0 ? "Assist Amount" : field.name, juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(knob);
        addAndMakeVisible(label);
    }
    syncPerformanceControls();

    groupFilter.setTitle("GM program group");
    programFilter.setTitle("Program");
    groupFilter.onChange = [this] { rebuildPrograms(); filterPresets(); };
    programFilter.onChange = [this] { filterPresets(); };
    addChildComponent(groupFilter);
    addChildComponent(programFilter);
    search.setTitle("Search presets");
    search.setTextToShowWhenEmpty("Search presets...", muted);
    search.setColour(juce::TextEditor::backgroundColourId, panel);
    search.setColour(juce::TextEditor::textColourId, foreground);
    search.onTextChange = [this] { filterPresets(); };
    addAndMakeVisible(search);
    presetList.setRowHeight(34);
    presetList.setColour(juce::ListBox::backgroundColourId, panel);
    addAndMakeVisible(presetList);

    for (auto* tab : { &previewTab, &envelopeTab })
    {
        tab->setClickingTogglesState(true);
        tab->setRadioGroupId(1);
        tab->setColour(juce::TextButton::buttonColourId, background);
        tab->setColour(juce::TextButton::buttonOnColourId, accent);
        tab->setColour(juce::TextButton::textColourOffId, foreground);
        tab->setColour(juce::TextButton::textColourOnId, background);
        tab->onClick = [this]
        {
            const bool envelope = envelopeTab.getToggleState();
            feelProfile.setVisible(!envelope);
            resetEnvelopeButton.setVisible(envelope);
            repaint();
        };
        addAndMakeVisible(*tab);
    }
    previewTab.setConnectedEdges(juce::Button::ConnectedOnRight);
    envelopeTab.setConnectedEdges(juce::Button::ConnectedOnLeft);
    previewTab.setToggleState(true, juce::dontSendNotification);

    resetEnvelopeButton.setTooltip("Restore the selected SoundFont preset's volume envelope.");
    resetEnvelopeButton.onClick = [this]
    {
        PerformancePatch patch;
        for (size_t i = 0; i < patch.values.size(); ++i)
        {
            const auto field = performanceParameters[i].member;
            if (field == &PerformanceSettings::attack || field == &PerformanceSettings::decay
                || field == &PerformanceSettings::sustain || field == &PerformanceSettings::release)
                patch.values[i] = 0;
        }
        const auto before = instrument.getPerformanceSettings();
        if (instrument.patchPerformance(status.selection, patch, true)
            && (before.attack || before.decay || before.sustain || before.release))
            instrument.autoPreview(status.selection);
        syncPerformanceControls();
    };
    addChildComponent(resetEnvelopeButton);
    auditionButton.setClickingTogglesState(true);
    auditionButton.setToggleState(instrument.autoAudition.load(), juce::dontSendNotification);
    auditionButton.setTitle("Auto Audition");
    auditionButton.setTooltip("Preview presets, Assist Amount and envelope edits while stopped. Double-click a preset to replay.");
    auditionButton.setColour(juce::TextButton::textColourOffId, muted);
    auditionButton.setColour(juce::TextButton::textColourOnId, accent);
    auditionButton.onClick = [this]
    {
        instrument.autoAudition.store(auditionButton.getToggleState());
        pendingAudition = 0;
        if (auditionButton.getToggleState()) instrument.autoPreview(status.selection);
    };
    addAndMakeVisible(auditionButton);
    feelProfile.addItemList({ "Assist: Auto", "Assist: Off", "Assist: Piano", "Assist: Strings", "Assist: Winds", "Assist: Guitar", "Assist: Synth Lead" }, 1);
    feelProfile.setTitle("Performance Assist type for this preset");
    feelProfile.setTooltip("Applies to playback and is saved for this preset.");
    feelProfile.onChange = [this]
    {
        auto settings = instrument.getPerformanceSettings();
        settings.profile = feelProfile.getSelectedId() - 1;
        instrument.setPerformanceSettings(settings, status.selection, false);
        syncPerformanceControls();
    };
    addAndMakeVisible(feelProfile);
    setResizable(true, true);
    setResizeLimits(860, 510, 1400, 880);
    setSize(980, 568);
    refresh();
    startTimerHz(12);
}

void SoundFontEditor::paint(juce::Graphics& graphics)
{
    graphics.fillAll(background);
    const auto width = getWidth() / 2 - 48;

    graphics.setColour(panel);
    graphics.fillRoundedRectangle(24.0f, 118.0f, static_cast<float>(width), 57.0f, 8.0f);
    graphics.fillRoundedRectangle(24.0f, 210.0f, static_cast<float>(width), 56.0f, 8.0f);

    graphics.setColour(foreground);
    graphics.setFont(type(25.0f, juce::Font::bold));
    graphics.drawText(instrument.getName(), 24, 26, width, 34, juce::Justification::centredLeft);

    graphics.setColour(muted);
    graphics.setFont(type(13.0f));
    graphics.drawText("SoundFont", 25, 92, width, 20, juce::Justification::centredLeft);
    graphics.drawText("Preset", 25, 184, width, 20, juce::Justification::centredLeft);

    if (envelopeTab.getToggleState())
        paintEnvelope(graphics);
    else
        paintPreview(graphics, previewBounds());
    auto controls = previewBounds().withY(previewBounds().getBottom() + 8).withHeight(112);
    graphics.setColour(panel);
    graphics.fillRoundedRectangle(controls.toFloat(), 8.0f);
    graphics.drawHorizontalLine(getHeight() - 44, 24.0f, static_cast<float>(getWidth() - 24));
}

juce::Rectangle<int> SoundFontEditor::previewBounds() const
{
    // Reserve the knob row and footer below both graph views.
    return { getWidth() / 2, 118, getWidth() - getWidth() / 2 - 24, getHeight() - 290 };
}

void SoundFontEditor::paintPreview(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(panel);
    g.fillRoundedRectangle(area.toFloat(), 9.0f);
    const auto* selected = status.presets ? findPreset(*status.presets, status.presetKey()) : nullptr;
    const auto family = selected ? previewSettings.familyFor(selected->family) : InstrumentFamily::other;
    if (family == InstrumentFamily::other)
    {
        g.setColour(foreground);
        g.setFont(type(17));
        const auto text = selected ? "MIDI plays without assist." : "Load a SoundFont.";
        g.drawFittedText(text, envelopePlot().toNearestInt(), juce::Justification::centred, 1);
        return;
    }

    auto body = area.reduced(14, 6);
    auto line = [&](juce::String text, int height, float size, juce::Colour colour)
    {
        g.setColour(colour);
        g.setFont(type(size));
        g.drawText(text, body.removeFromTop(height), juce::Justification::centredLeft);
    };
    const bool active = previewSettings.strength > 0;
    const auto graphText = active ? foreground : juce::Colour::greyLevel(0.70f);
    const auto graphMuted = active ? muted : juce::Colour::greyLevel(0.58f);
    const auto graphAccent = active ? accent : juce::Colour::greyLevel(0.48f);
    const auto heading = [&](const char* title)
    {
        auto row = body.removeFromTop(26);
        row.setRight(feelProfile.getX() - 8);
        g.setColour(graphText);
        g.setFont(type(17));
        g.drawFittedText(title, row, juce::Justification::centredLeft, 1);
    };

    auto drawKey = [&](juce::Rectangle<int>& row, juce::String label, juce::Colour colour, int width)
    {
        auto item = row.removeFromLeft(width);
        g.setColour(colour);
        g.fillRect(item.getX(), item.getCentreY() - 3, 12, 6);
        g.setColour(graphText);
        g.setFont(type(14));
        g.drawText(label, item.withTrimmedLeft(18), juce::Justification::centredLeft);
    };
    body.removeFromTop(2);
    if (family == InstrumentFamily::synthLead)
    {
        heading("Synth Lead  /  Filter attack");
        line("Brightness at note onset", 22, 13, graphMuted);
        const auto plot = body.reduced(8, 12).toFloat();
        juce::Path curve;
        for (int i = 0; i <= 100; ++i)
        {
            const float t = i / 100.0f;
            const float y = plot.getBottom() - plot.getHeight() * leadAttackShape(t, previewSettings.strength);
            if (i == 0) curve.startNewSubPath(plot.getX(), y);
            else curve.lineTo(plot.getX() + plot.getWidth() * t, y);
        }
        g.setColour(graphAccent);
        g.strokePath(curve, juce::PathStrokeType(2));
        return;
    }
    if (family == InstrumentFamily::piano)
    {
        heading("Piano  /  Pedal comparison");
        line("C major to F major", 22, 13, graphMuted);
        const float hold = static_cast<float>(pianoHoldSamples(1000, previewSettings));
        const int laneHeight = (body.getHeight() - 44) / 2;
        const auto drawLane = [&](const char* name, float firstEnd, float secondEnd)
        {
            auto lane = body.removeFromTop(laneHeight);
            g.setColour(graphText);
            g.drawText(name, lane.removeFromLeft(82), juce::Justification::centredLeft);
            const auto segment = [&](float start, float end, float y, juce::Colour colour)
            {
                g.setColour(colour);
                const float scale = lane.getWidth() / 1400.0f;
                g.fillRect(lane.getX() + start * scale, y, (end - start) * scale, 12.0f);
            };
            const float top = static_cast<float>(lane.getCentreY() - 13);
            segment(0, 450, top, graphMuted);
            segment(450, firstEnd, top, graphAccent);
            segment(600, 1050, top + 14, graphMuted);
            segment(1050, secondEnd, top + 14, graphAccent);
        };
        drawLane("No pedal", 450, 1050);
        drawLane("Assist", std::min(600.0f, 450 + hold), 1050 + hold);
        auto axis = body.removeFromTop(19).withTrimmedLeft(82);
        g.setColour(graphMuted);
        g.setFont(type(12));
        g.drawText("0", axis, juce::Justification::centredLeft);
        g.drawText("1400 ms", axis, juce::Justification::centredRight);
        drawKey(body, "Keys held", graphMuted, 102);
        drawKey(body, "Pedal sustain", graphAccent, 124);

        return;
    }
    PerformanceShaper demo;
    demo.setFamily(family);
    if (family == InstrumentFamily::strings || family == InstrumentFamily::winds)
    {
        const bool strings = family == InstrumentFamily::strings;
        heading(strings ? "Strings  /  Detached and connected" : "Winds  /  Breath and legato");
        line("Velocity change  /  Input 80", 19, 13, graphMuted);
        const auto& notes = strings ? AssistExample::strings : AssistExample::winds;
        // Use milliseconds as sample offsets for this isolated 1 kHz simulation.
        demo.beginBlock(previewSettings, 1000, std::nullopt);
        auto plot = body.reduced(4, 0);
        const float scale = (plot.getWidth() - 38.0f) / notes.back().end;
        const auto x = [&](int time) { return plot.getX() + 19 + time * scale; };
        const float unit = (plot.getHeight() - 76.0f) / 22.0f;
        const float zero = plot.getY() + 16 + 8 * unit;
        const int noteBand = plot.getBottom() - 42;
        g.setColour(graphMuted);
        g.drawHorizontalLine((int)zero, x(0)-9, x(notes.back().end));
        juce::Point<float> previous;
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& n = notes[i];
            if (i && notes[i-1].end <= n.start) demo.noteOff(notes[i-1].end, 0, notes[i-1].pitch);
            demo.beginChord(0, n.pitch, n.pitch, n.start);
            const int delta = demo.noteOn(n.start, 0, n.pitch, 80)->velocity - 80;
            if (i && notes[i-1].end > n.start) demo.noteOff(notes[i-1].end, 0, notes[i-1].pitch);
            const float centre = x(n.start);
            const float tip = zero - delta * unit;
            g.setColour(graphAccent);
            const juce::Point<float> point { centre, tip };
            if (i > 0) g.drawLine({ previous, point }, 1.8f);
            g.fillEllipse(centre-3.5f, tip-3.5f, 7, 7);
            previous = point;
            g.setFont(type(15, juce::Font::bold));
            g.drawText((delta > 0 ? "+" : "") + juce::String(delta), (int)centre-20,
                       (int)(delta >= 0 ? tip-19 : tip+4), 40, 15, juce::Justification::centred);
            g.setColour(graphMuted);
            g.setFont(type(14));
            g.fillRect(centre, noteBand+static_cast<float>(i%2)*6, x(n.end)-centre, 5.0f);
            g.drawText(n.label, (int)centre-27, noteBand+13, 54, 18, juce::Justification::centred);
        }
        return;
    }
    heading("Guitar  /  Six-note strum");
    line("Onset delay (ms)", 23, 13, graphMuted);
    constexpr int rate = 48000;
    demo.beginBlock(previewSettings, rate, std::nullopt);
    const auto& voicing = AssistExample::guitar;
    constexpr int count = 6;
    std::array<double, count> values {};
    demo.beginChord(0, voicing[0], voicing[5], 0);
    for (int pitch : voicing)
        demo.noteOn(0, 0, pitch, 80);
    while (auto note = demo.takeBefore(rate))
    {
        const auto slot = std::find(std::begin(voicing), std::end(voicing), note->pitch);
        values[static_cast<size_t>(slot - std::begin(voicing))] = 1000.0 * note->when / rate;
    }

    auto axis = body.removeFromBottom(20).withTrimmedLeft(38).withTrimmedRight(12);
    g.setColour(graphMuted);
    g.setFont(type(13));
    g.drawText("0", axis, juce::Justification::centredLeft);
    g.drawText("15 ms", axis, juce::Justification::centredRight);
    const float rowHeight = body.getHeight() / static_cast<float>(count);
    for (int i = 0; i < count; ++i)
    {
        const float y = body.getY() + (i + 0.5f) * rowHeight;
        g.setColour(graphText);
        g.drawText(juce::MidiMessage::getMidiNoteName(voicing[i], true, true, 4),
                   body.getX(), juce::roundToInt(y)-8, 34, 16, juce::Justification::centredLeft);
        g.setColour(graphMuted.withAlpha(0.25f));
        g.drawHorizontalLine(juce::roundToInt(y), axis.getX(), axis.getRight());
        const float onset = axis.getX() + axis.getWidth() * static_cast<float>(values[i] / 15.0);
        g.setColour(graphAccent);
        g.fillEllipse(onset-4, y-4, 8, 8);
    }
}

juce::Rectangle<float> SoundFontEditor::envelopePlot() const
{
    return previewBounds().withTrimmedTop(56).withTrimmedBottom(51).reduced(22, 0).toFloat();
}

std::array<juce::Point<float>, 4> SoundFontEditor::envelopePoints(float* delayEnd, float* holdEnd) const
{
    const auto r = envelopePlot();
    const auto& s = previewSettings;
    const auto* preset = status.presets ? findPreset(*status.presets, status.presetKey()) : nullptr;
    if (preset && preset->envelope)
    {
        const auto& base = *preset->envelope;
        const auto seconds = [](float tc, float minimum, float maximum)
        {
            return std::exp2(juce::jlimit(minimum, maximum, tc) / 1200.0f);
        };
        const float level = juce::jlimit(0.0f, 1.0f, 1.0f - (base.sustain - s.sustain * 2.4f) / 1000.0f);
        const float delay = seconds(base.delay, -12000, 5000);
        const float hold = base.hold <= -32768 ? 0.0f : seconds(base.hold, -12000, 5000);
        const auto attack = [&](int offset) { return seconds(base.attack + offset * 24.0f, -12000, 8000); };
        const auto decay = [&](int offset) { return seconds(base.decay + offset * 24.0f, -12000, 8000); };
        const auto release = [&](int offset) { return seconds(base.release + offset * 24.0f, -7200, 8000); };

        // Compress long stages and reserve space between handles for very short ones.
        // Use a fixed scale per preset so editing Release only moves the tail.
        const auto span = [](float duration) { return std::log1p(duration / 0.02f); };
        const float gap = std::min(30.0f, r.getWidth() * 0.09f);
        const float scale = (r.getWidth() - 4 * gap) / (span(delay) + span(attack(100))
            + span(hold) + span(decay(100)) + span(release(100)));
        const float start = r.getX() + scale * span(delay);
        const float peak = start + gap + scale * span(attack(s.attack));
        const float held = peak + scale * span(hold);
        const float knee = held + gap + scale * span(decay(s.decay) * (1.0f - level));
        const float off = knee + gap;
        const float end = off + gap + scale * span(release(s.release) * level);
        const float y = r.getBottom() - level * r.getHeight();
        if (delayEnd) *delayEnd = start;
        if (holdEnd) *holdEnd = held;
        return {{ {peak, r.getY()}, {knee, y}, {off, y}, {end, r.getBottom()} }};
    }
    const float peak = r.getX() + r.getWidth() * attackAxis.position(s.attack);
    const float knee = peak + r.getWidth() * decayFromPeak.position(s.decay);
    const float level = r.getY() + r.getHeight() * sustainAxis.position(s.sustain);
    const float off = r.getX() + r.getWidth() * noteOffPosition;
    if (delayEnd) *delayEnd = r.getX();
    if (holdEnd) *holdEnd = peak;
    return {{ {peak, r.getY()}, {knee, level}, {off, level},
              {off + r.getWidth() * releaseFromOff.position(s.release), r.getBottom()} }};
}

void SoundFontEditor::paintEnvelope(juce::Graphics& g)
{
    const auto r = envelopePlot();
    g.setColour(panel);
    g.fillRoundedRectangle(previewBounds().toFloat(), 9);
    g.setColour(foreground);
    g.setFont(type(17));
    g.drawText("Volume envelope", previewBounds().reduced(14, 8).removeFromTop(26),
               juce::Justification::centredLeft);

    if (!status.presets)
    {
        g.drawText("Load a SoundFont.", r.toNearestInt(), juce::Justification::centred);
        return;
    }
    float delayEnd, holdEnd;
    const auto points = envelopePoints(&delayEnd, &holdEnd);
    g.setColour(muted);
    g.drawVerticalLine(juce::roundToInt(points[2].x), r.getY(), r.getBottom());
    g.setFont(type(12));
    g.drawText("Note off", (int)points[2].x-25, (int)r.getBottom()+3, 50, 16, juce::Justification::centred);
    juce::Path curve;
    curve.startNewSubPath(r.getBottomLeft());
    curve.lineTo(delayEnd, r.getBottom());
    curve.lineTo(points[0]);
    curve.lineTo(holdEnd, r.getY());
    for (int i = 1; i < 4; ++i) curve.lineTo(points[i]);
    g.setColour(accent);
    g.strokePath(curve, juce::PathStrokeType(2));
    const char* labels[] = {"A","D/S","S","R"};
    for (int i = 0; i < 4; ++i)
    {
        const auto pt = points[i];
        const juce::Rectangle<float> handle { pt.x - 8, pt.y - 8, 16, 16 };
        g.setColour(panel);
        g.fillEllipse(handle);
        g.setColour(accent);
        g.fillEllipse(handle.reduced(4.0f));
        g.drawText(labels[i], (int)pt.x-14, (int)pt.y-24, 28, 16, juce::Justification::centred);
        g.setColour(juce::Colours::white);
        g.drawEllipse(handle, 1.25f);
    }
    const auto& s = previewSettings;
    g.setColour(muted);
    const auto* preset = findPreset(*status.presets, status.presetKey());
    const juce::String caption = preset && preset->envelope ? "Relative to preset" : "Offsets (no audition voice)";
    g.drawText(caption + "   A " + juce::String(s.attack) + "%   D " + juce::String(s.decay)
        + "%   S " + juce::String(s.sustain) + "%   R " + juce::String(s.release) + "%",
        (int)r.getX(), previewBounds().getBottom() - 27, (int)r.getWidth(), 20, juce::Justification::centredLeft);
}

void SoundFontEditor::mouseDown(const juce::MouseEvent& e)
{
    draggedPoint = -1;
    if (!envelopeTab.getToggleState() || !status.presets || status.loading) return;
    const auto points = envelopePoints();
    float nearest = 14;
    for (int i = 0; i < 4; ++i)
    {
        const auto distance = points[i].getDistanceFrom(e.position);
        if (distance < nearest) { nearest = distance; draggedPoint = i; }
    }
    envelopeChanged = false;
    dragStartSettings = previewSettings;
    draggedSelection = status.selection;
    envelopeGesture(true);
}

void SoundFontEditor::envelopeGesture(bool starting)
{
    if (draggedPoint == 0) instrument.parameterGesture(&PerformanceSettings::attack, starting);
    if (draggedPoint == 1) instrument.parameterGesture(&PerformanceSettings::decay, starting);
    if (draggedPoint == 1 || draggedPoint == 2) instrument.parameterGesture(&PerformanceSettings::sustain, starting);
    if (draggedPoint == 3) instrument.parameterGesture(&PerformanceSettings::release, starting);
}

void SoundFontEditor::mouseUp(const juce::MouseEvent&)
{
    envelopeGesture(false);
    if (draggedPoint >= 0 && envelopeChanged) instrument.autoPreview(draggedSelection);
    draggedPoint = -1;
}

void SoundFontEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (draggedPoint < 0 || draggedSelection != status.selection) return;
    auto s = instrument.getPerformanceSettings();
    const auto r = envelopePlot();
    const float dx = e.getDistanceFromDragStartX() / r.getWidth();
    const float dy = e.getDistanceFromDragStartY() / r.getHeight();
    const auto adjust = [](EnvelopeAxis axis, int start, float delta)
    {
        return axis.valueAt(axis.position(start) + delta);
    };
    if (draggedPoint == 0) s.attack = adjust(attackAxis, dragStartSettings.attack, dx);
    if (draggedPoint == 1) s.decay = adjust(decayFromPeak, dragStartSettings.decay, dx);
    if (draggedPoint == 1 || draggedPoint == 2)
        s.sustain = adjust(sustainAxis, dragStartSettings.sustain, dy);
    if (draggedPoint == 3) s.release = adjust(releaseFromOff, dragStartSettings.release, dx);
    envelopeChanged |= s.attack != previewSettings.attack || s.decay != previewSettings.decay
                    || s.sustain != previewSettings.sustain || s.release != previewSettings.release;
    instrument.setPerformanceSettings(s, draggedSelection, false);
    syncPerformanceControls();
}

void SoundFontEditor::mouseDoubleClick(const juce::MouseEvent&)
{
    if (draggedPoint < 0 || draggedSelection != status.selection) return;
    auto s = instrument.getPerformanceSettings();
    if (draggedPoint == 0) s.attack = 0;
    if (draggedPoint == 1) s.decay = 0;
    if (draggedPoint == 1 || draggedPoint == 2) s.sustain = 0;
    if (draggedPoint == 3) s.release = 0;
    envelopeChanged |= s.attack != previewSettings.attack || s.decay != previewSettings.decay
                    || s.sustain != previewSettings.sustain || s.release != previewSettings.release;
    instrument.setPerformanceSettings(s, draggedSelection, false);
    syncPerformanceControls();
}

void SoundFontEditor::resized()
{
    const auto width = getWidth() / 2;
    const auto preview = previewBounds();
    previewTab.setBounds(preview.getX(), preview.getY() - 33, 110, 28);
    envelopeTab.setBounds(previewTab.getRight(), previewTab.getY(), 56, previewTab.getHeight());
    const auto header = preview.reduced(panelHeaderInset).removeFromTop(25);
    feelProfile.setBounds(header.withLeft(header.getRight() - profileWidth));
    resetEnvelopeButton.setBounds(header.withLeft(header.getRight() - 66));
    filename.setBounds(40, 129, width - 186, 35);
    browseButton.setBounds(width - 126, 131, 88, 31);

    preset.setBounds(40, 215, width - 80, 24);
    address.setBounds(40, 239, width - 80, 20);
    int y = 282;
    if (groupFilter.isVisible() || programFilter.isVisible())
    {
        const int available = width - 48;
        const int groupWidth = programFilter.isVisible() ? available / 2 : available;
        groupFilter.setBounds(24, y, groupWidth, 26);
        const int offset = groupFilter.isVisible() ? groupWidth + 5 : 0;
        programFilter.setBounds(24 + offset, y, available - offset, 26);
        y += 32;
    }
    search.setBounds(24, y, width - 48, 32);
    presetList.setBounds(24, y + 40, width - 48, getHeight() - y - 92);
    const int cell = (getWidth() - width - 24) / 4;
    for (int i = 0; i < 4; ++i)
    {
        knobLabels[i].setBounds(width + i * cell, previewBounds().getBottom() + 12, cell, 22);
        knobs[i].setBounds(width + i * cell, previewBounds().getBottom() + 34, cell, 77);
    }
    connection.setBounds(25, getHeight() - 38, 120, 28);
    message.setBounds(connection.getRight() + 12, getHeight() - 44,
                      getWidth() - 269 - (connection.getRight() + 12), 40);
    auditionButton.setBounds(getWidth() - 257, getHeight() - 36, 131, 26);
    copyIdButton.setBounds(getWidth() - 110, getHeight() - 36, 86, 26);
}

void SoundFontEditor::browse()
{
    chooser = std::make_unique<juce::FileChooser>("Open a SoundFont", juce::File(), "*.sf2;*.sf3");
    const bool locate = status.needsLocate;
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeEditor = juce::Component::SafePointer<SoundFontEditor>(this), locate](const juce::FileChooser& dialog)
        {
            if (safeEditor != nullptr && dialog.getResult() != juce::File())
            {
                safeEditor->instrument.openSoundFont(dialog.getResult(), locate);
                safeEditor->refresh();
            }
        });
}

void SoundFontEditor::timerCallback()
{
    if (!(status == instrument.getSoundFontStatus()))
        refresh();
    if (pendingAudition && juce::Time::getMillisecondCounterHiRes() >= auditionDue)
    {
        if (!status.loading && status.selection == pendingAudition && auditionButton.getToggleState())
            instrument.autoPreview(pendingAudition);
        pendingAudition = 0;
    }
    const auto connectionText = "MCP: " + instrument.getConnectionStatus();
    if (connection.getText() != connectionText)
        connection.setText(connectionText, juce::dontSendNotification);
    syncPerformanceControls();
}

void SoundFontEditor::syncPerformanceControls()
{
    const auto settings = instrument.getPerformanceSettings();
    feelProfile.setSelectedId(settings.profile + 1, juce::dontSendNotification);
    if (settings.profile != previewSettings.profile || settings.strength != previewSettings.strength || settings.attack != previewSettings.attack
        || settings.decay != previewSettings.decay || settings.sustain != previewSettings.sustain
        || settings.release != previewSettings.release)
        repaint();
    previewSettings = settings;
    for (size_t i = 0; i < knobs.size(); ++i)
        knobs[i].setValue(settings.*performanceParameters[i].member, juce::dontSendNotification);
}

void SoundFontEditor::refresh()
{
    const auto oldPresets = status.presets;
    status = instrument.getSoundFontStatus();
    browseButton.setEnabled(!status.loading);
    browseButton.setButtonText(status.loading ? "Loading..." : status.needsLocate ? "Locate..." : "Browse...");
    auditionButton.setEnabled(status.presets && !status.loading);
    feelProfile.setEnabled(status.presets && !status.loading);
    resetEnvelopeButton.setEnabled(status.presets && !status.loading);
    filename.setText(status.fileName.isEmpty() ? "No SoundFont selected" : status.fileName, juce::dontSendNotification);
    const auto* selected = status.presets ? findPreset(*status.presets, status.presetKey()) : nullptr;
    preset.setText(selected ? selected->name : "-", juce::dontSendNotification);
    address.setText(selected ? selected->address() : juce::String(), juce::dontSendNotification);
    syncPerformanceControls();
    for (size_t i = 1; i < knobs.size(); ++i)
        knobs[i].setEnabled(status.presets != nullptr && !status.loading);
    presetList.setEnabled(!status.loading && status.presets != nullptr);
    if (status.presets != oldPresets)
    {
        search.clear();
        rebuildGroups();
        filterPresets();
    }
    else
        syncSelectedRow();
    message.setText(status.error, juce::dontSendNotification);
    message.setTooltip(status.error);
    message.setVisible(status.error.isNotEmpty());
    resized();
    repaint();
}

void SoundFontEditor::rebuildGroups()
{
    groupFilter.clear(juce::dontSendNotification);
    groupFilter.addItem("All groups", 1);
    std::array<bool, 17> present {};
    if (status.presets)
        for (const auto& entry : *status.presets)
            present[presetGroup(entry)] = true;
    for (int i = 0; i < 17; ++i)
        if (present[i])
        {
            juce::String range;
            if (i < 16)
                range = programNumber(i * 8) + "-" + programNumber(i * 8 + 7) + "  ";
            groupFilter.addItem(range + groupNames[i], i + 2);
        }
    groupFilter.setSelectedId(1, juce::dontSendNotification);
    groupFilter.setVisible(groupFilter.getNumItems() > 2);
    rebuildPrograms();
}

void SoundFontEditor::rebuildPrograms()
{
    programFilter.clear(juce::dontSendNotification);
    programFilter.addItem("All programs", 1);
    const int group = groupFilter.getSelectedId() - 2;
    std::array<const SoundFontPreset*, 128> representatives {};
    int count = 0;
    if (status.presets)
        for (const auto& entry : *status.presets)
            if (group < 0 || presetGroup(entry) == group)
            {
                ++count;
                // Entries are sorted by bank, so prefer the lowest available bank.
                if (!representatives[entry.program])
                    representatives[entry.program] = &entry;
            }
    for (const auto* entry : representatives)
        if (entry)
            programFilter.addItem(programNumber(entry->program) + "  " + entry->name, entry->program + 2);
    programFilter.setSelectedId(1, juce::dontSendNotification);
    programFilter.setVisible(programFilter.getNumItems() > 2
        && (group >= 0 || count > programFilter.getNumItems() - 1));
    resized();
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
            if ((groupFilter.getSelectedId() > 1 && presetGroup(entry) != groupFilter.getSelectedId() - 2)
                || (programFilter.getSelectedId() > 1 && entry.program != programFilter.getSelectedId() - 2))
                continue;
            if (query.isEmpty() || entry.name.containsIgnoreCase(query) || entry.address().containsIgnoreCase(query))
                filteredRows.push_back(i);
        }
    }
    presetList.updateContent();
    syncSelectedRow();
    // The same row components can now represent different presets.
    presetList.repaint();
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

void SoundFontEditor::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    const auto* entry = presetAt(row);
    if (!entry || status.loading || entry->key() != status.presetKey()) return;
    pendingAudition = 0;
    instrument.audition(status.selection);
}

void SoundFontEditor::selectedRowsChanged(int row)
{
    if (!syncingSelection)
        if (const auto* entry = presetAt(row))
        {
            if (entry->key() != status.presetKey()
                && instrument.requestPreset(status.generation(), entry->key()) && auditionButton.getToggleState())
            {
                pendingAudition = (status.selection & 0xffffffff00000000ULL) | entry->key();
                auditionDue = juce::Time::getMillisecondCounterHiRes() + 100;
            }
            refresh();
        }
}
