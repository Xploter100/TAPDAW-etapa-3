// TAPDAW - por TAPELAB
// La playlist: regla de compases y las pistas (empieza con una; hasta 200), con clips de audio y de patrón.
//  - Cuadro «Pistas» (arriba a la izquierda): cuántas pistas quieres.  Barras de desplazamiento arriba/abajo e izquierda/derecha.
//  - Cada pista: nombre (doble clic), color (clic en la cabecera), M = silenciar, S = solo, ● = armar para grabar.
//  - Arrastra un sample desde el explorador (o el Explorador de Windows) para crear un clip de audio.
//  - Doble clic en un carril vacío: pone el patrón actual.  Doble clic en un patrón: lo selecciona.
//  - Arrastra un clip para moverlo. El borde derecho de un patrón lo alarga.
//  - Clic derecho en un clip: duplicar / eliminar.  Supr: eliminar.
//  - Rueda: sube/baja.  Mayús + rueda: izquierda/derecha.  Ctrl + rueda: zoom.  Clic en la regla: mueve el cabezal.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Widgets.h"
#include "Sample.h"
#include "Engine.h"
#include "Project.h"

namespace tap
{
    inline juce::Colour trackColourOf (const Project& p, int i)
    {
        const juce::uint32 c = p.tracks[(size_t) i].colour;
        return c != 0 ? juce::Colour (c) : theme::trackColour (i);
    }

    //==============================================================================
    class TrackHeader : public juce::Component
    {
    public:
        TrackHeader (int idx, AudioEngine& e, Project& p, std::function<void()> changedFn)
            : index (idx), engine (e), project (p), onChanged (std::move (changedFn))
        {
            nameLabel.setEditable (false, true, false);
            nameLabel.setColour (juce::Label::textColourId, theme::bg);
            nameLabel.setColour (juce::Label::textWhenEditingColourId, theme::text);
            nameLabel.setColour (juce::Label::backgroundWhenEditingColourId, theme::bg);
            nameLabel.setFont (nameLabel.getFont().withHeight (13.0f).boldened());
            nameLabel.onTextChange = [this]
            {
                project.tracks[(size_t) index].name = nameLabel.getText();
            };
            addAndMakeVisible (nameLabel);

            for (auto* b : { &muteBtn, &soloBtn, &recBtn })
            {
                b->setClickingTogglesState (true);
                b->setWantsKeyboardFocus (false);
                b->setColour (juce::TextButton::buttonColourId, theme::bg.withAlpha (0.55f));
                b->setColour (juce::TextButton::textColourOffId, theme::text);
                b->setColour (juce::TextButton::textColourOnId, theme::bg);
            }

            muteBtn.setButtonText ("M");
            muteBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colours::white);
            muteBtn.setTooltip ("Silenciar esta pista");
            muteBtn.onClick = [this] { engine.tracks[(size_t) index].mute.store (muteBtn.getToggleState()); };
            addAndMakeVisible (muteBtn);

            soloBtn.setButtonText ("S");
            soloBtn.setColour (juce::TextButton::buttonOnColourId, theme::accent2);
            soloBtn.setTooltip ("Solo: silencia todas las demas pistas");
            soloBtn.onClick = [this] { engine.tracks[(size_t) index].solo.store (soloBtn.getToggleState()); };
            addAndMakeVisible (soloBtn);

            recBtn.setButtonText (juce::String::fromUTF8 ("\xE2\x97\x8F"));     // ●
            recBtn.setColour (juce::TextButton::textColourOffId, theme::danger);
            recBtn.setColour (juce::TextButton::buttonOnColourId, theme::danger);
            recBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            recBtn.setTooltip ("Armar para grabar");
            recBtn.onClick = [this] { engine.tracks[(size_t) index].armed.store (recBtn.getToggleState()); };
            addAndMakeVisible (recBtn);

            refreshLive();
        }

        void refreshLive()
        {
            const auto& ts = engine.tracks[(size_t) index];

            if (! nameLabel.isBeingEdited() && nameLabel.getText() != project.tracks[(size_t) index].name)
                nameLabel.setText (project.tracks[(size_t) index].name, juce::dontSendNotification);

            muteBtn.setToggleState (ts.mute.load(), juce::dontSendNotification);
            soloBtn.setToggleState (ts.solo.load(), juce::dontSendNotification);
            recBtn.setToggleState (ts.armed.load(), juce::dontSendNotification);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (trackColourOf (project, index));
            g.setColour (theme::bg.withAlpha (0.4f));
            g.fillRect (0, getHeight() - 1, getWidth(), 1);

            // número de pista
            g.setColour (theme::accent2);
            g.fillRect (numBox);
            g.setColour (theme::bg);
            g.setFont (12.0f);
            g.drawText (juce::String (index + 1), numBox, juce::Justification::centred, false);

            // destino en el mezclador
            const int target = engine.tracks[(size_t) index].insert.load();
            g.setColour (theme::bg.withAlpha (0.75f));
            g.setFont (11.0f);
            g.drawText (tx ("Audio → ") + (target == 0 ? juce::String ("Master") : "Insert " + juce::String (target)),
                        outRect, juce::Justification::centredLeft, true);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 4);

            auto top = r.removeFromTop (20);
            numBox = top.removeFromRight (24);
            top.removeFromRight (4);
            nameLabel.setBounds (top);

            r.removeFromTop (4);
            auto row = r.removeFromTop (22);
            muteBtn.setBounds (row.removeFromLeft (26));
            row.removeFromLeft (3);
            soloBtn.setBounds (row.removeFromLeft (26));
            row.removeFromLeft (3);
            recBtn.setBounds (row.removeFromLeft (26));
            row.removeFromLeft (6);
            outRect = row;
        }

        // Clic en la cabecera: color y salida al mezclador
        void mouseDown (const juce::MouseEvent&) override { showMenu(); }

    private:
        void showMenu()
        {
            juce::PopupMenu m, colours, outs;

            colours.addItem (99, "Automatico");
            colours.addSeparator();

            for (size_t i = 0; i < theme::userColours().size(); ++i)
                colours.addColouredItem (100 + (int) i, theme::userColours()[i].name, juce::Colour (theme::userColours()[i].argb));

            m.addSubMenu ("Color", colours);

            outs.addItem (200, "Master");

            for (int g = 0; g < kMaxInserts / 16; ++g)
            {
                juce::PopupMenu sub;

                for (int i = g * 16 + 1; i <= g * 16 + 16; ++i)
                    sub.addItem (200 + i, "Insert " + juce::String (i), true, engine.tracks[(size_t) index].insert.load() == i);

                outs.addSubMenu ("Inserts " + juce::String (g * 16 + 1) + "-" + juce::String (g * 16 + 16), sub);
            }

            m.addSubMenu (tx ("Enviar el audio a..."), outs);

            m.showMenuAsync (juce::PopupMenu::Options(),
                             [safe = juce::Component::SafePointer<TrackHeader> (this)] (int result)
                             {
                                 auto* self = safe.getComponent();

                                 if (self == nullptr || result <= 0)
                                     return;

                                 if (result == 99)
                                     self->project.tracks[(size_t) self->index].colour = 0;
                                 else if (result >= 100 && result < 200)
                                     self->project.tracks[(size_t) self->index].colour = theme::userColours()[(size_t) (result - 100)].argb;
                                 else if (result >= 200)
                                     self->engine.tracks[(size_t) self->index].insert.store (result - 200);

                                 self->repaint();

                                 if (self->onChanged)
                                     self->onChanged();
                             });
        }

        int index;
        AudioEngine& engine;
        Project& project;
        std::function<void()> onChanged;

        juce::Label nameLabel;
        juce::TextButton muteBtn, soloBtn, recBtn;
        juce::Rectangle<int> numBox, outRect;
    };

    //==============================================================================
    class PlaylistView : public juce::Component,
                         public juce::DragAndDropTarget,
                         public juce::FileDragAndDropTarget,
                         private juce::ScrollBar::Listener
    {
    public:
        std::function<void (const juce::String&)> onStatus;
        std::function<void (int)> onPatternActivated;     // id del patrón en el que se hizo doble clic

        PlaylistView (Project& p, AudioEngine& e, SampleLibrary& lib)
            : project (p), engine (e), library (lib), hBar (false), vBar (true)
        {
            setWantsKeyboardFocus (true);

            trackCount.setSliderStyle (juce::Slider::LinearBar);
            trackCount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 90, 20);
            trackCount.setRange (1.0, (double) kMaxTracks, 1.0);
            trackCount.setNumDecimalPlacesToDisplay (0);
            trackCount.setTextValueSuffix (" pistas");
            trackCount.setColour (juce::Slider::trackColourId, theme::panelHi.brighter (0.12f));
            trackCount.setColour (juce::Slider::backgroundColourId, theme::bg);
            trackCount.setWantsKeyboardFocus (false);
            trackCount.setMouseClickGrabsKeyboardFocus (false);
            trackCount.onValueChange = [this] { setNumTracks ((int) std::lround (trackCount.getValue())); };
            addAndMakeVisible (trackCount);

            addAndMakeVisible (headerHolder);

            hBar.addListener (this);
            vBar.addListener (this);
            hBar.setAutoHide (false);
            vBar.setAutoHide (false);
            addAndMakeVisible (hBar);
            addAndMakeVisible (vBar);

            rebuildHeaders();
        }

        int getSelectedClipId() const noexcept { return selectedId; }

        // Tras abrir un proyecto o crear uno nuevo
        void syncAll()
        {
            trackCount.setValue ((double) project.numTracks, juce::dontSendNotification);
            engine.numTracks.store (project.numTracks);
            rebuildHeaders();
            selectedId = -1;
            commit();
        }

        void scrollToStart()
        {
            scrollBeat = 0.0;
            scrollY = 0.0;
            layoutHeaders();
            updateScrollBars();
            repaint();
        }

        void setNumTracks (int n)
        {
            const int minimum = std::max (1, project.maxUsedTrack() + 1);

            if (n < minimum)
            {
                n = minimum;

                if (onStatus)
                    onStatus (tx ("Hay clips en la pista ") + juce::String (minimum) + tx (": no se pueden quitar esas pistas."));
            }

            n = juce::jlimit (1, kMaxTracks, n);
            project.numTracks = n;
            engine.numTracks.store (n);

            if ((int) std::lround (trackCount.getValue()) != n)
                trackCount.setValue ((double) n, juce::dontSendNotification);

            rebuildHeaders();
            clampScroll();
            updateScrollBars();
            repaint();
        }

        // Lo llama el temporizador de la ventana (unas 30 veces por segundo).
        void tick()
        {
            if (engine.isPlaying())
            {
                const double head = engine.getPositionBeats();
                const double visible = (double) lanesArea().getWidth() / ppb;

                if (head > scrollBeat + visible - 1.0 || head < scrollBeat)
                {
                    scrollBeat = std::max (0.0, head - 1.0);
                    clampScroll();
                    updateScrollBars();
                }
            }

            for (auto* h : headers)
                if (h->isVisible())
                    h->refreshLive();

            repaint();
        }

        //==============================================================================
        void resized() override
        {
            trackCount.setBounds (6, 4, headerW - 12, rulerH - 8);
            headerHolder.setBounds (0, rulerH, headerW, std::max (1, getHeight() - rulerH - kBarW));

            const auto lanes = lanesArea();
            vBar.setBounds (getWidth() - kBarW, lanes.getY(), kBarW, lanes.getHeight());
            hBar.setBounds (headerW, getHeight() - kBarW, lanes.getWidth(), kBarW);

            clampScroll();
            layoutHeaders();
            updateScrollBars();
        }

        void paint (juce::Graphics& g) override
        {
            const int w = getWidth();
            const int h = getHeight();
            const auto lanes = lanesArea();
            const double bpmNow = engine.bpm.load();

            g.fillAll (theme::bg);

            const double lastBeat = scrollBeat + (double) lanes.getWidth() / ppb;

            // ---- carriles, rejilla y clips
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (lanes);

                const int first = std::max (0, (int) std::floor (scrollY / (double) trackH));
                const int last = std::min (project.numTracks - 1, (int) std::floor ((scrollY + (double) lanes.getHeight()) / (double) trackH));

                for (int t = first; t <= last; ++t)
                {
                    const float y = trackY (t);
                    g.setColour (t % 2 == 0 ? theme::lane : theme::laneAlt);
                    g.fillRect ((float) headerW, y, (float) lanes.getWidth(), (float) trackH);
                    g.setColour (theme::line);
                    g.fillRect ((float) headerW, y + (float) trackH - 1.0f, (float) lanes.getWidth(), 1.0f);
                }

                // Zona más allá del final
                const float endX = beatToX ((double) (kTotalBars * kBeatsPerBar));

                if (endX < (float) lanes.getRight())
                {
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillRect (endX, (float) lanes.getY(), (float) lanes.getRight() - endX, (float) lanes.getHeight());
                }

                // Rejilla
                const int firstB = (int) std::floor (scrollBeat);
                const int lastB = (int) std::ceil (lastBeat);

                for (int b = firstB; b <= lastB; ++b)
                {
                    const bool isBar = (b % kBeatsPerBar) == 0;

                    if (! isBar && ppb < 14.0)
                        continue;

                    g.setColour (isBar ? theme::gridBar : theme::gridBeat);
                    g.fillRect (beatToX ((double) b), (float) lanes.getY(), 1.0f, (float) lanes.getHeight());

                    if (ppb >= 70.0)
                    {
                        g.setColour (theme::gridSub);

                        for (int s = 1; s < 4; ++s)
                            g.fillRect (beatToX ((double) b + (double) s * 0.25), (float) lanes.getY(), 1.0f, (float) lanes.getHeight());
                    }
                }

                // Pista bajo el cursor al arrastrar un archivo
                if (dropActive)
                {
                    g.setColour (theme::accent.withAlpha (0.10f));
                    g.fillRect ((float) headerW, trackY (dropTrack), (float) lanes.getWidth(), (float) trackH);
                    g.setColour (theme::accent);
                    g.fillRect (beatToX (dropBeat), trackY (dropTrack), 2.0f, (float) trackH);
                }

                // Clips
                for (const auto& c : project.clips)
                {
                    if (c.track >= project.numTracks)
                        continue;

                    const auto r = clipRect (c, bpmNow);

                    if (r.getRight() < (float) lanes.getX() || r.getX() > (float) lanes.getRight()
                        || r.getBottom() < (float) lanes.getY() || r.getY() > (float) lanes.getBottom())
                        continue;

                    const auto col = trackColourOf (project, c.track);
                    const bool selected = (c.id == selectedId);

                    g.setColour (col.withAlpha (c.isPattern() ? 0.92f : 1.0f));
                    g.fillRoundedRectangle (r, 2.0f);

                    juce::String name;

                    if (c.isPattern())
                    {
                        if (const Pattern* pat = findPatternConst (c.pattern))
                        {
                            drawPatternPreview (g, *pat, c, r);
                            name = pat->name;
                        }
                    }
                    else if (c.sample != nullptr)
                    {
                        drawWave (g, *c.sample, r);
                        name = c.sample->name;
                    }

                    g.setColour (selected ? juce::Colours::white : col.darker (0.45f));
                    g.drawRoundedRectangle (r, 2.0f, selected ? 2.0f : 1.0f);

                    g.setColour (juce::Colours::black.withAlpha (0.88f));
                    g.setFont (11.5f);
                    g.drawText (name, r.reduced (6.0f, 2.0f).withHeight (14.0f).toNearestInt(),
                                juce::Justification::centredLeft, true);
                }
            }

            // ---- regla
            {
                juce::Graphics::ScopedSaveState ss (g);
                const juce::Rectangle<int> ruler (headerW, 0, lanes.getWidth(), rulerH);
                g.reduceClipRegion (ruler);
                g.setColour (theme::panel);
                g.fillRect (ruler);

                int barStep = 1;

                while (ppb * (double) kBeatsPerBar * (double) barStep < 54.0 && barStep < 64)
                    barStep *= 2;

                const int firstBar = ((int) (scrollBeat / (double) kBeatsPerBar) / barStep) * barStep;

                g.setFont (11.5f);

                for (int bar = firstBar; (double) (bar * kBeatsPerBar) <= lastBeat; bar += barStep)
                {
                    const float x = beatToX ((double) (bar * kBeatsPerBar));
                    g.setColour (theme::line.brighter (0.5f));
                    g.fillRect (x, (float) rulerH - 10.0f, 1.0f, 10.0f);
                    g.setColour (theme::textDim);
                    g.drawText (juce::String (bar + 1), (int) x + 5, 0, 48, rulerH - 2, juce::Justification::centredLeft, false);
                }

                g.setColour (theme::line);
                g.fillRect (ruler.getX(), rulerH - 1, ruler.getWidth(), 1);
            }

            // ---- esquina y borde inferior derecho
            g.setColour (theme::panel);
            g.fillRect (0, 0, headerW, rulerH);
            g.fillRect (w - kBarW, h - kBarW, kBarW, kBarW);
            g.fillRect (0, h - kBarW, headerW, kBarW);

            // ---- cabezal
            const float px = beatToX (engine.getPositionBeats());

            if (px >= (float) lanes.getX() && px < (float) lanes.getRight())
            {
                g.setColour (theme::accent);
                g.fillRect (px - 1.0f, 0.0f, 2.0f, (float) lanes.getBottom());

                juce::Path tri;
                tri.addTriangle (px - 6.0f, 0.0f, px + 6.0f, 0.0f, px, 9.0f);
                g.fillPath (tri);
            }
        }

        //==============================================================================
        // Ratón
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int hit = inLanes (e.getPosition()) ? clipAt (e.position) : -1;
            bool onEdge = false;

            if (hit >= 0)
                if (auto* c = project.find (hit))
                    onEdge = c->isPattern() && e.position.x >= clipRect (*c, engine.bpm.load()).getRight() - 7.0f;

            setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            grabKeyboardFocus();

            if (e.x < headerW)
                return;

            if (e.y < rulerH && e.x < getWidth() - kBarW)
            {
                seeking = true;
                engine.seekBeats (snapBeat (xToBeat (e.position.x)));
                return;
            }

            if (! inLanes (e.getPosition()))
                return;

            const int hit = clipAt (e.position);
            selectedId = hit;
            dragId = -1;
            dragMode = DragMode::None;

            if (hit >= 0)
            {
                if (auto* c = project.find (hit))
                {
                    if (c->isPattern())
                        project.currentPattern = c->pattern;

                    if (e.mods.isPopupMenu())
                    {
                        showClipMenu (hit);
                    }
                    else
                    {
                        dragId = hit;
                        dragMoved = false;
                        dragGrabBeat = xToBeat (e.position.x) - c->startBeat;

                        const bool onEdge = c->isPattern()
                                            && e.position.x >= clipRect (*c, engine.bpm.load()).getRight() - 7.0f;
                        dragMode = onEdge ? DragMode::Resize : DragMode::Move;
                    }
                }
            }

            repaint();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (seeking)
            {
                engine.seekBeats (snapBeat (xToBeat (e.position.x)));
                return;
            }

            if (dragId < 0)
                return;

            auto* c = project.find (dragId);

            if (c == nullptr)
                return;

            const double totalBeats = (double) (kTotalBars * kBeatsPerBar);

            if (dragMode == DragMode::Resize)
            {
                const double end = std::min (totalBeats, snapBeat (xToBeat (e.position.x)));
                c->lengthBeats = std::max (snapStep(), end - c->startBeat);
            }
            else
            {
                c->startBeat = std::min (snapBeat (xToBeat (e.position.x) - dragGrabBeat), totalBeats - 1.0);
                c->track = trackAt (e.position.y);
            }

            dragMoved = true;
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            seeking = false;

            if (dragId >= 0 && dragMoved)
                commit();

            dragId = -1;
            dragMoved = false;
            dragMode = DragMode::None;
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (! inLanes (e.getPosition()))
                return;

            const int hit = clipAt (e.position);

            if (hit >= 0)
            {
                if (auto* c = project.find (hit))
                    if (c->isPattern() && onPatternActivated)
                        onPatternActivated (c->pattern);

                return;
            }

            // Carril vacío: se pone el patrón actual
            Pattern* pat = project.current();

            if (pat == nullptr)
            {
                project.currentPattern = project.newPattern();
                pat = project.current();
            }

            const double totalBeats = (double) (kTotalBars * kBeatsPerBar);
            const double len = std::max (4.0, pat->lengthBeats);
            const double beat = std::min (snapBeat (xToBeat (e.position.x)), totalBeats - len);
            selectedId = project.addPatternClip (trackAt (e.position.y), beat, len, pat->id);
            commit();

            if (onStatus)
                onStatus (tx ("Patrón colocado: ") + pat->name);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            if (e.mods.isCtrlDown() || e.mods.isCommandDown())
            {
                const double before = xToBeat (e.position.x);
                ppb = juce::jlimit (6.0, 180.0, ppb * (wheel.deltaY > 0.0f ? 1.18 : 1.0 / 1.18));
                scrollBeat = before - ((double) e.position.x - (double) headerW) / ppb;
            }
            else if (e.mods.isShiftDown())
            {
                const float d = wheel.deltaX != 0.0f ? wheel.deltaX : wheel.deltaY;
                scrollBeat -= (d > 0.0f ? 1.0 : -1.0) * (110.0 / ppb);
            }
            else
            {
                if (wheel.deltaX != 0.0f)
                    scrollBeat -= (wheel.deltaX > 0.0f ? 1.0 : -1.0) * (110.0 / ppb);

                if (wheel.deltaY != 0.0f)
                    scrollY -= (wheel.deltaY > 0.0f ? 1.0 : -1.0) * (double) trackH;
            }

            clampScroll();
            layoutHeaders();
            updateScrollBars();
            repaint();
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && selectedId >= 0)
            {
                deleteClip (selectedId);
                return true;
            }

            return false;
        }

        //==============================================================================
        // Arrastrar desde el explorador de TAPDAW
        bool isInterestedInDragSource (const SourceDetails& d) override
        {
            return d.description.isString() && juce::File (d.description.toString()).existsAsFile();
        }

        void itemDragEnter (const SourceDetails& d) override { updateDropHint (d.localPosition.toFloat()); }
        void itemDragMove  (const SourceDetails& d) override { updateDropHint (d.localPosition.toFloat()); }
        void itemDragExit  (const SourceDetails&) override   { dropActive = false; repaint(); }

        void itemDropped (const SourceDetails& d) override
        {
            dropActive = false;
            addClipFromFile (juce::File (d.description.toString()), d.localPosition.toFloat());
            repaint();
        }

        //==============================================================================
        // Arrastrar desde el Explorador de Windows
        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (const auto& f : files)
                if (juce::File (f).existsAsFile())
                    return true;

            return false;
        }

        void fileDragMove (const juce::StringArray&, int x, int y) override { updateDropHint ({ (float) x, (float) y }); }
        void fileDragExit (const juce::StringArray&) override { dropActive = false; repaint(); }

        void filesDropped (const juce::StringArray& files, int x, int y) override
        {
            dropActive = false;
            juce::Point<float> where { (float) x, (float) y };

            for (const auto& f : files)
            {
                if (addClipFromFile (juce::File (f), where) && selectedId >= 0)
                {
                    if (auto* c = project.find (selectedId))
                        where.x = beatToX (c->startBeat + project.clipLength (*c, engine.bpm.load()));
                }
            }

            repaint();
        }

    private:
        static constexpr int headerW = 190;
        static constexpr int rulerH = 30;
        static constexpr int trackH = 58;
        static constexpr int kBarW = 14;

        enum class DragMode { None, Move, Resize };

        struct HeaderHolder : public juce::Component {};

        //==============================================================================
        juce::Rectangle<int> lanesArea() const
        {
            return { headerW, rulerH, std::max (1, getWidth() - headerW - kBarW), std::max (1, getHeight() - rulerH - kBarW) };
        }

        bool inLanes (juce::Point<int> p) const { return lanesArea().contains (p); }

        float trackY (int t) const { return (float) rulerH + (float) t * (float) trackH - (float) scrollY; }
        float beatToX (double beat) const { return (float) headerW + (float) ((beat - scrollBeat) * ppb); }
        double xToBeat (float x) const { return scrollBeat + ((double) x - (double) headerW) / ppb; }

        int trackAt (float y) const
        {
            return juce::jlimit (0, std::max (0, project.numTracks - 1),
                                 (int) std::floor (((double) y - (double) rulerH + scrollY) / (double) trackH));
        }

        double snapDivision() const { return ppb >= 90.0 ? 4.0 : (ppb >= 36.0 ? 2.0 : 1.0); }
        double snapStep() const { return 1.0 / snapDivision(); }

        double snapBeat (double b) const
        {
            const double d = snapDivision();
            return std::max (0.0, std::floor (b * d + 0.5) / d);
        }

        void clampScroll()
        {
            const auto lanes = lanesArea();
            const double visibleBeats = (double) lanes.getWidth() / ppb;
            scrollBeat = juce::jlimit (0.0, std::max (0.0, (double) (kTotalBars * kBeatsPerBar) - visibleBeats), scrollBeat);

            const double total = (double) (project.numTracks * trackH);
            scrollY = juce::jlimit (0.0, std::max (0.0, total - (double) lanes.getHeight()), scrollY);
        }

        void updateScrollBars()
        {
            const auto lanes = lanesArea();
            const double visibleBeats = (double) lanes.getWidth() / ppb;
            hBar.setRangeLimits (0.0, (double) (kTotalBars * kBeatsPerBar), juce::dontSendNotification);
            hBar.setCurrentRange (scrollBeat, visibleBeats, juce::dontSendNotification);

            const double total = (double) (project.numTracks * trackH);
            vBar.setRangeLimits (0.0, std::max (total, (double) lanes.getHeight()), juce::dontSendNotification);
            vBar.setCurrentRange (scrollY, (double) lanes.getHeight(), juce::dontSendNotification);
        }

        void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override
        {
            if (bar == &hBar)
                scrollBeat = newRangeStart;
            else
                scrollY = newRangeStart;

            clampScroll();
            layoutHeaders();
            repaint();
        }

        void rebuildHeaders()
        {
            while (headers.size() > project.numTracks)
                headers.removeLast();

            while (headers.size() < project.numTracks)
            {
                headers.add (new TrackHeader (headers.size(), engine, project, [this] { repaint(); }));
                headerHolder.addAndMakeVisible (headers.getLast());
            }

            for (auto* h : headers)
                h->refreshLive();

            layoutHeaders();
        }

        void layoutHeaders()
        {
            const int visibleH = headerHolder.getHeight();

            for (int i = 0; i < headers.size(); ++i)
            {
                const int y = (int) std::lround ((double) (i * trackH) - scrollY);
                headers[i]->setBounds (0, y, headerW, trackH);
                headers[i]->setVisible (y + trackH > 0 && y < visibleH);
            }
        }

        const Pattern* findPatternConst (int id) const
        {
            for (const auto& p : project.patterns)
                if (p.id == id)
                    return &p;

            return nullptr;
        }

        juce::Rectangle<float> clipRect (const Clip& c, double bpmNow) const
        {
            const float x = beatToX (c.startBeat);
            const float w = (float) (project.clipLength (c, bpmNow) * ppb);
            return { x, trackY (c.track) + 3.0f, std::max (w, 3.0f), (float) trackH - 7.0f };
        }

        int clipAt (juce::Point<float> p) const
        {
            const double bpmNow = engine.bpm.load();

            for (size_t k = project.clips.size(); k-- > 0;)
            {
                const auto& c = project.clips[k];

                if (c.track < project.numTracks && clipRect (c, bpmNow).contains (p))
                    return c.id;
            }

            return -1;
        }

        void drawWave (juce::Graphics& g, const Sample& s, juce::Rectangle<float> r) const
        {
            const auto lanes = lanesArea();
            const auto vis = r.getIntersection (lanes.toFloat());

            if (vis.isEmpty() || s.peaks.empty())
                return;

            const float mid = r.getCentreY() + 7.0f;
            const float maxHalf = (r.getHeight() - 22.0f) * 0.5f;

            if (maxHalf < 2.0f)
                return;

            const int np = (int) s.peaks.size();
            const int x0 = (int) std::floor (vis.getX());
            const int x1 = (int) std::ceil (vis.getRight());

            g.setColour (juce::Colours::black.withAlpha (0.78f));

            for (int x = x0; x < x1; ++x)
            {
                const double f0 = ((double) x - (double) r.getX()) / (double) r.getWidth();
                const double f1 = ((double) x + 1.0 - (double) r.getX()) / (double) r.getWidth();
                const int i0 = juce::jlimit (0, np - 1, (int) (f0 * (double) np));
                const int i1 = juce::jlimit (i0 + 1, np, (int) std::ceil (f1 * (double) np));

                float pk = 0.0f;

                for (int i = i0; i < i1; ++i)
                    pk = std::max (pk, s.peaks[(size_t) i]);

                const float a = std::max (1.0f, pk * maxHalf);
                g.fillRect ((float) x, mid - a, 1.0f, a * 2.0f);
            }
        }

        // Miniatura de las notas del patrón (todas las de todos los canales, repetida a lo largo del clip)
        void drawPatternPreview (juce::Graphics& g, const Pattern& pat, const Clip& c, juce::Rectangle<float> r) const
        {
            const float areaTop = r.getY() + 18.0f;
            const float areaH = r.getHeight() - 22.0f;

            if (pat.lengthBeats <= 0.0 || areaH < 4.0f)
                return;

            g.setColour (theme::bg.withAlpha (0.35f));

            for (double off = pat.lengthBeats; off < c.lengthBeats; off += pat.lengthBeats)
                g.fillRect (beatToX (c.startBeat + off), r.getY() + 3.0f, 1.0f, r.getHeight() - 6.0f);

            if (pat.notes.empty())
                return;

            int lo = 127, hi = 0;

            for (const auto& n : pat.notes)
            {
                lo = std::min (lo, n.pitch);
                hi = std::max (hi, n.pitch);
            }

            if (hi - lo < 6)
            {
                const int mid = (hi + lo) / 2;
                lo = mid - 3;
                hi = mid + 3;
            }

            const float rowH = areaH / (float) (hi - lo + 1);
            g.setColour (juce::Colours::black.withAlpha (0.75f));

            for (double off = 0.0; off < c.lengthBeats; off += pat.lengthBeats)
            {
                for (const auto& n : pat.notes)
                {
                    const double s = off + n.start;

                    if (s >= c.lengthBeats)
                        continue;

                    const double e = std::min (off + n.start + n.length, c.lengthBeats);
                    const float x0 = beatToX (c.startBeat + s);
                    const float x1 = beatToX (c.startBeat + e);

                    if (x1 < (float) headerW || x0 > (float) getWidth())
                        continue;

                    g.fillRect (x0, areaTop + (float) (hi - n.pitch) * rowH,
                                std::max (1.5f, x1 - x0 - 0.5f), std::max (1.5f, rowH - 0.5f));
                }
            }
        }

        void updateDropHint (juce::Point<float> p)
        {
            dropActive = true;
            dropBeat = snapBeat (xToBeat (p.x));
            dropTrack = trackAt (p.y);
            repaint();
        }

        bool addClipFromFile (const juce::File& file, juce::Point<float> where)
        {
            juce::String err;
            const Sample* s = library.get (file, err);

            if (s == nullptr)
            {
                if (onStatus)
                    onStatus (err);

                return false;
            }

            const double beat = std::min (snapBeat (xToBeat (where.x)), (double) (kTotalBars * kBeatsPerBar) - 1.0);
            selectedId = project.add (trackAt (where.y), beat, s);
            commit();

            if (onStatus)
                onStatus (tx ("Añadido: ") + s->name + "  (" + juce::String (s->seconds(), 1) + " s)");

            return true;
        }

        void showClipMenu (int clipId)
        {
            const Clip* c = project.find (clipId);
            const bool isPat = c != nullptr && c->isPattern();

            juce::PopupMenu m;
            m.addItem (1, isPat ? tx ("Duplicar (comparte el patrón)") : juce::String ("Duplicar"));

            if (isPat)
                m.addItem (4, tx ("Duplicar como patrón nuevo"));

            m.addItem (2, "Eliminar");

            m.showMenuAsync (juce::PopupMenu::Options(),
                             [safe = juce::Component::SafePointer<PlaylistView> (this), clipId] (int result)
                             {
                                 if (auto* self = safe.getComponent())
                                     self->menuChoice (result, clipId);
                             });
        }

        void menuChoice (int result, int clipId)
        {
            if (result == 1)       duplicateClip (clipId, false);
            else if (result == 4)  duplicateClip (clipId, true);
            else if (result == 2)  deleteClip (clipId);
        }

        void duplicateClip (int id, bool newPattern)
        {
            auto* c = project.find (id);

            if (c == nullptr)
                return;

            const double total = (double) (kTotalBars * kBeatsPerBar) - 1.0;
            const double start = std::min (std::ceil (c->startBeat + project.clipLength (*c, engine.bpm.load())), total);
            const int track = c->track;

            if (c->isPattern())
            {
                const double len = c->lengthBeats;
                const int patId = newPattern ? project.clonePattern (c->pattern) : c->pattern;
                selectedId = project.addPatternClip (track, start, len, patId);
            }
            else
            {
                selectedId = project.add (track, start, c->sample);
            }

            commit();
        }

        void deleteClip (int id)
        {
            project.remove (id);

            if (selectedId == id)
                selectedId = -1;

            commit();
        }

        void commit()
        {
            publishProject (project, engine);
            repaint();
        }

        //==============================================================================
        Project& project;
        AudioEngine& engine;
        SampleLibrary& library;

        juce::Slider trackCount;
        HeaderHolder headerHolder;
        juce::OwnedArray<TrackHeader> headers;
        juce::ScrollBar hBar, vBar;

        double ppb = 44.0;          // píxeles por pulso
        double scrollBeat = 0.0;    // pulso que se ve a la izquierda
        double scrollY = 0.0;       // desplazamiento vertical en píxeles

        int selectedId = -1;
        int dragId = -1;
        DragMode dragMode = DragMode::None;
        double dragGrabBeat = 0.0;
        bool dragMoved = false;
        bool seeking = false;

        bool dropActive = false;
        double dropBeat = 0.0;
        int dropTrack = 0;
    };
}
