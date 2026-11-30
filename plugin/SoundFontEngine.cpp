// SPDX-License-Identifier: AGPL-3.0-only
#include "SoundFontEngine.h"
#include <fluidsynth.h>
#include <Windows.h>
#include <map>
#include <mutex>
#include <tuple>

namespace
{
// Only repair the outer size when the three SoundFont lists span the entire file.
bool needsRiffSizeRepair(const juce::File& file)
{
    juce::FileInputStream input(file);
    const auto length = input.getTotalLength();
    if (!input.openedOk() || length < 12 || length - 8 > UINT32_MAX)
        return false;

    char tag[4];
    const auto matches = [&](const char* expected)
    {
        return input.read(tag, 4) == 4 && std::memcmp(tag, expected, 4) == 0;
    };
    if (!matches("RIFF") || static_cast<uint32_t>(input.readInt()) == length - 8 || !matches("sfbk"))
        return false;
    for (const char* kind : { "INFO", "sdta", "pdta" })
    {
        if (!matches("LIST"))
            return false;
        const auto size = static_cast<uint32_t>(input.readInt());
        const auto end = input.getPosition() + size + (size & 1u);
        if (size < 4 || end > length || !matches(kind) || !input.setPosition(end))
            return false;
    }
    return input.getPosition() == length;
}

using RepairKey = std::tuple<juce::File, juce::int64, juce::int64>;

RepairKey repairKey(const juce::File& file)
{
    return { file, file.getSize(), file.getLastModificationTime().toMilliseconds() };
}

struct SharedRepair
{
    std::mutex loadMutex;
    std::unique_ptr<juce::TemporaryFile> copy;

    // Called under loadMutex. Publish only a finished copy so failed repairs can be retried.
    bool prepare(const RepairKey& key, juce::String& error)
    {
        if (copy) return true;
        const auto& source = std::get<0>(key);
        auto temp = std::make_unique<juce::TemporaryFile>(source.getFileExtension());
        const auto& file = temp->getFile();
        if (!source.copyFileTo(file) || file.getSize() != std::get<1>(key) || repairKey(source) != key)
        {
            error = "Could not copy the current SoundFont for RIFF size repair.";
            return false;
        }
        {
            juce::FileOutputStream output(file);
            if (!output.openedOk() || !output.setPosition(4)
                || !output.writeInt(static_cast<int>(file.getSize() - 8)))
            {
                error = "Could not repair the temporary SoundFont header.";
                return false;
            }
            output.flush();
            if (output.getStatus().failed())
            {
                error = output.getStatus().getErrorMessage();
                return false;
            }
        }
        copy = std::move(temp);
        return true;
    }
};

std::shared_ptr<SharedRepair> acquireRepair(const RepairKey& key)
{
    static std::mutex mutex;
    static std::map<RepairKey, std::weak_ptr<SharedRepair>> repairs;
    std::lock_guard lock(mutex);
    for (auto it = repairs.begin(); it != repairs.end();)
        if (it->second.expired()) it = repairs.erase(it);
        else ++it;

    auto& slot = repairs[key];
    if (auto existing = slot.lock()) return existing;
    auto repair = std::make_shared<SharedRepair>();
    slot = repair;
    return repair;
}

InstrumentFamily classifyPreset(const SoundFontPreset& preset, bool useGmFallback)
{
    const auto contains = [&](std::initializer_list<const char*> terms)
    {
        return std::any_of(terms.begin(), terms.end(),
                           [&](const char* term) { return preset.name.containsIgnoreCase(term); });
    };
    if (preset.drumKit || preset.name.startsWithIgnoreCase("harp")
        || contains({ "pizz", "tremolo strings", "harpsichord" }))
        return InstrumentFamily::other;
    if (contains({ "lead" }) || (useGmFallback && preset.bank == 0 && preset.program >= 80 && preset.program <= 87))
        return InstrumentFamily::synthLead;
    if (contains({ "piano", "pianoforte" }))
        return InstrumentFamily::piano;
    if (contains({ "guitar" }))
        return InstrumentFamily::guitar;
    if (contains({ "violin", "viola", "cello", "contrabass", "fiddle", "strings" }))
        return InstrumentFamily::strings;
    if (contains({ "flute", "sax", "clarinet", "oboe", "bassoon", "trumpet", "trombone", "horn", "tuba", "brass" }))
        return InstrumentFamily::winds;

    if (useGmFallback && preset.bank == 0)
    {
        const int program = preset.program;
        if (program <= 5)
            return InstrumentFamily::piano;
        if (program >= 24 && program <= 31)
            return InstrumentFamily::guitar;
        if ((program >= 40 && program <= 43) || (program >= 48 && program <= 51))
            return InstrumentFamily::strings;
        if (program >= 56 && program <= 79)
            return InstrumentFamily::winds;
    }
    return InstrumentFamily::other;
}
}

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
        X(fluid_synth_start) X(fluid_synth_get_voicelist) X(fluid_voice_gen_get) X(fluid_voice_get_actual_key) \
        X(fluid_voice_get_id) X(fluid_voice_get_key) X(fluid_voice_get_channel) X(fluid_voice_is_on) \
        X(fluid_voice_gen_set) X(fluid_voice_update_param) X(fluid_voice_is_playing) X(fluid_synth_get_polyphony) X(fluid_synth_get_active_voice_count) \
        X(fluid_synth_noteoff) X(fluid_synth_noteon) X(fluid_synth_cc) \
        X(fluid_synth_set_gen) X(fluid_synth_pitch_bend) X(fluid_synth_all_sounds_off)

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

    std::shared_ptr<SharedRepair> repaired;
    fluid_settings_t* settings = nullptr;
    fluid_synth_t* handle = nullptr;
    int soundFontId = FLUID_FAILED;

    struct LeadVoice
    {
        fluid_voice_t* voice;
        unsigned id;
        int64_t start;
        float cutoff, resonance;
    };
    std::vector<fluid_voice_t*> voiceList;
    std::vector<LeadVoice> attacks;
    int leadStrength = 0;
    int64_t clock = 0, nextUpdate = 0;

    void noteOn(int channel, int key, int velocity)
    {
        if (fluid_synth_noteon(handle, channel, key, velocity) != FLUID_OK || leadStrength == 0) return;
        fluid_synth_get_voicelist(handle, voiceList.data(), static_cast<int>(voiceList.size()), -1);
        for (auto* voice : voiceList)
        {
            if (!voice) break;
            if (!fluid_voice_is_on(voice) || fluid_voice_get_channel(voice) != channel
                || fluid_voice_get_key(voice) != key) continue;
            auto slot = std::find_if(attacks.begin(), attacks.end(),
                [voice](const LeadVoice& attack) { return attack.voice == voice; });
            const auto id = fluid_voice_get_id(voice);
            if (slot != attacks.end() && slot->id == id) continue;
            LeadVoice attack { voice, id, clock, fluid_voice_gen_get(voice, GEN_FILTERFC),
                                fluid_voice_gen_get(voice, GEN_FILTERQ) };
            if (slot == attacks.end()) attacks.push_back(attack);
            else *slot = attack;
        }
        nextUpdate = clock;
    }

    void updateAttacks(double rate)
    {
        attacks.erase(std::remove_if(attacks.begin(), attacks.end(), [&](const LeadVoice& attack)
        {
            auto* voice = attack.voice;
            if (fluid_voice_get_id(voice) != attack.id || !fluid_voice_is_playing(voice)) return true;
            const float progress = std::min(1.0f, static_cast<float>((clock - attack.start) / (rate * leadAttackSeconds)));
            const float depth = leadAttackShape(progress, leadStrength);
            // Open darker filters. For already-open filters, place a resonant peak in the presence range.
            const float peak = std::min(attack.cutoff + 4200.0f, 11500.0f - 600.0f * progress);
            fluid_voice_gen_set(voice, GEN_FILTERFC, attack.cutoff + depth * (peak - attack.cutoff));
            fluid_voice_gen_set(voice, GEN_FILTERQ, attack.resonance + depth * 225.0f);
            fluid_voice_update_param(voice, GEN_FILTERFC);
            fluid_voice_update_param(voice, GEN_FILTERQ);
            return depth == 0;
        }), attacks.end());
        // Leaving a synth API call flushes queued voice parameter updates to the renderer.
        fluid_synth_get_active_voice_count(handle);
        nextUpdate = clock + 64;
    }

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
        || engine->fluid_settings_setint(engine->settings, "synth.midi-channels", 32) != FLUID_OK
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

    {
        juce::File loadFile = file;
        std::unique_lock<std::mutex> loadLock;
        if (needsRiffSizeRepair(file))
        {
            const auto key = repairKey(file);
            engine->repaired = acquireRepair(key);
            // Serialise sfload for this copy too: concurrent cache misses in FluidSynth
            // can otherwise allocate duplicate waveforms during project restoration.
            loadLock = std::unique_lock(engine->repaired->loadMutex);
            if (!engine->repaired->prepare(key, error)) return false;
            loadFile = engine->repaired->copy->getFile();
        }
        engine->soundFontId = engine->fluid_synth_sfload(engine->handle, loadFile.getFullPathName().toRawUTF8(), 0);
    }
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
        {
            SoundFontPreset entry { candidateBank, candidateProgram,
                                    juce::String::fromUTF8(engine->fluid_preset_get_name(preset)) };
            // Probe one audition voice on the load worker before publishing this engine.
            // The unique ID excludes voices from earlier presets.
            const int id = static_cast<int>(entries->size()) + 1;
            if (engine->fluid_synth_start(engine->handle, id, preset, 0, 16, auditionKey, auditionVelocity) == FLUID_OK)
            {
                fluid_voice_t* voice = nullptr;
                engine->fluid_synth_get_voicelist(engine->handle, &voice, 1, id);
                if (voice)
                {
                    const auto gen = [&](int generator) { return engine->fluid_voice_gen_get(voice, generator); };
                    const float keyDistance = 60.0f - engine->fluid_voice_get_actual_key(voice);
                    entry.envelope = VolumeEnvelope {
                        gen(GEN_VOLENVDELAY), gen(GEN_VOLENVATTACK),
                        gen(GEN_VOLENVHOLD) + keyDistance * gen(GEN_KEYTOVOLENVHOLD),
                        gen(GEN_VOLENVDECAY) + keyDistance * gen(GEN_KEYTOVOLENVDECAY),
                        gen(GEN_VOLENVSUSTAIN), gen(GEN_VOLENVRELEASE) };
                }
            }
            engine->fluid_synth_all_sounds_off(engine->handle, 16);
            float silence[128];
            engine->fluid_synth_write_float(engine->handle, 64, silence, 0, 2, silence, 1, 2);
            entries->push_back(std::move(entry));
        }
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
    for (auto& entry : *entries)
    {
        entry.drumKit = entry.bank == 128;
        if (entry.bank == 127)
        {
            const auto name = entry.name.trim();
            const auto* drum = findPreset(*entries, (128u << 16) | static_cast<uint32_t>(entry.program));
            entry.drumKit = name.containsIgnoreCase("drum kit") || name.endsWithIgnoreCase(" kit")
                || (drum && name.isNotEmpty() && (drum->name.trim().equalsIgnoreCase(name)
                    || drum->name.trim().equalsIgnoreCase(name + " Set")));
        }
        entry.family = classifyPreset(entry, entries->size() > 1);
    }

    engine->voiceList.resize(engine->fluid_synth_get_polyphony(engine->handle));
    engine->attacks.reserve(engine->voiceList.size());
    synth = std::move(engine);
    presets = entries;
    const auto* preferred = preferredPreset ? findPreset(*entries, *preferredPreset) : nullptr;
    if (!selectPreset(preferred ? preferred->key() : entries->front().key()))
    {
        error = "Could not activate the selected preset.";
        return false;
    }

    return true;
}

const SoundFontPreset* findPreset(const std::vector<SoundFontPreset>& presets, uint32_t key)
{
    const auto entry = std::lower_bound(presets.begin(), presets.end(), key,
                                       [](const auto& preset, uint32_t value) { return preset.key() < value; });
    return entry != presets.end() && entry->key() == key ? &*entry : nullptr;
}

bool SoundFontEngine::selectPreset(uint32_t key)
{
    const auto* entry = findPreset(*presets, key);
    if (entry == nullptr)
        return false;

    for (int channel = 0; channel <= 16; ++channel)
    {
        if (synth->fluid_synth_program_select(synth->handle, channel, synth->soundFontId,
                                             static_cast<int>(key >> 16), static_cast<int>(key & 0xffff)) != FLUID_OK)
            return false;
    }
    for (int channel = 0; channel < 16; ++channel)
        releasePedal(channel);
    synth->fluid_synth_all_sounds_off(synth->handle, 16);
    previewCount = previewIndex = 0;
    detectedFamily = activeFamily = entry->family;
    selectedKey = key;
    performance.setFamily(entry->family);
    return true;
}

void SoundFontEngine::stopAudition()
{
    previewCount = previewIndex = previewPosition = 0;
    if (synth) synth->fluid_synth_all_sounds_off(synth->handle, 16);
}

void SoundFontEngine::audition(bool assist, PerformanceSettings settings)
{
    stopAudition();
    const auto family = assist ? settings.familyFor(detectedFamily) : InstrumentFamily::other;
    const auto add = [&](int ms, int pitch, int velocity)
    {
        previewEvents[previewCount++] = { juce::roundToInt(ms * sampleRate / 1000), pitch, velocity };
    };
    if (family == InstrumentFamily::piano)
    {
        const int hold = pianoHoldSamples(1000, settings);
        for (int pitch : {60, 64, 67}) { add(0, pitch, 80); add(std::min(600, 450 + hold), pitch, 0); }
        for (int pitch : {65, 69, 72}) { add(600, pitch, 80); add(1050 + hold, pitch, 0); }
    }
    else if (family == InstrumentFamily::other || family == InstrumentFamily::synthLead)
    {
        add(0, auditionKey, auditionVelocity);
        add(650, auditionKey, 0);
    }
    else
    {
        PerformanceShaper demo;
        demo.setFamily(family);
        demo.beginBlock(settings, 1000, std::nullopt);
        if (family == InstrumentFamily::guitar)
        {
            const auto& chord = AssistExample::guitar;
            demo.beginChord(0, chord.front(), chord.back(), 0);
            for (int pitch : chord)
            {
                if (auto n = demo.noteOn(0, 0, pitch, 80)) add(0, pitch, n->velocity);
                add(550, pitch, 0);
            }
            while (auto n = demo.takeBefore(550)) add(static_cast<int>(n->when), n->pitch, n->velocity);
        }
        else
        {
            const auto& notes = family == InstrumentFamily::strings ? AssistExample::strings : AssistExample::winds;
            for (size_t i = 0; i < notes.size(); ++i)
            {
                const auto& n = notes[i];
                if (i && notes[i-1].end <= n.start) demo.noteOff(notes[i-1].end, 0, notes[i-1].pitch);
                demo.beginChord(0, n.pitch, n.pitch, n.start);
                add(n.start, n.pitch, demo.noteOn(n.start, 0, n.pitch, 80)->velocity);
                add(n.end, n.pitch, 0);
                if (i && notes[i-1].end > n.start) demo.noteOff(notes[i-1].end, 0, notes[i-1].pitch);
            }
        }
    }
    std::sort(previewEvents.begin(), previewEvents.begin() + previewCount,
              [](auto a, auto b) { return a.sample < b.sample; });
}

void SoundFontEngine::releasePedal(int channel)
{
    auto& pedal = pedals[channel];
    if (pedal.down)
        synth->fluid_synth_cc(synth->handle, channel, 64, 0);
    pedal.down = false;
    pedal.release = -1;
}

void SoundFontEngine::render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi,
                             PerformanceSettings settings, std::optional<PerformanceBeat> beat)
{
    if (synth == nullptr)
        return;

    const auto family = settings.familyFor(detectedFamily);
    const int leadStrength = family == InstrumentFamily::synthLead ? settings.strength : 0;
    if (leadStrength != synth->leadStrength) synth->nextUpdate = synth->clock;
    synth->leadStrength = leadStrength;
    if (activeFamily != family)
    {
        for (int ch = 0; ch < 16; ++ch) releasePedal(ch);
        activeFamily = family;
        performance.setFamily(family);
    }
    if (settings.brightness != lastBrightness || settings.release != lastRelease
        || settings.attack != lastAttack || settings.decay != lastDecay || settings.sustain != lastSustain)
    {
        for (int ch = 0; ch <= 16; ++ch)
        {
            synth->fluid_synth_set_gen(synth->handle, ch, GEN_FILTERFC, settings.brightness * 36.0f);
            synth->fluid_synth_set_gen(synth->handle, ch, GEN_VOLENVATTACK, settings.attack * 24.0f);
            synth->fluid_synth_set_gen(synth->handle, ch, GEN_VOLENVDECAY, settings.decay * 24.0f);
            synth->fluid_synth_set_gen(synth->handle, ch, GEN_VOLENVSUSTAIN, -settings.sustain * 2.4f);
            synth->fluid_synth_set_gen(synth->handle, ch, GEN_VOLENVRELEASE, settings.release * 24.0f);
        }
        lastBrightness = settings.brightness;
        lastRelease = settings.release;
        lastAttack = settings.attack;
        lastDecay = settings.decay;
        lastSustain = settings.sustain;
    }
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    const auto numSamples = audio.getNumSamples();
    holdSamples = activeFamily == InstrumentFamily::piano ? pianoHoldSamples(sampleRate, settings) : 0;
    if (activeFamily == InstrumentFamily::piano && holdSamples == 0)
        for (int channel = 0; channel < 16; ++channel)
            releasePedal(channel);
    int position = 0;
    const auto renderUpTo = [&](int end)
    {
        while (end > position)
        {
            int length = end - position;
            if (previewIndex < previewCount)
            {
                const auto& event = previewEvents[previewIndex];
                if (event.sample == previewPosition)
                {
                    if (event.velocity) synth->noteOn(16, event.pitch, event.velocity);
                    else synth->fluid_synth_noteoff(synth->handle, 16, event.pitch);
                    ++previewIndex;
                    continue;
                }
                length = std::min(length, event.sample - previewPosition);

            }
            if (!synth->attacks.empty() && synth->clock >= synth->nextUpdate)
                synth->updateAttacks(sampleRate);
            if (!synth->attacks.empty())
                length = std::min(length, static_cast<int>(synth->nextUpdate - synth->clock));
            if (previewIndex < previewCount) previewPosition += length;
            synth->clock += length;
            synth->fluid_synth_write_float(synth->handle, length, left, position, 1, right, position, 1);
            position += length;
        }
    };

    const auto renderPedalsTo = [&](int end)
    {
        if (holdSamples > 0)
        {
            while (true)
            {
                int64_t next = pedalClock + end;
                for (const auto& pedal : pedals)
                    if (pedal.release >= 0)
                        next = std::min(next, pedal.release);
                if (next == pedalClock + end)
                    break;
                renderUpTo(static_cast<int>(next - pedalClock));
                for (int channel = 0; channel < 16; ++channel)
                    if (pedals[channel].release == next)
                        releasePedal(channel);
            }
        }
        renderUpTo(end);
    };

    performance.beginBlock(settings, sampleRate, beat);
    const auto renderQueued = [&](int before)
    {
        while (const auto note = performance.takeBefore(before))
        {
            renderUpTo(performance.sampleOffset(*note));
            synth->noteOn(note->channel, note->pitch, note->velocity);
        }
    };

    const auto end = midi.end();
    auto cursor = midi.begin();
    while (cursor != end)
    {
        const auto event = *cursor;
        if (event.samplePosition >= numSamples)
            break;

        const auto sample = std::max(0, event.samplePosition);
        renderQueued(sample);
        renderPedalsTo(sample);
        if (performance.analysesChords())
            analyseChords(cursor, end, event.samplePosition);

        do
        {
            handleMidi(*cursor, sample);
            ++cursor;
        }
        while (cursor != end && (*cursor).samplePosition == event.samplePosition);
    }
    renderQueued(numSamples);
    renderPedalsTo(numSamples);
    const float gain = juce::Decibels::decibelsToGain(static_cast<float>(settings.volumeDb));
    if (outputGain != gain || gain != 1.0f)
        for (int ch = 0; ch < 2; ++ch)
            audio.applyGainRamp(ch, 0, numSamples, outputGain, gain);
    outputGain = gain;
    pedalClock += numSamples;
    performance.endBlock(numSamples);
}

void SoundFontEngine::analyseChords(juce::MidiBufferIterator cursor, juce::MidiBufferIterator end, int sample)
{
    std::array<int, 16> lows, highs;
    lows.fill(128);
    highs.fill(-1);
    for (; cursor != end && (*cursor).samplePosition == sample; ++cursor)
    {
        const auto event = *cursor;
        if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0x90 && (event.data[2] & 0x7f) != 0)
        {
            const auto channel = static_cast<size_t>(event.data[0] & 0x0f);
            const int pitch = event.data[1] & 0x7f;
            lows[channel] = std::min(lows[channel], pitch);
            highs[channel] = std::max(highs[channel], pitch);
        }
    }

    for (size_t channel = 0; channel < lows.size(); ++channel)
        if (highs[channel] >= 0)
        {
            if (holdSamples > 0 && !pedals[channel].manual)
            {
                releasePedal(static_cast<int>(channel));
                if (highs[channel] > lows[channel])
                {
                    synth->fluid_synth_cc(synth->handle, static_cast<int>(channel), 64, 127);
                    pedals[channel].down = true;
                }
            }
            performance.beginChord(static_cast<int>(channel), lows[channel], highs[channel], std::max(0, sample));
        }
}

void SoundFontEngine::handleMidi(const juce::MidiMessageMetadata& event, int sample)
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
        case 0x80:
        case 0x90:
            if ((data[0] & 0xf0) == 0x80 || second == 0)
            {
                if (pedals[channel].down)
                    pedals[channel].release = pedalClock + sample + holdSamples;
                performance.noteOff(sample, channel, first);
                synth->fluid_synth_noteoff(handle, channel, first);
            }
            else if (const auto note = performance.noteOn(sample, channel, first, second))
            {
                synth->noteOn(channel, first, note->velocity);
            }
            break;
        case 0xb0:
            if (first == 121)
                lastBrightness = lastRelease = -101;
            if (first == 64)
            {
                pedals[channel] = {};
                pedals[channel].manual = true;
            }
            if (first == 120 || first == 121 || first == 123)
                releasePedal(channel);
            if (first == 120 || first == 123)
                performance.clearChannel(channel);
            synth->fluid_synth_cc(handle, channel, first, second);
            break;
        case 0xe0: synth->fluid_synth_pitch_bend(handle, channel, first | (second << 7)); break;
        default: break;
    }
}

void SoundFontEngine::reset()
{
    lastBrightness = lastRelease = -101;
    pedals = {};
    pedalClock = 0;
    previewCount = previewIndex = 0;
    performance.reset();
    if (synth == nullptr)
        return;

    for (int channel = 0; channel <= 16; ++channel)
    {
        synth->fluid_synth_all_sounds_off(synth->handle, channel);
        synth->fluid_synth_cc(synth->handle, channel, 121, 0);
    }
}
