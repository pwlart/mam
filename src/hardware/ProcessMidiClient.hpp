#pragma once

#include <cstdint>
#include <functional>
#include <mutex>

namespace mam::hardware {

struct MidiClientResult {
    int32_t status = 0;
    uint32_t client = 0;
};

// One successful client belongs to the process, not a discovery operation or
// playing session. CoreMIDI disposes clients at process exit. In particular,
// disposing the application's last client can make subsequent creation fail.
// Ports and their callbacks still belong to the individual operation/session.
//
// Injectable creation keeps lifetime/concurrency checks device-free. acquire()
// serializes creation on control threads; never call it from an audio callback.
class MidiClientLifetime {
public:
    using Create = std::function<MidiClientResult()>;
    explicit MidiClientLifetime(Create create);
    MidiClientResult acquire();
    MidiClientLifetime(const MidiClientLifetime&) = delete;
    MidiClientLifetime& operator=(const MidiClientLifetime&) = delete;

private:
    Create create_;
    std::mutex mutex_;
    uint32_t client_ = 0;
};

// Returns a borrowed process-lifetime client. Callers must never dispose it.
// Failed creation is not cached; a subsequent explicit attempt may retry.
MidiClientResult processMidiClient();

} // namespace mam::hardware
