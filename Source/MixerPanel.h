// TAPDAW - por TAPELAB
// Mezclador (diseño inspirado en el de FL Studio): master a la izquierda, 64 inserts con desplazamiento
// y, a la derecha, la lista de efectos / plugins del insert seleccionado.
//  - Fader, panorama, LED de silencio y solo en cada insert. Doble clic (o clic derecho) en la cabecera:
//    cambiar el color y el nombre (los inserts empiezan sin color).
//  - Lista de efectos: el ORDEN cambia el sonido. Arrastra un efecto para moverlo; clic derecho para más opciones.
//    Una ranura vacía abre el menú con los efectos integrados y los plugins instalados.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Widgets.h"
#include "Engine.h"
#include "Project.h"
#include "RenameBox.h"
#include "BuiltinFxEditor.h"

namespace tap
{
    class MixerPanel : public juce::Component
    {
    public:
        std::function<void (int, int)> onChooseEffect;    // (insert, posición): MainComponent muestra el menú
        std::function<void (int, int)> onRemoveEffect;    // (insert, posición)
        std::function<void (Effect*)> onOpenEditor;

        MixerPanel (Project& p, AudioEngine& e)
            : project (p), engine (e),
              master (*this, 0, 1, kMasterW),
              strips (*this, 1, kMaxInserts, kStripW),
              fxPanel (*this)
        {
            addAndMakeVisible (master);

            viewport.setViewedComponent (&strips, false);
            viewport.setScrollBarsShown (false, true);
            viewport.setScrollBarThickness (12);
            addAndMakeVisible (viewport);

            addAndMakeVisible (fxPanel);
            selectInsert (1);
        }

        void selectInsert (int insert)
        {
            selected = juce::jlimit (0, kMaxInserts, insert);
            fxPanel.setInsert (selected);
            repaint();
        }

        int selectedInsert() const noexcept { return selected; }

        // Tras abrir o crear un proyecto
        void refreshAll()
        {
            fxPanel.setInsert (selected);
            repaint();
        }

        // Cuando un efecto cambia de ranura o desaparece (para actualizar la lista)
        void effectsChanged() { fxPanel.setInsert (selected); }

        void tick()
        {
            if (! isVisible())
                return;

            master.repaint();
            strips.repaint();
            fxPanel.tick();
        }

        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff2b2f33)); }

        void resized() override
        {
            auto r = getLocalBounds();
            fxPanel.setBounds (r.removeFromRight (kFxW));
            master.setBounds (r.removeFromLeft (kMasterW));
            viewport.setBounds (r);
            strips.setSize (kMaxInserts * kStripW, std::max (100, viewport.getMaximumVisibleHeight()));
            master.setSize (kMasterW, getHeight());
        }

    private:
        static constexpr int kStripW = 66;
        static constexpr int kMasterW = 92;
        static constexpr int kFxW = 262;

        //==============================================================================
        // Una fila de canales (el master solo, o los 64 inserts), dibujada a mano.
        class StripsView : public juce::Component
        {
        public:
            StripsView (MixerPanel& o, int first, int count, int width)
                : owner (o), firstInsert (first), numStrips (count), stripW (width) {}

            void paint (juce::Graphics& g) override
            {
                const auto clip = g.getClipBounds();

                for (int i = 0; i < numStrips; ++i)
                {
                    const int x = i * stripW;

                    if (x + stripW < clip.getX() || x > clip.getRight())
                        continue;

                    paintStrip (g, firstInsert + i, x);
                }
            }

            void resized() override { repaint(); }

            void mouseDown (const juce::MouseEvent& e) override
            {
                const int i = e.x / stripW;

                if (i < 0 || i >= numStrips)
                    return;

                const int insert = firstInsert + i;
                const int x = i * stripW;
                auto& st = owner.engine.inserts[(size_t) insert];
                const auto geo = geometry (x);
                drag = Drag::None;

                owner.selectInsert (insert);

                if (e.mods.isPopupMenu() || e.y < kHeaderH)
                {
                    if (e.mods.isPopupMenu())
                        showStripMenu (insert);

                    return;
                }

                if (geo.mute.expanded (4.0f).contains (e.position))
                {
                    st.mute.store (! st.mute.load());
                }
                else if (geo.solo.expanded (3.0f).contains (e.position) && insert != 0)
                {
                    st.solo.store (! st.solo.load());
                }
                else if (e.position.distanceFrom (geo.panCentre) < geo.panRadius + 4.0f)
                {
                    drag = Drag::Pan; dragInsert = insert; dragStartY = e.y; dragStartValue = (st.pan.load() + 1.0f) * 0.5f;
                }
                else if (e.y >= geo.faderTop - 10.0f && e.y <= geo.faderBottom + 10.0f
                         && std::abs (e.position.x - geo.faderX) < 18.0f)
                {
                    drag = Drag::Fader; dragInsert = insert; setGainFromY (insert, geo, e.position.y);
                }

                repaint();
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (drag == Drag::None)
                    return;

                auto& st = owner.engine.inserts[(size_t) dragInsert];

                if (drag == Drag::Pan)
                {
                    const float v = juce::jlimit (0.0f, 1.0f, dragStartValue + (float) (dragStartY - e.y) / 90.0f);
                    st.pan.store (v * 2.0f - 1.0f);
                }
                else
                {
                    const int x = (dragInsert - firstInsert) * stripW;
                    setGainFromY (dragInsert, geometry (x), e.position.y);
                }

                repaint();
            }

            void mouseUp (const juce::MouseEvent&) override { drag = Drag::None; }

            void mouseDoubleClick (const juce::MouseEvent& e) override
            {
                const int i = e.x / stripW;

                if (i < 0 || i >= numStrips)
                    return;

                const int insert = firstInsert + i;
                const auto geo = geometry (i * stripW);
                auto& st = owner.engine.inserts[(size_t) insert];

                if (e.y < kHeaderH)
                    showStripMenu (insert);
                else if (e.position.distanceFrom (geo.panCentre) < geo.panRadius + 4.0f)
                    st.pan.store (0.0f);
                else if (std::abs (e.position.x - geo.faderX) < 18.0f)
                    st.gain.store (0.8f);

                repaint();
            }

        private:
            static constexpr int kHeaderH = 26;
            enum class Drag { None, Pan, Fader };

            struct Geo
            {
                juce::Rectangle<float> mute, solo, meterL, meterR, name;
                juce::Point<float> panCentre;
                float panRadius = 15.0f, faderX = 0.0f, faderTop = 0.0f, faderBottom = 0.0f;
            };

            Geo geometry (int x) const
            {
                Geo g;
                const float w = (float) stripW;
                const float h = (float) getHeight();
                const float cx = (float) x + w * 0.5f;

                g.name = { (float) x + 4.0f, (float) kHeaderH + 6.0f, 24.0f, 110.0f };
                g.meterL = { (float) x + w - 34.0f, (float) kHeaderH + 6.0f, 12.0f, 110.0f };
                g.meterR = { (float) x + w - 20.0f, (float) kHeaderH + 6.0f, 12.0f, 110.0f };
                g.mute = { cx - 8.0f, (float) kHeaderH + 126.0f, 16.0f, 16.0f };
                g.panCentre = { cx, (float) kHeaderH + 166.0f };
                g.panRadius = 16.0f;
                g.faderX = cx;
                g.faderTop = (float) kHeaderH + 196.0f;
                g.faderBottom = std::max (g.faderTop + 60.0f, h - 40.0f);
                g.solo = { cx - 8.0f, g.faderBottom + 14.0f, 16.0f, 16.0f };
                return g;
            }

            void setGainFromY (int insert, const Geo& geo, float y)
            {
                const float t = juce::jlimit (0.0f, 1.0f, (geo.faderBottom - y) / (geo.faderBottom - geo.faderTop));
                owner.engine.inserts[(size_t) insert].gain.store (t * 1.25f);
            }

            void paintStrip (juce::Graphics& g, int insert, int x)
            {
                auto& st = owner.engine.inserts[(size_t) insert];
                const auto& info = owner.project.inserts[(size_t) insert];
                const auto geo = geometry (x);
                const float w = (float) stripW;
                const float h = (float) getHeight();
                const bool selected = owner.selected == insert;
                const bool hasColour = info.colour != 0;

                // Fondo (neutro; con color solo si el usuario lo eligió)
                juce::Colour bg (0xff40464c);

                if (hasColour)
                    bg = juce::Colour (info.colour).withAlpha (0.35f).overlaidWith (juce::Colour (0xff3a3f44));

                g.setColour (bg);
                g.fillRect ((float) x, 0.0f, w - 1.0f, h);

                // Cabecera con el número
                g.setColour (hasColour ? juce::Colour (info.colour).darker (0.2f) : juce::Colour (0xff50575e));
                g.fillRect ((float) x, 0.0f, w - 1.0f, (float) kHeaderH);
                g.setColour (hasColour ? juce::Colours::black.withAlpha (0.85f) : theme::text);
                g.setFont (g.getCurrentFont().withHeight (13.0f).boldened());
                g.drawText (insert == 0 ? juce::String ("M") : juce::String (insert), x, 0, stripW - 1, kHeaderH, juce::Justification::centred, false);

                // Nombre en vertical
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    const auto c = geo.name.getCentre();
                    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, c.x, c.y));
                    g.setColour (theme::text);
                    g.setFont (12.0f);
                    g.drawText (info.name, juce::Rectangle<float> (c.x - 55.0f, c.y - 10.0f, 110.0f, 20.0f).toNearestInt(),
                                juce::Justification::centredLeft, true);
                }

                // Medidores
                if (insert == 0)
                {
                    drawVMeter (g, geo.meterL, st.peakL.load(), juce::Colour (0xff9be15a));
                    drawVMeter (g, geo.meterR, st.peakR.load(), juce::Colour (0xff9be15a));
                }
                else
                {
                    drawVMeter (g, geo.meterL, st.peakL.load(), juce::Colour (0xff9be15a));
                    drawVMeter (g, geo.meterR, st.peakR.load(), juce::Colour (0xff9be15a));
                }

                // LED de silencio (verde = suena)
                const bool muted = st.mute.load();
                g.setColour (juce::Colour (0xff15181b));
                g.fillEllipse (geo.mute);
                g.setColour (muted ? juce::Colour (0xff3a4a2c) : juce::Colour (0xff8be04a));
                g.fillEllipse (geo.mute.reduced (3.5f));

                // Panorama
                drawMiniKnob (g, geo.panCentre.x, geo.panCentre.y, geo.panRadius, (st.pan.load() + 1.0f) * 0.5f, true);

                // Fader
                g.setColour (juce::Colour (0xff15181b));
                g.fillRoundedRectangle (geo.faderX - 2.5f, geo.faderTop, 5.0f, geo.faderBottom - geo.faderTop, 2.0f);

                for (int k = 0; k <= 10; ++k)
                {
                    const float y = geo.faderTop + (geo.faderBottom - geo.faderTop) * (float) k / 10.0f;
                    g.setColour (juce::Colour (0xff23272b));
                    g.fillRect (geo.faderX - 14.0f, y, 7.0f, 1.0f);
                }

                const float t = juce::jlimit (0.0f, 1.0f, st.gain.load() / 1.25f);
                const float hy = geo.faderBottom - t * (geo.faderBottom - geo.faderTop);
                const juce::Rectangle<float> handle (geo.faderX - 12.0f, hy - 8.0f, 24.0f, 16.0f);
                g.setColour (juce::Colour (0xff8d949b));
                g.fillRoundedRectangle (handle, 3.0f);
                g.setColour (juce::Colour (0xff1a1d20));
                g.fillRect (handle.getX() + 3.0f, handle.getCentreY() - 0.8f, handle.getWidth() - 6.0f, 1.6f);

                // Solo
                if (insert != 0)
                {
                    g.setColour (juce::Colour (0xff15181b));
                    g.fillEllipse (geo.solo);
                    g.setColour (st.solo.load() ? theme::accent2 : juce::Colour (0xff4a4f55));
                    g.fillEllipse (geo.solo.reduced (3.5f));
                }

                // Borde del insert seleccionado
                if (selected)
                {
                    g.setColour (theme::accent);
                    g.drawRect ((float) x, 0.0f, w - 1.0f, h, 2.0f);
                }
            }

            void showStripMenu (int insert)
            {
                juce::PopupMenu m;
                juce::PopupMenu colours;

                for (size_t i = 0; i < theme::userColours().size(); ++i)
                    colours.addColouredItem (100 + (int) i, theme::userColours()[i].name, juce::Colour (theme::userColours()[i].argb));

                colours.addSeparator();
                colours.addItem (99, "Sin color");
                m.addSubMenu ("Color", colours);
                m.addItem (1, "Renombrar");

                m.showMenuAsync (juce::PopupMenu::Options(),
                                 [safe = juce::Component::SafePointer<StripsView> (this), insert] (int result)
                                 {
                                     auto* self = safe.getComponent();

                                     if (self == nullptr || result <= 0)
                                         return;

                                     auto& info = self->owner.project.inserts[(size_t) insert];

                                     if (result == 99)
                                         info.colour = 0;
                                     else if (result >= 100)
                                         info.colour = theme::userColours()[(size_t) (result - 100)].argb;
                                     else if (result == 1)
                                         RenameBox::showFor (*self, info.name,
                                                             [s2 = juce::Component::SafePointer<StripsView> (self), insert] (const juce::String& name)
                                                             {
                                                                 if (auto* v = s2.getComponent())
                                                                     v->owner.project.inserts[(size_t) insert].name = name;
                                                             });

                                     self->repaint();
                                 });
            }

            MixerPanel& owner;
            int firstInsert, numStrips, stripW;
            Drag drag = Drag::None;
            int dragInsert = 0, dragStartY = 0;
            float dragStartValue = 0.0f;
        };

        //==============================================================================
        // Lista de efectos del insert seleccionado (a la derecha).
        class FxPanel : public juce::Component
        {
        public:
            explicit FxPanel (MixerPanel& o) : owner (o)
            {
                addChildComponent (knobs);
            }

            ~FxPanel() override { knobs.setEffect (nullptr); }

            void setInsert (int insert)
            {
                if (insert != insertIndex)
                    selectedSlot = -1;

                insertIndex = insert;
                showSelected();
                repaint();
            }

            void tick()
            {
                Effect* fx = selectedSlot >= 0 ? owner.engine.getEffect (insertIndex, selectedSlot) : nullptr;

                if (fx != knobs.getEffect())
                    showSelected();
                else
                    knobs.tick();

                repaint();
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colour (0xff3a3f44));
                g.setColour (juce::Colour (0xff1f2327));
                g.fillRect (0, 0, 1, getHeight());

                const auto& info = owner.project.inserts[(size_t) insertIndex];
                g.setColour (theme::text);
                g.setFont (g.getCurrentFont().withHeight (13.0f).boldened());
                g.drawText ((insertIndex == 0 ? juce::String ("Master") : "Insert " + juce::String (insertIndex)) + "  -  " + info.name,
                            12, 0, getWidth() - 20, kHeaderH, juce::Justification::centredLeft, true);

                for (int pos = 0; pos < kNumFxSlots; ++pos)
                {
                    const juce::Rectangle<float> r (8.0f, (float) (kHeaderH + pos * kRowH), (float) getWidth() - 16.0f, (float) kRowH - 3.0f);
                    Effect* fx = owner.engine.getEffect (insertIndex, pos);
                    const FxSlot* slot = owner.engine.slotAt (insertIndex, pos);
                    const bool bypassed = slot != nullptr && slot->bypass.load();
                    const bool selected = pos == selectedSlot;
                    const bool dropTarget = dragging && dragTo == pos && dragTo != dragFrom;

                    g.setColour (fx == nullptr ? juce::Colour (0xff353a3f) : (selected ? juce::Colour (0xff636b73) : juce::Colour (0xff535a61)));
                    g.fillRoundedRectangle (r, 3.0f);

                    // Triángulo
                    g.setColour (fx == nullptr ? juce::Colour (0xff50575d) : juce::Colour (0xffc7ccd1));
                    juce::Path tri;
                    tri.addTriangle (r.getX() + 8.0f, r.getCentreY() - 4.0f, r.getX() + 8.0f, r.getCentreY() + 4.0f, r.getX() + 14.0f, r.getCentreY());
                    g.fillPath (tri);

                    g.setColour (fx == nullptr ? juce::Colour (0xff6a7279) : (bypassed ? theme::textDim : theme::text));
                    g.setFont (13.0f);
                    g.drawText (fx != nullptr ? effectName (fx) : "Slot " + juce::String (pos + 1),
                                r.withTrimmedLeft (22.0f).withTrimmedRight (30.0f).toNearestInt(), juce::Justification::centredLeft, true);

                    // LED de activación
                    if (fx != nullptr)
                    {
                        const juce::Rectangle<float> led (r.getRight() - 24.0f, r.getCentreY() - 6.0f, 12.0f, 12.0f);
                        g.setColour (juce::Colour (0xff15181b));
                        g.fillEllipse (led.expanded (2.0f));
                        g.setColour (bypassed ? juce::Colour (0xff3a4a2c) : juce::Colour (0xff8be04a));
                        g.fillEllipse (led);
                    }

                    if (dropTarget)
                    {
                        g.setColour (theme::accent);
                        g.drawRoundedRectangle (r, 3.0f, 2.0f);
                    }
                }

                if (selectedSlot >= 0 && knobs.getEffect() == nullptr && owner.engine.getEffect (insertIndex, selectedSlot) != nullptr)
                {
                    g.setColour (theme::textDim);
                    g.setFont (12.0f);
                    g.drawText (tx ("Doble clic en el plugin para abrir su interfaz."), 12, kHeaderH + kNumFxSlots * kRowH + 8,
                                getWidth() - 24, 34, juce::Justification::topLeft, true);
                }
            }

            void resized() override
            {
                const int top = kHeaderH + kNumFxSlots * kRowH + 10;
                knobs.setBounds (8, top, getWidth() - 16, std::max (0, getHeight() - top - 6));
            }

            void mouseDown (const juce::MouseEvent& e) override
            {
                downPos = e.getPosition();
                dragFrom = rowAt (e.y);
                dragTo = dragFrom;
                dragging = false;
                downOnLed = false;

                if (dragFrom < 0)
                    return;

                Effect* fx = owner.engine.getEffect (insertIndex, dragFrom);

                if (e.mods.isPopupMenu())
                {
                    showSlotMenu (dragFrom);
                    dragFrom = -1;
                    return;
                }

                if (fx != nullptr && e.x >= getWidth() - 34)
                {
                    downOnLed = true;

                    if (FxSlot* slot = owner.engine.slotAt (insertIndex, dragFrom))
                        slot->bypass.store (! slot->bypass.load());

                    dragFrom = -1;
                }
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (dragFrom < 0 || owner.engine.getEffect (insertIndex, dragFrom) == nullptr)
                    return;

                if (std::abs (e.y - downPos.y) > 5)
                    dragging = true;

                if (dragging)
                {
                    dragTo = juce::jlimit (0, kNumFxSlots - 1, (e.y - kHeaderH) / kRowH);
                    repaint();
                }
            }

            void mouseUp (const juce::MouseEvent& e) override
            {
                if (dragFrom < 0)
                {
                    dragging = false;
                    return;
                }

                const int from = dragFrom;
                const int to = dragTo;
                const bool wasDragging = dragging;
                dragFrom = -1;
                dragging = false;

                if (wasDragging)
                {
                    if (to != from)
                    {
                        owner.engine.moveEffect (insertIndex, from, to);
                        selectedSlot = to;
                        showSelected();
                    }

                    repaint();
                    return;
                }

                (void) e;
                Effect* fx = owner.engine.getEffect (insertIndex, from);

                if (fx == nullptr)
                {
                    selectedSlot = from;
                    if (owner.onChooseEffect)
                        owner.onChooseEffect (insertIndex, from);
                }
                else
                {
                    selectedSlot = from;
                    showSelected();

                    if (fx->kind() == EffectKind::External && owner.onOpenEditor)
                        owner.onOpenEditor (fx);
                }

                repaint();
            }

            void mouseDoubleClick (const juce::MouseEvent& e) override
            {
                const int pos = rowAt (e.y);

                if (pos < 0)
                    return;

                if (Effect* fx = owner.engine.getEffect (insertIndex, pos))
                    if (owner.onOpenEditor)
                        owner.onOpenEditor (fx);
            }

        private:
            static constexpr int kHeaderH = 30;
            static constexpr int kRowH = 27;

            int rowAt (int y) const
            {
                const int r = (y - kHeaderH) / kRowH;
                return (y >= kHeaderH && r >= 0 && r < kNumFxSlots) ? r : -1;
            }

            static juce::String effectName (Effect* fx)
            {
                if (fx->kind() == EffectKind::External)
                    if (auto* pf = dynamic_cast<PluginFx*> (fx))
                        return pf->description().name;

                return tx (effectInfo (fx->kind()).name);
            }

            void showSelected()
            {
                Effect* fx = selectedSlot >= 0 ? owner.engine.getEffect (insertIndex, selectedSlot) : nullptr;

                if (fx != nullptr && isBuiltinEffect (fx->kind()))
                {
                    knobs.setEffect (fx);
                    knobs.setVisible (true);
                }
                else
                {
                    knobs.setEffect (nullptr);
                    knobs.setVisible (false);
                }

                resized();
            }

            void showSlotMenu (int pos)
            {
                Effect* fx = owner.engine.getEffect (insertIndex, pos);
                const FxSlot* slot = owner.engine.slotAt (insertIndex, pos);
                const bool bypassed = slot != nullptr && slot->bypass.load();

                juce::PopupMenu m;
                m.addItem (1, fx == nullptr ? tx ("Elegir efecto...") : tx ("Cambiar efecto..."));

                if (fx != nullptr)
                {
                    m.addItem (2, tx ("Abrir interfaz"));
                    m.addItem (3, bypassed ? tx ("Activar") : tx ("Desactivar"));
                    m.addSeparator();
                    m.addItem (4, "Mover arriba", pos > 0);
                    m.addItem (5, "Mover abajo", pos < kNumFxSlots - 1);
                    m.addSeparator();
                    m.addItem (6, "Quitar");
                }

                m.showMenuAsync (juce::PopupMenu::Options(),
                                 [safe = juce::Component::SafePointer<FxPanel> (this), pos] (int result)
                                 {
                                     auto* self = safe.getComponent();

                                     if (self == nullptr || result <= 0)
                                         return;

                                     auto& o = self->owner;
                                     const int ins = self->insertIndex;
                                     Effect* f = o.engine.getEffect (ins, pos);

                                     if (result == 1 && o.onChooseEffect)       o.onChooseEffect (ins, pos);
                                     else if (result == 2 && f != nullptr && o.onOpenEditor) o.onOpenEditor (f);
                                     else if (result == 3)
                                     {
                                         if (FxSlot* s = o.engine.slotAt (ins, pos))
                                             s->bypass.store (! s->bypass.load());
                                     }
                                     else if (result == 4) { o.engine.moveEffect (ins, pos, pos - 1); self->selectedSlot = pos - 1; }
                                     else if (result == 5) { o.engine.moveEffect (ins, pos, pos + 1); self->selectedSlot = pos + 1; }
                                     else if (result == 6 && o.onRemoveEffect) o.onRemoveEffect (ins, pos);

                                     self->showSelected();
                                     self->repaint();
                                 });
            }

            MixerPanel& owner;
            EffectKnobPanel knobs;
            int insertIndex = 1, selectedSlot = -1;
            int dragFrom = -1, dragTo = -1;
            bool dragging = false, downOnLed = false;
            juce::Point<int> downPos;
        };

        //==============================================================================
        Project& project;
        AudioEngine& engine;
        int selected = 1;

        StripsView master;
        StripsView strips;
        juce::Viewport viewport;
        FxPanel fxPanel;
    };
}
