// TAPDAW - por TAPELAB
// Núcleo del motor de audio (solo C++ estándar, sin JUCE).
//
// Flujo de la señal (como en un DAW clásico):
//   patrones (notas) ──► canales del channel rack (instrumento integrado o plugin externo)
//                              │ cada canal se envía a un insert del mezclador
//   clips de audio ──► pista de la playlist ──► insert del mezclador
//   insert: cadena de hasta 10 efectos (el ORDEN cambia el sonido) ► volumen/panorama ► master
//   master: cadena de efectos ► volumen ► salida
//
// Reglas del hilo de audio: no reserva memoria, no usa cerrojos.
//  - los controles son atómicos;
//  - la lista de clips y patrones se publica como una "foto" inmutable (Arrangement);
//  - los instrumentos y efectos se cambian intercambiando un puntero atómico;
//  - el orden de los efectos de un insert es un único número atómico.
#pragma once

#include "Constants.h"
#include "Dsp.h"
#include "Effects.h"
#include "Instrument.h"
#include "Midi.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace tap
{
    struct SampleCore
    {
        static constexpr int kPeakWindow = 256;   // frames por cada pico guardado

        double rate = 44100.0;
        int64_t frames = 0;
        std::vector<int16_t> pcm;     // L,R,L,R,... en 16 bits
        std::vector<float> peaks;     // pico máximo por ventana (para dibujar la onda)

        double seconds() const noexcept { return rate > 0.0 ? (double) frames / rate : 0.0; }
        size_t bytes() const noexcept   { return pcm.size() * sizeof (int16_t) + peaks.size() * sizeof (float); }
    };

    struct NoteRT
    {
        double start = 0.0;       // en pulsos, dentro del patrón
        double length = 0.25;     // en pulsos
        int pitch = 60;
        int velocity = 100;
        int channel = 0;          // canal del channel rack que toca la nota
    };

    struct PatternRT
    {
        double lengthBeats = 4.0;
        std::vector<NoteRT> notes;
    };

    struct ClipRT
    {
        int track = 0;
        double startBeat = 0.0;
        double lengthBeats = 0.0;                 // solo clips de patrón (se repite el patrón)
        const SampleCore* sample = nullptr;       // clip de audio
        int pattern = -1;                         // clip de patrón: índice en Arrangement::patterns
    };

    struct Arrangement
    {
        std::vector<ClipRT> clips;
        std::vector<PatternRT> patterns;
    };

    //==============================================================================
    struct FxSlot
    {
        std::atomic<Effect*> fx { nullptr };
        std::atomic<bool> bypass { false };
    };

    // Cadena de efectos: "order" guarda en qué orden se aplican las ranuras (4 bits por posición),
    // así reordenar es un solo cambio atómico y nunca se aplica un efecto dos veces.
    struct FxChain
    {
        static constexpr uint64_t identity() noexcept
        {
            uint64_t o = 0;
            for (int i = 0; i < kNumFxSlots; ++i) o |= (uint64_t) i << (4 * i);
            return o;
        }

        std::array<FxSlot, (size_t) kNumFxSlots> slots;
        std::atomic<uint64_t> order { identity() };

        // Posición visible (0..9) → ranura física
        int physical (int pos) const noexcept { return (int) ((order.load (std::memory_order_acquire) >> (4 * pos)) & 0xF); }
    };

    struct InsertState
    {
        std::atomic<float> gain { 0.8f };
        std::atomic<float> pan  { 0.0f };       // -1 (izquierda) .. 1 (derecha)
        std::atomic<float> peakL { 0.0f }, peakR { 0.0f };
        std::atomic<bool>  mute { false };
        std::atomic<bool>  solo { false };
        FxChain chain;
    };

    struct ChannelState
    {
        std::atomic<Effect*> instrument { nullptr };
        std::atomic<int> insert { 0 };          // insert del mezclador al que se envía
        std::atomic<float> gain { 0.8f };
        std::atomic<float> pan  { 0.0f };
        std::atomic<bool> mute  { false };
    };

    struct PlaylistTrackState
    {
        std::atomic<bool> mute { false };
        std::atomic<bool> solo { false };
        std::atomic<bool> armed { false };      // armada para grabar
        std::atomic<int> insert { 0 };          // insert al que van sus clips de audio
    };

    //==============================================================================
    class EngineCore
    {
    public:
        static constexpr int kChunk = 512;

        EngineCore()
            : bus ((size_t) kNumInserts * 2 * (size_t) kChunk, 0.0f)
        {
            producerLock.clear();
            setSampleRate (44100.0);
        }

        // Se llama con el audio parado (al abrir o cambiar de dispositivo).
        void setSampleRate (double sr)
        {
            const double rate = sr > 0.0 ? sr : 44100.0;
            deviceRate.store (rate);

            for (auto& c : channels)
                if (Effect* fx = c.instrument.load())
                    fx->prepare (rate);

            for (auto& ins : inserts)
                for (auto& s : ins.chain.slots)
                    if (Effect* fx = s.fx.load())
                        fx->prepare (rate);
        }

        //==============================================================================
        // Hilo de mensajes

        // Publica una nueva lista de clips y patrones para el hilo de audio.
        void publish (Arrangement a)
        {
            auto arr = std::make_unique<Arrangement> (std::move (a));
            const Arrangement* raw = arr.get();
            owned.push_back (std::move (arr));
            live.store (raw, std::memory_order_release);

            // Se conservan las últimas fotos por si el hilo de audio aún usa una anterior.
            while (owned.size() > 24)
                owned.erase (owned.begin());
        }

        // Instala (o quita, con nullptr) el instrumento de un canal. Devuelve el puntero instalado.
        Effect* setChannelInstrument (int channel, std::unique_ptr<Effect> fx)
        {
            if (channel < 0 || channel >= kMaxChannels)
                return nullptr;

            return install (channels[(size_t) channel].instrument, std::move (fx));
        }

        Effect* getChannelInstrument (int channel) noexcept
        {
            return (channel >= 0 && channel < kMaxChannels) ? channels[(size_t) channel].instrument.load (std::memory_order_acquire) : nullptr;
        }

        // Ranuras de efectos. insert 0 = master. pos = posición visible en la lista (0..9).
        Effect* setEffect (int insert, int pos, std::unique_ptr<Effect> fx)
        {
            FxSlot* s = slotAt (insert, pos);
            return s != nullptr ? install (s->fx, std::move (fx)) : nullptr;
        }

        Effect* setEffect (int insert, int pos, EffectKind kind)
        {
            return setEffect (insert, pos, kind == EffectKind::None ? nullptr : createEffect (kind, deviceRate.load()));
        }

        Effect* getEffect (int insert, int pos) noexcept
        {
            FxSlot* s = slotAt (insert, pos);
            return s != nullptr ? s->fx.load (std::memory_order_acquire) : nullptr;
        }

        FxSlot* slotAt (int insert, int pos) noexcept
        {
            if (insert < 0 || insert >= kNumInserts || pos < 0 || pos >= kNumFxSlots)
                return nullptr;

            auto& chain = inserts[(size_t) insert].chain;
            return &chain.slots[(size_t) chain.physical (pos)];
        }

        // Mueve un efecto de una posición a otra (cambia el orden de la cadena). Es un solo cambio atómico.
        void moveEffect (int insert, int from, int to)
        {
            if (insert < 0 || insert >= kNumInserts || from < 0 || from >= kNumFxSlots || to < 0 || to >= kNumFxSlots || from == to)
                return;

            auto& chain = inserts[(size_t) insert].chain;
            const uint64_t old = chain.order.load();
            int seq[kNumFxSlots];

            for (int i = 0; i < kNumFxSlots; ++i)
                seq[i] = (int) ((old >> (4 * i)) & 0xF);

            const int moved = seq[from];

            if (from < to) for (int i = from; i < to; ++i) seq[i] = seq[i + 1];
            else           for (int i = from; i > to; --i) seq[i] = seq[i - 1];

            seq[to] = moved;

            uint64_t packed = 0;

            for (int i = 0; i < kNumFxSlots; ++i)
                packed |= (uint64_t) seq[i] << (4 * i);

            chain.order.store (packed, std::memory_order_release);
        }

        double sampleRate() const noexcept { return deviceRate.load(); }

        // Vuelve a dejar los efectos de un insert en su orden original (al crear/abrir proyectos).
        void resetEffectOrder (int insert) noexcept
        {
            if (insert >= 0 && insert < kNumInserts)
                inserts[(size_t) insert].chain.order.store (FxChain::identity());
        }

        double samplesPerBeat() const noexcept
        {
            return 60.0 / std::max (1.0, bpm.load()) * deviceRate.load();
        }

        double getPositionBeats() const noexcept
        {
            return (double) position.load() / samplesPerBeat();
        }

        void seekBeats (double beats)
        {
            position.store ((int64_t) std::llround (std::max (0.0, beats) * samplesPerBeat()));
        }

        bool isPlaying() const noexcept { return playing.load(); }

        void togglePlay()
        {
            if (playing.load())
            {
                playing.store (false);
                return;
            }

            if ((double) position.load() >= endSample())
                position.store (0);

            playing.store (true);
        }

        void stopAndRewind()
        {
            playing.store (false);
            position.store (0);
        }

        void startPreview (const SampleCore* s)
        {
            previewPos.store (0);
            previewSample.store (s);
        }

        void stopPreview() { previewSample.store (nullptr); }

        // Notas en vivo (clic en el teclado del piano roll, teclado MIDI, ...). Se pueden llamar desde
        // cualquier hilo. on=false suelta la nota. audition=true la suelta sola a los 0,3 s.
        void liveNote (int channel, int pitch, int velocity, bool on, bool audition = false)
        {
            if (channel < 0 || channel >= kMaxChannels)
                return;

            while (producerLock.test_and_set (std::memory_order_acquire)) {}

            const unsigned w = qWrite.load (std::memory_order_relaxed);
            const unsigned next = (w + 1) % kQueue;

            if (next != qRead.load (std::memory_order_acquire))
            {
                queue[w] = { channel, pitch, velocity, audition ? 3 : (on ? 1 : 0) };
                qWrite.store (next, std::memory_order_release);
            }

            producerLock.clear (std::memory_order_release);
        }

        //==============================================================================
        // Grabación: la interfaz reserva la memoria antes de empezar.
        bool prepareRecording (double maxSeconds)
        {
            recData.assign ((size_t) (deviceRate.load() * maxSeconds) * 2, 0);
            recCapacity = (int64_t) (recData.size() / 2);
            recFrames.store (0);
            return ! recData.empty();
        }

        void startRecording()
        {
            recStartPos = position.load();
            recFrames.store (0);
            recording.store (true);
        }

        // Para de grabar y entrega los datos (estéreo entrelazado, 16 bits). startPos = muestra de la línea de tiempo.
        std::vector<int16_t> stopRecording (int64_t& startPos, int64_t& frames)
        {
            recording.store (false);
            startPos = recStartPos;
            frames = std::min (recFrames.load(), recCapacity);
            recData.resize ((size_t) frames * 2);
            std::vector<int16_t> out;
            out.swap (recData);
            return out;
        }

        bool isRecording() const noexcept { return recording.load(); }

        //==============================================================================
        // Hilo de audio: escribe numSamples muestras (outR puede ser nullptr = salida mono).
        // inL/inR: entrada de la interfaz de audio (puede ser nullptr).
        void renderBlock (float* outL, float* outR, int numSamples, const float* inL = nullptr, const float* inR = nullptr)
        {
            int done = 0;

            while (done < numSamples)
            {
                const int n = std::min (kChunk, numSamples - done);

                if (recording.load (std::memory_order_relaxed) && inL != nullptr)
                    captureInput (inL + done, inR != nullptr ? inR + done : inL + done, n);

                renderChunk (n);

                for (int i = 0; i < n; ++i)
                {
                    if (outR != nullptr)
                    {
                        outL[done + i] = mixL[(size_t) i];
                        outR[done + i] = mixR[(size_t) i];
                    }
                    else
                    {
                        outL[done + i] = 0.5f * (mixL[(size_t) i] + mixR[(size_t) i]);
                    }
                }

                done += n;
            }
        }

        //==============================================================================
        // Estado compartido (atómico)
        std::atomic<bool>   playing    { false };
        std::atomic<bool>   metronome  { false };
        std::atomic<double> bpm        { 120.0 };
        std::atomic<int64_t> position  { 0 };
        std::atomic<int>    numTracks  { 1 };      // pistas visibles (para el solo de pistas)

        std::array<PlaylistTrackState, (size_t) kMaxTracks> tracks;
        std::array<ChannelState, (size_t) kMaxChannels> channels;
        std::array<InsertState, (size_t) kNumInserts> inserts;      // 0 = master

    private:
        static constexpr int kFadeSamples = 64;
        static constexpr unsigned kQueue = 256;
        static constexpr int kMaxEvents = 256;      // notas por canal y bloque
        static constexpr int kMaxPending = 4096;    // notas esperando su "soltar"

        struct LiveEvent { int channel = 0, pitch = 60, velocity = 100, type = 1; };   // type: 0 off, 1 on, 3 audición
        struct EventList { std::array<MidiEvent, (size_t) kMaxEvents> ev; int count = 0; };
        struct PendingOff { bool active = false; int channel = 0, pitch = 0; int64_t left = 0; };

        Effect* install (std::atomic<Effect*>& target, std::unique_ptr<Effect> fx)
        {
            Effect* raw = fx.get();
            Effect* old = target.exchange (raw, std::memory_order_acq_rel);

            if (fx != nullptr)
                effectsOwned.push_back (std::move (fx));

            if (old != nullptr)
            {
                for (size_t i = 0; i < effectsOwned.size(); ++i)
                {
                    if (effectsOwned[i].get() == old)
                    {
                        effectsRetired.push_back (std::move (effectsOwned[i]));
                        effectsOwned.erase (effectsOwned.begin() + (std::ptrdiff_t) i);
                        break;
                    }
                }

                // El hilo de audio puede estar usando el efecto anterior unos instantes más.
                while (effectsRetired.size() > 16)
                    effectsRetired.erase (effectsRetired.begin());
            }

            return raw;
        }

        double endSample() const noexcept
        {
            return (double) (kTotalBars * kBeatsPerBar) * samplesPerBeat();
        }

        float* busL (int i) noexcept { return bus.data() + (size_t) (i * 2) * (size_t) kChunk; }
        float* busR (int i) noexcept { return bus.data() + (size_t) (i * 2 + 1) * (size_t) kChunk; }

        // Interpolación lineal sobre un frame fraccionario (0 <= srcPos < frames).
        static inline void readLinear (const SampleCore& s, double srcPos, float& l, float& r) noexcept
        {
            const int64_t ip = (int64_t) srcPos;
            const float fr = (float) (srcPos - (double) ip);
            const int64_t ip1 = std::min<int64_t> (ip + 1, s.frames - 1);
            const int16_t* a = s.pcm.data() + (size_t) ip * 2;
            const int16_t* b = s.pcm.data() + (size_t) ip1 * 2;
            constexpr float k = 1.0f / 32768.0f;
            l = ((float) a[0] + ((float) b[0] - (float) a[0]) * fr) * k;
            r = ((float) a[1] + ((float) b[1] - (float) a[1]) * fr) * k;
        }

        static void panGains (float pan, float& gl, float& gr) noexcept
        {
            const float angle = dsp::clamp01 ((pan + 1.0f) * 0.5f) * (float) (dsp::kPi * 0.5);
            gl = std::cos (angle) * 1.41421356f;
            gr = std::sin (angle) * 1.41421356f;
        }

        void captureInput (const float* inL, const float* inR, int n) noexcept
        {
            const int64_t f = recFrames.load (std::memory_order_relaxed);

            if (f + n > recCapacity)
                return;

            int16_t* dst = recData.data() + (size_t) f * 2;

            for (int i = 0; i < n; ++i)
            {
                dst[2 * i]     = (int16_t) (std::max (-1.0f, std::min (1.0f, inL[i])) * 32767.0f);
                dst[2 * i + 1] = (int16_t) (std::max (-1.0f, std::min (1.0f, inR[i])) * 32767.0f);
            }

            recFrames.store (f + n, std::memory_order_release);
        }

        void addEvent (int ch, int offset, uint8_t type, int pitch, int vel) noexcept
        {
            EventList& el = events[(size_t) ch];

            if (el.count >= kMaxEvents)
                return;

            MidiEvent& m = el.ev[(size_t) el.count++];
            m.offset = offset;
            m.type = type;
            m.pitch = (uint8_t) std::max (0, std::min (127, pitch));
            m.velocity = (uint8_t) std::max (1, std::min (127, vel));
        }

        void schedulePending (int ch, int pitch, int64_t left) noexcept
        {
            for (auto& p : pending)
            {
                if (! p.active)
                {
                    p.active = true;
                    p.channel = ch;
                    p.pitch = pitch;
                    p.left = left;
                    return;
                }
            }
        }

        // Programa soltar una nota: "endFromChunkStart" = muestras desde el inicio de este bloque.
        // Si cae dentro del bloque actual se suelta en su muestra exacta; si no, queda pendiente.
        void scheduleOff (int ch, int pitch, int64_t endFromChunkStart, int n) noexcept
        {
            if (endFromChunkStart < n)
                addEvent (ch, (int) std::max<int64_t> (0, endFromChunkStart), MidiEvent::NoteOff, pitch, 64);
            else
                schedulePending (ch, pitch, endFromChunkStart - n);
        }

        void releaseEverything() noexcept
        {
            for (int c = 0; c < kMaxChannels; ++c)
                if (channels[(size_t) c].instrument.load (std::memory_order_relaxed) != nullptr)
                    addEvent (c, 0, MidiEvent::AllNotesOff, 0, 1);

            for (auto& p : pending)
                p.active = false;
        }

        void processChain (FxChain& chain, float* l, float* r, int n, double curBpm) noexcept
        {
            const uint64_t order = chain.order.load (std::memory_order_acquire);

            for (int pos = 0; pos < kNumFxSlots; ++pos)
            {
                FxSlot& slot = chain.slots[(size_t) ((order >> (4 * pos)) & 0xF)];
                Effect* fx = slot.fx.load (std::memory_order_acquire);

                if (fx != nullptr && ! slot.bypass.load (std::memory_order_relaxed))
                    fx->process (l, r, n, curBpm);
            }
        }

        static bool chainHasEffects (const FxChain& chain) noexcept
        {
            for (const auto& s : chain.slots)
                if (s.fx.load (std::memory_order_relaxed) != nullptr)
                    return true;

            return false;
        }

        bool trackAudible (int t, bool anySolo) const noexcept
        {
            const auto& ts = tracks[(size_t) t];
            return ! ts.mute.load (std::memory_order_relaxed) && (! anySolo || ts.solo.load (std::memory_order_relaxed));
        }

        void renderChunk (int n)
        {
            mixL.fill (0.0f);
            mixR.fill (0.0f);
            std::fill (bus.begin(), bus.end(), 0.0f);
            touched.fill (false);

            for (auto& el : events)
                el.count = 0;

            const double rate = deviceRate.load();
            const double spb = samplesPerBeat();
            const double curBpm = bpm.load();
            const bool isPlaying = playing.load();
            const int64_t pos = position.load();

            // Cambios de transporte: al parar o saltar, las notas se sueltan.
            if ((isPlaying && (! wasPlaying || pos != expectedPos)) || (! isPlaying && wasPlaying))
                releaseEverything();

            wasPlaying = isPlaying;
            expectedPos = pos + n;

            // 1) "Soltar" pendientes de notas anteriores
            for (auto& p : pending)
            {
                if (! p.active)
                    continue;

                if (p.left < n)
                {
                    addEvent (p.channel, (int) std::max<int64_t> (0, p.left), MidiEvent::NoteOff, p.pitch, 64);
                    p.active = false;
                }
                else
                {
                    p.left -= n;
                }
            }

            // 2) Notas en vivo (interfaz o teclado MIDI)
            for (;;)
            {
                const unsigned r0 = qRead.load (std::memory_order_relaxed);

                if (r0 == qWrite.load (std::memory_order_acquire))
                    break;

                const LiveEvent ev = queue[r0];
                qRead.store ((r0 + 1) % kQueue, std::memory_order_release);

                if (ev.type == 0)
                {
                    addEvent (ev.channel, 0, MidiEvent::NoteOff, ev.pitch, 64);
                }
                else
                {
                    addEvent (ev.channel, 0, MidiEvent::NoteOn, ev.pitch, ev.velocity);

                    if (ev.type == 3)
                        scheduleOff (ev.channel, ev.pitch, (int64_t) (0.3 * rate), n);
                }
            }

            // 3) Clips de audio y notas de los patrones
            if (isPlaying)
            {
                bool anySolo = false;
                const int nt = std::min (kMaxTracks, std::max (1, numTracks.load()));

                for (int t = 0; t < nt; ++t)
                    if (tracks[(size_t) t].solo.load (std::memory_order_relaxed))
                        anySolo = true;

                if (const Arrangement* arr = live.load (std::memory_order_acquire))
                {
                    for (const ClipRT& c : arr->clips)
                    {
                        if (c.track < 0 || c.track >= kMaxTracks || ! trackAudible (c.track, anySolo))
                            continue;

                        if (c.sample != nullptr)
                            renderAudioClip (c, pos, n, rate, spb);
                        else if (c.pattern >= 0 && c.pattern < (int) arr->patterns.size())
                            triggerPattern (c, arr->patterns[(size_t) c.pattern], pos, n, spb);
                    }
                }
            }

            // 4) Canales: cada instrumento recibe sus notas y su sonido va a su insert
            for (int c = 0; c < kMaxChannels; ++c)
            {
                ChannelState& cs = channels[(size_t) c];
                Effect* inst = cs.instrument.load (std::memory_order_acquire);

                if (inst == nullptr)
                    continue;

                EventList& el = events[(size_t) c];
                std::sort (el.ev.begin(), el.ev.begin() + el.count, [] (const MidiEvent& a, const MidiEvent& b)
                {
                    if (a.offset != b.offset) return a.offset < b.offset;
                    return (a.type == MidiEvent::NoteOn ? 1 : 0) < (b.type == MidiEvent::NoteOn ? 1 : 0);
                });

                chanL.fill (0.0f);
                chanR.fill (0.0f);
                inst->processWithMidi (chanL.data(), chanR.data(), n, curBpm, el.ev.data(), el.count);

                if (cs.mute.load (std::memory_order_relaxed))
                    continue;

                const int target = std::max (0, std::min (kMaxInserts, cs.insert.load (std::memory_order_relaxed)));
                float gl, gr;
                panGains (cs.pan.load (std::memory_order_relaxed), gl, gr);
                gl *= cs.gain.load (std::memory_order_relaxed);
                gr *= cs.gain.load (std::memory_order_relaxed);

                float* bl = busL (target);
                float* br = busR (target);

                for (int i = 0; i < n; ++i)
                {
                    bl[i] += chanL[(size_t) i] * gl;
                    br[i] += chanR[(size_t) i] * gr;
                }

                touched[(size_t) target] = true;
            }

            // 5) Inserts 1..64: efectos → volumen/panorama → master
            bool anyInsertSolo = false;

            for (int i = 1; i < kNumInserts; ++i)
                if (inserts[(size_t) i].solo.load (std::memory_order_relaxed))
                    anyInsertSolo = true;

            for (int i = 1; i < kNumInserts; ++i)
            {
                InsertState& ins = inserts[(size_t) i];
                const bool hasFx = chainHasEffects (ins.chain);

                if (! touched[(size_t) i] && ! hasFx)
                {
                    ins.peakL.store (ins.peakL.load() * 0.85f);
                    ins.peakR.store (ins.peakR.load() * 0.85f);
                    continue;
                }

                float* bl = busL (i);
                float* br = busR (i);
                processChain (ins.chain, bl, br, n, curBpm);

                float gl, gr;
                panGains (ins.pan.load(), gl, gr);
                gl *= ins.gain.load();
                gr *= ins.gain.load();

                const bool audible = ! ins.mute.load() && (! anyInsertSolo || ins.solo.load());
                float* ml = busL (0);
                float* mr = busR (0);
                float pl = 0.0f, pr = 0.0f;

                for (int k = 0; k < n; ++k)
                {
                    const float l = bl[k] * gl;
                    const float r = br[k] * gr;
                    pl = std::max (pl, std::abs (l));
                    pr = std::max (pr, std::abs (r));

                    if (audible)
                    {
                        ml[k] += l;
                        mr[k] += r;
                    }
                }

                ins.peakL.store (std::max (ins.peakL.load() * 0.90f, pl));
                ins.peakR.store (std::max (ins.peakR.load() * 0.90f, pr));
            }

            // 6) Master
            InsertState& master = inserts[0];
            float* ml = busL (0);
            float* mr = busR (0);
            processChain (master.chain, ml, mr, n, curBpm);

            // Metrónomo
            if (isPlaying && metronome.load())
            {
                const double nextBeat = std::ceil ((double) pos / spb) * spb;

                if (nextBeat < (double) (pos + n))
                {
                    const long long beatIndex = std::llround (nextBeat / spb);
                    clickAge = -(int) (nextBeat - (double) pos);
                    clickLen = (int) (0.045 * rate);
                    clickActive = true;
                    clickPhase = 0.0f;
                    const float freq = (beatIndex % kBeatsPerBar == 0) ? 1600.0f : 1000.0f;
                    clickInc = (float) (dsp::kTwoPi * freq / rate);
                }

                if (clickActive)
                {
                    for (int i = 0; i < n; ++i)
                    {
                        if (clickAge >= 0)
                        {
                            const float env = std::exp (-5.0f * (float) clickAge / (float) clickLen);
                            const float v = std::sin (clickPhase) * env * 0.35f;
                            clickPhase += clickInc;
                            ml[i] += v;
                            mr[i] += v;
                        }

                        if (++clickAge >= clickLen)
                        {
                            clickActive = false;
                            break;
                        }
                    }
                }
            }

            // Previsualización del explorador
            if (const SampleCore* ps = previewSample.load())
            {
                const double ratio = ps->rate / rate;
                const int64_t pp = previewPos.load();
                int i = 0;

                for (; i < n; ++i)
                {
                    const double sp = ((double) pp + (double) i) * ratio;

                    if ((int64_t) sp >= ps->frames)
                    {
                        previewSample.store (nullptr);
                        break;
                    }

                    float l = 0.0f, r = 0.0f;
                    readLinear (*ps, sp, l, r);
                    ml[i] += l * 0.8f;
                    mr[i] += r * 0.8f;
                }

                previewPos.store (pp + i);
            }

            // Volumen y panorama del master, limitador duro y medidores
            float gl, gr;
            panGains (master.pan.load(), gl, gr);
            gl *= master.gain.load();
            gr *= master.gain.load();
            const bool masterMuted = master.mute.load();
            float pl = 0.0f, pr = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                const float l = masterMuted ? 0.0f : std::min (1.0f, std::max (-1.0f, dsp::sanitize (ml[i]) * gl));
                const float r = masterMuted ? 0.0f : std::min (1.0f, std::max (-1.0f, dsp::sanitize (mr[i]) * gr));
                mixL[(size_t) i] = l;
                mixR[(size_t) i] = r;
                pl = std::max (pl, std::abs (l));
                pr = std::max (pr, std::abs (r));
            }

            master.peakL.store (std::max (master.peakL.load() * 0.90f, pl));
            master.peakR.store (std::max (master.peakR.load() * 0.90f, pr));

            if (isPlaying)
            {
                const double newPos = (double) pos + (double) n;

                if (newPos >= endSample())
                {
                    playing.store (false);
                    position.store ((int64_t) endSample());
                }
                else
                {
                    position.store (pos + n);
                }
            }
        }

        void renderAudioClip (const ClipRT& c, int64_t pos, int n, double rate, double spb) noexcept
        {
            const SampleCore* s = c.sample;

            if (s->frames <= 0)
                return;

            const double ratio = s->rate / rate;               // frames de origen por muestra de salida
            const double startS = c.startBeat * spb;           // inicio del clip (muestras de salida)
            const double lenS = (double) s->frames / ratio;    // duración del clip (muestras de salida)

            if (startS >= (double) (pos + n) || startS + lenS <= (double) pos)
                return;

            const int i0 = (int) std::max (0.0, std::ceil (startS - (double) pos));
            const int i1 = (int) std::min ((double) n, std::ceil (startS + lenS - (double) pos));

            const int target = std::max (0, std::min (kMaxInserts, tracks[(size_t) c.track].insert.load (std::memory_order_relaxed)));
            float* bl = busL (target);
            float* br = busR (target);
            touched[(size_t) target] = true;

            for (int i = i0; i < i1; ++i)
            {
                const double rel = ((double) pos + (double) i) - startS;
                const double sp = rel * ratio;

                if ((int64_t) sp >= s->frames)
                    break;

                float l = 0.0f, r = 0.0f;
                readLinear (*s, sp, l, r);

                // Fundidos de 64 muestras al inicio y al final: evitan clics.
                const double toEnd = lenS - rel;
                const float g = (float) std::min ({ 1.0, rel / (double) kFadeSamples, toEnd / (double) kFadeSamples });

                bl[i] += l * g;
                br[i] += r * g;
            }
        }

        // Lanza las notas del patrón cuyo inicio cae dentro de este bloque.
        void triggerPattern (const ClipRT& c, const PatternRT& pat, int64_t pos, int n, double spb) noexcept
        {
            const double clipStartS = c.startBeat * spb;
            const double clipEndS = clipStartS + c.lengthBeats * spb;
            const double patLenS = pat.lengthBeats * spb;

            if (patLenS <= 0.0 || clipStartS >= (double) (pos + n) || clipEndS <= (double) pos)
                return;

            for (const NoteRT& note : pat.notes)
            {
                if (note.channel < 0 || note.channel >= kMaxChannels || note.start < 0.0 || note.start >= pat.lengthBeats)
                    continue;

                if (channels[(size_t) note.channel].instrument.load (std::memory_order_relaxed) == nullptr)
                    continue;

                const double base = clipStartS + note.start * spb;
                const int kc = (int) std::floor (((double) pos - base) / patLenS);
                const double maxLen = std::min (note.length, pat.lengthBeats - note.start);
                const int64_t len = std::max<int64_t> (1, (int64_t) std::llround (maxLen * spb));

                for (int k = std::max (0, kc - 1); k <= kc + 2; ++k)
                {
                    const double s = base + (double) k * patLenS;

                    if (s < (double) pos || s >= (double) (pos + n) || s >= clipEndS)
                        continue;

                    const int offset = (int) (s - (double) pos);
                    addEvent (note.channel, offset, MidiEvent::NoteOn, note.pitch, note.velocity);
                    scheduleOff (note.channel, note.pitch, (int64_t) offset + len, n);
                }
            }
        }

        //==============================================================================
        std::atomic<const Arrangement*> live { nullptr };
        std::vector<std::unique_ptr<Arrangement>> owned;
        std::vector<std::unique_ptr<Effect>> effectsOwned, effectsRetired;

        std::atomic<double> deviceRate { 44100.0 };

        std::atomic<const SampleCore*> previewSample { nullptr };
        std::atomic<int64_t> previewPos { 0 };

        std::array<LiveEvent, kQueue> queue;
        std::atomic<unsigned> qWrite { 0 }, qRead { 0 };
        std::atomic_flag producerLock = ATOMIC_FLAG_INIT;

        std::vector<float> bus;
        std::array<bool, (size_t) kNumInserts> touched {};
        std::array<EventList, (size_t) kMaxChannels> events;
        std::array<PendingOff, (size_t) kMaxPending> pending;
        std::array<float, (size_t) kChunk> mixL {}, mixR {}, chanL {}, chanR {};

        // Grabación
        std::atomic<bool> recording { false };
        std::atomic<int64_t> recFrames { 0 };
        int64_t recCapacity = 0, recStartPos = 0;
        std::vector<int16_t> recData;

        // Solo hilo de audio
        bool wasPlaying = false;
        int64_t expectedPos = 0;
        bool clickActive = false;
        int clickAge = 0, clickLen = 1;
        float clickPhase = 0.0f, clickInc = 0.0f;
    };
}
