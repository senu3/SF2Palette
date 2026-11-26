// SPDX-License-Identifier: AGPL-3.0-only
#include "PerformanceShaper.h"

#include <cstdlib>
#include <iostream>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
}

int main()
{
    PerformanceShaper shaper;
    constexpr double rate = 48000.0;
    constexpr PerformanceBeat beat { 0.0, 2.0 / rate };

    shaper.setFamily(InstrumentFamily::piano);
    shaper.beginBlock({ 0 }, rate, beat);
    check(shaper.noteOn(0, 0, 60, 100)->velocity == 100, "Disabled shaping changed a note");
    shaper.beginBlock({ 0 }, rate, beat);
    check(shaper.noteOn(0, 0, 60, 100)->velocity == 100, "Zero strength changed a note");
    shaper.beginBlock({ 100 }, rate, beat);
    check(shaper.noteOn(0, 0, 60, 100)->velocity == 100, "Piano accent changed input");
    check(shaper.noteOn(6000, 0, 60, 100)->velocity == 100, "Piano repeat changed input");

    shaper.beginBlock({ 100 }, rate, std::nullopt);
    check(shaper.noteOn(12000, 0, 62, 80)->velocity == 80, "Piano contour changed input");
    check(shaper.noteOn(18000, 0, 60, 80)->velocity == 80, "Falling melody did not relax");
    for (const auto family : { InstrumentFamily::piano, InstrumentFamily::strings, InstrumentFamily::winds })
    {
        shaper.setFamily(family);
        shaper.beginChord(0, 60, 67, 0);
        check(shaper.noteOn(0, 0, 67, 85)->velocity == 85, "First chord tone changed");
        check(shaper.noteOn(0, 0, 60, 80)->velocity == 80, "Second chord tone changed");
    }

    shaper.setFamily(InstrumentFamily::strings);
    check(shaper.noteOn(0, 0, 60, 100)->velocity == 106, "String attack did not start a phrase");
    check(shaper.noteOn(1500, 0, 62, 100)->velocity == 86, "Overlapping string notes were not softened");

    shaper.setFamily(InstrumentFamily::winds);
    check(shaper.noteOn(0, 0, 60, 100)->velocity == 108, "Wind phrase did not start with an accent");
    shaper.noteOff(1200, 0, 60);
    check(shaper.noteOn(2000, 0, 64, 100)->velocity == 88, "Wind transition was not softened");
    shaper.noteOff(3000, 0, 64);
    check(shaper.noteOn(18000, 0, 64, 100)->velocity == 108, "Wind accent did not reset after a rest");

    for (const auto family : { InstrumentFamily::strings, InstrumentFamily::winds })
    {
        shaper.setFamily(family);
        shaper.beginBlock({50}, rate, beat);
        const bool strings = family == InstrumentFamily::strings;
        check(shaper.noteOn(0, 0, 60, 80)->velocity == (strings ? 82 : 83), "Half-strength attack changed");
        check(shaper.noteOn(1500, 0, 62, 80)->velocity == (strings ? 75 : 76), "Half-strength legato changed");
        check(shaper.noteOn(3000, 0, 74, 80)->velocity == 80, "Leap was softened");
    }
    shaper.beginBlock({100}, rate, beat);
    shaper.setFamily(InstrumentFamily::guitar);
    shaper.beginChord(0, 60, 72, 0);
    check(shaper.noteOn(100, 0, 60, 100).has_value(), "Ascending strum did not start on its lowest note");
    check(!shaper.noteOn(100, 0, 72, 100), "Ascending strum did not defer its highest note");
    check(!shaper.takeBefore(128), "A deferred note played too early");
    shaper.endBlock(128);
    const auto upperNote = shaper.takeBefore(1024);
    check(upperNote && upperNote->pitch == 72 && shaper.sampleOffset(*upperNote) == 644,
          "A deferred note did not cross the block boundary");

    shaper.beginChord(0, 60, 72, 0);
    check(shaper.noteOn(0, 0, 72, 100).has_value(), "Downstroke did not start on its highest note");
    check(!shaper.noteOn(0, 0, 60, 100), "Downstroke did not defer its lowest note");
    shaper.noteOff(32, 0, 60);
    check(!shaper.takeBefore(1024), "A cancelled delayed note became audible");

    shaper.beginChord(0, 60, 72, 0);
    check(!shaper.noteOn(0, 0, 72, 100), "The next strum did not reverse direction");
    shaper.clearChannel(0);
    check(!shaper.takeBefore(1024), "All-notes-off left a delayed note");
}
