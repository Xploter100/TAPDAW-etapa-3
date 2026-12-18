// TAPDAW - por TAPELAB
// Channel rack (diseño inspirado en el de FL Studio): una fila por instrumento o plugin.
//  - LED: activa / silencia el canal.   Perillas: volumen y panorama.
//  - Casilla numerada: a qué canal del mezclador se envía.
//  - Clic en el nombre: abre el plugin.   Clic derecho: piano roll, renombrar, reemplazar, eliminar.
//  - Pasos: crean el ritmo. Si el canal tiene notas dibujadas en el piano roll, en su lugar se ve
//    una miniatura de ellas (clic para abrir el piano roll).
//  - «+» al final: añade un instrumento (integrado o plugin externo).
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Widgets.h"
#include "Engine.h"
#include "Project.h"
#include "RenameBox.h"

namespace tap
{
    class ChannelRackPanel : public juce::Component
    {
    public:
        std::function<void (int)> onOpenEditor;        // clic en el nombre
        std::function<void (int)> onOpenPianoRoll;
        std::function<void (int)> onAddRequested;      // -1 = canal nuevo, >= 0 = reemplazar ese canal
        std::function<void (int)> onRemove;
        std::function<void (int)> onSelectChannel;
        std::function<void()> onPatternChanged;

        ChannelRackPanel (Project& p, AudioEngine& e)
            : project (p), engine (e), rows (*this)
        {
            patternBox.setWantsKeyboardFocus (false);
            patternBox.onChange = [this]
            {
                const int id = patternBox.getSelectedId();

                if (id == kNewPatternId)
                    project.currentPattern = project.newPattern();
                else if (id > 0)
                    project.currentPattern = id;

                refreshPatternBox();
                refreshLength();

                if (onPatternChanged)
                    onPatternChanged();
            };
            addAndMakeVisible (patternBox);

            for (auto* b : { &lenMinus, &lenPlus })
            {
                b->setWantsKeyboardFocus (false);
                addAndMakeVisible (*b);
            }

            lenMinus.setButtonText ("-");
            lenPlus.setButtonText ("+");
            lenMinus.onClick = [this] { changeLength (-4.0); };
            lenPlus.onClick  = [this] { changeLength (4.0); };

            lenLabel.setColour (juce::Label::textColourId, theme::textDim);
            lenLabel.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (lenLabel);

            viewport.setViewedComponent (&rows, false);
            viewport.setScrollBarsShown (true, true);
            viewport.setScrollBarThickness (12);
            addAndMakeVisible (viewport);

            refreshPatternBox();
            refreshLength();
        }

        // Lo llama el temporizador de la ventana.
        void tick()
        {
            if (! isVisible())
                return;

            refreshPatternBox();

            const auto* pat = project.current();
            const int steps = pat != nullptr ? std::max (4, (int) std::lround (pat->lengthBeats * 4.0)) : 16;
            const int w = RackRows::kStepsX + steps * RackRows::kCell + 20;
            const int h = (project.numChannels() + 1) * RackRows::kRowH + 12;

            if (rows.getWidth() != std::max (w, viewport.getMaximumVisibleWidth())
                || rows.getHeight() != std::max (h, viewport.getMaximumVisibleHeight()))
                rows.setSize (std::max (w, viewport.getMaximumVisibleWidth()), std::max (h, viewport.getMaximumVisibleHeight()));

            refreshLength();
            rows.repaint();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff3b4046));
            g.setColour (juce::Colour (0xff2c3035));
            g.fillRect (0, 0, getWidth(), kHeaderH);
            g.setColour (theme::textDim);
            g.setFont (12.0f);
            g.drawText ("Channel rack", getWidth() - 130, 0, 120, kHeaderH, juce::Justification::centredRight, false);
        }

        void resized() override
        {
            auto top = getLocalBounds().removeFromTop (kHeaderH).reduced (8, 5);
            patternBox.setBounds (top.removeFromLeft (160));
            top.removeFromLeft (10);
            lenMinus.setBounds (top.removeFromLeft (26));
            top.removeFromLeft (4);
            lenPlus.setBounds (top.removeFromLeft (26));
            top.removeFromLeft (8);
            lenLabel.setBounds (top.removeFromLeft (110));

            viewport.setBounds (getLocalBounds().withTrimmedTop (kHeaderH));
        }

        void refreshPatternBox()
        {
            // Solo se reconstruye si cambió la lista de patrones
            std::vector<int> ids;
            for (const auto& p : project.patterns) ids.push_back (p.id);

            if (ids != shownPatternIds)
            {
                shownPatternIds = ids;
                patternBox.clear (juce::dontSendNotification);

                for (const auto& p : project.patterns)
                    patternBox.addItem (p.name, p.id);

                patternBox.addItem (tx ("+ Nuevo patrón"), kNewPatternId);
            }

            if (patternBox.getSelectedId() != project.currentPattern)
                patternBox.setSelectedId (project.currentPattern, juce::dontSendNotification);
        }

    private:
        static constexpr int kHeaderH = 34;
        static constexpr int kNewPatternId = 100000;

        //==============================================================================
        // Las filas del rack, dibujadas a mano (así 100 canales no son 100 componentes).
        class RackRows : public juce::Component
        {
        public:
            static constexpr int kRowH = 42;
            static constexpr int kLedX = 8, kVolX = 40, kPanX = 70, kInsX = 92, kNameX = 136, kSelX = 274, kStepsX = 290, kCell = 26;

            explicit RackRows (ChannelRackPanel& o) : owner (o) {}

            void paint (juce::Graphics& g) override
            {
                auto& project = owner.project;
                auto& engine = owner.engine;
                const Pattern* pat = project.current();
                const int steps = pat != nullptr ? std::max (4, (int) std::lround (pat->lengthBeats * 4.0)) : 16;

                g.fillAll (juce::Colour (0xff3b4046));

                const auto slots = usedSlots();

                for (size_t i = 0; i < slots.size(); ++i)
                {
                    const int slot = slots[i];
                    const auto& info = project.channels[(size_t) slot];
                    const auto& cs = engine.channels[(size_t) slot];
                    const float y = (float) i * (float) kRowH;
                    const float cy = y + (float) kRowH * 0.5f;
                    const bool selected = (project.selectedChannel == slot);
                    const bool muted = cs.mute.load();

                    g.setColour (i % 2 == 0 ? juce::Colour (0xff3b4046) : juce::Colour (0xff373c42));
                    g.fillRect (0.0f, y, (float) getWidth(), (float) kRowH);

                    // LED
                    g.setColour (juce::Colour (0xff15181b));
                    g.fillEllipse ((float) kLedX, cy - 7.0f, 14.0f, 14.0f);
                    g.setColour (muted ? juce::Colour (0xff3a4a2c) : juce::Colour (0xff8be04a));
                    g.fillEllipse ((float) kLedX + 3.0f, cy - 4.0f, 8.0f, 8.0f);

                    // Perillas de volumen y panorama
                    drawMiniKnob (g, (float) kVolX, cy, 11.0f, cs.gain.load() / 1.25f, false);
                    drawMiniKnob (g, (float) kPanX, cy, 11.0f, (cs.pan.load() + 1.0f) * 0.5f, true);

                    // Casilla del insert del mezclador
                    const juce::Rectangle<float> ins ((float) kInsX, cy - 13.0f, 38.0f, 26.0f);
                    g.setColour (juce::Colour (0xff2a2e33));
                    g.fillRoundedRectangle (ins, 4.0f);
                    g.setColour (juce::Colour (0xff4f555c));
                    g.drawRoundedRectangle (ins, 4.0f, 1.0f);
                    g.setColour (theme::text);
                    g.setFont (13.0f);
                    const int target = cs.insert.load();
                    g.drawText (target == 0 ? juce::String ("M") : juce::String (target), ins.toNearestInt(), juce::Justification::centred, false);

                    // Nombre del canal (botón)
                    const juce::Rectangle<float> nameBtn ((float) kNameX, cy - 14.0f, 132.0f, 28.0f);
                    g.setColour (selected ? juce::Colour (0xff6c737b) : juce::Colour (0xff595f66));
                    g.fillRoundedRectangle (nameBtn, 5.0f);
                    g.setColour (juce::Colour (0xff2b2f34));
                    g.drawRoundedRectangle (nameBtn, 5.0f, 1.0f);
                    g.setColour (theme::text);
                    g.setFont (13.0f);
                    g.drawText (info.name, nameBtn.reduced (8.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);

                    // Marca de canal seleccionado
                    g.setColour (selected ? juce::Colour (0xff8be04a) : juce::Colour (0xff2a2e33));
                    g.fillRoundedRectangle ((float) kSelX, cy - 14.0f, 7.0f, 28.0f, 2.0f);

                    // Pasos o miniatura del piano roll
                    if (pat != nullptr)
                    {
                        if (Project::hasNotes (*pat, slot) && ! Project::isStepOnly (*pat, slot))
                            paintMiniRoll (g, *pat, slot, cy, steps);
                        else
                            paintSteps (g, *pat, slot, cy, steps);
                    }
                }

                // Botón «+» para añadir un canal
                const float addY = (float) slots.size() * (float) kRowH;
                const juce::Rectangle<float> addBtn ((float) kNameX, addY + 8.0f, 150.0f, 26.0f);
                g.setColour (juce::Colour (0xff2c3035));
                g.fillRoundedRectangle (addBtn, 5.0f);
                g.setColour (juce::Colour (0xffff7fb0));
                g.setFont (g.getCurrentFont().withHeight (18.0f).boldened());
                g.drawText ("+", addBtn.withWidth (30.0f).toNearestInt(), juce::Justification::centred, false);
                g.setColour (theme::textDim);
                g.setFont (12.0f);
                g.drawText (tx ("Añadir instrumento"), addBtn.withTrimmedLeft (28.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }

            void mouseDown (const juce::MouseEvent& e) override
            {
                auto& project = owner.project;
                auto& engine = owner.engine;
                const auto slots = usedSlots();
                const int row = e.y / kRowH;
                painting = false;
                knobDrag = -1;

                if (row >= (int) slots.size())
                {
                    if (e.x >= kNameX && e.x <= kNameX + 150 && owner.onAddRequested)
                        owner.onAddRequested (-1);

                    return;
                }

                const int slot = slots[(size_t) row];
                auto& cs = engine.channels[(size_t) slot];
                owner.select (slot);

                const float cy = (float) row * (float) kRowH + (float) kRowH * 0.5f;

                if (e.x < kLedX + 18)                                       // LED
                {
                    cs.mute.store (! cs.mute.load());
                }
                else if (std::abs ((float) e.x - (float) kVolX) < 13.0f)    // volumen
                {
                    knobDrag = 0; dragSlot = slot; dragStartY = e.y; dragStartValue = cs.gain.load() / 1.25f;
                }
                else if (std::abs ((float) e.x - (float) kPanX) < 13.0f)    // panorama
                {
                    knobDrag = 1; dragSlot = slot; dragStartY = e.y; dragStartValue = (cs.pan.load() + 1.0f) * 0.5f;
                }
                else if (e.x >= kInsX && e.x < kInsX + 40)                  // insert de destino
                {
                    showInsertMenu (slot);
                }
                else if (e.x >= kNameX && e.x < kNameX + 134)               // nombre
                {
                    if (e.mods.isPopupMenu())
                        showNameMenu (slot);
                    else if (owner.onOpenEditor)
                        owner.onOpenEditor (slot);
                }
                else if (e.x >= kStepsX)                                    // pasos / miniatura
                {
                    Pattern* pat = project.current();

                    if (pat == nullptr)
                        return;

                    if (Project::hasNotes (*pat, slot) && ! Project::isStepOnly (*pat, slot))
                    {
                        if (owner.onOpenPianoRoll)
                            owner.onOpenPianoRoll (slot);

                        return;
                    }

                    const int steps = std::max (4, (int) std::lround (pat->lengthBeats * 4.0));
                    const int step = (e.x - kStepsX) / kCell;

                    if (step >= 0 && step < steps)
                    {
                        paintValue = ! hasStep (*pat, slot, step);
                        painting = true;
                        dragSlot = slot;
                        setStep (*pat, slot, step, paintValue);
                    }
                }

                (void) cy;
                repaint();
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                auto& project = owner.project;

                if (knobDrag >= 0)
                {
                    auto& cs = owner.engine.channels[(size_t) dragSlot];
                    const float v = juce::jlimit (0.0f, 1.0f, dragStartValue + (float) (dragStartY - e.y) / 90.0f);

                    if (knobDrag == 0) cs.gain.store (v * 1.25f);
                    else               cs.pan.store (v * 2.0f - 1.0f);

                    repaint();
                    return;
                }

                if (! painting)
                    return;

                Pattern* pat = project.current();
                const int steps = pat != nullptr ? std::max (4, (int) std::lround (pat->lengthBeats * 4.0)) : 0;
                const int step = (e.x - kStepsX) / kCell;

                if (pat != nullptr && e.x >= kStepsX && step >= 0 && step < steps && hasStep (*pat, dragSlot, step) != paintValue)
                {
                    setStep (*pat, dragSlot, step, paintValue);
                    repaint();
                }
            }

            void mouseUp (const juce::MouseEvent&) override
            {
                if (painting)
                    publishProject (owner.project, owner.engine);

                painting = false;
                knobDrag = -1;
            }

            void mouseDoubleClick (const juce::MouseEvent& e) override
            {
                // doble clic en una perilla: valores por defecto
                const auto slots = usedSlots();
                const int row = e.y / kRowH;

                if (row < 0 || row >= (int) slots.size())
                    return;

                auto& cs = owner.engine.channels[(size_t) slots[(size_t) row]];

                if (std::abs ((float) e.x - (float) kVolX) < 13.0f) cs.gain.store (0.8f);
                if (std::abs ((float) e.x - (float) kPanX) < 13.0f) cs.pan.store (0.0f);
                repaint();
            }

        private:
            std::vector<int> usedSlots() const
            {
                std::vector<int> v;

                for (int i = 0; i < kMaxChannels; ++i)
                    if (owner.project.channels[(size_t) i].used)
                        v.push_back (i);

                return v;
            }

            static bool hasStep (const Pattern& p, int channel, int step)
            {
                const double start = (double) step * 0.25;

                for (const auto& n : p.notes)
                    if (n.channel == channel && n.pitch == kStepPitch && std::abs (n.start - start) < 0.01)
                        return true;

                return false;
            }

            void setStep (Pattern& p, int channel, int step, bool on)
            {
                const double start = (double) step * 0.25;

                if (on)
                {
                    Note n;
                    n.channel = channel;
                    n.pitch = kStepPitch;
                    n.start = start;
                    n.length = 0.25;
                    n.velocity = 100;
                    p.notes.push_back (n);
                    owner.engine.liveNote (channel, kStepPitch, 100, true, true);
                }
                else
                {
                    p.notes.erase (std::remove_if (p.notes.begin(), p.notes.end(),
                                                   [channel, start] (const Note& n)
                                                   { return n.channel == channel && n.pitch == kStepPitch && std::abs (n.start - start) < 0.01; }),
                                   p.notes.end());
                }
            }

            void paintSteps (juce::Graphics& g, const Pattern& pat, int slot, float cy, int steps)
            {
                for (int s = 0; s < steps; ++s)
                {
                    const bool on = hasStep (pat, slot, s);
                    const bool alt = ((s / 4) % 2) == 1;
                    const juce::Rectangle<float> r ((float) (kStepsX + s * kCell) + 1.5f, cy - 13.0f, (float) kCell - 3.5f, 26.0f);

                    g.setColour (on ? juce::Colour (0xffff5a46) : (alt ? juce::Colour (0xff6a5659) : juce::Colour (0xff575c63)));
                    g.fillRoundedRectangle (r, 3.0f);
                    g.setColour (on ? juce::Colour (0xffffa08f) : juce::Colour (0xff2a2e33));
                    g.drawRoundedRectangle (r, 3.0f, 1.0f);
                }
            }

            void paintMiniRoll (juce::Graphics& g, const Pattern& pat, int slot, float cy, int steps)
            {
                const juce::Rectangle<float> box ((float) kStepsX, cy - 15.0f, (float) (steps * kCell) - 2.0f, 30.0f);
                g.setColour (juce::Colour (0xff2c3238));
                g.fillRoundedRectangle (box, 4.0f);

                int lo = 127, hi = 0;

                for (const auto& n : pat.notes)
                    if (n.channel == slot)
                    {
                        lo = std::min (lo, n.pitch);
                        hi = std::max (hi, n.pitch);
                    }

                if (hi - lo < 11)
                {
                    const int mid = (hi + lo) / 2;
                    lo = mid - 5;
                    hi = mid + 5;
                }

                const float rowH = (box.getHeight() - 4.0f) / (float) (hi - lo + 1);
                const float beatW = box.getWidth() / (float) std::max (1.0, pat.lengthBeats);

                g.setColour (juce::Colour (0xffb4f0ae));

                for (const auto& n : pat.notes)
                {
                    if (n.channel != slot)
                        continue;

                    g.fillRect (box.getX() + (float) n.start * beatW,
                                box.getY() + 2.0f + (float) (hi - n.pitch) * rowH,
                                std::max (2.0f, (float) n.length * beatW - 0.5f), std::max (1.5f, rowH - 0.5f));
                }
            }

            void showInsertMenu (int slot)
            {
                juce::PopupMenu m;
                m.addItem (1, "Master");

                for (int g = 0; g < kMaxInserts / 16; ++g)
                {
                    juce::PopupMenu sub;

                    for (int i = g * 16 + 1; i <= g * 16 + 16; ++i)
                        sub.addItem (i + 1, "Insert " + juce::String (i) + "  -  " + owner.project.inserts[(size_t) i].name,
                                     true, owner.engine.channels[(size_t) slot].insert.load() == i);

                    m.addSubMenu ("Inserts " + juce::String (g * 16 + 1) + "-" + juce::String (g * 16 + 16), sub);
                }

                m.showMenuAsync (juce::PopupMenu::Options(),
                                 [safe = juce::Component::SafePointer<RackRows> (this), slot] (int result)
                                 {
                                     if (result <= 0)
                                         return;

                                     if (auto* self = safe.getComponent())
                                     {
                                         self->owner.engine.channels[(size_t) slot].insert.store (result - 1);
                                         self->repaint();
                                     }
                                 });
            }

            void showNameMenu (int slot)
            {
                juce::PopupMenu m;
                m.addItem (1, "Piano roll");
                m.addItem (2, tx ("Abrir plugin / ajustes"));
                m.addSeparator();
                m.addItem (3, "Renombrar");
                m.addItem (4, "Reemplazar...");
                m.addItem (5, tx ("Eliminar canal"));

                m.showMenuAsync (juce::PopupMenu::Options(),
                                 [safe = juce::Component::SafePointer<RackRows> (this), slot] (int result)
                                 {
                                     auto* self = safe.getComponent();

                                     if (self == nullptr || result <= 0)
                                         return;

                                     auto& o = self->owner;

                                     if (result == 1 && o.onOpenPianoRoll)      o.onOpenPianoRoll (slot);
                                     else if (result == 2 && o.onOpenEditor)    o.onOpenEditor (slot);
                                     else if (result == 3)                      self->rename (slot);
                                     else if (result == 4 && o.onAddRequested)  o.onAddRequested (slot);
                                     else if (result == 5 && o.onRemove)        o.onRemove (slot);
                                 });
            }

            void rename (int slot)
            {
                RenameBox::showFor (*this, owner.project.channels[(size_t) slot].name,
                                    [safe = juce::Component::SafePointer<RackRows> (this), slot] (const juce::String& name)
                                    {
                                        if (auto* self = safe.getComponent())
                                        {
                                            self->owner.project.channels[(size_t) slot].name = name;
                                            self->repaint();
                                        }
                                    });
            }

            ChannelRackPanel& owner;
            bool painting = false, paintValue = true;
            int knobDrag = -1, dragSlot = -1, dragStartY = 0;
            float dragStartValue = 0.0f;
        };

        //==============================================================================
        void select (int slot)
        {
            project.selectedChannel = slot;
            engine.liveChannel.store (slot);

            if (onSelectChannel)
                onSelectChannel (slot);
        }

        void changeLength (double delta)
        {
            Pattern* pat = project.current();

            if (pat == nullptr)
                return;

            const double newLen = juce::jlimit (4.0, 64.0, pat->lengthBeats + delta);

            if (newLen < pat->lengthBeats)   // al acortar se recortan las notas que sobran
            {
                pat->notes.erase (std::remove_if (pat->notes.begin(), pat->notes.end(),
                                                  [newLen] (const Note& n) { return n.start >= newLen; }),
                                  pat->notes.end());

                for (auto& n : pat->notes)
                    n.length = std::min (n.length, newLen - n.start);
            }

            pat->lengthBeats = newLen;
            publishProject (project, engine);
            refreshLength();

            if (onPatternChanged)
                onPatternChanged();
        }

        void refreshLength()
        {
            const Pattern* pat = project.current();
            const juce::String t = pat != nullptr ? juce::String ((int) (pat->lengthBeats / kBeatsPerBar))
                                                        + (pat->lengthBeats > 4.5 ? " compases" : " compás") : juce::String();

            if (lenLabel.getText() != t)
                lenLabel.setText (t, juce::dontSendNotification);
        }

        //==============================================================================
        Project& project;
        AudioEngine& engine;

        juce::ComboBox patternBox;
        juce::TextButton lenMinus, lenPlus;
        juce::Label lenLabel;
        std::vector<int> shownPatternIds;

        RackRows rows;
        juce::Viewport viewport;
    };
}
