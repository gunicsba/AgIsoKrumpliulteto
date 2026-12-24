// clang++ -std=c++17 firmware/tests/test_test_run.cpp -o test_test_run.exe
#include "../src/pulse.hpp"
#include "../src/test_run.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using krumpli::TestRun;
using M = TestRun::Message;

/// A motor with a dead band and a time constant, an encoder, and the same rate filter as in the firmware.
struct Rig {
    TestRun run;
    krumpli::PulseRate rate{0.1f, 0.03f};
    float full = 9.0f, dead = 10.0f, tau = 0.15f;   // cup/s at 100 %, PWM %, s
    float speed = 0, pwm = 0, peak_error = 0;
    double position = 0;
    std::uint32_t counted = 0;
    float since = 1e9f, period = 0;

    void step(const TestRun::Params &p, int cycles) {
        for (int i = 0; i < cycles; ++i) {
            const float goal = pwm > dead ? full * (pwm - dead) / (100 - dead) : 0;
            speed += (goal - speed) * 0.02f / tau;
            position += speed * 0.02f * p.pulses_per_cup;
            const auto n = static_cast<std::uint32_t>(position) - counted;
            counted += n;
            since += 0.02f;
            if (n > 0) { period = since < 1e8f ? since / n : 0; since = 0; }
            const krumpli::PulseSample s{n, static_cast<std::uint32_t>(period * 1e6f), since > 1000 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(since * 1e6f)};
            rate.update(0.02f, s, 0.5f);
            pwm = run.update(0.02f, n, rate.hz(), p);
            peak_error = std::max(peak_error, std::fabs(run.error_cups()));
        }
    }
};

int main() {
    // the defaults of the pool: 6 km/h, 30 cm, 128 pulses
    const TestRun::Params def{6.0f, 0.3f, 128.0f, 1.5f, 0.8f, 2.5f, 1.5f, 0.5f};
    for (const float ppc : {20.0f, 128.0f, 300.0f}) {
        for (const float kmh : {2.0f, 4.0f, 6.0f}) {   // settles on the target, no lasting oscillation
            Rig r; auto p = def; p.pulses_per_cup = ppc; p.speed_kmh = kmh;
            r.run.allow(true); r.run.start_stop(p); r.step(p, 750);
            const double from = r.position; r.peak_error = 0; r.step(p, 500);
            const double cups_s = (r.position - from) / ppc / 10.0;
            std::printf("ppc %.0f, %.0f km/h: %.3f cup/s (target %.3f), peak error %.3f, max %.1f km/h\n", ppc, kmh, cups_s,
                        TestRun::target_cups_s(p), r.peak_error, r.run.max_speed_kmh());
            CHECK(r.run.running() && r.run.message() == M::Running);
            CHECK(std::fabs(cups_s / TestRun::target_cups_s(p) - 1.0) < 0.01);
            CHECK(r.peak_error < 0.2f);
        }
    }
    {   // too much for the drive: reported, then stopped
        Rig r; auto p = def; p.speed_kmh = 12.0f; r.run.allow(true); r.run.start_stop(p);
        r.step(p, 100); CHECK(r.run.message() == M::Limit); r.step(p, 500); CHECK(!r.run.running() && r.run.message() == M::Lag && r.pwm == 0);
    }
    {   // jam
        Rig r; r.full = 0; r.run.allow(true); r.run.start_stop(def); r.step(def, 75); CHECK(r.run.message() == M::Jam && r.pwm == 0);
    }
    {   // conditions and STOP
        Rig r; r.run.start_stop(def); CHECK(!r.run.running() && r.run.message() == M::Refused);
        r.run.allow(true); r.run.start_stop(def); r.step(def, 50); CHECK(r.pwm > 0);
        r.run.allow(false); r.step(def, 1); CHECK(r.pwm == 0 && r.run.message() == M::Aborted);
        r.run.allow(true); r.step(def, 1); CHECK(r.pwm == 0);   // does not restart by itself
        r.run.start_stop(def); CHECK(r.run.running()); r.run.start_stop(def); CHECK(!r.run.running() && r.run.message() == M::Stopped);
    }
    {   // more pulses than the input can count
        TestRun t; auto p = def; p.pulses_per_cup = 1000; t.allow(true); t.start_stop(p);
        CHECK(!t.running() && t.message() == M::TooFast);
    }
    std::printf(failures ? "%d failure(s)\n" : "OK\n", failures);
    return failures != 0;
}
