// TAPDAW - por TAPELAB
// Motor de audio para JUCE: une el núcleo (Core/EngineCore.h, sin JUCE) con el dispositivo de audio,
// la entrada de la interfaz (grabación) y los controladores MIDI. Todo el sonido se genera en el núcleo.
#pragma once

#include "Common.h"
#include "Sample.h"
#include "PluginHost.h"
#include "Core/EngineCore.h"

namespace tap
{
    class AudioEngine : public EngineCore,
                        public juce::AudioSource,
                        private juce::ChangeListener,
                        private juce::MidiInputCallback
    {
    public:
        AudioEngine()
        {
            inBufL.assign (kMaxBlock, 0.0f);
            inBufR.assign (kMaxBlock, 0.0f);
        }

        ~AudioEngine() override { stop(); }

        // Abre el dispositivo de audio (con la configuración guardada, si existe).
        // Devuelve un texto de error (vacío si todo va bien).
        juce::String start()
        {
            std::unique_ptr<juce::XmlElement> saved = juce::parseXML (dataDir().getChildFile ("audio.xml"));

            const juce::String err = deviceManager.initialise (2, 2, saved.get(), true);
            deviceManager.addChangeListener (this);
            deviceManager.addMidiInputDeviceCallback ({}, this);
            updateDeviceInfo();

            player.setSource (this);
            deviceManager.addAudioCallback (&player);
            return err;
        }

        void stop()
        {
            saveAudioSettings();
            deviceManager.removeMidiInputDeviceCallback ({}, this);
            deviceManager.removeChangeListener (this);
            deviceManager.removeAudioCallback (&player);
            player.setSource (nullptr);
        }

        void saveAudioSettings()
        {
            if (auto xml = deviceManager.createStateXml())
                xml->writeTo (dataDir().getChildFile ("audio.xml"));
        }

        // Latencia total (entrada + salida) de la interfaz, en muestras.
        int deviceLatencySamples() const
        {
            if (auto* d = deviceManager.getCurrentAudioDevice())
                return d->getInputLatencyInSamples() + d->getOutputLatencyInSamples();

            return 0;
        }

        //==============================================================================
        // juce::AudioSource
        void prepareToPlay (int /*samplesPerBlockExpected*/, double sampleRate) override
        {
            setSampleRate (sampleRate);
        }

        void releaseResources() override {}

        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            juce::ScopedNoDenormals noDenormals;

            juce::AudioBuffer<float>* buffer = info.buffer;
            const int numCh = buffer->getNumChannels();
            const int n = info.numSamples;
            const float* inL = nullptr;
            const float* inR = nullptr;

            // AudioSourcePlayer deja la entrada de la interfaz en los primeros canales del buffer:
            // se copia antes de empezar a escribir el sonido de salida.
            const int nIn = numInputs.load();

            if (isRecording() && nIn > 0 && numCh > 0 && n <= (int) kMaxBlock)
            {
                std::copy (buffer->getReadPointer (0, info.startSample), buffer->getReadPointer (0, info.startSample) + n, inBufL.data());
                const float* second = buffer->getReadPointer (nIn > 1 && numCh > 1 ? 1 : 0, info.startSample);
                std::copy (second, second + n, inBufR.data());
                inL = inBufL.data();
                inR = inBufR.data();
            }

            buffer->clear (info.startSample, n);

            if (numCh < 1)
                return;

            float* outL = buffer->getWritePointer (0, info.startSample);
            float* outR = numCh > 1 ? buffer->getWritePointer (1, info.startSample) : nullptr;

            renderBlock (outL, outR, n, inL, inR);
        }

        //==============================================================================
        // Dispositivo y controladores
        juce::AudioDeviceManager deviceManager;

        std::atomic<int> numInputs { 0 };
        std::atomic<int> liveChannel { -1 };        // canal que toca el teclado MIDI

        // Actividad MIDI para el monitor de la ventana "Controlador"
        std::atomic<int> midiCounter { 0 }, midiLastType { 0 }, midiLastNote { 0 }, midiLastValue { 0 };
        std::atomic<double> midiDeliveryMs { 0.0 };

    private:
        static constexpr size_t kMaxBlock = 16384;

        void updateDeviceInfo()
        {
            if (auto* d = deviceManager.getCurrentAudioDevice())
                numInputs.store (d->getActiveInputChannels().countNumberOfSetBits());
            else
                numInputs.store (0);
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            updateDeviceInfo();
            saveAudioSettings();
        }

        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
        {
            const int ch = liveChannel.load();

            if (m.isNoteOn())
            {
                if (ch >= 0) liveNote (ch, m.getNoteNumber(), (int) m.getVelocity(), true);
                midiLastType.store (1); midiLastNote.store (m.getNoteNumber()); midiLastValue.store ((int) m.getVelocity());
            }
            else if (m.isNoteOff())
            {
                if (ch >= 0) liveNote (ch, m.getNoteNumber(), 0, false);
                midiLastType.store (2); midiLastNote.store (m.getNoteNumber()); midiLastValue.store (0);
            }
            else if (m.isController())
            {
                midiLastType.store (3); midiLastNote.store (m.getControllerNumber()); midiLastValue.store (m.getControllerValue());
            }
            else
            {
                midiLastType.store (4); midiLastNote.store (0); midiLastValue.store (0);
            }

            // Retraso entre que el controlador envía el mensaje y que llega al programa
            midiDeliveryMs.store ((juce::Time::getMillisecondCounterHiRes() * 0.001 - m.getTimeStamp()) * 1000.0);
            midiCounter.fetch_add (1);
        }

        juce::AudioSourcePlayer player;
        std::vector<float> inBufL, inBufR;
    };
}
