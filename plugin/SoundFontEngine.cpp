// SPDX-License-Identifier: AGPL-3.0-only
#include "SoundFontEngine.h"
#include <fluidsynth.h>
#include <Windows.h>

struct SoundFontEngine::Synth
{
    // Resolve the bundled DLL so the DAW's DLL search path never needs changing.
    static HMODULE openLibrary()
    {
        const auto path = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile("libfluidsynth-3.dll").getFullPathName();
        return LoadLibraryExW(path.toWideCharPointer(), nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }

    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)>
        library { openLibrary(), FreeLibrary };

    template <typename Function>
    Function resolve(const char* name) const
    {
        // Windows specifies GetProcAddress for obtaining a function pointer of the exported type.
        return reinterpret_cast<Function>(GetProcAddress(library.get(), name));
    }

    #define FLUID_ENGINE_FUNCTIONS(X) \
        X(new_fluid_settings) X(delete_fluid_settings) \
        X(fluid_settings_setnum) X(fluid_settings_setint) \
        X(new_fluid_synth) X(delete_fluid_synth) \
        X(fluid_synth_sfload) X(fluid_synth_get_sfont_by_id) \
        X(fluid_sfont_iteration_start) X(fluid_sfont_iteration_next) \
        X(fluid_preset_get_banknum) X(fluid_preset_get_num) X(fluid_preset_get_name) \
        X(fluid_synth_program_select) X(fluid_synth_write_float) \
        X(fluid_synth_noteoff) X(fluid_synth_noteon) X(fluid_synth_cc) \
        X(fluid_synth_pitch_bend) X(fluid_synth_all_sounds_off)

    #define DECLARE_FLUID_FUNCTION(name) decltype(&::name) name = nullptr;
    FLUID_ENGINE_FUNCTIONS(DECLARE_FLUID_FUNCTION)
    #undef DECLARE_FLUID_FUNCTION

    bool resolveFunctions()
    {
        if (library == nullptr)
            return false;

        #define RESOLVE_FLUID_FUNCTION(name) name = resolve<decltype(name)>(#name);
        FLUID_ENGINE_FUNCTIONS(RESOLVE_FLUID_FUNCTION)
        #undef RESOLVE_FLUID_FUNCTION
        #define FLUID_FUNCTION_PRESENT(name) && name != nullptr
        return true FLUID_ENGINE_FUNCTIONS(FLUID_FUNCTION_PRESENT);
        #undef FLUID_FUNCTION_PRESENT
    }
    #undef FLUID_ENGINE_FUNCTIONS

    fluid_settings_t* settings = nullptr;
    fluid_synth_t* handle = nullptr;
    int soundFontId = FLUID_FAILED;

    ~Synth()
    {
        if (handle != nullptr)
            delete_fluid_synth(handle);
        if (settings != nullptr)
            delete_fluid_settings(settings);
    }
};

SoundFontEngine::SoundFontEngine(double sampleRateToUse) : sampleRate(sampleRateToUse) {}
SoundFontEngine::~SoundFontEngine() = default;

bool SoundFontEngine::load(const juce::File& file, std::optional<uint32_t> preferredPreset, juce::String& error)
{
    if (!file.hasFileExtension("sf2;sf3") || !file.existsAsFile())
    {
        error = "Choose an existing SF2 or SF3 file.";
        return false;
    }

    auto engine = std::make_unique<Synth>();
    if (!engine->resolveFunctions())
    {
        error = "Could not load the bundled FluidSynth runtime.";
        return false;
    }

    engine->settings = engine->new_fluid_settings();
    if (engine->settings == nullptr
        || engine->fluid_settings_setnum(engine->settings, "synth.sample-rate", sampleRate) != FLUID_OK
        || engine->fluid_settings_setint(engine->settings, "synth.threadsafe-api", 0) != FLUID_OK)
    {
        error = "Could not configure the synthesizer at this sample rate.";
        return false;
    }

    engine->handle = engine->new_fluid_synth(engine->settings);
    if (engine->handle == nullptr)
    {
        error = "Could not create the synthesizer.";
        return false;
    }

    engine->soundFontId = engine->fluid_synth_sfload(engine->handle, file.getFullPathName().toRawUTF8(), 0);
    auto* soundFont = engine->soundFontId == FLUID_FAILED ? nullptr
        : engine->fluid_synth_get_sfont_by_id(engine->handle, engine->soundFontId);
    if (soundFont == nullptr)
    {
        error = "Could not read this SoundFont.";
        return false;
    }

    // Prefer GM bank 0 / program 0. A custom bank may only contain other presets.
    engine->fluid_sfont_iteration_start(soundFont);
    auto entries = std::make_shared<std::vector<SoundFontPreset>>();
    while (auto* preset = engine->fluid_sfont_iteration_next(soundFont))
    {
        const auto candidateBank = engine->fluid_preset_get_banknum(preset);
        const auto candidateProgram = engine->fluid_preset_get_num(preset);
        if (juce::isPositiveAndBelow(candidateBank, 65536) && juce::isPositiveAndBelow(candidateProgram, 128))
            entries->push_back({ candidateBank, candidateProgram,
                                 juce::String::fromUTF8(engine->fluid_preset_get_name(preset)) });
    }

    if (entries->empty())
    {
        error = "This SoundFont has no presets.";
        return false;
    }

    std::stable_sort(entries->begin(), entries->end(),
                     [](const auto& a, const auto& b) { return a.key() < b.key(); });
    entries->erase(std::unique(entries->begin(), entries->end(),
                               [](const auto& a, const auto& b) { return a.key() == b.key(); }), entries->end());
    const auto preferred = std::find_if(entries->begin(), entries->end(),
                                        [&](const auto& preset) { return preset.key() == preferredPreset; });

    synth = std::move(engine);
    if (!selectPreset(preferred != entries->end() ? preferred->key() : entries->front().key()))
    {
        error = "Could not activate the selected preset.";
        return false;
    }

    presets = std::move(entries);
    return true;
}

bool SoundFontEngine::selectPreset(uint32_t key)
{
    for (int channel = 0; channel < 16; ++channel)
    {
        if (synth->fluid_synth_program_select(synth->handle, channel, synth->soundFontId,
                                             static_cast<int>(key >> 16), static_cast<int>(key & 0xffff)) != FLUID_OK)
            return false;
    }
    selectedKey = key;
    return true;
}

void SoundFontEngine::render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi)
{
    if (synth == nullptr)
        return;

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    const auto numSamples = audio.getNumSamples();
    int position = 0;
    const auto renderUpTo = [&](int end)
    {
        if (end > position)
        {
            synth->fluid_synth_write_float(synth->handle, end - position, left, position, 1, right, position, 1);
            position = end;
        }
    };

    for (const auto event : midi)
    {
        if (event.samplePosition >= numSamples)
            break;

        renderUpTo(event.samplePosition);
        handleMidi(event);
    }
    renderUpTo(numSamples);
}

void SoundFontEngine::handleMidi(const juce::MidiMessageMetadata& event)
{
    // Read the buffer in place so even long SysEx messages need no allocation.
    if (event.numBytes != 3)
        return;

    const auto* data = event.data;
    const int channel = data[0] & 0x0f;
    const int first = data[1] & 0x7f;
    const int second = data[2] & 0x7f;
    auto* handle = synth->handle;

    switch (data[0] & 0xf0)
    {
        case 0x80: synth->fluid_synth_noteoff(handle, channel, first); break;
        case 0x90:
            if (second == 0)
                synth->fluid_synth_noteoff(handle, channel, first);
            else
                synth->fluid_synth_noteon(handle, channel, first, second);
            break;
        case 0xb0: synth->fluid_synth_cc(handle, channel, first, second); break;
        case 0xe0: synth->fluid_synth_pitch_bend(handle, channel, first | (second << 7)); break;
        default: break;
    }
}

void SoundFontEngine::reset()
{
    if (synth == nullptr)
        return;

    for (int channel = 0; channel < 16; ++channel)
    {
        synth->fluid_synth_all_sounds_off(synth->handle, channel);
        synth->fluid_synth_cc(synth->handle, channel, 121, 0);
    }
}
