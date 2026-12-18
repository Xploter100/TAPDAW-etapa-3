// TAPDAW - por TAPELAB
// Perillas para los efectos e instrumentos integrados (el panel del mezclador y la ventana del sintetizador).
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Knob.h"
#include "Core/Effects.h"

namespace tap
{
    class EffectKnobPanel : public juce::Component
    {
    public:
        EffectKnobPanel()
        {
            for (size_t i = 0; i < knobs.size(); ++i)
            {
                const int pi = (int) i;
                knobs[i] = std::make_unique<Knob> ("", [this, pi] (float v)
                {
                    if (fx != nullptr && pi < effectInfo (fx->kind()).numParams)
                        fx->set (pi, v);
                }, 0.5);
                addChildComponent (*knobs[i]);
            }
        }

        // nullptr = sin efecto. Hay que llamarlo con nullptr antes de que el efecto desaparezca.
        void setEffect (Effect* e)
        {
            fx = e;

            for (auto& k : knobs)
                k->setVisible (false);

            if (fx == nullptr)
                return;

            const auto& info = effectInfo (fx->kind());

            for (int i = 0; i < info.numParams && i < (int) knobs.size(); ++i)
            {
                knobs[(size_t) i]->setLabelText (tx (info.paramNames[i]));

                if (fx->kind() == EffectKind::Synth && i == 0)
                    knobs[0]->setFormatter ([] (double v)
                    {
                        static const char* names[4] = { "Seno", "Sierra", "Cuadrada", "Triangular" };
                        return juce::String (names[std::min (3, (int) (v * 3.0 + 0.5))]);
                    });

                knobs[(size_t) i]->setValue ((double) fx->get (i));
                knobs[(size_t) i]->setVisible (true);
            }

            resized();
        }

        Effect* getEffect() const noexcept { return fx; }

        // Sincroniza las perillas con el efecto (por si cambian desde otro sitio).
        void tick()
        {
            if (fx == nullptr)
                return;

            const int n = effectInfo (fx->kind()).numParams;

            for (int i = 0; i < n && i < (int) knobs.size(); ++i)
                knobs[(size_t) i]->setValue ((double) fx->get (i));
        }

        // Alto necesario para las perillas del efecto actual
        int preferredHeight (int width) const
        {
            if (fx == nullptr)
                return 0;

            const int n = effectInfo (fx->kind()).numParams;
            const int cols = std::max (1, std::min (4, width / 78));
            return ((n + cols - 1) / cols) * 92;
        }

        void resized() override
        {
            if (fx == nullptr)
                return;

            const int n = effectInfo (fx->kind()).numParams;
            const int cols = std::max (1, std::min (4, getWidth() / 78));
            const int cw = getWidth() / cols;

            for (int i = 0; i < n && i < (int) knobs.size(); ++i)
                knobs[(size_t) i]->setBounds ((i % cols) * cw, (i / cols) * 92, cw, 92);
        }

    private:
        Effect* fx = nullptr;
        std::array<std::unique_ptr<Knob>, 8> knobs;
    };

    // Ventana con las perillas de un efecto o instrumento integrado.
    class BuiltinFxWindow : public juce::DocumentWindow
    {
    public:
        BuiltinFxWindow (const juce::String& title, Effect* fx, std::function<void()> closed)
            : juce::DocumentWindow (title, theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
              onClose (std::move (closed))
        {
            setUsingNativeTitleBar (true);

            const int cols = 3;
            const int n = fx != nullptr ? effectInfo (fx->kind()).numParams : 0;
            const int w = cols * 96 + 24;
            const int h = std::max (1, (n + cols - 1) / cols) * 92 + 24;

            panel.setSize (w - 24, h - 24);
            panel.setEffect (fx);

            holder.addAndMakeVisible (panel);
            holder.setSize (w, h);
            panel.setTopLeftPosition (12, 12);

            setContentNonOwned (&holder, true);
            setResizable (false, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        ~BuiltinFxWindow() override
        {
            panel.setEffect (nullptr);
            clearContentComponent();
        }

        void closeButtonPressed() override
        {
            if (onClose)
                onClose();
        }

    private:
        struct Holder : public juce::Component
        {
            void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }
        };

        Holder holder;
        EffectKnobPanel panel;
        std::function<void()> onClose;
    };
}
