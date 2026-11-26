#include <doctest/doctest.h>
#include "live/LiveSessionWatchdog.hpp"

#include <limits>
#include <stdexcept>

using mam::live::LiveSessionWatchdog;
using Decision = mam::live::LiveWatchdogDecision;

TEST_CASE("Live watchdog rejects invalid duration and stall intervals") {
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(0)), std::invalid_argument);
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(301)), std::invalid_argument);
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(std::numeric_limits<double>::quiet_NaN())), std::invalid_argument);
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(30, 0)), std::invalid_argument);
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(1, 2)), std::invalid_argument);
    CHECK_THROWS_AS(static_cast<void>(LiveSessionWatchdog(30, std::numeric_limits<double>::infinity())), std::invalid_argument);
}

TEST_CASE("Live watchdog fails startup without callbacks even when duration expires") {
    LiveSessionWatchdog guard(1);
    CHECK(guard.check(0, 0) == Decision::Continue);
    CHECK(guard.check(0.999, 0) == Decision::Continue);
    CHECK(guard.check(1, 0) == Decision::CallbackStalled);
}

TEST_CASE("Live watchdog uses progress time instead of rendered sample count") {
    LiveSessionWatchdog guard(30);
    CHECK(guard.check(0.1, 1) == Decision::Continue);
    CHECK(guard.check(0.5, 500) == Decision::Continue);
    CHECK(guard.check(1.499, 500) == Decision::Continue);
    CHECK(guard.check(1.5, 500) == Decision::CallbackStalled);
}

TEST_CASE("Live watchdog completes a duration with continuing callback progress") {
    LiveSessionWatchdog guard(2);
    CHECK(guard.check(0.5, 1) == Decision::Continue);
    CHECK(guard.check(1, 2) == Decision::Continue);
    CHECK(guard.check(1.5, 3) == Decision::Continue);
    CHECK(guard.check(2, 4) == Decision::DurationElapsed);
}

TEST_CASE("Live watchdog rejects nonmonotonic clocks and callback counters") {
    SUBCASE("elapsed time") {
        LiveSessionWatchdog guard(30);
        REQUIRE(guard.check(0.5, 1) == Decision::Continue);
        CHECK(guard.check(0.4, 2) == Decision::ClockInvalid);
    }
    SUBCASE("callback count") {
        LiveSessionWatchdog guard(30);
        REQUIRE(guard.check(0.5, 2) == Decision::Continue);
        CHECK(guard.check(0.6, 1) == Decision::ClockInvalid);
    }
    SUBCASE("nonfinite time") {
        LiveSessionWatchdog guard(30);
        CHECK(guard.check(std::numeric_limits<double>::quiet_NaN(), 1) == Decision::ClockInvalid);
    }
}
