#include "AudioDevices.hpp"

#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace mam::hardware {
namespace {
using Json = nlohmann::json;
constexpr UInt32 maximumPropertyBytes = 1024u * 1024u;

struct Property {
    AudioObjectID object;
    AudioObjectPropertySelector selector;
    AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal;
    const char* name;

    AudioObjectPropertyAddress address() const {
        return {selector, scope, kAudioObjectPropertyElementMain};
    }
};

const char* scopeName(AudioObjectPropertyScope scope) {
    if (scope == kAudioObjectPropertyScopeInput) return "input";
    if (scope == kAudioObjectPropertyScopeOutput) return "output";
    return "global";
}

void error(Json& errors, const Property& property, const char* operation,
           const char* reason, std::optional<OSStatus> status = std::nullopt) {
    errors.push_back({{"device_id", property.object}, {"property", property.name},
                      {"scope", scopeName(property.scope)}, {"operation", operation},
                      {"reason", reason},
                      {"os_status", status ? Json(*status) : Json(nullptr)}});
}

template <typename T>
std::optional<T> scalar(const Property& property, Json& errors) {
    static_assert(std::is_trivially_copyable_v<T>);
    T value{};
    UInt32 size = sizeof(T);
    const auto address = property.address();
    const OSStatus status = AudioObjectGetPropertyData(
        property.object, &address, 0, nullptr, &size, &value);
    if (status != noErr) {
        error(errors, property, "read", "CoreAudio property read failed", status);
        return std::nullopt;
    }
    if (size != sizeof(T)) {
        error(errors, property, "read", "Unexpected property size");
        return std::nullopt;
    }
    return value;
}

template <typename T>
std::optional<std::vector<T>> array(const Property& property, Json& errors) {
    static_assert(std::is_trivially_copyable_v<T>);
    UInt32 size = 0;
    const auto address = property.address();
    OSStatus status = AudioObjectGetPropertyDataSize(
        property.object, &address, 0, nullptr, &size);
    if (status != noErr) {
        error(errors, property, "size", "CoreAudio property-size query failed", status);
        return std::nullopt;
    }
    if (size > maximumPropertyBytes || size % sizeof(T) != 0) {
        error(errors, property, "size", "Invalid or excessive property size");
        return std::nullopt;
    }
    std::vector<T> result(size / sizeof(T));
    if (size == 0) return result;
    const UInt32 capacity = size;
    status = AudioObjectGetPropertyData(
        property.object, &address, 0, nullptr, &size, result.data());
    if (status != noErr) {
        error(errors, property, "read", "CoreAudio property read failed", status);
        return std::nullopt;
    }
    if (size > capacity || size % sizeof(T) != 0) {
        error(errors, property, "read", "Property size changed or was malformed");
        return std::nullopt;
    }
    result.resize(size / sizeof(T));
    return result;
}

struct OwnedString {
    CFStringRef value = nullptr;
    ~OwnedString() { if (value) CFRelease(value); }
    OwnedString() = default;
    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;
};

Json stringProperty(const Property& property, Json& errors) {
    // CoreAudio's CFString properties return a reference owned by the caller.
    OwnedString text;
    UInt32 size = sizeof(text.value);
    const auto address = property.address();
    const OSStatus status = AudioObjectGetPropertyData(
        property.object, &address, 0, nullptr, &size, &text.value);
    if (status != noErr) {
        error(errors, property, "read", "CoreAudio string read failed", status);
        return nullptr;
    }
    if (size != sizeof(text.value) || !text.value ||
        CFGetTypeID(text.value) != CFStringGetTypeID()) {
        error(errors, property, "read", "Invalid string property");
        return nullptr;
    }
    const CFIndex maximumBytes = CFStringGetMaximumSizeForEncoding(
        CFStringGetLength(text.value), kCFStringEncodingUTF8);
    if (maximumBytes < 0 || maximumBytes >= maximumPropertyBytes) {
        error(errors, property, "decode", "Invalid or excessive string size");
        return nullptr;
    }
    std::vector<char> utf8(static_cast<size_t>(maximumBytes) + 1);
    if (!CFStringGetCString(text.value, utf8.data(), static_cast<CFIndex>(utf8.size()),
                            kCFStringEncodingUTF8)) {
        error(errors, property, "decode", "Cannot convert string to UTF-8");
        return nullptr;
    }
    return std::string(utf8.data());
}

template <typename T>
Json numberProperty(const Property& property, Json& errors) {
    const auto value = scalar<T>(property, errors);
    if (!value) return nullptr;
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(*value) || *value <= 0) {
            error(errors, property, "decode", "Expected a finite positive value");
            return nullptr;
        }
    }
    return *value;
}

bool validRange(const AudioValueRange& range) {
    return std::isfinite(range.mMinimum) && std::isfinite(range.mMaximum) &&
           range.mMinimum > 0 && range.mMaximum >= range.mMinimum;
}

Json rangeJson(const AudioValueRange& range) {
    return {{"minimum", range.mMinimum}, {"maximum", range.mMaximum}};
}

Json rangeProperty(const Property& property, Json& errors) {
    const auto range = scalar<AudioValueRange>(property, errors);
    if (!range) return nullptr;
    if (!validRange(*range)) {
        error(errors, property, "decode", "Expected an ordered finite positive range");
        return nullptr;
    }
    return rangeJson(*range);
}

Json rangesProperty(const Property& property, Json& errors) {
    const auto ranges = array<AudioValueRange>(property, errors);
    if (!ranges) return nullptr;
    Json result = Json::array();
    for (const auto& range : *ranges) {
        if (!validRange(range)) {
            error(errors, property, "decode", "Expected ordered finite positive rate ranges");
            return nullptr;
        }
        result.push_back(rangeJson(range));
    }
    return result;
}

Json channelCount(const Property& property, Json& errors) {
    const auto data = array<std::byte>(property, errors);
    if (!data) return nullptr;
    constexpr size_t headerBytes = offsetof(AudioBufferList, mBuffers);
    if (data->size() < headerBytes) {
        error(errors, property, "decode", "Truncated AudioBufferList header");
        return nullptr;
    }
    // Decode by memcpy: the property storage need not be AudioBuffer-aligned.
    UInt32 count = 0;
    std::memcpy(&count, data->data(), sizeof(count));
    if (count > (data->size() - headerBytes) / sizeof(AudioBuffer)) {
        error(errors, property, "decode", "Truncated AudioBufferList entries");
        return nullptr;
    }
    uint64_t channels = 0;
    for (UInt32 index = 0; index < count; ++index) {
        AudioBuffer buffer{};
        const size_t offset = headerBytes + static_cast<size_t>(index) * sizeof(AudioBuffer);
        std::memcpy(&buffer, data->data() + offset, sizeof(buffer));
        channels += buffer.mNumberChannels;
    }
    return channels;
}

Json direction(AudioObjectID device, AudioObjectPropertyScope scope, Json& errors) {
    Json result = {{"channels", channelCount({device, kAudioDevicePropertyStreamConfiguration,
                                              scope, "stream_configuration"}, errors)},
                   {"latency_frames", nullptr}, {"safety_offset_frames", nullptr}};
    // An input-only/output-only device need not expose timing properties for
    // its absent direction. Null here means not applicable, not measured zero.
    if (result["channels"].is_number_unsigned() && result["channels"] == 0) return result;
    result["latency_frames"] = numberProperty<UInt32>(
        {device, kAudioDevicePropertyLatency, scope, "device_latency"}, errors);
    result["safety_offset_frames"] = numberProperty<UInt32>(
        {device, kAudioDevicePropertySafetyOffset, scope, "safety_offset"}, errors);
    return result;
}

Json defaultDevice(AudioObjectPropertySelector selector, const char* name, Json& errors) {
    const auto device = scalar<AudioObjectID>(
        {kAudioObjectSystemObject, selector, kAudioObjectPropertyScopeGlobal, name}, errors);
    return device && *device != kAudioObjectUnknown ? Json(*device) : Json(nullptr);
}
} // namespace

nlohmann::json discoverAudioDevices() {
    Json errors = Json::array();
    Json result = {{"status", "ok"}, {"devices", Json::array()},
                   {"default_input_device_id", nullptr}, {"default_output_device_id", nullptr},
                   {"errors", Json::array()}};
    const auto devices = array<AudioObjectID>(
        {kAudioObjectSystemObject, kAudioHardwarePropertyDevices,
         kAudioObjectPropertyScopeGlobal, "devices"}, errors);
    result["default_input_device_id"] = defaultDevice(
        kAudioHardwarePropertyDefaultInputDevice, "default_input_device", errors);
    result["default_output_device_id"] = defaultDevice(
        kAudioHardwarePropertyDefaultOutputDevice, "default_output_device", errors);
    if (!devices) {
        result["status"] = "error";
        result["errors"] = std::move(errors);
        return result;
    }
    for (const auto device : *devices) {
        const auto global = kAudioObjectPropertyScopeGlobal;
        Json row = {{"id", device}};
        row["uid"] = stringProperty({device, kAudioDevicePropertyDeviceUID, global, "device_uid"}, errors);
        row["name"] = stringProperty({device, kAudioObjectPropertyName, global, "name"}, errors);
        row["manufacturer"] = stringProperty({device, kAudioObjectPropertyManufacturer, global, "manufacturer"}, errors);
        const auto alive = scalar<UInt32>({device, kAudioDevicePropertyDeviceIsAlive, global, "alive"}, errors);
        row["alive"] = alive ? Json(*alive != 0) : Json(nullptr);
        row["nominal_sample_rate_hz"] = numberProperty<Float64>(
            {device, kAudioDevicePropertyNominalSampleRate, global, "nominal_sample_rate"}, errors);
        row["available_nominal_sample_rates"] = rangesProperty(
            {device, kAudioDevicePropertyAvailableNominalSampleRates, global, "available_nominal_sample_rates"}, errors);
        row["buffer_size_frames"] = numberProperty<UInt32>(
            {device, kAudioDevicePropertyBufferFrameSize, global, "buffer_frame_size"}, errors);
        row["buffer_size_range_frames"] = rangeProperty(
            {device, kAudioDevicePropertyBufferFrameSizeRange, global, "buffer_frame_size_range"}, errors);
        row["input"] = direction(device, kAudioObjectPropertyScopeInput, errors);
        row["output"] = direction(device, kAudioObjectPropertyScopeOutput, errors);
        result["devices"].push_back(std::move(row));
    }
    result["status"] = errors.empty() ? "ok" : "partial";
    result["errors"] = std::move(errors);
    return result;
}

} // namespace mam::hardware
