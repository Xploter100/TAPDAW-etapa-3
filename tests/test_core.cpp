// Pruebas del núcleo de audio de TAPDAW (sin JUCE).  Compilar:
//   g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I../Source/Core test_core.cpp -o test_core
#include "EngineCore.h"
#include "Wav.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace tap;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("  FALLO: %s  (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static bool finiteAndBounded (const std::vector<float>& v, float limit)
{
    for (float x : v) if (!(x == x) || std::abs (x) > limit) return false;
    return true;
}
static double energy (const std::vector<float>& v, size_t a, size_t b)
{
    double e = 0; for (size_t i = a; i < b && i < v.size(); ++i) e += (double) v[i] * v[i]; return e;
}

// "Plugin externo" falso: apunta cada nota que recibe con su posición absoluta y suena como un tono fijo.
class FakeInstrument : public Effect
{
public:
    struct Rec { int64_t sample; int type; int pitch; int velocity; };
    std::vector<Rec> log;
    int64_t rendered = 0;
    bool sorted = true;

    FakeInstrument() : Effect (EffectKind::External) {}
    bool isInstrument() const noexcept override { return true; }
    void process (float*, float*, int n, double) override { rendered += n; }
    void processWithMidi (float* l, float* r, int n, double, const MidiEvent* ev, int numEv) override
    {
        for (int i = 0; i < numEv; ++i)
        {
            if (i > 0 && ev[i].offset < ev[i - 1].offset) sorted = false;
            log.push_back ({ rendered + ev[i].offset, ev[i].type, ev[i].pitch, ev[i].velocity });
        }
        for (int i = 0; i < n; ++i) { l[i] += 0.1f; r[i] += 0.1f; }
        rendered += n;
    }
};

static void testEffects()
{
    std::printf("[efectos]\n");
    const double sr = 44100.0;

    for (int k = (int) EffectKind::Filter; k <= (int) EffectKind::Chorus; ++k)
    {
        auto fx = createEffect ((EffectKind) k, sr);
        CHECK (fx != nullptr, "createEffect");
        const auto& info = effectInfo ((EffectKind) k);

        for (int variant = 0; variant < 3; ++variant)
        {
            for (int p = 0; p < info.numParams; ++p)
                fx->set (p, variant == 0 ? 0.0f : (variant == 1 ? info.defaults[p] : 1.0f));

            fx->prepare (sr);
            std::vector<float> l (4410), r (4410);
            double phase = 0;
            float maxOut = 0; bool ok = true; double e = 0;

            for (int block = 0; block < 40; ++block)
            {
                for (size_t i = 0; i < l.size(); ++i) { l[i] = r[i] = (block < 20) ? 0.5f * (float) std::sin (phase) : 0.0f; phase += 2 * 3.14159265 * 440.0 / sr; }
                fx->process (l.data(), r.data(), (int) l.size(), 120.0);
                for (size_t i = 0; i < l.size(); ++i)
                {
                    if (!(l[i] == l[i]) || !(r[i] == r[i])) ok = false;
                    maxOut = std::max ({ maxOut, std::abs (l[i]), std::abs (r[i]) });
                    e += l[i] * l[i];
                }
            }
            char msg[160];
            std::snprintf (msg, sizeof msg, "%s variante %d: valores no finitos", info.name, variant);
            CHECK (ok, msg);
            std::snprintf (msg, sizeof msg, "%s variante %d: nivel excesivo (%.2f)", info.name, variant, maxOut);
            CHECK (maxOut < 40.0f, msg);
            if (variant == 1) { std::snprintf (msg, sizeof msg, "%s: sin señal con valores por defecto", info.name); CHECK (e > 1.0e-3, msg); }
        }
    }

    auto d = createEffect (EffectKind::Delay, sr);
    d->set (0, 0.3f); d->set (1, 0.0f); d->set (2, 1.0f); d->set (3, 1.0f);
    std::vector<float> l (44100, 0.0f), r (44100, 0.0f);
    l[0] = r[0] = 1.0f;
    d->process (l.data(), r.data(), (int) l.size(), 120.0);
    const double expect = 0.375 * 0.5 * sr;
    size_t peakIdx = 1; for (size_t i = 1; i < l.size(); ++i) if (std::abs (l[i]) > std::abs (l[peakIdx])) peakIdx = i;
    std::printf("  delay: eco en la muestra %zu (esperado ~%.0f)\n", peakIdx, expect);
    CHECK (std::abs ((double) peakIdx - expect) < 40.0, "posición del eco del delay");
}

static void testInstruments()
{
    std::printf("[instrumentos integrados]\n");
    const double sr = 44100.0;

    for (int wave = 0; wave < 4; ++wave)
    {
        SynthFx s; s.set (0, wave / 3.0f); s.prepare (sr);
        MidiEvent on; on.offset = 100; on.type = MidiEvent::NoteOn; on.pitch = 69; on.velocity = 100;
        MidiEvent off; off.offset = 8000; off.type = MidiEvent::NoteOff; off.pitch = 69;
        std::vector<float> l (44100, 0.0f), r (44100, 0.0f);
        MidiEvent ev[2] = { on, off };
        s.processWithMidi (l.data(), r.data(), (int) l.size(), 120.0, ev, 2);
        CHECK (finiteAndBounded (l, 2.0f), "sintetizador finito");
        CHECK (energy (l, 0, 99) < 1.0e-12, "silencio antes de la nota");
        const double e1 = energy (l, 3000, 7000), e2 = energy (l, 40000, 44100);
        std::printf("  onda %d: energía durante la nota %.3f, tras soltarla %.7f\n", wave, e1, e2);
        CHECK (e1 > 0.01, "el sintetizador suena");
        CHECK (e2 < e1 * 0.001, "se apaga tras soltar la nota");
    }

    for (int t = 0; t < drums::Count; ++t)
    {
        DrumFx d (t); d.prepare (sr);
        MidiEvent on; on.offset = 0; on.type = MidiEvent::NoteOn; on.velocity = 110;
        std::vector<float> l (44100, 0.0f), r (44100, 0.0f);
        d.processWithMidi (l.data(), r.data(), (int) l.size(), 120.0, &on, 1);
        const double e = energy (l, 0, 20000);
        std::printf("  %-15s energía %.3f\n", drums::name (t), e);
        CHECK (finiteAndBounded (l, 3.0f), "batería finita");
        CHECK (e > 0.001, "la batería suena");
    }

    SynthFx many; many.prepare (sr);
    std::vector<MidiEvent> evs (60);
    for (size_t i = 0; i < evs.size(); ++i) { evs[i].offset = (int) i; evs[i].type = MidiEvent::NoteOn; evs[i].pitch = (uint8_t) (40 + i); evs[i].velocity = 127; }
    std::vector<float> l (2048, 0.0f), r (2048, 0.0f);
    many.processWithMidi (l.data(), r.data(), 2048, 120.0, evs.data(), (int) evs.size());
    CHECK (finiteAndBounded (l, 20.0f), "polifonía extrema finita");
}

static std::unique_ptr<SampleCore> makeSample (double rate, double seconds, double freq)
{
    auto s = std::make_unique<SampleCore>();
    s->rate = rate; s->frames = (int64_t) (rate * seconds);
    s->pcm.resize ((size_t) s->frames * 2);
    for (int64_t i = 0; i < s->frames; ++i)
    {
        const auto v = (int16_t) (16000.0 * std::sin (2.0 * 3.14159265 * freq * (double) i / rate));
        s->pcm[(size_t) i * 2] = v; s->pcm[(size_t) i * 2 + 1] = v;
    }
    return s;
}

static std::vector<float> render (EngineCore& e, int totalSamples, int block, const std::vector<float>* input = nullptr)
{
    std::vector<float> out ((size_t) totalSamples * 2);
    std::vector<float> l ((size_t) block), r ((size_t) block);
    int done = 0;
    while (done < totalSamples)
    {
        const int n = std::min (block, totalSamples - done);
        if (input != nullptr) e.renderBlock (l.data(), r.data(), n, input->data() + done, nullptr);
        else                  e.renderBlock (l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) { out[(size_t) (done + i) * 2] = l[(size_t) i]; out[(size_t) (done + i) * 2 + 1] = r[(size_t) i]; }
        done += n;
    }
    return out;
}
static std::vector<float> left (const std::vector<float>& st) { std::vector<float> v (st.size() / 2); for (size_t i = 0; i < v.size(); ++i) v[i] = st[i * 2]; return v; }
static std::vector<float> right (const std::vector<float>& st) { std::vector<float> v (st.size() / 2); for (size_t i = 0; i < v.size(); ++i) v[i] = st[i * 2 + 1]; return v; }

static NoteRT note (double start, double len, int pitch, int vel, int ch) { NoteRT n; n.start = start; n.length = len; n.pitch = pitch; n.velocity = vel; n.channel = ch; return n; }

static void testEngine()
{
    std::printf("[motor]\n");
    const double sr = 44100.0;

    // 1) Eventos exactos hacia un "plugin externo": entrada y salida de cada nota, repetición del patrón
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr); e.bpm.store (120.0);
        auto fake = std::make_unique<FakeInstrument>();
        FakeInstrument* fi = fake.get();
        e.setChannelInstrument (3, std::move (fake));

        Arrangement a; PatternRT p; p.lengthBeats = 4.0;
        p.notes.push_back (note (1.0, 0.5, 69, 100, 3));
        p.notes.push_back (note (3.5, 2.0, 72, 90, 3));          // más larga que lo que queda del patrón: se recorta
        p.notes.push_back (note (0.0, 1.0, 60, 100, 7));         // canal sin instrumento: se ignora
        a.patterns.push_back (p);
        ClipRT c; c.track = 0; c.startBeat = 0.0; c.lengthBeats = 8.0; c.pattern = 0; a.clips.push_back (c);
        e.publish (a);
        e.playing.store (true);
        render (e, (int) (5.0 * sr), 333);                       // bloques de tamaño raro a propósito

        CHECK (fi->sorted, "los eventos llegan ordenados");
        auto find = [&] (int type, int pitch, int nth) -> int64_t
        {
            int k = 0;
            for (auto& r : fi->log) if (r.type == type && r.pitch == pitch && k++ == nth) return r.sample;
            return -1;
        };
        const int64_t on1 = find (MidiEvent::NoteOn, 69, 0), off1 = find (MidiEvent::NoteOff, 69, 0), on2 = find (MidiEvent::NoteOn, 69, 1);
        std::printf("  nota 69: on=%lld (esperado 22050) off=%lld (esperado 33075) repetición=%lld (esperado 110250)\n", (long long) on1, (long long) off1, (long long) on2);
        CHECK (on1 == 22050, "inicio exacto de la nota");
        CHECK (off1 == 33075, "fin exacto de la nota");
        CHECK (on2 == 110250, "el patrón se repite dentro del clip");
        const int64_t off72 = find (MidiEvent::NoteOff, 72, 0);
        std::printf("  nota 72 (recortada al final del patrón): off=%lld (esperado 88200)\n", (long long) off72);
        CHECK (off72 == 88200, "la nota larga se recorta al final del patrón");
        CHECK (find (MidiEvent::NoteOn, 60, 0) == -1, "un canal sin instrumento no recibe notas");

        // Al parar se sueltan todas las notas
        e.playing.store (false);
        render (e, 1024, 512);
        bool gotAllOff = false; for (auto& r : fi->log) if (r.type == MidiEvent::AllNotesOff) gotAllOff = true;
        CHECK (gotAllOff, "al parar se envía 'todas las notas fuera'");
    }

    // 2) Sintetizador y batería en canales, enviados a inserts distintos
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        e.setChannelInstrument (0, createInstrument (EffectKind::Synth, 0, sr));
        e.setChannelInstrument (1, createInstrument (EffectKind::Drum, drums::Kick, sr));
        e.channels[0].insert.store (2);
        e.channels[1].insert.store (0);
        Arrangement a; PatternRT p; p.lengthBeats = 4.0;
        p.notes.push_back (note (0.0, 1.0, 69, 110, 0)); p.notes.push_back (note (2.0, 0.25, 60, 120, 1));
        a.patterns.push_back (p); ClipRT c; c.lengthBeats = 4.0; c.pattern = 0; a.clips.push_back (c); e.publish (a);
        e.playing.store (true);
        auto out = left (render (e, (int) (2.0 * sr), 512));
        CHECK (finiteAndBounded (out, 1.0f), "salida finita");
        CHECK (energy (out, 0, 20000) > 0.01, "suena el sintetizador (insert 2)");
        CHECK (energy (out, 44100, 55000) > 0.01, "suena el bombo (master)");
        std::printf("  insert 2 pico L=%.3f  master pico L=%.3f\n", e.inserts[2].peakL.load(), e.inserts[0].peakL.load());
        CHECK (e.inserts[2].peakL.load() > 0.0f || e.inserts[2].peakR.load() > 0.0f, "el medidor del insert 2 se mueve");

        // mute del insert 2 silencia el sintetizador, no el bombo
        e.inserts[2].mute.store (true); e.seekBeats (0.0);
        auto o2 = left (render (e, (int) (2.0 * sr), 512));
        CHECK (energy (o2, 0, 20000) < 1.0e-9, "insert silenciado");
        CHECK (energy (o2, 44100, 55000) > 0.01, "el otro insert sigue sonando");
        e.inserts[2].mute.store (false);

        // mute de canal
        e.channels[1].mute.store (true); e.seekBeats (0.0);
        auto o3 = left (render (e, (int) (2.0 * sr), 512));
        CHECK (energy (o3, 44100, 55000) < 1.0e-9, "canal silenciado");
        e.channels[1].mute.store (false);

        // solo de insert (el bombo va ahora a otro insert, no directo al master)
        e.channels[1].insert.store (3);
        e.inserts[2].solo.store (true); e.seekBeats (0.0);
        auto o4 = left (render (e, (int) (2.0 * sr), 512));
        CHECK (energy (o4, 0, 20000) > 0.01 && energy (o4, 44100, 55000) < 1.0e-9, "solo de insert");
        e.inserts[2].solo.store (false);
    }

    // 3) Pistas de la playlist: clip de audio, mute / solo, destino y panorama
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr); e.numTracks.store (5);
        auto s = makeSample (22050.0, 1.0, 440.0);
        Arrangement a;
        ClipRT c1; c1.track = 0; c1.sample = s.get(); a.clips.push_back (c1);
        e.publish (a);
        e.playing.store (true);
        auto st = render (e, (int) sr, 512);
        CHECK (energy (left (st), 1000, 20000) > 1.0, "el clip de audio suena (remuestreado)");

        e.inserts[0].pan.store (1.0f); e.seekBeats (0.0);
        auto st2 = render (e, 20000, 512);
        std::printf("  pan master a la derecha: L=%.4f R=%.4f\n", energy (left (st2), 0, 20000), energy (right (st2), 0, 20000));
        CHECK (energy (left (st2), 0, 20000) < energy (right (st2), 0, 20000) * 1.0e-3, "el panorama del master funciona");
        e.inserts[0].pan.store (0.0f);

        e.tracks[0].mute.store (true); e.seekBeats (0.0);
        CHECK (energy (left (render (e, 20000, 512)), 0, 20000) < 1.0e-9, "mute de pista");
        e.tracks[0].mute.store (false); e.tracks[3].solo.store (true); e.seekBeats (0.0);
        CHECK (energy (left (render (e, 20000, 512)), 0, 20000) < 1.0e-9, "solo en otra pista silencia esta");
        e.tracks[3].solo.store (false);

        // enviar el audio a un insert con efecto
        e.tracks[0].insert.store (5);
        e.setEffect (5, 0, EffectKind::Distortion);
        e.seekBeats (0.0);
        CHECK (energy (left (render (e, 20000, 512)), 1000, 20000) > 1.0, "audio enviado a un insert con efecto");
    }

    // 4) El ORDEN de los efectos cambia el sonido, y reordenar es consistente
    {
        auto run = [&] (bool distortionFirst)
        {
            auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
            e.setChannelInstrument (0, createInstrument (EffectKind::Synth, 0, sr));
            e.channels[0].insert.store (1);
            Effect* d = e.setEffect (1, distortionFirst ? 0 : 1, EffectKind::Distortion);
            Effect* f = e.setEffect (1, distortionFirst ? 1 : 0, EffectKind::Filter);
            d->set (0, 1.0f); d->set (2, 1.0f); d->set (3, 0.5f); d->set (1, 1.0f);
            f->set (0, 0.35f); f->set (1, 0.1f); f->set (2, 0.0f);
            Arrangement a; PatternRT p; p.lengthBeats = 4.0; p.notes.push_back (note (0.0, 2.0, 57, 120, 0));
            a.patterns.push_back (p); ClipRT c; c.lengthBeats = 4.0; c.pattern = 0; a.clips.push_back (c); e.publish (a);
            e.playing.store (true);
            return left (render (e, (int) sr, 512));
        };
        auto a = run (true), b = run (false);
        double diff = 0; for (size_t i = 0; i < a.size(); ++i) diff += std::abs (a[i] - b[i]);
        std::printf("  diferencia entre Distorsión→Filtro y Filtro→Distorsión: %.2f\n", diff);
        CHECK (diff > 50.0, "cambiar el orden de los efectos cambia el sonido");

        // moveEffect: colocar el filtro (pos 1) delante (pos 0) debe dar lo mismo que montarlo así de entrada
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        e.setChannelInstrument (0, createInstrument (EffectKind::Synth, 0, sr)); e.channels[0].insert.store (1);
        Effect* d = e.setEffect (1, 0, EffectKind::Distortion);
        Effect* f = e.setEffect (1, 1, EffectKind::Filter);
        d->set (0, 1.0f); d->set (2, 1.0f); d->set (3, 0.5f); d->set (1, 1.0f);
        f->set (0, 0.35f); f->set (1, 0.1f); f->set (2, 0.0f);
        Arrangement arr; PatternRT p; p.lengthBeats = 4.0; p.notes.push_back (note (0.0, 2.0, 57, 120, 0));
        arr.patterns.push_back (p); ClipRT c; c.lengthBeats = 4.0; c.pattern = 0; arr.clips.push_back (c); e.publish (arr);
        e.moveEffect (1, 1, 0);
        CHECK (e.getEffect (1, 0) == f && e.getEffect (1, 1) == d, "moveEffect intercambia las posiciones visibles");
        e.moveEffect (1, 0, 4);
        CHECK (e.getEffect (1, 4) == f && e.getEffect (1, 1) == nullptr, "moveEffect a una posición vacía");
        e.moveEffect (1, 4, 0);
        e.playing.store (true);
        auto moved = left (render (e, (int) sr, 512));
        double diff2 = 0; for (size_t i = 0; i < moved.size(); ++i) diff2 += std::abs (moved[i] - b[i]);
        std::printf("  tras moveEffect, diferencia con el montaje directo: %.6f\n", diff2);
        CHECK (diff2 < 1.0e-3, "reordenar equivale a montarlo en ese orden");
        // cada efecto sigue en una sola posición
        int count = 0; for (int i = 0; i < kNumFxSlots; ++i) if (e.getEffect (1, i) != nullptr) ++count;
        CHECK (count == 2, "no se duplican ni se pierden efectos al reordenar");
    }

    // 5) Efectos con cola: reverb tras parar; cambiar y quitar efectos en caliente
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        e.setChannelInstrument (0, createInstrument (EffectKind::Synth, 0, sr)); e.channels[0].insert.store (2);
        Effect* rv = e.setEffect (2, 0, EffectKind::Reverb);
        rv->set (0, 1.0f); rv->set (3, 0.6f);
        e.setEffect (0, 0, EffectKind::Compressor);
        e.setEffect (0, 1, EffectKind::EQ);
        Arrangement a; PatternRT p; p.lengthBeats = 4.0; p.notes.push_back (note (0.0, 1.0, 60, 127, 0));
        a.patterns.push_back (p); ClipRT c; c.lengthBeats = 4.0; c.pattern = 0; a.clips.push_back (c); e.publish (a);
        e.playing.store (true);
        render (e, (int) (0.6 * sr), 512);
        e.playing.store (false);
        auto tail = left (render (e, (int) (1.5 * sr), 512));
        const double eTail = energy (tail, (size_t) (0.5 * sr), (size_t) (1.0 * sr));
        std::printf("  energía de la cola de reverb 0.5-1.0 s tras parar: %.5f\n", eTail);
        CHECK (finiteAndBounded (tail, 1.0f), "cola finita");
        CHECK (eTail > 1.0e-5, "la reverb deja cola después de parar");
        bool ok = true;
        e.playing.store (true); e.seekBeats (0.0);
        for (int k = 0; k < 40; ++k)
        {
            e.setEffect (2, 1 + k % 5, (EffectKind) (1 + k % 7));
            e.setEffect (2, 0, k % 2 ? EffectKind::None : EffectKind::Delay);
            if (k % 3 == 0) e.moveEffect (2, k % 10, (k * 7) % 10);
            ok = ok && finiteAndBounded (left (render (e, 700, 256)), 1.0f);
        }
        CHECK (ok, "cambiar, quitar y reordenar efectos en caliente");
    }

    // 6) Notas en vivo
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        e.setChannelInstrument (4, createInstrument (EffectKind::Drum, drums::Snare, sr));
        e.liveNote (4, 60, 120, true, true);
        auto out = left (render (e, 8000, 256));
        CHECK (energy (out, 0, 8000) > 0.01, "nota en vivo con el transporte parado");

        auto fake = std::make_unique<FakeInstrument>(); FakeInstrument* fi = fake.get();
        e.setChannelInstrument (5, std::move (fake));
        e.liveNote (5, 64, 100, true, false);
        render (e, 1024, 256);
        e.liveNote (5, 64, 0, false, false);
        render (e, 1024, 256);
        int ons = 0, offs = 0; for (auto& r : fi->log) { if (r.type == MidiEvent::NoteOn) ++ons; if (r.type == MidiEvent::NoteOff) ++offs; }
        CHECK (ons == 1 && offs == 1, "nota en vivo: on y off");
        e.liveNote (5, 70, 100, true, true);
        render (e, (int) (0.5 * sr), 512);
        offs = 0; for (auto& r : fi->log) if (r.type == MidiEvent::NoteOff && r.pitch == 70) ++offs;
        CHECK (offs == 1, "la audición se suelta sola");
        for (int i = 0; i < 1000; ++i) e.liveNote (5, 50 + i % 20, 100, true, true);   // cola llena: no debe fallar
        CHECK (finiteAndBounded (left (render (e, 4096, 256)), 1.0f), "cola de notas saturada");
    }

    // 7) Grabación desde la entrada de audio
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        CHECK (e.prepareRecording (2.0), "reserva de memoria para grabar");
        std::vector<float> input ((size_t) (sr * 1.0));
        for (size_t i = 0; i < input.size(); ++i) input[i] = 0.5f * (float) std::sin (2 * 3.14159265 * 440.0 * (double) i / sr);
        e.playing.store (true);
        e.startRecording();
        render (e, (int) input.size(), 300, &input);
        e.playing.store (false);
        int64_t start = -1, frames = 0;
        auto data = e.stopRecording (start, frames);
        std::printf("  grabación: %lld frames desde la muestra %lld\n", (long long) frames, (long long) start);
        CHECK (frames == (int64_t) input.size() && start == 0, "se graban todas las muestras");
        bool same = true;
        for (size_t i = 0; i < input.size(); i += 97)
            if (std::abs ((int) data[i * 2] - (int) (input[i] * 32767.0f)) > 1 || data[i * 2] != data[i * 2 + 1]) same = false;
        CHECK (same, "los datos grabados coinciden con la entrada (mono → estéreo)");
        auto bytes = wav::encode16 (data.data(), frames, 2, 44100);
        CHECK (bytes.size() == 44 + (size_t) frames * 4 && std::memcmp (bytes.data(), "RIFF", 4) == 0 && std::memcmp (bytes.data() + 8, "WAVE", 4) == 0, "cabecera WAV correcta");
    }

    // 8) Saltos, final de la playlist y valores extremos
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (96000.0); e.bpm.store (300.0);
        for (int ch = 0; ch < 8; ++ch) e.setChannelInstrument (ch, createInstrument (ch % 2 ? EffectKind::Drum : EffectKind::Synth, ch % 8, 96000.0));
        Arrangement a; PatternRT p; for (int i = 0; i < 64; ++i) p.notes.push_back (note (i * 0.0625, 0.0625, 36 + i % 30, 127, i % 8));
        a.patterns.push_back (p); ClipRT c; c.track = 5; c.lengthBeats = 64.0; c.pattern = 0; a.clips.push_back (c); e.publish (a);
        e.playing.store (true);
        bool ok = true;
        for (int k = 0; k < 40; ++k) { e.seekBeats ((double) (k * 7 % 250)); ok = ok && finiteAndBounded (left (render (e, 4096, 1000)), 1.0f); }
        CHECK (ok, "saltos de posición con muchos canales a 300 bpm");
        e.seekBeats (kTotalBars * kBeatsPerBar - 1.0); render (e, 400000, 512);
        CHECK (! e.playing.load(), "se detiene al llegar al final de la playlist");
    }

    // 9) 100 canales y 64 inserts a la vez
    {
        auto ep_ = std::make_unique<EngineCore>(); EngineCore& e = *ep_; e.setSampleRate (sr);
        Arrangement a; PatternRT p; p.lengthBeats = 4.0;
        for (int ch = 0; ch < kMaxChannels; ++ch)
        {
            e.setChannelInstrument (ch, createInstrument (ch % 3 == 0 ? EffectKind::Synth : EffectKind::Drum, ch % 8, sr));
            e.channels[(size_t) ch].insert.store (1 + ch % kMaxInserts);
            p.notes.push_back (note (0.0, 0.5, 48 + ch % 24, 100, ch));
        }
        for (int i = 1; i <= kMaxInserts; ++i) e.setEffect (i, i % kNumFxSlots, (EffectKind) (1 + i % 7));
        a.patterns.push_back (p); ClipRT c; c.lengthBeats = 4.0; c.pattern = 0; a.clips.push_back (c); e.publish (a);
        e.playing.store (true);
        auto out = left (render (e, (int) (2.0 * sr), 512));
        CHECK (finiteAndBounded (out, 1.0f), "100 canales + 64 inserts: salida finita");
        CHECK (energy (out, 0, 40000) > 0.01, "100 canales + 64 inserts: suena");
    }
}

int main()
{
    testEffects();
    testInstruments();
    testEngine();
    std::printf(failures == 0 ? "\nTODO CORRECTO\n" : "\n%d FALLOS\n", failures);
    return failures == 0 ? 0 : 1;
}
