#include "hardware/MidiInbox.hpp"
#include <doctest/doctest.h>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

using mam::hardware::MidiInbox;
using mam::hardware::MidiMessage;

namespace mam::hardware {
// Holds the same gate as an already-entered callback, so rejection is forced
// by a handshake rather than made probable with sleeps or repeated races.
struct MidiInboxTestAccess {
    static bool holdIngress(MidiInbox& inbox) {
        return !inbox.ingress_.test_and_set(std::memory_order_acquire);
    }
    static void releaseIngress(MidiInbox& inbox) {
        inbox.ingress_.clear(std::memory_order_release);
    }
    static void nextAttempt(MidiInbox& inbox, uint64_t attempt) {
        inbox.attempt_.store(attempt, std::memory_order_relaxed);
    }
};
}

namespace {
void note(MidiInbox& inbox, uint64_t time) {
    const std::array<uint8_t, 3> bytes{0x90, static_cast<uint8_t>(time % 128), 100};
    inbox.receive(bytes, time);
}
}

TEST_CASE("MIDI inbox preserves complete messages and diagnostic counts") {
    MidiInbox inbox;
    MidiMessage message;
    CHECK_FALSE(inbox.pop(message));
    const std::array<uint8_t, 2> first{0x91, 60};
    const std::array<uint8_t, 10> second{100, 61, 99, 0xf0, 0x7d, 1, 0xf7, 2, 0xd0, 40};
    inbox.receive(first, 10);
    CHECK_FALSE(inbox.pop(message));
    inbox.receive(second, 20);
    REQUIRE(inbox.pop(message));
    CHECK(message.status == 0x91);
    CHECK(message.data1 == 60);
    CHECK(message.data2 == 100);
    CHECK(message.hostTime == 10);
    REQUIRE(inbox.pop(message));
    CHECK(message.data1 == 61);
    CHECK(message.data2 == 99);
    CHECK(message.hostTime == 20);
    REQUIRE(inbox.pop(message));
    CHECK(message.status == 0xd0);
    CHECK(message.data1 == 40);
    CHECK_FALSE(inbox.pop(message));
    CHECK(inbox.ignoredSysExBytes() == 4);
    CHECK(inbox.malformedBytes() == 1);
    CHECK(inbox.droppedMessages() == 0);
    CHECK(inbox.droppedInputChunks() == 0);
}

TEST_CASE("MIDI inbox full capacity drops complete messages and wrapping preserves FIFO") {
    MidiInbox inbox;
    REQUIRE(inbox.capacity() == 1023);
    for (uint64_t index = 0; index < 1025; ++index) note(inbox, index);
    CHECK(inbox.droppedMessages() == 2);
    MidiMessage message;
    for (uint64_t index = 0; index < 511; ++index) {
        REQUIRE(inbox.pop(message));
        CHECK(message.hostTime == index);
        CHECK(message.data1 == index % 128);
    }
    for (uint64_t index = 2000; index < 2511; ++index) note(inbox, index);
    for (uint64_t index = 511; index < 1023; ++index) {
        REQUIRE(inbox.pop(message));
        CHECK(message.hostTime == index);
    }
    for (uint64_t index = 2000; index < 2511; ++index) {
        REQUIRE(inbox.pop(message));
        CHECK(message.hostTime == index);
    }
    CHECK_FALSE(inbox.pop(message));
    CHECK(inbox.droppedMessages() == 2);
}

TEST_CASE("MIDI inbox message overflow does not corrupt byte-stream decoding") {
    MidiInbox inbox;
    const std::array<uint8_t, 1> clock{0xf8};
    for (size_t index = 0; index < inbox.capacity(); ++index) inbox.receive(clock, 10);
    const std::array<uint8_t, 3> dropped{0x90, 60, 100};
    inbox.receive(dropped, 20);
    CHECK(inbox.droppedMessages() == 1);
    MidiMessage message;
    for (size_t index = 0; index < inbox.capacity(); ++index) {
        REQUIRE(inbox.pop(message));
        CHECK(message.status == 0xf8);
    }
    const std::array<uint8_t, 2> running{61, 99};
    inbox.receive(running, 30);
    REQUIRE(inbox.pop(message));
    CHECK(message.status == 0x90);
    CHECK(message.data1 == 61);
    CHECK(message.data2 == 99);
    CHECK(message.hostTime == 30);
    CHECK_FALSE(inbox.pop(message));
}

TEST_CASE("MIDI inbox contended chunks return promptly and invalidate partial running state") {
    MidiInbox inbox;
    const std::array<uint8_t, 2> partial{0x90, 60};
    inbox.receive(partial, 10);
    REQUIRE(mam::hardware::MidiInboxTestAccess::holdIngress(inbox));
    std::promise<void> returned;
    auto completion = returned.get_future();
    std::jthread producer([&] {
        const std::array<uint8_t, 1> missingVelocity{100};
        inbox.receive(missingVelocity, 20);
        returned.set_value();
    });
    const auto status = completion.wait_for(std::chrono::seconds(2));
    // Release even on regression, so a blocking implementation can unwind.
    mam::hardware::MidiInboxTestAccess::releaseIngress(inbox);
    producer.join();
    REQUIRE(status == std::future_status::ready);
    CHECK(inbox.droppedInputChunks() == 1);
    const std::array<uint8_t, 3> orphan{101, 62, 99};
    inbox.receive(orphan, 30);
    MidiMessage message;
    CHECK_FALSE(inbox.pop(message));
    CHECK(inbox.malformedBytes() == 3);
    CHECK(inbox.streamDiscontinuities() == 1);
    note(inbox, 40);
    REQUIRE(inbox.pop(message));
    CHECK(message.status == 0x90);
    CHECK(message.hostTime == 40);
    CHECK_FALSE(inbox.pop(message));
}

TEST_CASE("MIDI inbox reordered admission reports a stream discontinuity without a false dropped chunk") {
    MidiInbox inbox;
    const std::array<uint8_t, 2> partial{0x90, 60};
    // Simulate a caller with an older reserved attempt entering after another
    // accepted chunk. No gate is contended, but the byte order is discontinuous.
    mam::hardware::MidiInboxTestAccess::nextAttempt(inbox, 1);
    inbox.receive(partial, 20);
    mam::hardware::MidiInboxTestAccess::nextAttempt(inbox, 0);
    const std::array<uint8_t, 1> oldVelocity{100};
    inbox.receive(oldVelocity, 10);
    MidiMessage message;
    CHECK_FALSE(inbox.pop(message));
    CHECK(inbox.droppedInputChunks() == 0);
    CHECK(inbox.streamDiscontinuities() == 1);
    CHECK(inbox.malformedBytes() == 1);
}

TEST_CASE("MIDI inbox concurrent single producer and consumer retain every admitted message") {
    MidiInbox inbox;
    constexpr uint64_t total = 20000;
    std::barrier start(2);
    std::atomic<bool> producerDone{false};
    uint64_t submitted = 0; // Read by the consumer only after join.
    std::jthread producer([&](std::stop_token stop) {
        start.arrive_and_wait();
        for (uint64_t index = 0; index < total && !stop.stop_requested(); ++index) {
            note(inbox, index);
            ++submitted;
        }
        producerDone.store(true, std::memory_order_release);
    });
    uint64_t received = 0;
    uint64_t previousTime = 0;
    bool sequenceCorrect = true;
    auto consume = [&](const MidiMessage& message) {
        sequenceCorrect = sequenceCorrect && message.hostTime < total &&
            (received == 0 || message.hostTime > previousTime) &&
            message.status == 0x90 && message.size == 3 &&
            message.data1 == message.hostTime % 128 && message.data2 == 100;
        previousTime = message.hostTime;
        ++received;
    };
    bool timedOut = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    start.arrive_and_wait();
    while (true) {
        MidiMessage message;
        if (inbox.pop(message)) {
            consume(message);
        } else if (producerDone.load(std::memory_order_acquire)) {
            // Recheck after acquiring completion: a final push may have raced
            // the preceding empty observation. Completion alone is not a drain.
            if (!inbox.pop(message)) break;
            consume(message);
        } else {
            std::this_thread::yield();
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            timedOut = true;
            producer.request_stop();
            break;
        }
    }
    producer.join();
    MidiMessage remainder;
    while (inbox.pop(remainder)) consume(remainder);
    CHECK_FALSE(timedOut);
    CHECK(submitted == total);
    CHECK(sequenceCorrect);
    CHECK(received + inbox.droppedMessages() == total);
    CHECK(inbox.droppedInputChunks() == 0);
    CHECK(inbox.streamDiscontinuities() == 0);
}

TEST_CASE("MIDI inbox concurrent input producers account for every accepted or dropped chunk") {
    MidiInbox inbox;
    constexpr size_t batches = 100;
    std::barrier rendezvous(3);
    auto produce = [&](uint64_t source) {
        for (size_t batch = 0; batch < batches; ++batch) {
            rendezvous.arrive_and_wait();
            note(inbox, source * 1000 + batch);
            rendezvous.arrive_and_wait();
        }
    };
    std::jthread first(produce, 1);
    std::jthread second(produce, 2);
    uint64_t received = 0;
    bool valuesValid = true;
    for (size_t batch = 0; batch < batches; ++batch) {
        rendezvous.arrive_and_wait();
        rendezvous.arrive_and_wait();
        bool seenFirst = false;
        bool seenSecond = false;
        MidiMessage message;
        while (inbox.pop(message)) {
            ++received;
            const bool fromFirst = message.hostTime == 1000 + batch;
            const bool fromSecond = message.hostTime == 2000 + batch;
            valuesValid = valuesValid && (fromFirst || fromSecond) &&
                !(fromFirst && seenFirst) && !(fromSecond && seenSecond) &&
                message.status == 0x90 && message.data1 == message.hostTime % 128 && message.data2 == 100;
            seenFirst = seenFirst || fromFirst;
            seenSecond = seenSecond || fromSecond;
        }
    }
    first.join();
    second.join();
    CHECK(valuesValid);
    CHECK(received + inbox.droppedInputChunks() == 200);
    CHECK(inbox.droppedMessages() == 0);
}
