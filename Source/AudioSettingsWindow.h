// TAPDAW - por TAPELAB
// Ventana de audio con dos pestañas:
//   Interfaz: controlador (driver), dispositivo, entradas y salidas, frecuencia y tamaño del búfer.
//   Controlador: controladores MIDI externos, monitor de actividad y retraso.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Engine.h"

namespace tap
{
    //==============================================================================
    class InterfacePage : public juce::Component,
                          private juce::Timer
    {
    public:
        explicit InterfacePage (AudioEngine& e)
            : engine (e),
              selector (e.deviceManager, 0, 2, 0, 2, false, false, true, false)
        {
            addAndMakeVisible (selector);

            info.setColour (juce::Label::textColourId, theme::textDim);
            info.setJustificationType (juce::Justification::topLeft);
            info.setMinimumHorizontalScale (1.0f);
            addAndMakeVisible (info);

            updateInfo();
            startTimer (500);
        }

        void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            info.setBounds (r.removeFromBottom (118));
            selector.setBounds (r);
        }

    private:
        void timerCallback() override { updateInfo(); }

        void updateInfo()
        {
            juce::String s;

            if (auto* d = engine.deviceManager.getCurrentAudioDevice())
            {
                const double rate = d->getCurrentSampleRate();
                const int buf = d->getCurrentBufferSizeSamples();
                const double inMs = rate > 0 ? 1000.0 * d->getInputLatencyInSamples() / rate : 0.0;
                const double outMs = rate > 0 ? 1000.0 * d->getOutputLatencyInSamples() / rate : 0.0;

                s << "Controlador (driver): " << d->getTypeName() << "\n"
                  << "Dispositivo: " << d->getName() << "\n"
                  << tx ("Frecuencia: ") << juce::String (rate, 0) << " Hz     "
                  << tx ("Búfer: ") << buf << " muestras (" << juce::String (rate > 0 ? 1000.0 * buf / rate : 0.0, 1) << " ms)\n"
                  << "Latencia: entrada " << juce::String (inMs, 1) << " ms  /  salida " << juce::String (outMs, 1) << " ms\n";
            }
            else
            {
                s << tx ("No hay ningún dispositivo de audio abierto.\n");
            }

            s << tx ("Consejo: un búfer pequeño baja la latencia al tocar y grabar, pero necesita más CPU.\n")
              << tx ("Para interfaces con driver ASIO instala su driver (o ASIO4ALL); si no aparece, usa los modos «Windows Audio (Exclusive / Low Latency)».");

            if (info.getText() != s)
                info.setText (s, juce::dontSendNotification);
        }

        AudioEngine& engine;
        juce::AudioDeviceSelectorComponent selector;
        juce::Label info;
    };

    //==============================================================================
    class ControllerPage : public juce::Component,
                           private juce::Timer
    {
    public:
        explicit ControllerPage (AudioEngine& e) : engine (e)
        {
            rescan.setButtonText ("Buscar controladores");
            rescan.onClick = [this] { rebuild(); };
            addAndMakeVisible (rescan);

            monitor.setColour (juce::Label::textColourId, theme::text);
            monitor.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (monitor);

            hint.setColour (juce::Label::textColourId, theme::textDim);
            hint.setJustificationType (juce::Justification::topLeft);
            hint.setText (tx ("Activa tu controlador y toca una tecla o mueve un mando: debe aparecer en el monitor. "
                              "El teclado MIDI toca el canal que tengas seleccionado en el channel rack. "
                              "Si hay retraso, baja el tamaño del búfer en la pestaña «Interfaz»."),
                          juce::dontSendNotification);
            addAndMakeVisible (hint);

            lastCount = engine.midiCounter.load();
            rebuild();
            startTimer (100);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::panel);
            g.setColour (theme::text);
            g.setFont (g.getCurrentFont().withHeight (14.0f).boldened());
            g.drawText ("Controladores MIDI detectados", 16, 10, getWidth() - 200, 24, juce::Justification::centredLeft, false);

            if (devices.isEmpty())
            {
                g.setColour (theme::textDim);
                g.setFont (13.0f);
                g.drawText (tx ("No se detecta ningún controlador MIDI. Conéctalo, instala su driver y pulsa «Buscar controladores»."),
                            16, 44, getWidth() - 32, 40, juce::Justification::topLeft, true);
            }
        }

        void resized() override
        {
            rescan.setBounds (getWidth() - 186, 10, 170, 26);

            int y = 44;

            for (auto* t : toggles)
            {
                t->setBounds (16, y, getWidth() - 32, 24);
                y += 28;
            }

            auto r = getLocalBounds().reduced (16);
            hint.setBounds (r.removeFromBottom (64));
            monitor.setBounds (r.removeFromBottom (110));
        }

    private:
        void rebuild()
        {
            toggles.clear();
            devices = juce::MidiInput::getAvailableDevices();

            for (const auto& d : devices)
            {
                auto* t = new juce::ToggleButton (d.name);
                t->setToggleState (engine.deviceManager.isMidiInputDeviceEnabled (d.identifier), juce::dontSendNotification);
                t->setColour (juce::ToggleButton::textColourId, theme::text);
                t->onClick = [this, id = d.identifier, t]
                {
                    engine.deviceManager.setMidiInputDeviceEnabled (id, t->getToggleState());
                };
                toggles.add (t);
                addAndMakeVisible (t);
            }

            resized();
            repaint();
        }

        void timerCallback() override
        {
            const int count = engine.midiCounter.load();
            juce::String s;

            int enabled = 0;
            for (auto* t : toggles)
                if (t->getToggleState())
                    ++enabled;

            s << "Monitor MIDI  (" << enabled << " activo(s))\n";

            if (count == 0)
            {
                s << tx ("Sin mensajes todavía.");
            }
            else
            {
                const int type = engine.midiLastType.load();
                s << tx ("Último mensaje: ")
                  << (type == 1 ? "nota pulsada" : (type == 2 ? "nota soltada" : (type == 3 ? "mando / pedal (CC)" : "otro")))
                  << "   n." << engine.midiLastNote.load() << "   valor " << engine.midiLastValue.load() << "\n"
                  << "Mensajes recibidos: " << count << "\n"
                  << "Retraso de llegada del controlador: " << juce::String (engine.midiDeliveryMs.load(), 1) << " ms";
            }

            if (auto* d = engine.deviceManager.getCurrentAudioDevice())
            {
                const double rate = d->getCurrentSampleRate();
                const double outMs = rate > 0 ? 1000.0 * d->getOutputLatencyInSamples() / rate : 0.0;
                s << "\nLatencia de salida de audio: " << juce::String (outMs, 1) << " ms";
            }

            if (monitor.getText() != s)
                monitor.setText (s, juce::dontSendNotification);

            lastCount = count;
        }

        AudioEngine& engine;
        juce::TextButton rescan;
        juce::Label monitor, hint;
        juce::OwnedArray<juce::ToggleButton> toggles;
        juce::Array<juce::MidiDeviceInfo> devices;
        int lastCount = 0;
    };

    //==============================================================================
    class AudioSettingsWindow : public juce::DocumentWindow
    {
    public:
        AudioSettingsWindow (AudioEngine& engine, std::function<void()> closed)
            : juce::DocumentWindow ("Audio - TAPDAW", theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
              onClose (std::move (closed)),
              tabs (juce::TabbedButtonBar::TabsAtTop)
        {
            setUsingNativeTitleBar (true);

            tabs.addTab ("Interfaz", theme::panel, new InterfacePage (engine), true);
            tabs.addTab ("Controlador", theme::panel, new ControllerPage (engine), true);
            tabs.setSize (640, 640);

            setContentNonOwned (&tabs, true);
            setResizable (true, false);
            setResizeLimits (560, 520, 1100, 1000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        ~AudioSettingsWindow() override { clearContentComponent(); }

        void closeButtonPressed() override
        {
            if (onClose)
                onClose();
        }

    private:
        std::function<void()> onClose;
        juce::TabbedComponent tabs;
    };
}
