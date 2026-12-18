// TAPDAW - por TAPELAB
// Plugins externos (VST3): escaneo, lista de plugins instalados, creación de instancias y
// la ventana con la interfaz del plugin.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Core/EngineCore.h"

namespace tap
{
    // Carpeta donde TAPDAW guarda sus ajustes (lista de plugins, configuración de audio...).
    inline juce::File dataDir()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                     .getChildFile ("TAPELAB").getChildFile ("TAPDAW");
        d.createDirectory();
        return d;
    }

    //==============================================================================
    // Un plugin externo dentro del motor: se comporta como cualquier otro efecto/instrumento.
    class PluginFx : public Effect
    {
    public:
        PluginFx (std::unique_ptr<juce::AudioPluginInstance> p, const juce::PluginDescription& d)
            : Effect (EffectKind::External), plugin (std::move (p)), desc (d)
        {
            plugin->enableAllBuses();
            numIn = plugin->getTotalNumInputChannels();
            numOut = plugin->getTotalNumOutputChannels();
            buffer.setSize (std::max ({ 2, numIn, numOut }), EngineCore::kChunk);
            midi.ensureSize (8192);
        }

        ~PluginFx() override
        {
            plugin->releaseResources();
        }

        juce::AudioPluginInstance& instance() noexcept { return *plugin; }
        const juce::PluginDescription& description() const noexcept { return desc; }
        bool isInstrument() const noexcept override { return desc.isInstrument; }

        void prepare (double sampleRate) override
        {
            Effect::prepare (sampleRate);
            plugin->prepareToPlay (sampleRate, EngineCore::kChunk);
        }

        void process (float* l, float* r, int n, double bpm) override
        {
            processWithMidi (l, r, n, bpm, nullptr, 0);
        }

        void processWithMidi (float* l, float* r, int n, double, const MidiEvent* ev, int numEv) override
        {
            buffer.clear();

            if (numIn >= 2)
            {
                std::copy (l, l + n, buffer.getWritePointer (0));
                std::copy (r, r + n, buffer.getWritePointer (1));
            }
            else if (numIn == 1)
            {
                float* in = buffer.getWritePointer (0);

                for (int i = 0; i < n; ++i)
                    in[i] = 0.5f * (l[i] + r[i]);
            }

            midi.clear();

            for (int i = 0; i < numEv; ++i)
            {
                const int offset = std::max (0, std::min (n - 1, ev[i].offset));

                if (ev[i].type == MidiEvent::NoteOn)
                    midi.addEvent (juce::MidiMessage::noteOn (1, (int) ev[i].pitch, (juce::uint8) ev[i].velocity), offset);
                else if (ev[i].type == MidiEvent::NoteOff)
                    midi.addEvent (juce::MidiMessage::noteOff (1, (int) ev[i].pitch, (juce::uint8) 64), offset);
                else
                    midi.addEvent (juce::MidiMessage::allNotesOff (1), offset);
            }

            juce::AudioBuffer<float> block (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
            plugin->processBlock (block, midi);

            const float* outL = block.getReadPointer (0);
            const float* outR = block.getReadPointer (numOut >= 2 ? 1 : 0);

            for (int i = 0; i < n; ++i)
            {
                l[i] = outL[i];
                r[i] = outR[i];
            }
        }

    private:
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        juce::PluginDescription desc;
        int numIn = 0, numOut = 2;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midi;
    };

    //==============================================================================
    // Lista de plugins instalados + escaneo en segundo plano.
    class PluginManager : private juce::Thread
    {
    public:
        std::function<void()> onScanFinished;       // en el hilo de mensajes

        PluginManager() : juce::Thread ("TAPDAW plugin scan")
        {
            formats.addDefaultFormats();
            load();
        }

        ~PluginManager() override
        {
            stopThread (4000);
        }

        juce::AudioPluginFormatManager formats;
        juce::KnownPluginList known;

        // Plugins encontrados por primera vez en el último escaneo (se marcan en amarillo).
        std::set<juce::String> newIds;

        bool isScanning() const { return isThreadRunning(); }

        juce::String currentScanName() const
        {
            const juce::ScopedLock sl (nameLock);
            return scanName;
        }

        void startScan()
        {
            if (isThreadRunning())
                return;

            newIds.clear();
            startThread();
        }

        void createInstance (const juce::PluginDescription& d, double sampleRate,
                             std::function<void (std::unique_ptr<juce::AudioPluginInstance>, const juce::String&)> done)
        {
            formats.createPluginInstanceAsync (d, sampleRate, EngineCore::kChunk, std::move (done));
        }

        void save() const
        {
            if (auto xml = known.createXml())
                xml->writeTo (dataDir().getChildFile ("plugins.xml"));
        }

    private:
        void load()
        {
            if (auto xml = juce::parseXML (dataDir().getChildFile ("plugins.xml")))
                known.recreateFromXml (*xml);
        }

        void run() override
        {
            std::set<juce::String> before;

            for (const auto& d : known.getTypes())
                before.insert (d.createIdentifierString());

            const juce::File deadMans = dataDir().getChildFile ("scan-in-progress.txt");

            for (int i = 0; i < formats.getNumFormats() && ! threadShouldExit(); ++i)
            {
                juce::AudioPluginFormat* format = formats.getFormat (i);

                juce::PluginDirectoryScanner scanner (known, *format, format->getDefaultLocationsToSearch(), true, deadMans);
                juce::String name;

                while (! threadShouldExit() && scanner.scanNextFile (true, name))
                {
                    const juce::ScopedLock sl (nameLock);
                    scanName = name;
                }
            }

            std::set<juce::String> found;

            for (const auto& d : known.getTypes())
                if (before.count (d.createIdentifierString()) == 0)
                    found.insert (d.createIdentifierString());

            {
                const juce::ScopedLock sl (nameLock);
                scanName = {};
            }

            juce::MessageManager::callAsync ([this, found]
            {
                newIds = found;
                save();

                if (onScanFinished)
                    onScanFinished();
            });
        }

        juce::CriticalSection nameLock;
        juce::String scanName;
    };

    //==============================================================================
    // Ventana con la interfaz propia del plugin.
    class PluginWindow : public juce::DocumentWindow
    {
    public:
        PluginWindow (const juce::String& title, juce::AudioPluginInstance& p, std::function<void()> closed)
            : juce::DocumentWindow (title, theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
              onClose (std::move (closed))
        {
            setUsingNativeTitleBar (true);

            if (p.hasEditor())
                editor.reset (p.createEditorIfNeeded());

            if (editor == nullptr)
                editor = std::make_unique<juce::GenericAudioProcessorEditor> (p);

            setContentNonOwned (editor.get(), true);
            setResizable (editor->isResizable(), false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        ~PluginWindow() override
        {
            clearContentComponent();
            editor.reset();
        }

        void closeButtonPressed() override
        {
            if (onClose)
                onClose();
        }

    private:
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        std::function<void()> onClose;
    };
}
