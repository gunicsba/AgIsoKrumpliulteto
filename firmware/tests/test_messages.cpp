// clang++ -std=c++17 firmware/tests/test_messages.cpp -o test_messages.exe
#include "../src/messages.hpp"
#include <cstdio>

int main() {
    using namespace krumpli;
    int failures = 0;
    const auto check = [&](const char *t) {
        const std::string s = latin2(t);
        if (s.empty() || s.size() > 40) { ++failures; std::printf("FAIL %zu characters: %s\n", s.size(), t); }
    };
    for (int i = 0; i <= static_cast<int>(Calibration::Message::Aborted); ++i) check(message_text(static_cast<Calibration::Message>(i)));
    for (int i = 0; i <= static_cast<int>(TestRun::Message::Lag); ++i) check(message_text(static_cast<TestRun::Message>(i)));
    if (latin2("áÉőŰ") != "\xE1\xC9\xF5\xDB") { ++failures; std::printf("FAIL latin2\n"); }
    if (centered("ab", 6) != "  ab") { ++failures; std::printf("FAIL centered\n"); }
    std::printf(failures ? "%d failure(s)\n" : "OK\n", failures);
    return failures != 0;
}
