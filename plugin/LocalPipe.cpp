// SPDX-License-Identifier: AGPL-3.0-only
#include "LocalPipe.h"
#include "PluginProcessor.h"
#include <Windows.h>
#include <sddl.h>

namespace
{
constexpr DWORD maxRequestBytes = 32768;
constexpr DWORD maxReplyBytes = 8 * 1024 * 1024;

struct Handle
{
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { if (value != nullptr && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    HANDLE value;
};

PSECURITY_DESCRIPTOR makePipeSecurity()
{
    HANDLE processToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &processToken))
        return nullptr;
    const Handle token(processToken);
    DWORD bytes = 0;
    GetTokenInformation(token.value, TokenUser, nullptr, 0, &bytes);
    std::vector<std::byte> buffer(bytes);
    if (bytes == 0 || !GetTokenInformation(token.value, TokenUser, buffer.data(), bytes, &bytes))
        return nullptr;

    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(buffer.data())->User.Sid, &sid))
        return nullptr;
    const auto sddl = juce::String("D:P(A;;GA;;;") + juce::String(sid) + ")";
    LocalFree(sid);

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.toWideCharPointer(), SDDL_REVISION_1,
                                                         &descriptor, nullptr);
    return descriptor;
}

bool finishIo(HANDLE pipe, OVERLAPPED& io, HANDLE stop, BOOL completed, DWORD& bytes, DWORD timeout)
{
    if (completed)
        return true;
    if (GetLastError() != ERROR_IO_PENDING)
        return false;

    const HANDLE events[] { stop, io.hEvent };
    if (WaitForMultipleObjects(2, events, FALSE, timeout) == WAIT_OBJECT_0 + 1)
        return GetOverlappedResult(pipe, &io, &bytes, FALSE) != FALSE;

    CancelIoEx(pipe, &io);
    GetOverlappedResult(pipe, &io, &bytes, TRUE);
    return false;
}

juce::var failure(const juce::String& message)
{
    auto result = juce::DynamicObject::Ptr(new juce::DynamicObject());
    result->setProperty("success", false);
    result->setProperty("error", message);
    return result.get();
}

juce::var describePreset(const SoundFontPreset& entry)
{
    auto result = juce::DynamicObject::Ptr(new juce::DynamicObject());
    result->setProperty("drum_kit", entry.drumKit);
    result->setProperty("name", entry.name);
    result->setProperty("bank", entry.bank);
    result->setProperty("program", entry.program);
    result->setProperty("preset_id", juce::String(entry.bank) + ":" + juce::String(entry.program));
    return result.get();
}

constexpr const char* profileNames[] = { "auto", "none", "piano", "strings", "winds", "guitar" };
struct SettingField
{
    const char* name;
    int PerformanceSettings::*member;
    int minimum, maximum;
};
constexpr SettingField settingFields[] = {
    { "auto_feel", &PerformanceSettings::strength, 0, 100 },
    { "brightness", &PerformanceSettings::brightness, -100, 100 },
    { "release", &PerformanceSettings::release, -100, 100 },
    { "volume_db", &PerformanceSettings::volumeDb, -24, 12 },
    { "attack", &PerformanceSettings::attack, -100, 100 },
    { "decay", &PerformanceSettings::decay, -100, 100 },
    { "sustain", &PerformanceSettings::sustain, -100, 100 }
};

juce::var describeSettings(const PerformanceSettings& settings)
{
    auto result = juce::DynamicObject::Ptr(new juce::DynamicObject());
    for (const auto& field : settingFields)
        result->setProperty(field.name, settings.*field.member);
    result->setProperty("profile", profileNames[settings.profile]);
    return result.get();
}

bool localSoundFontPath(const juce::String& path)
{
    if (path.length() < 4 || !juce::CharacterFunctions::isLetter(path[0]) || path[1] != ':'
        || (path[2] != '\\' && path[2] != '/') || path.substring(2).containsChar(':'))
        return false;
    const auto drive = path.substring(0, 2) + "\\";
    const auto driveType = GetDriveTypeW(drive.toWideCharPointer());
    return (driveType == DRIVE_FIXED || driveType == DRIVE_REMOVABLE || driveType == DRIVE_RAMDISK)
        && (path.endsWithIgnoreCase(".sf2") || path.endsWithIgnoreCase(".sf3"));
}

juce::var parseRequest(const char* data, int size)
{
    if (std::memchr(data, 0, static_cast<size_t>(size)) != nullptr
        || !juce::CharPointer_UTF8::isValidString(data, size))
        return {};

    // Requests contain only scalar properties. Reject nested JSON before recursive parsing.
    bool quoted = false;
    bool escaped = false;
    int depth = 0;
    for (const char ch : std::string_view(data, static_cast<size_t>(size)))
    {
        if (quoted)
        {
            if (!escaped && ch == '"')
                quoted = false;
            escaped = !escaped && ch == '\\';
        }
        else if (ch == '"')
        {
            quoted = true;
        }
        else if (ch == '[' || ch == ']' || (ch == '{' && ++depth > 1) || (ch == '}' && --depth < 0))
        {
            return {};
        }
    }
    return juce::JSON::parse(juce::String::fromUTF8(data, size));
}
}

LocalPipe::LocalPipe(SoundFontProcessor& processor) : instrument(processor)
{
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stopEvent != nullptr)
        worker = std::thread([this] { run(); });
}

LocalPipe::~LocalPipe()
{
    if (stopEvent != nullptr)
    {
        SetEvent(stopEvent);
        if (worker.joinable())
            worker.join();
        CloseHandle(stopEvent);
    }
}

void LocalPipe::run()
{
    const auto name = juce::String("\\\\.\\pipe\\SoundFontMCP.v1.") + instanceId;
    const auto security = makePipeSecurity();
    if (security == nullptr)
        return;
    SECURITY_ATTRIBUTES attributes { sizeof(SECURITY_ATTRIBUTES), security, FALSE };
    const Handle pipe(CreateNamedPipeW(name.toWideCharPointer(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS, 1,
        65536, maxRequestBytes, 0, &attributes));
    LocalFree(security);
    const Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (pipe.value == INVALID_HANDLE_VALUE || event.value == nullptr)
        return;

    std::array<char, maxRequestBytes> buffer {};
    available.store(true);
    while (WaitForSingleObject(stopEvent, 0) == WAIT_TIMEOUT)
    {
        OVERLAPPED io {};
        io.hEvent = event.value;
        ResetEvent(event.value);
        DWORD bytes = 0;
        const BOOL connected = ConnectNamedPipe(pipe.value, &io);
        if (!connected)
        {
            const auto error = GetLastError();
            if (error == ERROR_NO_DATA)
            {
                DisconnectNamedPipe(pipe.value);
                continue;
            }
            if (error != ERROR_PIPE_CONNECTED && !finishIo(pipe.value, io, stopEvent, FALSE, bytes, INFINITE))
                break;
        }

        ResetEvent(event.value);
        const auto read = ReadFile(pipe.value, buffer.data(), maxRequestBytes, &bytes, &io);
        if (finishIo(pipe.value, io, stopEvent, read, bytes, 2000) && bytes != 0)
        {
            const auto request = parseRequest(buffer.data(), static_cast<int>(bytes));
            auto reply = juce::JSON::toString(dispatch(request), true);
            if (reply.getNumBytesAsUTF8() > maxReplyBytes)
                reply = juce::JSON::toString(failure("Preset list exceeds the response limit."), true);
            ResetEvent(event.value);
            const auto wrote = WriteFile(pipe.value, reply.toRawUTF8(),
                                         static_cast<DWORD>(reply.getNumBytesAsUTF8()), &bytes, &io);
            finishIo(pipe.value, io, stopEvent, wrote, bytes, 2000);
            // The client owns the connection and closes it after reading the response.
            // An outstanding read also lets the stop event interrupt a stalled client.
            ResetEvent(event.value);
            const auto closed = ReadFile(pipe.value, buffer.data(), 1, &bytes, &io);
            finishIo(pipe.value, io, stopEvent, closed, bytes, 2000);
        }
        DisconnectNamedPipe(pipe.value);
    }
    available.store(false);
}

juce::var LocalPipe::dispatch(const juce::var& request)
{
    const auto* object = request.getDynamicObject();
    if (object == nullptr || !object->getProperty("instance_id").isString()
        || object->getProperty("instance_id").toString() != instanceId
        || !object->getProperty("method").isString())
        return failure("Invalid instance or request.");
    lastRequest.store(juce::Time::getMillisecondCounter());

    const auto method = object->getProperty("method").toString();
    if (method == "load_soundfont")
    {
        const auto& path = object->getProperty("file_path");
        if (!path.isString() || !localSoundFontPath(path.toString()))
            return failure("Use an absolute path to an SF2 or SF3 file on a local drive.");
        instrument.openSoundFont(juce::File(path.toString()));
        auto result = juce::DynamicObject::Ptr(new juce::DynamicObject());
        result->setProperty("instance_id", instanceId);
        result->setProperty("accepted", true);
        result->setProperty("load_status", "loading");
        return result.get();
    }

    PerformanceSettings saved, effective;
    const auto status = instrument.getSoundFontStatus(&saved, &effective);
    auto requestedSelection = status.selection;
    const auto selectionId = juce::String::toHexString(static_cast<juce::int64>(status.selection));
    if (method == "set_performance_settings" || method == "audition_preset")
    {
        if (object->getProperty("selection_id") != juce::var(selectionId))
            return failure("Selection changed. Read get_current_state again.");
        if (method == "audition_preset")
        {
            if (!instrument.requestAudition(status.selection)) return failure("Preset unavailable or changed.");
        }
        else
        {
            std::array<std::optional<int>, 8> patch {};
            for (size_t i = 0; i < std::size(settingFields); ++i)
            {
                const auto& field = settingFields[i];
                if (!object->hasProperty(field.name)) continue;
                const auto& value = object->getProperty(field.name);
                if (!value.isInt() || int(value) < field.minimum || int(value) > field.maximum)
                    return failure(juce::String("Invalid value for ") + field.name);
                patch[i] = int(value);
            }
            if (object->hasProperty("profile"))
            {
                const auto& profile = object->getProperty("profile");
                for (size_t i = 0; i < std::size(profileNames); ++i)
                    if (profile.isString() && profile.toString() == profileNames[i]) patch.back() = static_cast<int>(i);
                if (!patch.back()) return failure("Unknown profile.");
            }
            if (std::none_of(patch.begin(), patch.end(), [](auto& value) { return value.has_value(); }))
                return failure("Supply at least one setting.");
            if (!instrument.patchPerformance(status.selection, patch)) return failure("Preset unavailable or changed.");
        }
        auto reply = juce::DynamicObject::Ptr(new juce::DynamicObject());
        reply->setProperty("instance_id", instanceId);
        reply->setProperty("selection_id", selectionId);
        reply->setProperty("accepted", true);
        return reply.get();
    }
    if (method == "select_preset")
    {
        const auto& bank = object->getProperty("bank");
        const auto& program = object->getProperty("program");
        if (!bank.isInt() || !program.isInt() || !juce::isPositiveAndBelow(static_cast<int>(bank), 65536)
            || !juce::isPositiveAndBelow(static_cast<int>(program), 128))
            return failure("Invalid bank or program.");
        const auto key = SoundFontPreset { static_cast<int>(bank), static_cast<int>(program), {} }.key();
        if (!instrument.requestPreset(status.generation(), key))
            return failure("Preset unavailable or SoundFont loading.");
        requestedSelection = (static_cast<uint64_t>(status.generation()) << 32) | key;
    }
    else if (method != "get_current_state" && method != "get_presets")
    {
        return failure("Unknown method.");
    }

    const auto current = method == "select_preset" ? instrument.getSoundFontStatus() : status;
    if (method == "select_preset" && current.selection != requestedSelection)
        return failure("Preset selection was superseded.");
    auto result = juce::DynamicObject::Ptr(new juce::DynamicObject());
    result->setProperty("instance_id", instanceId);
    result->setProperty("plugin_name", instrument.getName());
    result->setProperty("connection", "available");
    result->setProperty("soundfont", current.fileName);
    result->setProperty("loading", current.loading);
    result->setProperty("error", current.error);
    const bool applied = instrument.hasAppliedSelection(current.selection);
    result->setProperty("preset_applied", applied);
    auto selected = juce::var();
    juce::Array<juce::var> presets;
    const auto query = object->getProperty("query").toString();
    if (current.presets)
    {
        if (const auto* entry = findPreset(*current.presets, current.presetKey()))
        {
            selected = describePreset(*entry);
            if (method == "get_current_state")
                result->setProperty("resolved_profile", profileNames[1 + static_cast<int>(effective.familyFor(entry->family))]);
        }
        if (method == "get_presets")
            for (const auto& entry : *current.presets)
            {
                if (object->hasProperty("bank") && entry.bank != int(object->getProperty("bank"))) continue;
                if (object->hasProperty("drum_kit") && entry.drumKit != bool(object->getProperty("drum_kit"))) continue;
                if (query.isNotEmpty() && !entry.name.containsIgnoreCase(query)) continue;
                presets.add(describePreset(entry));
            }
    }
    result->setProperty("preset", selected);
    result->setProperty("selection_id", juce::String::toHexString(static_cast<juce::int64>(current.selection)));
    if (method == "get_current_state")
    {
        result->setProperty("saved_settings", describeSettings(saved));
        result->setProperty("effective_settings", describeSettings(effective));
    }
    if (method == "get_presets")
        result->setProperty("presets", juce::var(std::move(presets)));
    if (method == "select_preset")
    {
        result->setProperty("accepted", true);
        result->setProperty("success", applied);
    }
    return result.get();
}
