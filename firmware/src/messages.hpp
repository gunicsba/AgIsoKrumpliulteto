#pragma once
// Message lines of the calibration and test run screens (40 characters in the pool).
#include "calibration.hpp"
#include "test_run.hpp"

#include <cstddef>
#include <string>

namespace krumpli {

/// UTF-8 to ISO 8859-2, for the Hungarian letters.
inline std::string latin2(const char *utf8) {
    std::string out;
    for (const char *p = utf8; *p; ++p) {
        const auto c = static_cast<unsigned char>(*p);
        if (c < 0x80 || !p[1]) {
            out += *p;
            continue;
        }
        const auto d = static_cast<unsigned char>(*++p);
        if (c == 0xC5) out += static_cast<char>(d == 0x91 ? 0xF5 : d == 0x90 ? 0xD5 : d == 0xB1 ? 0xFB : 0xDB);   // ő Ő ű Ű
        else out += static_cast<char>(d + 0x40);
    }
    return out;
}

inline std::string centered(const std::string &s, std::size_t length) {
    return s.size() < length ? std::string((length - s.size()) / 2, ' ') + s : s;
}

inline const char *message_text(Calibration::Message m) {
    using M = Calibration::Message;
    switch (m) {
    case M::Align: return "Állíts egy csészét a jelhez, majd NULLA!";
    case M::Zeroed: return "START: forgatás N csészényit";
    case M::Turning: return "Forog, számold a csészéket! STOP: áll";
    case M::Finish: return "FINOM: N. csésze a jelhez, majd MENTÉS";
    case M::Confirm: return "Nagy eltérés! Jó a darab? MENTÉS újra";
    case M::OutOfRange: return "Hibás érték, nincs elmentve";
    case M::Saved: return "Elmentve";
    case M::NoPulses: return "Nem jön impulzus a jeladóról!";
    case M::Refused: return "Csak álló, felemelt gépnél indul";
    case M::Aborted: return "Megszakadt, kezdd újra: ráállás, NULLA";
    }
    return "";
}

inline const char *message_text(TestRun::Message m) {
    using M = TestRun::Message;
    switch (m) {
    case M::Ready: return "START: indul, mint ültetéskor";
    case M::Running: return "Fut, STOP megállítja";
    case M::Limit: return "A hajtás nem bírja ezt a sebességet!";
    case M::Stopped: return "Megállítva";
    case M::Refused: return "Csak álló, felemelt gépnél indul";
    case M::TooFast: return "Túl sok impulzus a jeladó bemenetnek";
    case M::Aborted: return "Megszakadt";
    case M::Jam: return "Elakadás: nem jön impulzus a jeladóról";
    case M::Lag: return "Nagy lemaradás: kisebb km/h kell";
    }
    return "";
}

} // namespace krumpli
