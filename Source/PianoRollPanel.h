// TAPDAW - por TAPELAB
// Piano roll (diseño inspirado en el de FL Studio): edita las notas del canal seleccionado en el patrón actual.
//  - Clic en una celda vacía: crea una nota.  Arrastra una nota: la mueve.
//  - Borde derecho de una nota: cambia su duración.  Clic derecho: la borra.
//  - Clic en el teclado de la izquierda: suena esa nota.
//  - Panel de abajo: velocidad de cada nota (arrastra la barra hacia arriba o abajo; arrastra a lo ancho para pintar).
//  - Rueda: sube/baja.  Mayús + rueda: desplaza en el tiempo.  Ctrl + rueda: zoom.  También hay barras de desplazamiento.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Engine.h"
#include "Project.h"

namespace tap
{
    class PianoRollPanel : public juce::Component,
                           private juce::ScrollBar::Listener
    {
    public:
        PianoRollPanel (Project& p, AudioEngine& e)
            : project (p), engine (e), hBar (false), vBar (true)
        {
            snapBox.addItem ("1/4", 1);
            snapBox.addItem ("1/8", 2);
            snapBox.addItem ("1/16", 3);
            snapBox.addItem ("1/32", 4);
            snapBox.setSelectedId (3, juce::dontSendNotification);
            snapBox.setWantsKeyboardFocus (false);
            snapBox.onChange = [this] { repaint(); };
            addAndMakeVisible (snapBox);

            hBar.addListener (this);
            vBar.addListener (this);
            hBar.setAutoHide (false);
            vBar.setAutoHide (false);
            addAndMakeVisible (hBar);
            addAndMakeVisible (vBar);

            topPitch = 84;
        }

        // Elige el canal del channel rack cuyas notas se editan.
        void setChannel (int slot)
        {
            channel = slot;
            repaint();
        }

        int getChannel() const noexcept { return channel; }

        void tick()
        {
            if (isVisible())
            {
                updateScrollBars();
                repaint();
            }
        }

        //==============================================================================
        void paint (juce::Graphics& g) override
        {
            g.fillAll (cBg);

            const Pattern* pat = project.current();
            const bool valid = pat != nullptr && channel >= 0 && channel < kMaxChannels && project.channels[(size_t) channel].used;

            // Barra superior
            g.setColour (juce::Colour (0xff2b3036));
            g.fillRect (0, 0, getWidth(), kToolbarH);
            g.setColour (theme::text);
            g.setFont (13.0f);
            g.drawText ("Piano roll  -  " + (valid ? project.channels[(size_t) channel].name : juce::String ("(sin canal)")),
                        12, 0, getWidth() - 200, kToolbarH, juce::Justification::centredLeft, true);

            if (! valid)
            {
                g.setColour (theme::textDim);
                g.setFont (14.0f);
                g.drawText (tx ("Haz clic derecho en el nombre de un canal del channel rack y elige «Piano roll»."),
                            getLocalBounds().withTrimmedTop (kToolbarH), juce::Justification::centred, true);
                return;
            }

            const auto grid = gridArea();
            const int rows = visibleRows();

            // ---- regla
            {
                const juce::Rectangle<int> ruler (kKeysW, kToolbarH, grid.getWidth(), kRulerH);
                g.setColour (juce::Colour (0xff1d262d));
                g.fillRect (ruler);

                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (ruler);

                const double lastBeat = scrollBeat + (double) grid.getWidth() / ppb;
                g.setFont (11.5f);

                for (int b = (int) std::floor (scrollBeat); (double) b <= lastBeat; ++b)
                {
                    const float x = beatToX ((double) b);
                    const bool isBar = (b % kBeatsPerBar) == 0;
                    g.setColour (isBar ? juce::Colour (0xffd5dce1) : juce::Colour (0xff6c7a85));
                    g.fillRect (x, (float) (kToolbarH + kRulerH) - (isBar ? 10.0f : 5.0f), 1.0f, isBar ? 10.0f : 5.0f);

                    if (isBar)
                        g.drawText (juce::String (b / kBeatsPerBar + 1), (int) x + 4, kToolbarH, 40, kRulerH - 2,
                                    juce::Justification::centredLeft, false);
                }
            }

            // ---- teclado
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (0, grid.getY(), kKeysW, grid.getHeight());

                for (int i = 0; i <= rows; ++i)
                {
                    const int p = topPitch - i;

                    if (p < kMinPitch)
                        break;

                    const float y = (float) grid.getY() + (float) i * rowH;
                    const bool black = isBlackKey (p);

                    g.setColour (juce::Colour (0xfff3f5f6));
                    g.fillRect (0.0f, y, (float) kKeysW - 1.0f, rowH - 1.0f);

                    if (black)
                    {
                        g.setColour (juce::Colour (0xff17191b));
                        g.fillRect (0.0f, y, (float) kKeysW * 0.62f, rowH - 1.0f);
                    }

                    if (p % 12 == 0)
                    {
                        g.setColour (juce::Colour (0xff3d4850));
                        g.setFont (10.5f);
                        g.drawText ("C" + juce::String (p / 12), kKeysW - 30, (int) y, 26, (int) rowH,
                                    juce::Justification::centredRight, false);
                    }
                }
            }

            // ---- rejilla y notas
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (grid);

                for (int i = 0; i <= rows; ++i)
                {
                    const int p = topPitch - i;

                    if (p < kMinPitch)
                        break;

                    const float y = (float) grid.getY() + (float) i * rowH;
                    g.setColour (isBlackKey (p) ? cRowBlack : cRowWhite);
                    g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowH);
                    g.setColour (p % 12 == 0 ? cLineStrong : cLine);
                    g.fillRect ((float) grid.getX(), y + rowH - 1.0f, (float) grid.getWidth(), 1.0f);
                }

                // Zona más allá del final del patrón
                const float endX = beatToX (pat->lengthBeats);

                if (endX < (float) grid.getRight())
                {
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillRect (endX, (float) grid.getY(), (float) grid.getRight() - endX, (float) grid.getHeight());
                }

                // Líneas de tiempo
                const double step = snapStep();
                const double lastBeat = scrollBeat + (double) grid.getWidth() / ppb;

                for (double b = std::floor (scrollBeat / step) * step; b <= lastBeat; b += step)
                {
                    const bool isBar = std::fmod (b + 1.0e-6, (double) kBeatsPerBar) < 1.0e-3;
                    const bool isBeat = std::fmod (b + 1.0e-6, 1.0) < 1.0e-3;

                    if (! isBeat && ppb * step < 9.0)
                        continue;

                    g.setColour (isBar ? cBarLine : (isBeat ? cBeatLine : cSubLine));
                    g.fillRect (beatToX (b), (float) grid.getY(), isBar ? 2.0f : 1.0f, (float) grid.getHeight());
                }

                // Notas de otros canales (fantasma) y del canal actual
                for (const auto& n : pat->notes)
                {
                    if (n.channel == channel)
                        continue;

                    g.setColour (juce::Colour (0x33ffffff));
                    g.fillRect (noteRect (n).reduced (0.0f, 2.0f));
                }

                for (const auto& n : pat->notes)
                {
                    if (n.channel != channel)
                        continue;

                    const auto r = noteRect (n);

                    if (r.getBottom() < (float) grid.getY() || r.getY() > (float) grid.getBottom()
                        || r.getRight() < (float) grid.getX() || r.getX() > (float) grid.getRight())
                        continue;

                    g.setColour (cNote.withAlpha (0.55f + 0.45f * ((float) n.velocity / 127.0f)));
                    g.fillRoundedRectangle (r, 2.0f);
                    g.setColour (cNoteEdge);
                    g.drawRoundedRectangle (r, 2.0f, 1.0f);
                }

                // Cabezal
                bool playing = false;
                const double head = playheadBeat (playing);

                if (playing)
                {
                    g.setColour (juce::Colours::white.withAlpha (0.85f));
                    g.fillRect (beatToX (head) - 1.0f, (float) grid.getY(), 2.0f, (float) grid.getHeight());
                }
            }

            // ---- panel de velocidad ("Control")
            paintVelocityLane (g, *pat);

            g.setColour (juce::Colour (0xff12181d));
            g.fillRect (kKeysW - 1, grid.getY(), 1, grid.getHeight());
        }

        void resized() override
        {
            snapBox.setBounds (getWidth() - 96, 4, 84, kToolbarH - 8);

            const auto grid = gridArea();
            vBar.setBounds (getWidth() - kBarW, grid.getY(), kBarW, grid.getHeight());
            hBar.setBounds (kKeysW, getHeight() - kBarW, std::max (1, getWidth() - kKeysW - kBarW), kBarW);

            clampScroll();
            updateScrollBars();
        }

        //==============================================================================
        void mouseDown (const juce::MouseEvent& e) override
        {
            Pattern* pat = project.current();

            if (pat == nullptr || channel < 0 || ! project.channels[(size_t) channel].used)
                return;

            dragNote = -1;
            velDrag = false;

            // Panel de velocidad
            if (velArea().contains (e.getPosition()))
            {
                velDrag = true;
                setVelocityAt (*pat, e.position);
                return;
            }

            const auto grid = gridArea();

            if (e.x < kKeysW)    // teclado
            {
                if (e.y >= grid.getY() && e.y < grid.getBottom())
                    engine.liveNote (channel, pitchAt ((float) e.y), 100, true, true);

                return;
            }

            if (! grid.contains (e.getPosition()))
                return;

            const int hit = noteAt (*pat, e.position);

            if (e.mods.isPopupMenu())
            {
                if (hit >= 0)
                {
                    pat->notes.erase (pat->notes.begin() + hit);
                    commit();
                }

                return;
            }

            if (hit >= 0)
            {
                const auto r = noteRect (pat->notes[(size_t) hit]);
                dragNote = hit;
                dragMode = (e.position.x >= r.getRight() - 6.0f) ? Mode::Resize : Mode::Move;
                grabBeat = xToBeat (e.position.x) - pat->notes[(size_t) hit].start;
                engine.liveNote (channel, pat->notes[(size_t) hit].pitch, pat->notes[(size_t) hit].velocity, true, true);
                return;
            }

            // Celda vacía: nota nueva
            Note n;
            n.channel = channel;
            n.pitch = pitchAt ((float) e.y);
            n.start = std::max (0.0, std::floor (xToBeat (e.position.x) / snapStep() + 1.0e-9) * snapStep());

            if (n.start >= pat->lengthBeats)
                return;

            n.length = std::min (std::max (lastLength, snapStep()), pat->lengthBeats - n.start);
            n.velocity = 100;
            pat->notes.push_back (n);

            dragNote = (int) pat->notes.size() - 1;
            dragMode = Mode::Move;
            grabBeat = xToBeat (e.position.x) - n.start;
            engine.liveNote (channel, n.pitch, n.velocity, true, true);
            repaint();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            Pattern* pat = project.current();

            if (pat == nullptr)
                return;

            if (velDrag)
            {
                setVelocityAt (*pat, e.position);
                return;
            }

            if (dragNote < 0 || dragNote >= (int) pat->notes.size())
                return;

            Note& n = pat->notes[(size_t) dragNote];

            if (dragMode == Mode::Resize)
            {
                const double end = std::floor (xToBeat (e.position.x) / snapStep() + 0.5) * snapStep();
                n.length = std::min (std::max (snapStep(), end - n.start), pat->lengthBeats - n.start);
                lastLength = n.length;
            }
            else
            {
                const double s = std::floor ((xToBeat (e.position.x) - grabBeat) / snapStep() + 0.5) * snapStep();
                n.start = std::min (std::max (0.0, s), std::max (0.0, pat->lengthBeats - n.length));

                const int p = pitchAt ((float) e.y);

                if (p != n.pitch)
                {
                    n.pitch = p;
                    engine.liveNote (channel, p, n.velocity, true, true);
                }
            }

            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragNote >= 0 || velDrag)
                commit();

            dragNote = -1;
            velDrag = false;
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            bool onEdge = false;

            if (e.x >= kKeysW && gridArea().contains (e.getPosition()))
            {
                if (auto* pat = project.current())
                {
                    const int hit = noteAt (*pat, e.position);
                    onEdge = hit >= 0 && e.position.x >= noteRect (pat->notes[(size_t) hit]).getRight() - 6.0f;
                }
            }

            setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            if (e.mods.isCtrlDown() || e.mods.isCommandDown())
            {
                const double before = xToBeat (e.position.x);
                ppb = juce::jlimit (12.0, 480.0, ppb * (wheel.deltaY > 0.0f ? 1.18 : 1.0 / 1.18));
                scrollBeat = before - ((double) e.position.x - (double) kKeysW) / ppb;
            }
            else if (e.mods.isShiftDown())
            {
                const float d = wheel.deltaX != 0.0f ? wheel.deltaX : wheel.deltaY;
                scrollBeat -= (d > 0.0f ? 1.0 : -1.0) * (100.0 / ppb);
            }
            else if (wheel.deltaY != 0.0f)
            {
                topPitch += (wheel.deltaY > 0.0f ? 3 : -3);
            }

            clampScroll();
            updateScrollBars();
            repaint();
        }

    private:
        static constexpr int kToolbarH = 30;
        static constexpr int kRulerH = 22;
        static constexpr int kKeysW = 84;
        static constexpr int kVelH = 92;
        static constexpr int kBarW = 14;
        static constexpr int kMinPitch = 0;
        static constexpr int kMaxPitch = 127;

        enum class Mode { Move, Resize };

        // Colores del piano roll (azul grisáceo con notas verdes)
        const juce::Colour cBg        { 0xff1f2a31 };
        const juce::Colour cRowWhite  { 0xff3a4b57 };
        const juce::Colour cRowBlack  { 0xff2f3d48 };
        const juce::Colour cLine      { 0xff273540 };
        const juce::Colour cLineStrong{ 0xff1a252d };
        const juce::Colour cBarLine   { 0xff131b21 };
        const juce::Colour cBeatLine  { 0xff222f39 };
        const juce::Colour cSubLine   { 0xff2a3944 };
        const juce::Colour cNote      { 0xffb4f0ae };
        const juce::Colour cNoteEdge  { 0xff5da358 };

        //==============================================================================
        juce::Rectangle<int> gridArea() const
        {
            const int top = kToolbarH + kRulerH;
            const int bottom = std::max (top + 20, getHeight() - kBarW - kVelH);
            return { kKeysW, top, std::max (1, getWidth() - kKeysW - kBarW), bottom - top };
        }

        juce::Rectangle<int> velArea() const
        {
            const auto grid = gridArea();
            return { kKeysW, grid.getBottom(), grid.getWidth(), kVelH };
        }

        int visibleRows() const { return (int) std::ceil ((double) gridArea().getHeight() / (double) rowH); }

        static bool isBlackKey (int p)
        {
            const int m = ((p % 12) + 12) % 12;
            return m == 1 || m == 3 || m == 6 || m == 8 || m == 10;
        }

        double snapStep() const
        {
            switch (snapBox.getSelectedId())
            {
                case 1:  return 1.0;
                case 2:  return 0.5;
                case 4:  return 0.125;
                default: return 0.25;
            }
        }

        float beatToX (double beat) const { return (float) kKeysW + (float) ((beat - scrollBeat) * ppb); }
        double xToBeat (float x) const { return scrollBeat + ((double) x - (double) kKeysW) / ppb; }

        int pitchAt (float y) const
        {
            const int row = (int) std::floor (((double) y - (double) gridArea().getY()) / (double) rowH);
            return juce::jlimit (kMinPitch, kMaxPitch, topPitch - row);
        }

        juce::Rectangle<float> noteRect (const Note& n) const
        {
            const float y = (float) gridArea().getY() + (float) (topPitch - n.pitch) * rowH;
            return { beatToX (n.start), y + 1.0f, std::max (4.0f, (float) (n.length * ppb) - 1.0f), rowH - 2.0f };
        }

        int noteAt (const Pattern& pat, juce::Point<float> p) const
        {
            for (size_t i = pat.notes.size(); i-- > 0;)
                if (pat.notes[i].channel == channel && noteRect (pat.notes[i]).contains (p))
                    return (int) i;

            return -1;
        }

        // Cabezal dentro del patrón actual, si algún clip de ese patrón está sonando
        double playheadBeat (bool& active) const
        {
            active = false;

            if (! engine.isPlaying())
                return 0.0;

            const Pattern* pat = const_cast<Project&> (project).current();

            if (pat == nullptr || pat->lengthBeats <= 0.0)
                return 0.0;

            const double pos = engine.getPositionBeats();

            for (const auto& c : project.clips)
            {
                if (c.pattern == project.currentPattern && pos >= c.startBeat && pos < c.startBeat + c.lengthBeats)
                {
                    active = true;
                    return std::fmod (pos - c.startBeat, pat->lengthBeats);
                }
            }

            return 0.0;
        }

        //==============================================================================
        void paintVelocityLane (juce::Graphics& g, const Pattern& pat)
        {
            const auto area = velArea();

            g.setColour (juce::Colour (0xff1a2329));
            g.fillRect (0, area.getY(), kKeysW, area.getHeight());
            g.setColour (theme::textDim);
            g.setFont (12.0f);
            g.drawText ("Velocidad", 10, area.getY(), kKeysW - 14, 24, juce::Justification::centredLeft, false);

            g.setColour (juce::Colour (0xff222d35));
            g.fillRect (area);
            g.setColour (juce::Colour (0xff131b21));
            g.fillRect (area.getX(), area.getY(), area.getWidth(), 2);

            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (area);

            const float bottom = (float) area.getBottom() - 6.0f;
            const float full = (float) area.getHeight() - 18.0f;

            for (const auto& n : pat.notes)
            {
                if (n.channel != channel)
                    continue;

                const float x = beatToX (n.start) + 1.0f;

                if (x < (float) area.getX() - 8.0f || x > (float) area.getRight() + 8.0f)
                    continue;

                const float top = bottom - full * ((float) n.velocity / 127.0f);
                g.setColour (juce::Colours::white.withAlpha (0.88f));
                g.fillRect (x - 1.0f, top, 2.0f, bottom - top);
                g.fillEllipse (x - 4.0f, top - 4.0f, 8.0f, 8.0f);
            }
        }

        void setVelocityAt (Pattern& pat, juce::Point<float> p)
        {
            const auto area = velArea();
            const float bottom = (float) area.getBottom() - 6.0f;
            const float full = (float) area.getHeight() - 18.0f;
            const int vel = juce::jlimit (1, 127, (int) std::lround ((bottom - p.y) / full * 127.0f));

            // la nota más cercana a la posición del ratón
            int best = -1;
            float bestDist = 9.0f;

            for (size_t i = 0; i < pat.notes.size(); ++i)
            {
                if (pat.notes[i].channel != channel)
                    continue;

                const float d = std::abs (beatToX (pat.notes[i].start) + 1.0f - p.x);

                if (d < bestDist)
                {
                    bestDist = d;
                    best = (int) i;
                }
            }

            if (best >= 0)
            {
                pat.notes[(size_t) best].velocity = vel;
                repaint();
            }
        }

        void clampScroll()
        {
            const int rows = std::max (1, visibleRows());
            topPitch = juce::jlimit (std::min (kMinPitch + rows - 1, kMaxPitch), kMaxPitch, topPitch);

            double len = 4.0;

            if (auto* pat = project.current())
                len = pat->lengthBeats;

            const double visible = (double) gridArea().getWidth() / ppb;
            scrollBeat = juce::jlimit (0.0, std::max (0.0, len + 2.0 - visible), scrollBeat);
        }

        void updateScrollBars()
        {
            double len = 4.0;

            if (auto* pat = project.current())
                len = pat->lengthBeats;

            const double visibleBeats = (double) gridArea().getWidth() / ppb;
            hBar.setRangeLimits (0.0, std::max (len + 2.0, visibleBeats), juce::dontSendNotification);
            hBar.setCurrentRange (scrollBeat, visibleBeats, juce::dontSendNotification);

            const int rows = std::max (1, visibleRows());
            vBar.setRangeLimits (0.0, (double) (kMaxPitch - kMinPitch + 1), juce::dontSendNotification);
            vBar.setCurrentRange ((double) (kMaxPitch - topPitch), (double) rows, juce::dontSendNotification);
        }

        void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override
        {
            if (bar == &hBar)
                scrollBeat = newRangeStart;
            else
                topPitch = kMaxPitch - (int) std::lround (newRangeStart);

            clampScroll();
            repaint();
        }

        void commit()
        {
            publishProject (project, engine);
            repaint();
        }

        //==============================================================================
        Project& project;
        AudioEngine& engine;

        int channel = -1;
        juce::ComboBox snapBox;
        juce::ScrollBar hBar, vBar;

        double ppb = 80.0;           // píxeles por pulso
        double scrollBeat = 0.0;
        int topPitch = 84;           // nota de la fila de arriba
        float rowH = 16.0f;

        Mode dragMode = Mode::Move;
        int dragNote = -1;
        bool velDrag = false;
        double grabBeat = 0.0;
        double lastLength = 0.5;
    };
}
