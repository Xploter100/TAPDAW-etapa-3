// TAPDAW - por TAPELAB
// Modelo del proyecto (solo se toca desde el hilo de mensajes):
//   pistas de la playlist, canales del channel rack, inserts del mezclador, patrones y clips.
#pragma once

#include "Common.h"
#include "Sample.h"
#include "Core/EngineCore.h"

namespace tap
{
    constexpr int kStepPitch = 60;      // nota que usan los pasos del secuenciador (C5 en la numeración de FL)

    struct Note
    {
        int pitch = kStepPitch;
        double start = 0.0;       // en pulsos, dentro del patrón
        double length = 0.25;     // en pulsos
        int velocity = 100;
        int channel = 0;          // canal del channel rack
    };

    struct Pattern
    {
        int id = 0;
        juce::String name;
        double lengthBeats = 4.0;
        std::vector<Note> notes;
    };

    // Un clip es de audio (sample != nullptr) o de patrón (pattern >= 0).
    struct Clip
    {
        int id = 0;
        int track = 0;
        double startBeat = 0.0;
        const Sample* sample = nullptr;
        int pattern = -1;             // id del patrón
        double lengthBeats = 0.0;     // solo clips de patrón

        bool isPattern() const noexcept { return pattern >= 0; }
    };

    struct TrackInfo
    {
        juce::String name;
        juce::uint32 colour = 0;      // 0 = color automático de la paleta
    };

    struct InsertInfo
    {
        juce::String name;
        juce::uint32 colour = 0;      // 0 = sin color
    };

    enum class ChannelKind { Synth, Drum, External };

    struct ChannelInfo
    {
        bool used = false;
        juce::String name;
        ChannelKind kind = ChannelKind::Synth;
        int drumType = 0;
        juce::String pluginXml;       // descripción del plugin externo (XML)
        juce::String pluginState;     // estado del plugin externo (base64), al abrir un proyecto
        juce::uint32 colour = 0;
    };

    class Project
    {
    public:
        int numTracks = 1;
        std::array<TrackInfo, (size_t) kMaxTracks> tracks;
        std::array<InsertInfo, (size_t) kNumInserts> inserts;
        std::array<ChannelInfo, (size_t) kMaxChannels> channels;
        std::vector<Clip> clips;
        std::vector<Pattern> patterns;
        int currentPattern = -1;
        int selectedChannel = -1;

        Project() { reset(); }

        void reset()
        {
            numTracks = 1;
            clips.clear();
            patterns.clear();
            nextId = 1;
            nextPatternId = 1;
            selectedChannel = -1;

            for (int i = 0; i < kMaxTracks; ++i)
                tracks[(size_t) i] = { "Pista " + juce::String (i + 1), 0 };

            for (int i = 0; i < kNumInserts; ++i)
                inserts[(size_t) i] = { i == 0 ? juce::String ("Master") : "Insert " + juce::String (i), 0 };

            for (auto& c : channels)
                c = ChannelInfo();

            currentPattern = newPattern();
        }

        //==============================================================================
        // Patrones
        int newPattern()
        {
            Pattern p;
            p.id = nextPatternId++;
            p.name = tx ("Patrón ") + juce::String (p.id);
            patterns.push_back (p);
            return p.id;
        }

        // Para cargar proyectos guardados (conserva el id original).
        void addPatternRaw (const Pattern& p)
        {
            patterns.push_back (p);
            nextPatternId = std::max (nextPatternId, p.id + 1);
        }

        Pattern* findPattern (int id)
        {
            for (auto& p : patterns)
                if (p.id == id)
                    return &p;

            return nullptr;
        }

        Pattern* current() { return findPattern (currentPattern); }

        // ¿Las notas del canal en este patrón caben en la cuadrícula de pasos? (todas en la nota de los
        // pasos, de 1/16 y alineadas). Si no, el channel rack muestra la miniatura del piano roll.
        static bool isStepOnly (const Pattern& p, int channel)
        {
            for (const auto& n : p.notes)
            {
                if (n.channel != channel)
                    continue;

                const double q = n.start / 0.25;

                if (n.pitch != kStepPitch || std::abs (n.length - 0.25) > 0.01 || std::abs (q - std::round (q)) > 0.02)
                    return false;
            }

            return true;
        }

        static bool hasNotes (const Pattern& p, int channel)
        {
            for (const auto& n : p.notes)
                if (n.channel == channel)
                    return true;

            return false;
        }

        //==============================================================================
        // Canales
        int addChannel (ChannelKind kind, int drumType, const juce::String& name)
        {
            for (int i = 0; i < kMaxChannels; ++i)
            {
                if (! channels[(size_t) i].used)
                {
                    ChannelInfo c;
                    c.used = true;
                    c.kind = kind;
                    c.drumType = drumType;
                    c.name = name;
                    channels[(size_t) i] = c;
                    return i;
                }
            }

            return -1;
        }

        void removeChannel (int slot)
        {
            if (slot < 0 || slot >= kMaxChannels)
                return;

            channels[(size_t) slot] = ChannelInfo();

            for (auto& p : patterns)
                p.notes.erase (std::remove_if (p.notes.begin(), p.notes.end(),
                                               [slot] (const Note& n) { return n.channel == slot; }),
                               p.notes.end());

            if (selectedChannel == slot)
                selectedChannel = -1;
        }

        int numChannels() const
        {
            int n = 0;

            for (const auto& c : channels)
                if (c.used)
                    ++n;

            return n;
        }

        //==============================================================================
        // Clips
        int add (int track, double startBeat, const Sample* sample)
        {
            Clip c;
            c.id = nextId++;
            c.track = juce::jlimit (0, kMaxTracks - 1, track);
            c.startBeat = std::max (0.0, startBeat);
            c.sample = sample;
            clips.push_back (c);
            return c.id;
        }

        int addPatternClip (int track, double startBeat, double lengthBeats, int patternId)
        {
            if (findPattern (patternId) == nullptr)
                patternId = newPattern();

            Clip c;
            c.id = nextId++;
            c.track = juce::jlimit (0, kMaxTracks - 1, track);
            c.startBeat = std::max (0.0, startBeat);
            c.pattern = patternId;
            c.lengthBeats = std::max (1.0, lengthBeats);
            clips.push_back (c);
            return c.id;
        }

        // Copia independiente de un patrón (devuelve el id nuevo, o -1).
        int clonePattern (int id)
        {
            const Pattern* src = findPattern (id);

            if (src == nullptr)
                return -1;

            Pattern p = *src;
            p.id = nextPatternId++;
            p.name = src->name + " (copia)";
            patterns.push_back (p);
            return p.id;
        }

        Clip* find (int id)
        {
            for (auto& c : clips)
                if (c.id == id)
                    return &c;

            return nullptr;
        }

        const Clip* findConst (int id) const
        {
            for (const auto& c : clips)
                if (c.id == id)
                    return &c;

            return nullptr;
        }

        void remove (int id)
        {
            clips.erase (std::remove_if (clips.begin(), clips.end(),
                                         [id] (const Clip& c) { return c.id == id; }),
                         clips.end());
        }

        // Duración de un clip en pulsos (el audio depende del tempo).
        double clipLength (const Clip& c, double bpm) const
        {
            if (c.isPattern())
                return c.lengthBeats;

            return c.sample != nullptr ? c.sample->seconds() * bpm / 60.0 : 0.0;
        }

        int maxUsedTrack() const
        {
            int m = 0;

            for (const auto& c : clips)
                m = std::max (m, c.track);

            return m;
        }

        // Foto inmutable para el hilo de audio.
        Arrangement toArrangement() const
        {
            Arrangement a;
            std::map<int, int> indexOf;

            for (const auto& p : patterns)
            {
                indexOf[p.id] = (int) a.patterns.size();

                PatternRT pr;
                pr.lengthBeats = p.lengthBeats;

                for (const auto& n : p.notes)
                {
                    NoteRT r;
                    r.start = n.start;
                    r.length = n.length;
                    r.pitch = n.pitch;
                    r.velocity = n.velocity;
                    r.channel = n.channel;
                    pr.notes.push_back (r);
                }

                a.patterns.push_back (std::move (pr));
            }

            for (const auto& c : clips)
            {
                ClipRT r;
                r.track = c.track;
                r.startBeat = c.startBeat;

                if (c.isPattern())
                {
                    const auto it = indexOf.find (c.pattern);

                    if (it == indexOf.end())
                        continue;

                    r.pattern = it->second;
                    r.lengthBeats = c.lengthBeats;
                }
                else
                {
                    if (c.sample == nullptr)
                        continue;

                    r.sample = c.sample;
                }

                a.clips.push_back (r);
            }

            return a;
        }

    private:
        int nextId = 1;
        int nextPatternId = 1;
    };

    // Envía el estado actual del proyecto al hilo de audio.
    inline void publishProject (const Project& p, EngineCore& e)
    {
        e.publish (p.toArrangement());
    }
}
