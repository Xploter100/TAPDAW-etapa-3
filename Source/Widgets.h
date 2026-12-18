// TAPDAW - por TAPELAB
// Widgets propios: botón con iconos dibujados y medidores de nivel.
#pragma once

#include "Common.h"
#include "Theme.h"

namespace tap
{
    class IconButton : public juce::Button
    {
    public:
        enum class Kind { Play, Stop, Record, Metronome, Rack, Roll, Mixer };

        explicit IconButton (Kind k) : juce::Button ("icon"), kind (k)
        {
            setWantsKeyboardFocus (false);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (2.0f);
            const bool on = getToggleState();
            const auto onCol = (kind == Kind::Metronome) ? theme::accent2
                             : (kind == Kind::Record ? theme::danger : theme::accent);

            g.setColour (on ? onCol.withAlpha (0.18f) : theme::panelHi);
            g.fillRoundedRectangle (r, 9.0f);

            if (over || down || on)
            {
                g.setColour (on ? onCol : theme::line.brighter (0.4f));
                g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.2f);
            }

            const auto c = r.getCentre();
            const float s = std::min (r.getWidth(), r.getHeight()) * 0.26f;
            g.setColour (on ? onCol : (kind == Kind::Play ? theme::accent : (kind == Kind::Record ? theme::danger : theme::text)));

            switch (kind)
            {
                case Kind::Play:
                {
                    if (on)   // reproduciendo: se muestra "pausa"
                    {
                        g.fillRoundedRectangle (c.x - s, c.y - s, s * 0.8f, s * 2.0f, 1.5f);
                        g.fillRoundedRectangle (c.x + s * 0.2f, c.y - s, s * 0.8f, s * 2.0f, 1.5f);
                    }
                    else
                    {
                        juce::Path p;
                        p.addTriangle (c.x - s * 0.7f, c.y - s, c.x - s * 0.7f, c.y + s, c.x + s, c.y);
                        g.fillPath (p);
                    }
                    break;
                }

                case Kind::Stop:
                    g.fillRoundedRectangle (c.x - s, c.y - s, s * 2.0f, s * 2.0f, 2.5f);
                    break;

                case Kind::Record:
                    g.fillEllipse (c.x - s, c.y - s, s * 2.0f, s * 2.0f);
                    break;

                case Kind::Metronome:
                {
                    juce::Path p;
                    p.startNewSubPath (c.x - s, c.y + s);
                    p.lineTo (c.x - s * 0.45f, c.y - s);
                    p.lineTo (c.x + s * 0.45f, c.y - s);
                    p.lineTo (c.x + s, c.y + s);
                    p.closeSubPath();
                    g.strokePath (p, juce::PathStrokeType (1.8f));
                    g.drawLine (c.x, c.y + s * 0.6f, c.x + s * 0.55f, c.y - s * 0.8f, 1.8f);
                    break;
                }

                case Kind::Rack:    // cuadrícula de pasos
                {
                    for (int row = 0; row < 3; ++row)
                        for (int col = 0; col < 4; ++col)
                            g.fillRoundedRectangle (c.x - s * 1.15f + (float) col * s * 0.62f,
                                                    c.y - s * 0.95f + (float) row * s * 0.78f,
                                                    s * 0.46f, s * 0.5f, 1.0f);
                    break;
                }

                case Kind::Roll:    // teclas de piano
                {
                    for (int k = 0; k < 4; ++k)
                        g.drawRect (c.x - s * 1.1f + (float) k * s * 0.55f, c.y - s, s * 0.55f, s * 2.0f, 1.2f);

                    for (int k = 0; k < 3; ++k)
                        if (k != 1)
                            g.fillRect (c.x - s * 0.85f + (float) k * s * 0.55f, c.y - s, s * 0.3f, s * 1.1f);

                    break;
                }

                case Kind::Mixer:   // faders
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        const float x = c.x - s * 0.9f + (float) k * s * 0.9f;
                        g.fillRect (x - 0.8f, c.y - s, 1.6f, s * 2.0f);
                        g.fillRect (x - s * 0.3f, c.y - s * 0.35f + (float) ((k * 5) % 3 - 1) * s * 0.5f, s * 0.6f, s * 0.5f);
                    }

                    break;
                }
            }
        }

    private:
        Kind kind;
    };

    // Medidor horizontal (0..1 lineal -> escala en dB)
    inline void drawHMeter (juce::Graphics& g, juce::Rectangle<float> r, float peak)
    {
        g.setColour (theme::bg);
        g.fillRoundedRectangle (r, 2.0f);

        const float db = juce::Decibels::gainToDecibels (peak, -60.0f);
        const float n = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);

        g.setColour (n > 0.93f ? theme::danger : theme::accent);
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * n), 2.0f);
    }

    // Medidor vertical
    inline void drawVMeter (juce::Graphics& g, juce::Rectangle<float> r, float peak, juce::Colour colour)
    {
        g.setColour (theme::bg);
        g.fillRoundedRectangle (r, 2.0f);

        const float db = juce::Decibels::gainToDecibels (peak, -60.0f);
        const float n = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        const float h = r.getHeight() * n;

        g.setColour (n > 0.93f ? theme::danger : colour);
        g.fillRoundedRectangle (r.getX(), r.getBottom() - h, r.getWidth(), h, 2.0f);
    }

    // Perilla pequeña dibujada a mano (channel rack y mezclador). value 0..1; bipolar = raya desde el centro.
    inline void drawMiniKnob (juce::Graphics& g, float cx, float cy, float radius, float value, bool bipolar)
    {
        g.setColour (juce::Colour (0xff111316));
        g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff2a2d32));
        g.fillEllipse (cx - radius + 2.0f, cy - radius + 2.0f, radius * 2.0f - 4.0f, radius * 2.0f - 4.0f);

        const float a0 = juce::MathConstants<float>::pi * 1.25f;
        const float a1 = juce::MathConstants<float>::pi * 2.75f;
        const float ang = a0 + juce::jlimit (0.0f, 1.0f, value) * (a1 - a0);

        // arco de valor
        juce::Path arc;
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        arc.addCentredArc (cx, cy, radius - 0.5f, radius - 0.5f, 0.0f, std::min (from, ang), std::max (from, ang), true);
        g.setColour (theme::accent.withAlpha (0.85f));
        g.strokePath (arc, juce::PathStrokeType (1.6f));

        // indicador
        const float ix = cx + std::sin (ang) * (radius - 3.0f);
        const float iy = cy - std::cos (ang) * (radius - 3.0f);
        g.setColour (theme::text);
        g.drawLine (cx, cy, ix, iy, 1.6f);
    }
}
