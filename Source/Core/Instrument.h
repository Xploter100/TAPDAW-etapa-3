// TAPDAW - por TAPELAB
// Instrumentos integrados (solo C++ estándar): sintetizador polifónico y sonidos de batería
// sintéticos. No usan samples, así que casi no ocupan memoria. Son "efectos" especiales que
// reciben notas (igual que un plugin externo), así que el canal no distingue entre unos y otros.
#pragma once

#include "Effects.h"

#include <array>

namespace tap
{
    namespace drums
    {
        enum : int { Kick = 0, Snare, HatClosed, HatOpen, Clap, TomLow, TomHigh, Rim, Count };

        inline const char* name (int type) noexcept
        {
            static const char* names[Count] = { "Bombo", "Caja", "Hi-hat", "Hi-hat abierto", "Palmas",
                                                "Tom grave", "Tom agudo", "Rim" };
            return names[(type >= 0 && type < Count) ? type : 0];
        }
    }

    //==============================================================================
    // Sintetizador: onda (seno/sierra/cuadrada/triangular), envolvente ADSR y filtro paso bajo.
    class SynthFx : public Effect
    {
    public:
        static constexpr int kVoices = 16;

        SynthFx() : Effect (EffectKind::Synth) {}

        bool isInstrument() const noexcept override { return true; }

        void prepare (double s) override
        {
            Effect::prepare (s);

            for (auto& v : voices)
                v.active = false;
        }

        void process (float* l, float* r, int n, double bpm) override { processWithMidi (l, r, n, bpm, nullptr, 0); }

        void processWithMidi (float* l, float* r, int n, double, const MidiEvent* ev, int numEv) override
        {
            computeConstants();

            int pos = 0;

            for (int e = 0; e <= numEv; ++e)
            {
                const int end = e < numEv ? std::min (n, std::max (pos, ev[e].offset)) : n;

                if (end > pos)
                    renderSegment (l + pos, r + pos, end - pos);

                pos = end;

                if (e < numEv)
                    handleEvent (ev[e]);
            }
        }

    private:
        struct Voice
        {
            bool active = false, held = false;
            int pitch = 60, stage = 0;
            float vel = 1.0f, env = 0.0f, z1 = 0.0f, z2 = 0.0f;
            double phase = 0.0, phase2 = 0.37, inc = 0.0;
            uint64_t order = 0;
        };

        void computeConstants()
        {
            wave = std::min (3, (int) (get (0) * 3.0f + 0.5f));
            sustain = get (3);

            const double atkSec = 0.002 + (double) get (1) * get (1) * 2.0;
            const double decSec = 0.01 + (double) get (2) * get (2) * 3.0;
            const double relSec = 0.01 + (double) get (4) * get (4) * 3.0;

            attackInc = (float) (1.0 / (atkSec * sr));
            decayStep = (float) ((1.0 - sustain) / (decSec * sr));
            relCoef = (float) std::exp (-6.9 / (relSec * sr));

            filt.setLowpass (sr, 40.0 * std::pow (2.0, (double) get (5) * 9.0), 0.6 + (double) get (6) * 8.0);
        }

        void handleEvent (const MidiEvent& e)
        {
            if (e.type == MidiEvent::NoteOn)
            {
                Voice* v = nullptr;

                for (auto& c : voices)
                    if (! c.active) { v = &c; break; }

                if (v == nullptr)    // sin voces libres: se roba la más antigua
                {
                    v = &voices[0];

                    for (auto& c : voices)
                        if (c.order < v->order)
                            v = &c;
                }

                *v = Voice();
                v->active = true;
                v->held = true;
                v->pitch = e.pitch;
                v->vel = std::min (1.0f, std::max (0.0f, (float) e.velocity / 127.0f));
                v->inc = 440.0 * std::pow (2.0, ((double) e.pitch - 69.0) / 12.0) / sr;
                v->order = ++counter;
            }
            else
            {
                for (auto& v : voices)
                    if (v.active && v.held && (e.type == MidiEvent::AllNotesOff || v.pitch == e.pitch))
                    {
                        v.held = false;
                        v.stage = 3;
                    }
            }
        }

        static float osc (int wave, double ph, double dt) noexcept
        {
            switch (wave)
            {
                case 0:  return (float) std::sin (dsp::kTwoPi * ph);
                case 1:  return (float) (2.0 * ph - 1.0) - dsp::polyBlep (ph, dt);
                case 2:
                {
                    float v = ph < 0.5 ? 1.0f : -1.0f;
                    v += dsp::polyBlep (ph, dt);
                    double p2 = ph + 0.5;
                    if (p2 >= 1.0) p2 -= 1.0;
                    return v - dsp::polyBlep (p2, dt);
                }
                default: return (float) (4.0 * std::fabs (ph - 0.5) - 1.0);
            }
        }

        void renderSegment (float* l, float* r, int n)
        {
            for (auto& v : voices)
            {
                if (! v.active)
                    continue;

                for (int i = 0; i < n; ++i)
                {
                    switch (v.stage)
                    {
                        case 0:  v.env += attackInc; if (v.env >= 1.0f)    { v.env = 1.0f;    v.stage = 1; } break;
                        case 1:  v.env -= decayStep; if (v.env <= sustain) { v.env = sustain; v.stage = 2; } break;
                        case 2:  break;
                        default: v.env *= relCoef;   if (v.env < 1.0e-4f) v.active = false; break;
                    }

                    if (! v.active)
                        break;

                    const float o1 = osc (wave, v.phase, v.inc);
                    const float o2 = osc (wave, v.phase2, v.inc * 1.004);
                    v.phase += v.inc;          if (v.phase >= 1.0)  v.phase -= 1.0;
                    v.phase2 += v.inc * 1.004; if (v.phase2 >= 1.0) v.phase2 -= 1.0;

                    const float x = (o1 + o2) * 0.5f;
                    const float y = filt.b0 * x + v.z1;
                    v.z1 = filt.b1 * x - filt.a1 * y + v.z2;
                    v.z2 = filt.b2 * x - filt.a2 * y;

                    const float out = y * v.env * v.vel * 0.22f;
                    l[i] += out;
                    r[i] += out;
                }
            }
        }

        int wave = 1;
        float sustain = 0.6f, attackInc = 0.01f, decayStep = 0.0001f, relCoef = 0.999f;
        dsp::Biquad filt;
        uint64_t counter = 0;
        std::array<Voice, kVoices> voices;
    };

    //==============================================================================
    // Un sonido de batería sintético (bombo, caja...). Cualquier nota lo dispara.
    class DrumFx : public Effect
    {
    public:
        static constexpr int kHits = 8;

        explicit DrumFx (int drumType) : Effect (EffectKind::Drum), type (drumType) {}

        int drumType() const noexcept { return type; }
        bool isInstrument() const noexcept override { return true; }

        void prepare (double s) override
        {
            Effect::prepare (s);

            for (auto& h : hits)
                h.active = false;
        }

        void process (float* l, float* r, int n, double bpm) override { processWithMidi (l, r, n, bpm, nullptr, 0); }

        void processWithMidi (float* l, float* r, int n, double, const MidiEvent* ev, int numEv) override
        {
            int pos = 0;

            for (int e = 0; e <= numEv; ++e)
            {
                const int end = e < numEv ? std::min (n, std::max (pos, ev[e].offset)) : n;

                if (end > pos)
                    renderSegment (l + pos, r + pos, end - pos);

                pos = end;

                if (e < numEv && ev[e].type == MidiEvent::NoteOn)
                    trigger (ev[e].velocity);
            }
        }

    private:
        struct Hit
        {
            bool active = false;
            int age = 0;
            float vel = 1.0f, aux = 0.0f;
            double phase = 0.0;
            uint64_t order = 0;
        };

        void trigger (int velocity)
        {
            Hit* h = nullptr;

            for (auto& c : hits)
                if (! c.active) { h = &c; break; }

            if (h == nullptr)
            {
                h = &hits[0];

                for (auto& c : hits)
                    if (c.order < h->order)
                        h = &c;
            }

            *h = Hit();
            h->active = true;
            h->vel = std::min (1.0f, std::max (0.0f, (float) velocity / 127.0f));
            h->order = ++counter;
        }

        void renderSegment (float* l, float* r, int n)
        {
            for (auto& h : hits)
            {
                if (! h.active)
                    continue;

                for (int i = 0; i < n && h.active; ++i)
                {
                    const float out = renderHit (h);
                    l[i] += out;
                    r[i] += out;
                }
            }
        }

        float renderHit (Hit& h)
        {
            const int age = h.age++;
            const double t = (double) age / sr;
            float out = 0.0f;

            switch (type)
            {
                case drums::Kick:
                {
                    h.phase += (45.0 + 130.0 * std::exp (-t / 0.03)) / sr;
                    out = (float) (std::sin (dsp::kTwoPi * h.phase) * std::exp (-t / 0.18));
                    if (age < 96) out += rng.next() * 0.25f * (1.0f - (float) age / 96.0f);
                    if (t > 0.9) h.active = false;
                    break;
                }
                case drums::Snare:
                {
                    const float nz = rng.next();
                    h.aux += 0.35f * (nz - h.aux);
                    const float tone = (float) (std::sin (dsp::kTwoPi * 190.0 * t) * std::exp (-t / 0.07)) * 0.55f;
                    out = tone + (nz - h.aux) * (float) std::exp (-t / 0.12) * 0.8f;
                    if (t > 0.6) h.active = false;
                    break;
                }
                case drums::HatClosed:
                case drums::HatOpen:
                {
                    const bool open = (type == drums::HatOpen);
                    const float nz = rng.next();
                    h.aux += 0.7f * (nz - h.aux);
                    out = (nz - h.aux) * (float) std::exp (-t / (open ? 0.28 : 0.03)) * 0.6f;
                    if (t > (open ? 1.2 : 0.2)) h.active = false;
                    break;
                }
                case drums::Clap:
                {
                    const float nz = rng.next();
                    h.aux += 0.3f * (nz - h.aux);
                    const double env = t < 0.033 ? std::exp (-std::fmod (t, 0.011) / 0.0035)
                                                 : std::exp (-(t - 0.033) / 0.09) * 0.85;
                    out = (nz - h.aux) * (float) env * 0.9f;
                    if (t > 0.6) h.active = false;
                    break;
                }
                case drums::TomLow:
                case drums::TomHigh:
                {
                    const double f0 = (type == drums::TomLow) ? 95.0 : 150.0;
                    h.phase += (f0 + 70.0 * std::exp (-t / 0.045)) / sr;
                    out = (float) (std::sin (dsp::kTwoPi * h.phase) * std::exp (-t / 0.2)) * 0.9f;
                    if (t > 0.8) h.active = false;
                    break;
                }
                default:   // Rim
                {
                    out = (float) ((std::sin (dsp::kTwoPi * 480.0 * t) + 0.6 * std::sin (dsp::kTwoPi * 1650.0 * t))
                                   * std::exp (-t / 0.012)) * 0.6f;
                    if (t > 0.08) h.active = false;
                    break;
                }
            }

            return out * h.vel;
        }

        int type;
        uint64_t counter = 0;
        dsp::Rng rng;
        std::array<Hit, kHits> hits;
    };

    // Crea un instrumento integrado: Synth, o Drum con el tipo de sonido indicado.
    inline std::unique_ptr<Effect> createInstrument (EffectKind kind, int drumType, double sampleRate)
    {
        std::unique_ptr<Effect> fx;

        if (kind == EffectKind::Synth)      fx = std::make_unique<SynthFx>();
        else if (kind == EffectKind::Drum)  fx = std::make_unique<DrumFx> (drumType);

        if (fx != nullptr)
            fx->prepare (sampleRate);

        return fx;
    }
}
