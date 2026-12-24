// clang++ -std=c++17 firmware/tests/test_motor_test.cpp -o test_motor_test.exe
#include "../src/motor_test.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    using krumpli::MotorTest;
    {   // needs permission
        MotorTest m; m.pressed(0); CHECK(m.step(20, 20, 30, 0) == 0);
    }
    {   // runs while held, stops at once on release
        MotorTest m; m.allow(true); m.pressed(1000);
        for (unsigned t = 1020; t < 5000; t += 20) { if (t % 200 == 0) m.held(t); CHECK(m.step(t, 20, 30, 0) == 30); }
        m.stop(); CHECK(m.step(5000, 20, 30, 0) == 0);
        m.held(5010); CHECK(m.step(5020, 20, 30, 0) == 0);
    }
    {   // lost release: stops after 500 ms, a late held does not restart
        MotorTest m; m.allow(true); m.pressed(0);
        CHECK(m.step(500, 20, 30, 0) == 30); CHECK(m.step(501, 20, 30, 0) == 0);
        m.held(520); CHECK(m.step(540, 20, 30, 0) == 0);
        m.pressed(600); CHECK(m.step(620, 20, 30, 0) == 30);
    }
    {   // a held that arrives too late, before the cycle noticed the timeout
        MotorTest m; m.allow(true); m.pressed(0); m.held(900); CHECK(m.step(901, 20, 30, 0) == 0);
    }
    {   // losing permission (screen left, VT lost, OTA) needs a new press
        MotorTest m; m.allow(true); m.pressed(0); m.allow(false); m.allow(true); m.held(10); CHECK(m.step(20, 20, 30, 0) == 0);
    }
    {   // the key event is newer than the cycle time
        MotorTest m; m.allow(true); m.pressed(1005); CHECK(m.step(1000, 20, 30, 0) == 30);
    }
    {   // ramp, limits, timer wrap
        MotorTest m; m.allow(true); m.pressed(0xFFFFFFF0u);
        CHECK(m.step(4, 20, 200, 500) == 4); CHECK(m.step(24, 20, 200, 500) == 8); CHECK(m.step(44, 20, 200, 0) == 100);
        CHECK(m.step(64, 20, -5, 0) == 0);
    }
    std::printf(failures ? "%d failure(s)\n" : "OK\n", failures);
    return failures != 0;
}
