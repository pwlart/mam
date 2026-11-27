#include "live/LiveSessionController.hpp"
#include <doctest/doctest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

namespace {
using namespace mam::live;
using Block = std::array<float, 1024>;

void send(LiveMidiRenderer& renderer, uint8_t status, uint8_t note, uint8_t value) {
    const std::array<uint8_t, 3> message{status, note, value};
    renderer.receive(message, 0);
}

struct AudioProbeState {
    std::atomic<double> energy{0};
    std::atomic<uint64_t> renderedFrames{0};
    std::atomic<double> frequencyHz{0};
};

// A device-free backend that really renders the requested instrument. This
// bridges controller admission and resulting PCM, rather than only observing
// a fake setParameter call. Only the owned session worker touches the renderer.
class AudioProbeBackend final : public LiveSessionBackend {
public:
    explicit AudioProbeBackend(std::shared_ptr<AudioProbeState> state) : state_(std::move(state)) {}
    LiveSessionDeviceInfo prepare(const LiveMidiOptions& options) override {
        renderer_ = std::make_unique<LiveMidiRenderer>(48000, 512, options.channel,
            options.gainDb, options.controls, options.instrument);
        return {"Generated output", "fixture", "Generated input", 48000, 512, 2, 512};
    }
    void activate() override { active_ = true; send(*renderer_, 0x90, 69, 127); }
    void verifySelection() override {}
    LiveSessionMetrics metrics() const override {
        LiveSessionMetrics result;
        if (!renderer_) return result;
        result.rendererAvailable = true;
        if (active_) {
            if (!renderer_->renderBlock(block_, 512)) throw std::runtime_error("generated renderer failed");
            double energy = 0;
            for (float sample : block_) energy += static_cast<double>(sample) * sample;
            for (size_t i = 0; i < block_.size(); i += 2) {
                if (lastSample_ <= 0 && block_[i] > 0) ++positiveCrossings_;
                lastSample_ = block_[i];
            }
            frequencyFrames_ += 512;
            if (frequencyFrames_ == 8192) {
                state_->frequencyHz.store(static_cast<double>(positiveCrossings_) * 48000 / frequencyFrames_);
                frequencyFrames_ = positiveCrossings_ = 0;
            }
            state_->energy.store(energy / static_cast<double>(block_.size()));
            state_->renderedFrames.fetch_add(512);
        }
        result.renderer = renderer_->stats();
        result.completedAudioCallbacks = result.renderer.callbacks;
        return result;
    }
    bool setParameter(LiveParameter parameter, float value) override {
        return renderer_->setParameter(parameter, value);
    }
    void panic() override { renderer_->requestPanic(); }
    LiveSessionCleanup close() noexcept override { active_ = false; renderer_->requestStop(); return {}; }
private:
    std::shared_ptr<AudioProbeState> state_;
    std::unique_ptr<LiveMidiRenderer> renderer_;
    mutable Block block_{};
    mutable float lastSample_ = 0;
    mutable uint32_t positiveCrossings_ = 0, frequencyFrames_ = 0;
    bool active_ = false;
};

template<class Predicate>
bool until(Predicate predicate) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        if (predicate()) return true;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < end);
    return false;
}
}

TEST_CASE("live controller output and tuning commands reach rendered Poly samples") {
    const auto state = std::make_shared<AudioProbeState>();
    LiveSessionController controller([state] { return std::make_unique<AudioProbeBackend>(state); });
    LiveMidiOptions options;
    options.sourceUniqueId = 1;
    options.outputDeviceId = 1;
    options.seconds = 0;
    options.instrument = LiveInstrument::Poly;
    options.initialSoundParameters = defaultLiveParameterValues();
    (*options.initialSoundParameters)[0] = 8000;
    (*options.initialSoundParameters)[1] = 0;
    (*options.initialSoundParameters)[2] = 0;
    (*options.initialSoundParameters)[4] = 3;
    (*options.initialSoundParameters)[5] = 1;
    (*options.initialSoundParameters)[6] = 5;
    (*options.initialSoundParameters)[7] = 1;
    REQUIRE(controller.start(options));
    REQUIRE(until([&] { return state->renderedFrames.load() >= 9600 &&
                              state->frequencyHz.load() > 430 && state->frequencyHz.load() < 450; }));
    const double originalEnergy = state->energy.load();
    REQUIRE(originalEnergy > 1e-6);
    REQUIRE(controller.setParameter(LiveParameter::GainDb, -42));
    REQUIRE(until([&] {
        return controller.snapshot().stats.gainDb == -42 && state->energy.load() < originalEnergy / 100;
    }));
    CHECK(state->energy.load() > originalEnergy / 1000);
    REQUIRE(controller.setParameter(LiveParameter::TuneSemitones, 12));
    REQUIRE(until([&] { return controller.snapshot().stats.parameterValues[11] == 12 &&
                              state->frequencyHz.load() > 865 && state->frequencyHz.load() < 895; }));
    // A strong low-pass change must alter actual PCM energy even with the
    // reported sine waveform. Mere command acceptance cannot pass this check.
    const auto beforeCutoff = state->renderedFrames.load();
    REQUIRE(controller.setParameter(LiveParameter::CutoffHz, 80));
    REQUIRE(until([&] {
        return state->renderedFrames.load() >= beforeCutoff + 9600 &&
               controller.snapshot().stats.cutoffHz == 80;
    }));
    CHECK(state->energy.load() < originalEnergy / 100000);
    controller.requestStop();
    REQUIRE(until([&] { return controller.snapshot().state == LiveSessionState::Stopped; }));
}

TEST_CASE("every supported live timbre control changes generated PCM in its musical context") {
    constexpr std::array<float, 12> changed{2400, 0.55f, 0.1f, -30, 1, 180,
                                          1200, 0.1f, 1500, 300, 0.8f, 12};
    for (const auto instrument : {LiveInstrument::Acid, LiveInstrument::Poly}) {
        for (size_t index = 0; index < changed.size(); ++index) {
            const auto parameter = static_cast<LiveParameter>(index);
            if (!parameterSupported(instrument, parameter)) continue;
            CAPTURE(static_cast<int>(instrument));
            CAPTURE(index);
            LiveMidiRenderer reference(48000, 512, 1, -18, {}, instrument);
            LiveMidiRenderer adjusted(48000, 512, 1, -18, {}, instrument);
            Block a{}, b{};
            if (parameter == LiveParameter::GlideMs && instrument == LiveInstrument::Poly) {
                for (uint8_t note = 48; note < 56; ++note) {
                    send(reference, 0x90, note, 100); send(adjusted, 0x90, note, 100);
                }
            } else {
                send(reference, 0x90, 60, 100); send(adjusted, 0x90, 60, 100);
            }
            double differenceEnergy = 0;
            for (unsigned block = 0; block < 150; ++block) {
                if (block == 10) REQUIRE(adjusted.setParameter(parameter, changed[index]));
                if (block == 20) {
                    const uint8_t pitch = parameter == LiveParameter::GlideMs ? 84 : 60;
                    send(reference, 0x90, pitch, 100); send(adjusted, 0x90, pitch, 100);
                }
                if (block == 60) {
                    send(reference, 0xb0, 123, 0); send(adjusted, 0xb0, 123, 0);
                }
                REQUIRE(reference.renderBlock(a, 512));
                REQUIRE(adjusted.renderBlock(b, 512));
                if (block < 10) REQUIRE(a == b);
                for (size_t sample = 0; sample < a.size(); ++sample) {
                    const double difference = static_cast<double>(a[sample]) - b[sample];
                    differenceEnergy += difference * difference;
                }
            }
            CHECK(differenceEnergy > 0.0001);
            CHECK(adjusted.stats().parameterValues[index] == changed[index]);
        }
    }
}
