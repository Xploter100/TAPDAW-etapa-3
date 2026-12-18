// TAPDAW - por TAPELAB
// Eventos de notas que el motor entrega a los instrumentos (sin JUCE).
#pragma once

#include <cstdint>

namespace tap
{
    struct MidiEvent
    {
        enum Type : uint8_t { NoteOff = 0, NoteOn = 1, AllNotesOff = 2 };

        int offset = 0;               // muestra dentro del bloque
        uint8_t type = NoteOn;
        uint8_t pitch = 60;
        uint8_t velocity = 100;
    };
}
