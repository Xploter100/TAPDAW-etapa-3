// TAPDAW - por TAPELAB
// Barra superior: logo (disco de vinilo), reproducir / detener / grabar / metrónomo, posición, tempo,
// botones para mostrar u ocultar el channel rack, el piano roll y el mezclador, proyecto y «Options».
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Widgets.h"
#include "VinylLogo.h"
#include "Engine.h"

namespace tap
{
    class TransportBar : public juce::Component
    {
    public:
        std::function<void()> onPlayToggle, onStop, onRecord, onNew, onOpen, onSave, onOptions;
        std::function<void (bool)> onToggleRack, onToggleRoll, onToggleMixer;

        explicit TransportBar (AudioEngine& e)
            : engine (e),
              playBtn (IconButton::Kind::Play),
              stopBtn (IconButton::Kind::Stop),
              recBtn (IconButton::Kind::Record),
              metroBtn (IconButton::Kind::Metronome),
              rackBtn (IconButton::Kind::Rack),
              rollBtn (IconButton::Kind::Roll),
              mixerBtn (IconButton::Kind::Mixer)
        {
            playBtn.setTooltip ("Reproducir / pausa (Espacio)");
            playBtn.onClick = [this] { if (onPlayToggle) onPlayToggle(); };
            addAndMakeVisible (playBtn);

            stopBtn.setTooltip ("Detener y volver al inicio");
            stopBtn.onClick = [this] { if (onStop) onStop(); };
            addAndMakeVisible (stopBtn);

            recBtn.setTooltip ("Grabar (arma antes una pista con el boton rojo)");
            recBtn.onClick = [this] { if (onRecord) onRecord(); };
            addAndMakeVisible (recBtn);

            metroBtn.setClickingTogglesState (true);
            metroBtn.setTooltip (tx ("Metrónomo"));
            metroBtn.onClick = [this] { engine.metronome.store (metroBtn.getToggleState()); };
            addAndMakeVisible (metroBtn);

            setupPanelButton (rackBtn, "Channel rack", [this] (bool on) { if (onToggleRack) onToggleRack (on); });
            setupPanelButton (rollBtn, "Piano roll",   [this] (bool on) { if (onToggleRoll) onToggleRoll (on); });
            setupPanelButton (mixerBtn, "Mezclador",   [this] (bool on) { if (onToggleMixer) onToggleMixer (on); });

            bpm.setSliderStyle (juce::Slider::LinearBar);
            bpm.setTextBoxStyle (juce::Slider::TextBoxRight, false, 90, 22);
            bpm.setRange (40.0, 300.0, 0.01);
            bpm.setNumDecimalPlacesToDisplay (2);
            bpm.setTextValueSuffix (" BPM");
            bpm.setValue (engine.bpm.load(), juce::dontSendNotification);
            bpm.setColour (juce::Slider::trackColourId, theme::panelHi.brighter (0.12f));
            bpm.setColour (juce::Slider::backgroundColourId, theme::bg);
            bpm.setWantsKeyboardFocus (false);
            bpm.setMouseClickGrabsKeyboardFocus (false);
            bpm.onValueChange = [this] { engine.bpm.store (bpm.getValue()); };
            addAndMakeVisible (bpm);

            setupButton (newBtn,  "Nuevo",   [this] { if (onNew) onNew(); });
            setupButton (openBtn, "Abrir",   [this] { if (onOpen) onOpen(); });
            setupButton (saveBtn, "Guardar", [this] { if (onSave) onSave(); });
            setupButton (optionsBtn, "Options", [this] { if (onOptions) onOptions(); });
            optionsBtn.setColour (juce::TextButton::buttonColourId, theme::panelHi.brighter (0.15f));
        }

        juce::Component& optionsAnchor() { return optionsBtn; }

        void setPlaying (bool p)
        {
            if (playBtn.getToggleState() != p)
                playBtn.setToggleState (p, juce::dontSendNotification);
        }

        void setRecording (bool r)
        {
            if (recBtn.getToggleState() != r)
                recBtn.setToggleState (r, juce::dontSendNotification);
        }

        void setPanelStates (bool rack, bool roll, bool mixer)
        {
            rackBtn.setToggleState (rack, juce::dontSendNotification);
            rollBtn.setToggleState (roll, juce::dontSendNotification);
            mixerBtn.setToggleState (mixer, juce::dontSendNotification);
        }

        void syncFromEngine()
        {
            bpm.setValue (engine.bpm.load(), juce::dontSendNotification);
            metroBtn.setToggleState (engine.metronome.load(), juce::dontSendNotification);
        }

        void tick() { repaint(); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::panel);
            g.setColour (theme::line);
            g.fillRect (0, getHeight() - 1, getWidth(), 1);

            // Logo: disco de vinilo (la etiqueta gira con la reproducción) + nombre
            auto logo = logoArea;
            const auto disc = logo.removeFromLeft (46).withSizeKeepingCentre (44, 44).toFloat();
            drawVinyl (g, disc, (float) (engine.getPositionBeats() * juce::MathConstants<double>::halfPi));
            logo.removeFromLeft (8);

            g.setColour (theme::accent);
            g.setFont (g.getCurrentFont().withHeight (21.0f).boldened());
            g.drawText ("TAPDAW", logo.removeFromTop (30), juce::Justification::centredLeft, false);
            g.setColour (theme::textDim);
            g.setFont (g.getCurrentFont().withHeight (10.5f));
            g.drawText ("por TAPELAB", logo, juce::Justification::topLeft, false);

            // Pantalla de posición
            g.setColour (theme::bg);
            g.fillRoundedRectangle (timeArea.toFloat(), 8.0f);
            g.setColour (theme::line);
            g.drawRoundedRectangle (timeArea.toFloat().reduced (0.5f), 8.0f, 1.0f);

            const double beats = engine.getPositionBeats();
            const int bar = (int) (beats / (double) kBeatsPerBar) + 1;
            const int beat = (int) std::fmod (beats, (double) kBeatsPerBar) + 1;
            const int ticks = (int) ((beats - std::floor (beats)) * 100.0);
            const juce::String t = juce::String::formatted ("%03d:%d:%02d", bar, beat, ticks);

            g.setColour (theme::text);
            g.setFont (g.getCurrentFont().withHeight (22.0f).boldened());
            constexpr int cell = 14;
            const int totalW = t.length() * cell;
            int x = timeArea.getX() + (timeArea.getWidth() - totalW) / 2;

            for (int i = 0; i < t.length(); ++i)
            {
                g.drawText (juce::String::charToString (t[i]), x, timeArea.getY(), cell, timeArea.getHeight(),
                            juce::Justification::centred, false);
                x += cell;
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 8);

            // Botones de la derecha
            optionsBtn.setBounds (r.removeFromRight (78).withSizeKeepingCentre (78, 32));
            r.removeFromRight (6);
            saveBtn.setBounds (r.removeFromRight (66).withSizeKeepingCentre (66, 32));
            r.removeFromRight (4);
            openBtn.setBounds (r.removeFromRight (56).withSizeKeepingCentre (56, 32));
            r.removeFromRight (4);
            newBtn.setBounds (r.removeFromRight (56).withSizeKeepingCentre (56, 32));

            logoArea = r.removeFromLeft (148);
            r.removeFromLeft (8);

            const int bw = 40;
            auto place = [&] (juce::Component& c)
            {
                c.setBounds (r.removeFromLeft (bw).withSizeKeepingCentre (bw, 44));
                r.removeFromLeft (4);
            };

            place (playBtn);
            place (stopBtn);
            place (recBtn);
            place (metroBtn);

            r.removeFromLeft (6);
            timeArea = r.removeFromLeft (124).withSizeKeepingCentre (124, 44);
            r.removeFromLeft (8);
            bpm.setBounds (r.removeFromLeft (124).withSizeKeepingCentre (124, 32));
            r.removeFromLeft (10);

            place (rackBtn);
            place (rollBtn);
            place (mixerBtn);
        }

    private:
        template <typename Fn>
        void setupButton (juce::TextButton& b, const juce::String& label, Fn fn)
        {
            b.setButtonText (label);
            b.setWantsKeyboardFocus (false);
            b.setMouseClickGrabsKeyboardFocus (false);
            b.onClick = std::move (fn);
            addAndMakeVisible (b);
        }

        template <typename Fn>
        void setupPanelButton (IconButton& b, const juce::String& tip, Fn fn)
        {
            b.setClickingTogglesState (true);
            b.setTooltip (tip);
            b.onClick = [&b, fn] { fn (b.getToggleState()); };
            addAndMakeVisible (b);
        }

        AudioEngine& engine;

        IconButton playBtn, stopBtn, recBtn, metroBtn, rackBtn, rollBtn, mixerBtn;
        juce::Slider bpm;
        juce::TextButton newBtn, openBtn, saveBtn, optionsBtn;

        juce::Rectangle<int> logoArea, timeArea;
    };
}
