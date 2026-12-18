// TAPDAW - por TAPELAB
// Ventana flotante dentro del programa: se puede mover por todo el DAW, ampliar (arrastrando los bordes
// o con el botón de maximizar), minimizar a la barra de título y cerrar.
#pragma once

#include "Common.h"
#include "Theme.h"

namespace tap
{
    class FloatingPanel : public juce::Component
    {
    public:
        FloatingPanel (const juce::String& titleText, std::function<void()> hiddenFn)
            : title (titleText), onHidden (std::move (hiddenFn)), border (this, &constrainer)
        {
            constrainer.setMinimumSize (340, 160);
            constrainer.setMinimumOnscreenAmounts (40, 120, 40, 120);

            border.setBorderThickness (juce::BorderSize<int> (4));
            addAndMakeVisible (border);

            addMouseListener (this, true);     // para traer la ventana al frente al pulsar en su contenido
            setVisible (false);
        }

        // El contenido no pasa a ser propiedad de la ventana.
        void setContent (juce::Component* c)
        {
            content = c;
            addAndMakeVisible (content);
            border.toFront (false);
            resized();
        }

        void setTitle (const juce::String& t)
        {
            title = t;
            repaint();
        }

        // Zona del programa donde se puede maximizar (sin la barra superior ni la de estado).
        void setWorkArea (juce::Rectangle<int> area) { workArea = area; }

        void showPanel()
        {
            setVisible (true);
            toFront (true);
        }

        void hidePanel()
        {
            if (! isVisible())
                return;

            setVisible (false);

            if (onHidden)
                onHidden();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff23262a));

            // Barra de título
            g.setColour (juce::Colour (0xff33373d));
            g.fillRect (0, 0, getWidth(), kTitleH);
            g.setColour (theme::line);
            g.fillRect (0, kTitleH - 1, getWidth(), 1);

            g.setColour (theme::accent);
            g.fillRect (0, 0, 3, kTitleH);
            g.setColour (theme::text);
            g.setFont (13.0f);
            g.drawText (title, 12, 0, getWidth() - 110, kTitleH, juce::Justification::centredLeft, true);

            // Botones: minimizar, maximizar, cerrar
            const auto mb = minimiseRect(), xb = maximiseRect(), cb = closeRect();
            g.setColour (theme::textDim.brighter (0.4f));
            g.fillRect (mb.getCentreX() - 5.0f, mb.getCentreY() + 3.0f, 10.0f, 1.6f);
            g.drawRect (xb.getCentreX() - 5.0f, xb.getCentreY() - 5.0f, 10.0f, 10.0f, 1.4f);
            g.drawLine (cb.getCentreX() - 5.0f, cb.getCentreY() - 5.0f, cb.getCentreX() + 5.0f, cb.getCentreY() + 5.0f, 1.6f);
            g.drawLine (cb.getCentreX() + 5.0f, cb.getCentreY() - 5.0f, cb.getCentreX() - 5.0f, cb.getCentreY() + 5.0f, 1.6f);

            g.setColour (theme::line.brighter (0.3f));
            g.drawRect (getLocalBounds(), 1);
        }

        void resized() override
        {
            border.setBounds (getLocalBounds());

            if (content != nullptr)
                content->setBounds (1, kTitleH, getWidth() - 2, std::max (0, getHeight() - kTitleH - 1));
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.eventComponent != this)
            {
                toFront (false);
                return;
            }

            toFront (true);
            dragging = false;

            if (e.y >= kTitleH)
                return;

            const auto p = e.position;

            if (closeRect().contains (p))         { hidePanel(); return; }
            if (maximiseRect().contains (p))      { toggleMaximise(); return; }
            if (minimiseRect().contains (p))      { toggleMinimise(); return; }

            dragging = ! maximised;
            dragger.startDraggingComponent (this, e);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.eventComponent == this && dragging)
                dragger.dragComponent (this, e, &constrainer);
        }

        void mouseUp (const juce::MouseEvent&) override { dragging = false; }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (e.eventComponent == this && e.y < kTitleH
                && ! closeRect().contains (e.position) && ! maximiseRect().contains (e.position) && ! minimiseRect().contains (e.position))
                toggleMaximise();
        }

    private:
        static constexpr int kTitleH = 28;

        juce::Rectangle<float> closeRect() const    { return { (float) getWidth() - 30.0f, 0.0f, 28.0f, (float) kTitleH }; }
        juce::Rectangle<float> maximiseRect() const { return { (float) getWidth() - 58.0f, 0.0f, 28.0f, (float) kTitleH }; }
        juce::Rectangle<float> minimiseRect() const { return { (float) getWidth() - 86.0f, 0.0f, 28.0f, (float) kTitleH }; }

        void toggleMinimise()
        {
            if (maximised)
                toggleMaximise();

            minimised = ! minimised;

            if (minimised)
            {
                savedHeight = getHeight();
                setSize (getWidth(), kTitleH + 2);
            }
            else
            {
                setSize (getWidth(), std::max (160, savedHeight));
            }

            if (content != nullptr)
                content->setVisible (! minimised);

            border.setVisible (! minimised);
        }

        void toggleMaximise()
        {
            if (minimised)
                toggleMinimise();

            maximised = ! maximised;

            if (maximised)
            {
                savedBounds = getBounds();
                setBounds (workArea);
            }
            else
            {
                setBounds (savedBounds);
            }
        }

        juce::String title;
        std::function<void()> onHidden;
        juce::Component* content = nullptr;
        juce::Rectangle<int> workArea, savedBounds;
        int savedHeight = 300;
        bool minimised = false, maximised = false, dragging = false;

        juce::ComponentBoundsConstrainer constrainer;
        juce::ResizableBorderComponent border;
        juce::ComponentDragger dragger;
    };
}
