#include "ProcessMidiClient.hpp"

#include <CoreMIDI/CoreMIDI.h>
#include <stdexcept>
#include <utility>

namespace mam::hardware {

MidiClientLifetime::MidiClientLifetime(Create create) : create_(std::move(create)) {
    if (!create_) throw std::invalid_argument("MIDI client creation function is empty");
}

MidiClientResult MidiClientLifetime::acquire() {
    std::lock_guard lock(mutex_);
    if (client_ != 0) return {noErr, client_};
    auto result = create_();
    if (result.status != noErr) {
        // A handle returned alongside failure is not an admitted client.
        result.client = 0;
        return result;
    }
    if (result.client == 0) return {kMIDIInvalidClient, 0};
    client_ = result.client;
    return result;
}

MidiClientResult processMidiClient() {
    // There is intentionally no MIDIClientDispose here. Apple documents both
    // automatic exit cleanup and the hazard of disposing an app's last client:
    // https://developer.apple.com/documentation/coremidi/midiclientdispose(_:)
    static MidiClientLifetime lifetime([] {
        MIDIClientRef client = 0;
        const auto status = MIDIClientCreate(CFSTR("MAM MIDI"), nullptr, nullptr, &client);
        return MidiClientResult{status, client};
    });
    return lifetime.acquire();
}

} // namespace mam::hardware
