#include "live/AudioHistory.hpp"
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <barrier>
#include <bit>
#include <cmath>
#include <limits>
#include <thread>
#include <vector>

namespace mam::live {
struct AudioHistoryTestAccess {
    static void invalidate(AudioHistory& history, uint64_t frame) {
        history.slots_[frame % history.capacityFrames_].sequence.store(0);
    }
    static void producerCursor(AudioHistory& history, uint64_t next) { history.nextFrame_ = next; }
};
}

namespace {
using namespace mam::live;

std::vector<float> sequence(uint64_t start, uint32_t count) {
    std::vector<float> samples(static_cast<size_t>(count) * 2);
    for (uint32_t i = 0; i < count; ++i) {
        samples[static_cast<size_t>(i) * 2] = static_cast<float>(start + i);
        samples[static_cast<size_t>(i) * 2 + 1] = -static_cast<float>(start + i) - 0.25f;
    }
    return samples;
}

bool validSequence(const AudioHistorySnapshot& snapshot) {
    if (snapshot.endFrame < snapshot.startFrame ||
        snapshot.interleaved.size() != (snapshot.endFrame - snapshot.startFrame) * 2) return false;
    for (uint64_t frame = snapshot.startFrame; frame < snapshot.endFrame; ++frame) {
        const auto offset = static_cast<size_t>(frame - snapshot.startFrame) * 2;
        if (snapshot.interleaved[offset] != static_cast<float>(frame) ||
            snapshot.interleaved[offset + 1] != -static_cast<float>(frame) - 0.25f) return false;
    }
    return true;
}
}

TEST_CASE("audio history validates sample rate and fixed memory bounds") {
    CHECK_THROWS_AS((AudioHistory{7999}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{192001}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{std::numeric_limits<double>::quiet_NaN()}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{48000, 0}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{48000, 10.01}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{48000, 10, 0}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{48000, 10, 2.01}), std::invalid_argument);
    CHECK_THROWS_AS((AudioHistory{48000, 1, std::numeric_limits<double>::infinity()}), std::invalid_argument);
    const AudioHistory history(48000);
    CHECK(history.historyFrames() == 480000);
    CHECK(history.capacityFrames() == 576000);
    CHECK(history.sampleRate() == 48000);
}

TEST_CASE("audio history begins empty and zero-frame writes do not publish samples") {
    AudioHistory history(8000, 0.001, 0.0005);
    REQUIRE(history.write({}, 0));
    const auto empty = history.snapshot();
    CHECK(empty.interleaved.empty());
    CHECK(empty.startFrame == 0);
    CHECK(empty.endFrame == 0);
    CHECK(empty.totalFrames == 0);
    CHECK(empty.overwrittenFrames == 0);
    CHECK(empty.droppedFrames == 0);
    CHECK(empty.sampleRate == 8000);
    CHECK(empty.snapshotAttempts == 1);
    CHECK_FALSE(empty.captureFaulted);
}

TEST_CASE("audio history preserves stereo bits and ignores storage beyond valid frames") {
    AudioHistory history(8000, 0.001, 0.0005);
    const std::array<float, 8> samples{
        -0.0f, 0.25f, -0.75f, 0.5f, std::bit_cast<float>(uint32_t{1}), -1.0f, 99, 99};
    REQUIRE(history.write(samples, 3));
    const auto captured = history.snapshot();
    REQUIRE(captured.interleaved.size() == 6);
    for (size_t i = 0; i < captured.interleaved.size(); ++i)
        CHECK(std::bit_cast<uint32_t>(captured.interleaved[i]) == std::bit_cast<uint32_t>(samples[i]));
    CHECK(captured.startFrame == 0);
    CHECK(captured.endFrame == 3);
    CHECK(history.capturedFrames() == 3);
}

TEST_CASE("audio history exports the latest window across partial blocks and ring wrap") {
    AudioHistory history(8000, 0.001, 0.0005); // Eight history frames, four slack frames.
    REQUIRE(history.write(sequence(0, 5), 5));
    const auto first = history.snapshot();
    REQUIRE(validSequence(first));
    CHECK(first.startFrame == 0);
    CHECK(first.endFrame == 5);
    REQUIRE(history.write(sequence(5, 10), 10));
    const auto wrapped = history.snapshot();
    CHECK(wrapped.startFrame == 7);
    CHECK(wrapped.endFrame == 15);
    CHECK(wrapped.totalFrames == 15);
    CHECK(wrapped.overwrittenFrames == 3);
    CHECK(wrapped.droppedFrames == 0);
    CHECK(validSequence(wrapped));
    // Detached snapshots do not change when a producer later reuses slots.
    CHECK(first.interleaved == sequence(0, 5));
}

TEST_CASE("audio history handles a block larger than physical ring capacity") {
    AudioHistory history(8000, 0.001, 0.0005);
    REQUIRE(history.write(sequence(0, 37), 37));
    const auto snapshot = history.snapshot();
    CHECK(snapshot.startFrame == 29);
    CHECK(snapshot.endFrame == 37);
    CHECK(snapshot.overwrittenFrames == 25);
    CHECK(validSequence(snapshot));
}

TEST_CASE("audio history recent windows cap copies without changing full export history") {
    AudioHistory history(8000, 0.001, 0.0005);
    CHECK_THROWS_AS(history.snapshotRecent(0), std::invalid_argument);
    CHECK(history.snapshotRecent(3).interleaved.empty());
    REQUIRE(history.write(sequence(0, 37), 37));
    const auto before = history.snapshot();
    const auto recent = history.snapshotRecent(3);
    CHECK(recent.startFrame == 34);
    CHECK(recent.endFrame == 37);
    CHECK(recent.totalFrames == 37);
    CHECK(recent.interleaved == sequence(34, 3));
    CHECK(history.snapshotRecent(10000).interleaved == before.interleaved);
    CHECK(history.snapshot().interleaved == before.interleaved);
    // An older slot racing reuse need not invalidate the smaller reader.
    AudioHistoryTestAccess::invalidate(history, 29);
    CHECK_THROWS_AS(history.snapshot(), AudioHistoryBusy);
    CHECK(history.snapshotRecent(3).interleaved == recent.interleaved);
}

TEST_CASE("audio history short input latches capture fault without changing prior audio") {
    AudioHistory history(8000, 0.001, 0.0005);
    REQUIRE(history.write(sequence(0, 3), 3));
    const auto before = history.snapshot();
    const std::array<float, 3> incomplete{1, 2, 3};
    CHECK_FALSE(history.write(incomplete, 2));
    CHECK_FALSE(history.write(sequence(3, 3), 3));
    const auto after = history.snapshot();
    CHECK(after.interleaved == before.interleaved);
    CHECK(after.startFrame == before.startFrame);
    CHECK(after.endFrame == before.endFrame);
    CHECK(after.droppedFrames == 5);
    CHECK(after.captureFaulted);
    CHECK(history.captureFaulted());
}

TEST_CASE("audio history rejects unbounded blocks before reading their storage") {
    AudioHistory history(8000, 0.001, 0.0005);
    CHECK_FALSE(history.write({}, 65537));
    CHECK(history.droppedFrames() == 65537);
    CHECK(history.capturedFrames() == 0);
    CHECK(history.snapshot().interleaved.empty());
}

TEST_CASE("audio history frame-counter overflow preserves the last complete capture") {
    AudioHistory history(8000, 0.001, 0.0005);
    REQUIRE(history.write(sequence(0, 3), 3));
    AudioHistoryTestAccess::producerCursor(history, std::numeric_limits<uint64_t>::max());
    const auto one = sequence(3, 1);
    CHECK_FALSE(history.write(one, 1));
    const auto snapshot = history.snapshot();
    CHECK(snapshot.interleaved == sequence(0, 3));
    CHECK(snapshot.endFrame == 3);
    CHECK(snapshot.captureFaulted);
    CHECK(snapshot.droppedFrames == 1);
}

TEST_CASE("audio history unavailable generation reports bounded snapshot failure") {
    AudioHistory history(8000, 0.001, 0.0005);
    REQUIRE(history.write(sequence(0, 8), 8));
    // Emulate a paused producer which has invalidated an about-to-be-reused slot.
    AudioHistoryTestAccess::invalidate(history, 0);
    CHECK_THROWS_AS(history.snapshot(), AudioHistoryBusy);
    // A failed reader never changes the audio producer's capture state.
    CHECK_FALSE(history.captureFaulted());
    CHECK(history.droppedFrames() == 0);
    REQUIRE(history.write(sequence(8, 8), 8));
    CHECK(validSequence(history.snapshot()));
}

TEST_CASE("audio history concurrent snapshots never mix stereo or frame generations") {
    AudioHistory history(8000, 0.008, 0.004); // Intentionally small for frequent reuse.
    std::barrier rendezvous(2);
    std::atomic<bool> done{false}, producerOk{true};
    constexpr uint64_t blocks = 12000;
    constexpr uint32_t blockFrames = 7;
    std::thread producer([&] {
        std::array<float, blockFrames * 2> block{};
        rendezvous.arrive_and_wait();
        for (uint64_t i = 0; i < blocks; ++i) {
            for (uint32_t j = 0; j < blockFrames; ++j) {
                const auto frame = i * blockFrames + j;
                block[j * 2] = static_cast<float>(frame);
                block[j * 2 + 1] = -static_cast<float>(frame) - 0.25f;
            }
            if (!history.write(block, blockFrames)) producerOk.store(false);
            if (i % 32 == 0) std::this_thread::yield();
        }
        done.store(true);
    });
    rendezvous.arrive_and_wait();
    bool valid = true;
    unsigned observed = 0, busy = 0;
    do {
        try {
            const auto snapshot = observed % 2 == 0 ? history.snapshot() : history.snapshotRecent(13);
            valid = valid && validSequence(snapshot) && snapshot.endFrame % blockFrames == 0 &&
                    snapshot.endFrame <= blocks * blockFrames;
            ++observed;
        } catch (const AudioHistoryBusy&) { ++busy; }
    } while (!done.load());
    producer.join();
    CHECK(producerOk.load());
    CHECK(valid);
    CHECK(observed + busy > 0);
    const auto final = history.snapshot();
    CHECK(final.endFrame == blocks * blockFrames);
    CHECK(final.startFrame == blocks * blockFrames - 64);
    CHECK(validSequence(final));
    CHECK_FALSE(final.captureFaulted);
}

TEST_CASE("audio history retains a detached stopped-session tail") {
    AudioHistorySnapshot detached;
    {
        AudioHistory history(44100, 0.001, 0.0005);
        REQUIRE(history.write(sequence(0, 100), 100));
        detached = history.snapshot();
        CHECK(detached.startFrame == 55); // ceil(44.1) history frames.
        CHECK(detached.endFrame == 100);
    }
    CHECK(detached.interleaved == sequence(55, 45));
    CHECK(detached.sampleRate == 44100);
}
