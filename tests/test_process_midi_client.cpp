#include "hardware/ProcessMidiClient.hpp"
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using mam::hardware::MidiClientLifetime;
using mam::hardware::MidiClientResult;
}

TEST_CASE("MIDI process client is inert until acquired and reused across operations") {
    unsigned creates = 0;
    MidiClientLifetime lifetime([&] {
        ++creates;
        return MidiClientResult{0, 42};
    });
    CHECK(creates == 0);
    // Discovery, playback, stop and refresh must not make a fresh last client.
    for (int operation = 0; operation < 100; ++operation) {
        const auto result = lifetime.acquire();
        CHECK(result.status == 0);
        CHECK(result.client == 42);
    }
    CHECK(creates == 1);
}

TEST_CASE("MIDI process client retries a failed creation without caching its handle") {
    unsigned creates = 0;
    MidiClientLifetime lifetime([&] {
        ++creates;
        return creates == 1 ? MidiClientResult{-2, 123} : MidiClientResult{0, 84};
    });
    const auto failed = lifetime.acquire();
    CHECK(failed.status == -2);
    CHECK(failed.client == 0);
    const auto recovered = lifetime.acquire();
    CHECK(recovered.status == 0);
    CHECK(recovered.client == 84);
    CHECK(lifetime.acquire().client == 84);
    CHECK(creates == 2);
}

TEST_CASE("MIDI process client rejects empty success and retries creator exceptions") {
    unsigned creates = 0;
    MidiClientLifetime lifetime([&]() -> MidiClientResult {
        ++creates;
        if (creates == 1) return {0, 0};
        if (creates == 2) throw std::runtime_error("generated creation error");
        return {0, 99};
    });
    const auto empty = lifetime.acquire();
    CHECK(empty.status != 0);
    CHECK(empty.client == 0);
    CHECK_THROWS_AS(lifetime.acquire(), std::runtime_error);
    CHECK(lifetime.acquire().client == 99);
    CHECK(lifetime.acquire().client == 99);
    CHECK(creates == 3);
    CHECK_THROWS_AS(MidiClientLifetime(MidiClientLifetime::Create{}), std::invalid_argument);
}

TEST_CASE("MIDI process client serializes concurrent callers onto one successful handle") {
    constexpr size_t count = 24;
    std::atomic<unsigned> creates{0};
    MidiClientLifetime lifetime([&] {
        creates.fetch_add(1);
        return MidiClientResult{0, 6789};
    });
    std::mutex mutex;
    std::condition_variable gate;
    size_t ready = 0;
    bool released = false;
    std::array<MidiClientResult, count> results;
    std::vector<std::thread> callers;
    for (size_t i = 0; i < count; ++i) {
        callers.emplace_back([&, i] {
            {
                std::unique_lock lock(mutex);
                ++ready;
                gate.notify_all();
                gate.wait(lock, [&] { return released; });
            }
            results[i] = lifetime.acquire();
        });
    }
    {
        std::unique_lock lock(mutex);
        gate.wait(lock, [&] { return ready == count; });
        released = true;
    }
    gate.notify_all();
    for (auto& caller : callers) caller.join();
    CHECK(creates.load() == 1);
    for (const auto& result : results) {
        CHECK(result.status == 0);
        CHECK(result.client == 6789);
    }
}
