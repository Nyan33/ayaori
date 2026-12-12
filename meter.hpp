// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vector>

namespace ayaori {
struct Signature {
    int tick=0,numerator=4,denominator=4;
    int beatTicks() const noexcept;
    int barTicks() const noexcept{return beatTicks()*numerator;}
    bool operator==(const Signature&) const=default;
};
struct Position {
    int bar=1,beat=1,part=0;
    bool operator==(const Position&) const=default;
};
// Beat labels use the denominator, tempo always counts quarter notes.
// A change starts a new bar; an interrupted previous bar counts once.
// Musical positions are one-based except for the tick within a beat.
struct Meter {
    std::vector<Signature> points{{}};
    bool operator==(const Meter&) const=default;
    bool valid() const noexcept;
    const Signature& at(int tick) const noexcept;
    Position position(int tick) const noexcept;
    int tick(Position) const noexcept; // -1 for unreachable coordinates
    bool set(Signature);
    bool erase(int tick);
};
}
