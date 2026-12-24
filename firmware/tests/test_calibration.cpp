// clang++ -std=c++17 firmware/tests/test_calibration.cpp -o test_calibration.exe
#include "../src/calibration.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using krumpli::Calibration;
using M = Calibration::Message;
using S = Calibration::Step;

/// Runs until it stops; 5 pulses per cycle while turning.
static int turn(Calibration &c, unsigned n, unsigned old, int limit = 100000) {
    int i = 0;
    while (i < limit && c.running()) { c.update(0.02f, 5, n, old); ++i; }
    return i;
}

int main() {
    {   // the whole sequence
        Calibration c; c.open(); c.allow(true);
        c.start_stop(); CHECK(!c.running());                       // needs ZERO first
        c.jog_pressed(); CHECK(c.update(0.02f, 7, 20, 12800)); c.jog_released(); CHECK(!c.update(0.02f, 1, 20, 12800));
        c.fine(12800); CHECK(c.running()); CHECK(turn(c, 20, 12800) == 2);   // 128 / 20 = 6 pulses
        c.zero(); CHECK(c.pulses() == 0 && c.step() == S::Turn && c.save(20, 12800) == 0);
        c.start_stop(); turn(c, 20, 12800);
        CHECK(c.step() == S::Finish && c.pulses() >= 2496 && c.pulses() < 2502);   // 19.5 cups
        c.update(0.02f, 2570 - c.pulses(), 20, 12800);
        CHECK(c.value(20) == 12850); CHECK(c.save(20, 12800) == 12850);
        CHECK(c.message() == M::Saved && c.step() == S::Align && c.save(20, 12800) == 0);
    }
    {   // the old value was wrong: START goes on after the automatic stop, STOP ends it
        Calibration c; c.open(); c.allow(true); c.zero(); c.start_stop(); turn(c, 20, 12800);
        c.start_stop(); CHECK(c.running()); CHECK(turn(c, 20, 12800, 1500) == 1500); c.start_stop(); CHECK(!c.running());
        CHECK(c.save(20, 12800) == 0 && c.message() == M::Confirm);
        c.cups_changed(); CHECK(c.save(20, 12800) == 0);
        CHECK(c.save(20, 12800) == c.pulses() * 5);
    }
    {   // a fine step takes the confirmation back
        Calibration c; c.open(); c.allow(true); c.zero(); c.start_stop(); c.update(0.02f, 100, 20, 12800); c.start_stop();
        CHECK(c.save(20, 12800) == 0 && c.message() == M::Confirm);
        c.fine(12800); turn(c, 20, 12800); CHECK(c.save(20, 12800) == 0 && c.message() == M::Confirm);
    }
    {   // lowered or moving: stops, and the count has to be started again
        Calibration c; c.open(); c.allow(true); c.zero(); c.start_stop(); c.allow(false);
        CHECK(!c.update(0.02f, 0, 20, 12800) && c.step() == S::Align && c.message() == M::Aborted);
        c.jog_pressed(); CHECK(!c.running() && c.message() == M::Refused);
    }
    {   // no pulses
        Calibration c; c.open(); c.allow(true); c.zero(); c.start_stop();
        int i = 0; while (c.update(0.02f, 0, 20, 12800) && i < 1000) ++i;
        CHECK(i >= 99 && i <= 101 && c.jammed() && c.message() == M::NoPulses);
        CHECK(!c.update(0.02f, 0, 20, 12800) && !c.jammed());
        c.fine(12800); i = 0; while (c.update(0.02f, 0, 20, 12800) && i < 1000) ++i;
        CHECK(i <= 51 && c.message() == M::NoPulses);
    }
    {   // out of range
        Calibration c; c.open(); c.allow(true); c.zero(); c.start_stop(); c.start_stop();
        CHECK(c.save(20, 12800) == 0 && c.message() == M::OutOfRange);
    }
    std::printf(failures ? "%d failure(s)\n" : "OK\n", failures);
    return failures != 0;
}
