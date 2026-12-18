// TAPDAW - por TAPELAB
// Constantes globales (sin dependencias de JUCE).
#pragma once

namespace tap
{
    constexpr int kMaxTracks    = 200;   // pistas de la playlist
    constexpr int kMaxChannels  = 100;   // canales del channel rack
    constexpr int kMaxInserts   = 64;    // inserts del mezclador (el 0 es el master)
    constexpr int kNumInserts   = kMaxInserts + 1;
    constexpr int kNumFxSlots   = 10;    // efectos por insert
    constexpr int kBeatsPerBar  = 4;     // compás 4/4
    constexpr int kTotalBars    = 128;   // longitud de la playlist en compases
}
