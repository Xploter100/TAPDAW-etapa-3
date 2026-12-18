// TAPDAW - por TAPELAB
// Componente principal: barra superior, explorador, playlist y las ventanas flotantes
// (channel rack, piano roll y mezclador). También gestiona los plugins, la grabación y los proyectos (.tapdaw).
#pragma once

#include "Common.h"
#include "Theme.h"
#include "Sample.h"
#include "Engine.h"
#include "Project.h"
#include "PluginHost.h"
#include "TransportBar.h"
#include "BrowserPanel.h"
#include "PlaylistView.h"
#include "FloatingPanel.h"
#include "ChannelRackPanel.h"
#include "PianoRollPanel.h"
#include "MixerPanel.h"
#include "BuiltinFxEditor.h"
#include "PluginsWindow.h"
#include "AudioSettingsWindow.h"
#include "Core/Wav.h"

namespace tap
{
    class MainComponent : public juce::Component,
                          public juce::DragAndDropContainer,
                          private juce::Timer
    {
    public:
        MainComponent()
            : transport (engine),
              playlist (project, engine, library),
              rackContent (project, engine),
              rollContent (project, engine),
              mixerContent (project, engine),
              rackPanel ("Channel rack", [this] { updatePanelButtons(); }),
              rollPanel ("Piano roll", [this] { updatePanelButtons(); }),
              mixerPanel (tx ("Mezclador"), [this] { updatePanelButtons(); }),
              tooltips (this, 700)
        {
            setWantsKeyboardFocus (true);

            addAndMakeVisible (transport);
            addAndMakeVisible (browser);
            addAndMakeVisible (playlist);

            rackPanel.setContent (&rackContent);
            rollPanel.setContent (&rollContent);
            mixerPanel.setContent (&mixerContent);
            addChildComponent (rackPanel);
            addChildComponent (rollPanel);
            addChildComponent (mixerPanel);

            status.setColour (juce::Label::textColourId, theme::textDim);
            status.setColour (juce::Label::backgroundColourId, theme::panel);
            status.setFont (status.getFont().withHeight (12.0f));
            status.setBorderSize (juce::BorderSize<int> (0, 14, 0, 14));
            addAndMakeVisible (status);

            // ---- barra superior
            transport.onPlayToggle = [this] { if (! engine.isRecording()) engine.togglePlay(); };
            transport.onStop       = [this] { stopAll(); };
            transport.onRecord     = [this] { toggleRecord(); };
            transport.onNew        = [this] { newProject(); };
            transport.onOpen       = [this] { openProject(); };
            transport.onSave       = [this] { saveProject(); };
            transport.onOptions    = [this] { showOptionsMenu(); };
            transport.onToggleRack  = [this] (bool on) { setPanelVisible (rackPanel, on); };
            transport.onToggleRoll  = [this] (bool on) { setPanelVisible (rollPanel, on); };
            transport.onToggleMixer = [this] (bool on) { setPanelVisible (mixerPanel, on); };

            browser.onPreview = [this] (const juce::File& f) { previewFile (f); };
            playlist.onStatus = [this] (const juce::String& s) { setStatus (s); };
            playlist.onPatternActivated = [this] (int patternId)
            {
                project.currentPattern = patternId;
                setPanelVisible (rackPanel, true);
            };

            // ---- channel rack
            rackContent.onOpenEditor    = [this] (int slot) { openChannelEditor (slot); };
            rackContent.onOpenPianoRoll = [this] (int slot) { openPianoRoll (slot); };
            rackContent.onAddRequested  = [this] (int slot) { showAddChannelMenu (slot); };
            rackContent.onRemove        = [this] (int slot) { removeChannel (slot); };
            rackContent.onSelectChannel = [this] (int slot) { selectChannel (slot); };

            // ---- mezclador
            mixerContent.onChooseEffect = [this] (int insert, int pos) { showEffectMenu (insert, pos); };
            mixerContent.onRemoveEffect = [this] (int insert, int pos) { removeEffect (insert, pos); };
            mixerContent.onOpenEditor   = [this] (Effect* fx) { openEffectEditor (fx, effectTitle (fx)); };

            auto start = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

            if (! start.isDirectory())
                start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

            browser.setDirectory (start);

            setSize (1280, 780);

            const juce::String err = engine.start();

            if (err.isNotEmpty())
                setStatus ("Audio: " + err);
            else
                setStatus (tx ("Listo. Pulsa los botones de la barra para abrir el channel rack, el piano roll y el mezclador."));

            createDefaultChannels();
            playlist.syncAll();
            publishProject (project, engine);

            rackPanel.setBounds (300, 90, 700, 300);
            rollPanel.setBounds (340, 120, 820, 520);
            mixerPanel.setBounds (290, 160, 960, 460);
            rackPanel.showPanel();
            updatePanelButtons();

            startTimerHz (30);
        }

        ~MainComponent() override
        {
            stopTimer();
            closeAllEditors();
            pluginsWindow.reset();
            audioWindow.reset();
            engine.stop();
        }

        void paint (juce::Graphics& g) override { g.fillAll (theme::bg); }

        void resized() override
        {
            auto r = getLocalBounds();
            transport.setBounds (r.removeFromTop (64));
            status.setBounds (r.removeFromBottom (26));
            browser.setBounds (r.removeFromLeft (270));
            playlist.setBounds (r);

            const auto work = getLocalBounds().withTrimmedTop (64).withTrimmedBottom (26);

            for (auto* p : { &rackPanel, &rollPanel, &mixerPanel })
            {
                p->setWorkArea (work);
                p->setBounds (p->getBounds().withX (juce::jlimit (0, std::max (0, getWidth() - 160), p->getX()))
                                            .withY (juce::jlimit (64, std::max (64, getHeight() - 60), p->getY())));
            }
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress::spaceKey)
            {
                if (! engine.isRecording())
                    engine.togglePlay();

                return true;
            }

            return false;
        }

    private:
        //==============================================================================
        // Ventanas flotantes
        void setPanelVisible (FloatingPanel& p, bool on)
        {
            if (on)
                p.showPanel();
            else
                p.hidePanel();

            updatePanelButtons();
        }

        void updatePanelButtons()
        {
            transport.setPanelStates (rackPanel.isVisible(), rollPanel.isVisible(), mixerPanel.isVisible());
        }

        void setStatus (const juce::String& s)
        {
            status.setText (s, juce::dontSendNotification);
        }

        void timerCallback() override
        {
            if (! focusTaken && isShowing())
            {
                grabKeyboardFocus();
                focusTaken = true;
            }

            if (engine.isRecording() && ! engine.isPlaying())
                finishRecording();

            transport.setPlaying (engine.isPlaying());
            transport.setRecording (engine.isRecording());
            transport.tick();
            playlist.tick();

            if (rackPanel.isVisible())  rackContent.tick();
            if (rollPanel.isVisible())  rollContent.tick();
            if (mixerPanel.isVisible()) mixerContent.tick();

            if (++infoCounter >= 10)
            {
                infoCounter = 0;
                const double mb = (double) library.totalBytes() / (1024.0 * 1024.0);
                browser.setInfo (tx ("Samples en RAM: ") + juce::String (mb, 1) + " MB");
            }
        }

        void previewFile (const juce::File& f)
        {
            juce::String err;
            auto s = library.load (f, err, 180.0);

            if (s == nullptr)
            {
                setStatus (err);
                return;
            }

            // Se guardan las últimas 3 previsualizaciones: el hilo de audio puede seguir
            // leyendo la anterior unos milisegundos después de cambiar de sample.
            engine.stopPreview();
            previewRing[(size_t) previewIdx] = std::move (s);
            engine.startPreview (previewRing[(size_t) previewIdx].get());
            previewIdx = (previewIdx + 1) % (int) previewRing.size();
        }

        //==============================================================================
        // Editores de plugins / instrumentos
        static juce::String effectTitle (Effect* fx)
        {
            if (fx == nullptr)
                return {};

            if (auto* pf = dynamic_cast<PluginFx*> (fx))
                return pf->description().name;

            return tx (effectInfo (fx->kind()).name);
        }

        void openEffectEditor (Effect* fx, const juce::String& title)
        {
            if (fx == nullptr)
                return;

            const auto it = editorWindows.find (fx);

            if (it != editorWindows.end())
            {
                it->second->toFront (true);
                return;
            }

            auto closeFn = [safe = juce::Component::SafePointer<MainComponent> (this), fx]
            {
                juce::MessageManager::callAsync ([safe, fx]
                {
                    if (auto* self = safe.getComponent())
                        self->editorWindows.erase (fx);
                });
            };

            if (auto* pf = dynamic_cast<PluginFx*> (fx))
            {
                editorWindows[fx] = std::make_unique<PluginWindow> (title, pf->instance(), closeFn);
            }
            else if (effectInfo (fx->kind()).numParams > 0)
            {
                editorWindows[fx] = std::make_unique<BuiltinFxWindow> (title, fx, closeFn);
            }
            else
            {
                setStatus (tx ("Este sonido de batería no tiene ajustes."));
            }
        }

        void closeEditorFor (Effect* fx)
        {
            if (fx != nullptr)
                editorWindows.erase (fx);
        }

        void closeAllEditors() { editorWindows.clear(); }

        void openChannelEditor (int slot)
        {
            openEffectEditor (engine.getChannelInstrument (slot), project.channels[(size_t) slot].name);
        }

        void openPianoRoll (int slot)
        {
            selectChannel (slot);
            setPanelVisible (rollPanel, true);
        }

        void selectChannel (int slot)
        {
            project.selectedChannel = slot;
            engine.liveChannel.store (slot);
            rollContent.setChannel (slot);

            if (slot >= 0)
                rollPanel.setTitle ("Piano roll  -  " + project.channels[(size_t) slot].name);
        }

        //==============================================================================
        // Canales del channel rack
        void resetChannelState (int slot)
        {
            auto& cs = engine.channels[(size_t) slot];
            cs.gain.store (0.8f);
            cs.pan.store (0.0f);
            cs.mute.store (false);
            cs.insert.store (0);
        }

        int createBuiltinChannel (ChannelKind kind, int drumType)
        {
            const juce::String name = kind == ChannelKind::Synth ? tx ("Sintetizador") : tx (drums::name (drumType));
            const int slot = project.addChannel (kind, drumType, name);

            if (slot < 0)
            {
                setStatus (tx ("Se alcanzó el máximo de 100 canales."));
                return -1;
            }

            resetChannelState (slot);
            engine.setChannelInstrument (slot, createInstrument (kind == ChannelKind::Synth ? EffectKind::Synth : EffectKind::Drum,
                                                                 drumType, engine.sampleRate()));
            return slot;
        }

        void setBuiltinInstrument (int slot, ChannelKind kind, int drumType)
        {
            closeEditorFor (engine.getChannelInstrument (slot));
            auto& info = project.channels[(size_t) slot];
            info.kind = kind;
            info.drumType = drumType;
            info.pluginXml = {};
            info.pluginState = {};
            info.name = kind == ChannelKind::Synth ? tx ("Sintetizador") : tx (drums::name (drumType));
            engine.setChannelInstrument (slot, createInstrument (kind == ChannelKind::Synth ? EffectKind::Synth : EffectKind::Drum,
                                                                 drumType, engine.sampleRate()));
        }

        void createDefaultChannels()
        {
            createBuiltinChannel (ChannelKind::Drum, drums::Kick);
            createBuiltinChannel (ChannelKind::Drum, drums::Clap);
            createBuiltinChannel (ChannelKind::Drum, drums::HatClosed);
            createBuiltinChannel (ChannelKind::Drum, drums::Snare);
            selectChannel (0);
        }

        std::vector<juce::PluginDescription> pluginList (bool instruments) const
        {
            std::vector<juce::PluginDescription> v;

            for (const auto& d : plugins.known.getTypes())
                if (d.isInstrument == instruments)
                    v.push_back (d);

            std::sort (v.begin(), v.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
            {
                return a.name.compareIgnoreCase (b.name) < 0;
            });

            return v;
        }

        // Menú del «+» del channel rack. replaceSlot >= 0 cambia el instrumento de ese canal.
        void showAddChannelMenu (int replaceSlot)
        {
            juce::PopupMenu m, drumMenu, pluginMenu;
            const auto list = pluginList (true);

            m.addItem (1, tx ("Sintetizador TAPDAW"));

            for (int t = 0; t < drums::Count; ++t)
                drumMenu.addItem (10 + t, tx (drums::name (t)));

            m.addSubMenu (tx ("Batería"), drumMenu);

            if (list.empty())
            {
                m.addItem (2, tx ("Plugins: ninguno (Options > Plugins > Actualizar listado)"), false);
            }
            else
            {
                for (size_t i = 0; i < list.size(); ++i)
                    pluginMenu.addItem (1000 + (int) i, list[i].name + "   (" + list[i].pluginFormatName + ")");

                m.addSubMenu ("Plugins instalados", pluginMenu);
            }

            m.showMenuAsync (juce::PopupMenu::Options(),
                             [safe = juce::Component::SafePointer<MainComponent> (this), replaceSlot, list] (int result)
                             {
                                 auto* self = safe.getComponent();

                                 if (self == nullptr || result <= 0)
                                     return;

                                 if (result >= 1000)
                                 {
                                     self->addPluginChannel (list[(size_t) (result - 1000)], replaceSlot, {});
                                     return;
                                 }

                                 const ChannelKind kind = result == 1 ? ChannelKind::Synth : ChannelKind::Drum;
                                 const int drumType = result >= 10 ? result - 10 : 0;

                                 if (replaceSlot >= 0)
                                {
                                    self->setBuiltinInstrument (replaceSlot, kind, drumType);
                                }
                                 else
                                {
                                    const int slot = self->createBuiltinChannel (kind, drumType);

                                    if (slot >= 0)
                                        self->selectChannel (slot);
                                }
                             });
        }

        void addPluginChannel (const juce::PluginDescription& desc, int replaceSlot, const juce::String& state)
        {
            setStatus (tx ("Cargando ") + desc.name + "...");

            plugins.createInstance (desc, engine.sampleRate(),
                                    [safe = juce::Component::SafePointer<MainComponent> (this), desc, replaceSlot, state]
                                    (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
                                    {
                                        auto* self = safe.getComponent();

                                        if (self == nullptr)
                                            return;

                                        if (instance == nullptr)
                                            self->setStatus (tx ("No se pudo cargar ") + desc.name + ": " + error);
                                        else
                                            self->installPluginChannel (std::move (instance), desc, replaceSlot, state, -1);
                                    });
        }

        // fixedSlot >= 0: al abrir un proyecto, el canal ya existe en project.channels
        void installPluginChannel (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::PluginDescription& desc,
                                   int replaceSlot, const juce::String& state, int fixedSlot)
        {
            applyPluginState (*instance, state);

            int slot = fixedSlot >= 0 ? fixedSlot : replaceSlot;

            if (slot >= 0)
            {
                closeEditorFor (engine.getChannelInstrument (slot));
            }
            else
            {
                slot = project.addChannel (ChannelKind::External, 0, desc.name);

                if (slot < 0)
                {
                    setStatus (tx ("Se alcanzó el máximo de 100 canales."));
                    return;
                }

                resetChannelState (slot);
            }

            auto& info = project.channels[(size_t) slot];
            info.used = true;
            info.kind = ChannelKind::External;

            if (fixedSlot < 0)
                info.name = desc.name;

            if (auto xml = desc.createXml())
                info.pluginXml = xml->toString();

            auto fx = std::make_unique<PluginFx> (std::move (instance), desc);
            fx->prepare (engine.sampleRate());
            engine.setChannelInstrument (slot, std::move (fx));

            if (fixedSlot < 0)
            {
                selectChannel (slot);
                setStatus (desc.name + tx (" cargado. Haz clic en su nombre para abrirlo."));
            }
        }

        static void applyPluginState (juce::AudioPluginInstance& p, const juce::String& base64)
        {
            if (base64.isEmpty())
                return;

            juce::MemoryBlock mb;

            if (mb.fromBase64Encoding (base64) && mb.getSize() > 0)
                p.setStateInformation (mb.getData(), (int) mb.getSize());
        }

        void removeChannel (int slot)
        {
            closeEditorFor (engine.getChannelInstrument (slot));
            engine.setChannelInstrument (slot, nullptr);
            project.removeChannel (slot);
            publishProject (project, engine);

            if (project.selectedChannel < 0)
            {
                engine.liveChannel.store (-1);
                rollContent.setChannel (-1);
            }
        }

        //==============================================================================
        // Efectos del mezclador
        void showEffectMenu (int insert, int pos)
        {
            juce::PopupMenu m, builtin, ext;
            const auto list = pluginList (false);

            for (int k = (int) EffectKind::Filter; k <= (int) EffectKind::Chorus; ++k)
                builtin.addItem (10 + k, tx (effectInfo ((EffectKind) k).name));

            m.addSubMenu ("Efectos TAPDAW", builtin);

            if (list.empty())
            {
                m.addItem (2, tx ("Plugins: ninguno (Options > Plugins > Actualizar listado)"), false);
            }
            else
            {
                for (size_t i = 0; i < list.size(); ++i)
                    ext.addItem (1000 + (int) i, list[i].name + "   (" + list[i].pluginFormatName + ")");

                m.addSubMenu ("Plugins instalados", ext);
            }

            if (engine.getEffect (insert, pos) != nullptr)
            {
                m.addSeparator();
                m.addItem (3, "Quitar");
            }

            m.showMenuAsync (juce::PopupMenu::Options(),
                             [safe = juce::Component::SafePointer<MainComponent> (this), insert, pos, list] (int result)
                             {
                                 auto* self = safe.getComponent();

                                 if (self == nullptr || result <= 0)
                                     return;

                                 if (result == 3)
                                     self->removeEffect (insert, pos);
                                 else if (result >= 1000)
                                     self->addPluginEffect (list[(size_t) (result - 1000)], insert, pos, {});
                                 else if (result >= 10)
                                     self->setBuiltinEffect (insert, pos, (EffectKind) (result - 10));
                             });
        }

        void setBuiltinEffect (int insert, int pos, EffectKind kind)
        {
            closeEditorFor (engine.getEffect (insert, pos));
            engine.setEffect (insert, pos, kind);

            if (FxSlot* s = engine.slotAt (insert, pos))
                s->bypass.store (false);

            mixerContent.effectsChanged();
        }

        void removeEffect (int insert, int pos)
        {
            closeEditorFor (engine.getEffect (insert, pos));
            engine.setEffect (insert, pos, EffectKind::None);
            mixerContent.effectsChanged();
        }

        void addPluginEffect (const juce::PluginDescription& desc, int insert, int pos, const juce::String& state)
        {
            setStatus (tx ("Cargando ") + desc.name + "...");

            plugins.createInstance (desc, engine.sampleRate(),
                                    [safe = juce::Component::SafePointer<MainComponent> (this), desc, insert, pos, state]
                                    (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
                                    {
                                        auto* self = safe.getComponent();

                                        if (self == nullptr)
                                            return;

                                        if (instance == nullptr)
                                        {
                                            self->setStatus (tx ("No se pudo cargar ") + desc.name + ": " + error);
                                            return;
                                        }

                                        applyPluginState (*instance, state);
                                        self->closeEditorFor (self->engine.getEffect (insert, pos));

                                        auto fx = std::make_unique<PluginFx> (std::move (instance), desc);
                                        fx->prepare (self->engine.sampleRate());
                                        self->engine.setEffect (insert, pos, std::move (fx));

                                        if (FxSlot* s = self->engine.slotAt (insert, pos))
                                            s->bypass.store (false);

                                        self->mixerContent.effectsChanged();
                                        self->setStatus (desc.name + " cargado.");
                                    });
        }

        //==============================================================================
        // Options
        void showOptionsMenu()
        {
            juce::PopupMenu m;
            m.addItem (1, "Plugins...");
            m.addItem (2, tx ("Audio (interfaz y controlador)..."));

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&transport.optionsAnchor()),
                             [safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
                             {
                                 auto* self = safe.getComponent();

                                 if (self == nullptr)
                                     return;

                                 if (result == 1)       self->showPluginsWindow();
                                 else if (result == 2)  self->showAudioWindow();
                             });
        }

        void showPluginsWindow()
        {
            if (pluginsWindow != nullptr)
            {
                pluginsWindow->toFront (true);
                return;
            }

            pluginsWindow = std::make_unique<PluginsWindow> (plugins, [safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                juce::MessageManager::callAsync ([safe]
                {
                    if (auto* self = safe.getComponent())
                        self->pluginsWindow.reset();
                });
            });
        }

        void showAudioWindow()
        {
            if (audioWindow != nullptr)
            {
                audioWindow->toFront (true);
                return;
            }

            audioWindow = std::make_unique<AudioSettingsWindow> (engine, [safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                juce::MessageManager::callAsync ([safe]
                {
                    if (auto* self = safe.getComponent())
                    {
                        self->engine.saveAudioSettings();
                        self->audioWindow.reset();
                    }
                });
            });
        }

        //==============================================================================
        // Transporte y grabación
        void stopAll()
        {
            if (engine.isRecording())
                finishRecording();

            engine.stopAndRewind();
            playlist.scrollToStart();
        }

        void toggleRecord()
        {
            if (engine.isRecording())
            {
                finishRecording();
                return;
            }

            int track = -1;

            for (int t = 0; t < project.numTracks; ++t)
                if (engine.tracks[(size_t) t].armed.load())
                {
                    track = t;
                    break;
                }

            if (track < 0)
            {
                setStatus (tx ("Arma una pista con el botón rojo ● de su cabecera y vuelve a pulsar grabar."));
                return;
            }

            if (engine.numInputs.load() <= 0)
            {
                setStatus (tx ("No hay entrada de audio activa. Revisa Options > Audio > Interfaz."));
                return;
            }

            if (! engine.prepareRecording (600.0))
            {
                setStatus (tx ("No hay memoria suficiente para grabar."));
                return;
            }

            recordTrack = track;
            engine.startRecording();

            if (! engine.isPlaying())
                engine.togglePlay();

            setStatus (tx ("Grabando en la pista ") + juce::String (track + 1) + tx (". Pulsa Stop para terminar."));
        }

        void finishRecording()
        {
            int64_t startPos = 0, frames = 0;
            std::vector<int16_t> data = engine.stopRecording (startPos, frames);
            engine.playing.store (false);

            // Lo que entra por la interfaz llega con retraso (latencia de entrada + salida): se recorta del principio.
            const int64_t skip = std::min<int64_t> ((int64_t) engine.deviceLatencySamples(), std::max<int64_t> (0, frames - 1));
            const int64_t kept = frames - skip;

            if (kept < 512 || recordTrack < 0)
            {
                setStatus (tx ("La grabación está vacía."));
                return;
            }

            auto s = std::make_unique<Sample>();
            s->rate = engine.sampleRate();
            s->frames = kept;
            s->pcm.assign (data.begin() + (std::ptrdiff_t) (skip * 2), data.end());
            SampleLibrary::buildPeaks (*s);

            const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                 .getChildFile ("TAPDAW").getChildFile ("Grabaciones");
            dir.createDirectory();

            const juce::String stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S");
            s->file = dir.getChildFile ("Grabacion_" + stamp + ".wav");
            s->name = "Grabacion " + juce::Time::getCurrentTime().formatted ("%H:%M:%S");

            const auto bytes = wav::encode16 (s->pcm.data(), s->frames, 2, (int) std::lround (s->rate));
            const bool saved = s->file.replaceWithData (bytes.data(), bytes.size());

            const double beat = (double) startPos / engine.samplesPerBeat();
            const Sample* adopted = library.adopt (std::move (s));
            project.add (recordTrack, beat, adopted);
            publishProject (project, engine);

            setStatus (saved ? tx ("Grabación guardada en: ") + adopted->file.getFullPathName()
                             : tx ("Grabación añadida (no se pudo guardar el archivo WAV)."));
        }

        //==============================================================================
        // Estado del motor
        void resetEngineState()
        {
            engine.stopAndRewind();
            closeAllEditors();

            for (int c = 0; c < kMaxChannels; ++c)
            {
                engine.setChannelInstrument (c, nullptr);
                resetChannelState (c);
            }

            for (int i = 0; i < kNumInserts; ++i)
            {
                auto& ins = engine.inserts[(size_t) i];
                ins.gain.store (0.8f);
                ins.pan.store (0.0f);
                ins.mute.store (false);
                ins.solo.store (false);
                engine.resetEffectOrder (i);

                for (int pos = 0; pos < kNumFxSlots; ++pos)
                {
                    engine.setEffect (i, pos, EffectKind::None);

                    if (FxSlot* slot = engine.slotAt (i, pos))
                        slot->bypass.store (false);
                }
            }

            for (auto& t : engine.tracks)
            {
                t.mute.store (false);
                t.solo.store (false);
                t.armed.store (false);
                t.insert.store (0);
            }

            engine.bpm.store (120.0);
            engine.metronome.store (false);
            engine.liveChannel.store (-1);
        }

        void refreshAllViews()
        {
            transport.syncFromEngine();
            playlist.syncAll();
            playlist.scrollToStart();
            mixerContent.refreshAll();
            rackContent.refreshPatternBox();
            rollContent.setChannel (project.selectedChannel);
        }

        void newProject()
        {
            resetEngineState();
            project.reset();
            createDefaultChannels();
            currentFile = juce::File();
            refreshAllViews();
            setStatus ("Proyecto nuevo.");
        }

        //==============================================================================
        // Guardar
        void saveProject()
        {
            if (currentFile != juce::File())
            {
                writeProject (currentFile);
                return;
            }

            chooser = std::make_unique<juce::FileChooser> (tx ("Guardar proyecto"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                               .getChildFile ("Proyecto.tapdaw"),
                                                           "*.tapdaw");

            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
                                  {
                                      auto* self = safe.getComponent();
                                      auto f = fc.getResult();

                                      if (self == nullptr || f == juce::File())
                                          return;

                                      self->writeProject (f.withFileExtension ("tapdaw"));
                                  });
        }

        void writeEffect (juce::XmlElement& parent, int insert, int pos)
        {
            Effect* fx = engine.getEffect (insert, pos);
            FxSlot* sl = engine.slotAt (insert, pos);

            if (fx == nullptr || sl == nullptr)
                return;

            auto* e = parent.createNewChildElement ("Fx");
            e->setAttribute ("pos", pos);
            e->setAttribute ("kind", (int) fx->kind());
            e->setAttribute ("bypass", sl->bypass.load() ? 1 : 0);

            if (auto* pf = dynamic_cast<PluginFx*> (fx))
            {
                writePluginInfo (*e, *pf);
            }
            else
            {
                const int n = effectInfo (fx->kind()).numParams;

                for (int i = 0; i < n; ++i)
                    e->setAttribute ("p" + juce::String (i), (double) fx->get (i));
            }
        }

        static void writePluginInfo (juce::XmlElement& e, PluginFx& pf)
        {
            if (auto d = pf.description().createXml())
                e.addChildElement (d.release());

            juce::MemoryBlock mb;
            pf.instance().getStateInformation (mb);
            e.setAttribute ("state", mb.toBase64Encoding());
        }

        void writeProject (const juce::File& f)
        {
            juce::XmlElement root ("TAPDAWPROJECT");
            root.setAttribute ("version", 3);
            root.setAttribute ("bpm", engine.bpm.load());
            root.setAttribute ("numTracks", project.numTracks);
            root.setAttribute ("currentPattern", project.currentPattern);

            for (int i = 0; i < kNumInserts; ++i)
            {
                const auto& st = engine.inserts[(size_t) i];
                const auto& info = project.inserts[(size_t) i];
                auto* e = root.createNewChildElement ("Insert");
                e->setAttribute ("index", i);
                e->setAttribute ("name", info.name);
                e->setAttribute ("colour", (int) info.colour);
                e->setAttribute ("gain", (double) st.gain.load());
                e->setAttribute ("pan", (double) st.pan.load());
                e->setAttribute ("mute", st.mute.load() ? 1 : 0);
                e->setAttribute ("solo", st.solo.load() ? 1 : 0);

                for (int pos = 0; pos < kNumFxSlots; ++pos)
                    writeEffect (*e, i, pos);
            }

            for (int i = 0; i < project.numTracks; ++i)
            {
                const auto& ts = engine.tracks[(size_t) i];
                auto* t = root.createNewChildElement ("Track");
                t->setAttribute ("index", i);
                t->setAttribute ("name", project.tracks[(size_t) i].name);
                t->setAttribute ("colour", (int) project.tracks[(size_t) i].colour);
                t->setAttribute ("mute", ts.mute.load() ? 1 : 0);
                t->setAttribute ("solo", ts.solo.load() ? 1 : 0);
                t->setAttribute ("insert", ts.insert.load());
            }

            for (int slot = 0; slot < kMaxChannels; ++slot)
            {
                const auto& info = project.channels[(size_t) slot];

                if (! info.used)
                    continue;

                const auto& cs = engine.channels[(size_t) slot];
                auto* c = root.createNewChildElement ("Channel");
                c->setAttribute ("slot", slot);
                c->setAttribute ("name", info.name);
                c->setAttribute ("kind", (int) info.kind);
                c->setAttribute ("drum", info.drumType);
                c->setAttribute ("insert", cs.insert.load());
                c->setAttribute ("gain", (double) cs.gain.load());
                c->setAttribute ("pan", (double) cs.pan.load());
                c->setAttribute ("mute", cs.mute.load() ? 1 : 0);

                Effect* inst = engine.getChannelInstrument (slot);

                if (auto* pf = dynamic_cast<PluginFx*> (inst))
                {
                    writePluginInfo (*c, *pf);
                }
                else if (inst != nullptr)
                {
                    const int n = effectInfo (inst->kind()).numParams;

                    for (int i = 0; i < n; ++i)
                        c->setAttribute ("p" + juce::String (i), (double) inst->get (i));
                }
            }

            for (const auto& p : project.patterns)
            {
                auto* pe = root.createNewChildElement ("Pattern");
                pe->setAttribute ("id", p.id);
                pe->setAttribute ("name", p.name);
                pe->setAttribute ("length", p.lengthBeats);

                for (const auto& n : p.notes)
                {
                    auto* ne = pe->createNewChildElement ("Note");
                    ne->setAttribute ("pitch", n.pitch);
                    ne->setAttribute ("start", n.start);
                    ne->setAttribute ("len", n.length);
                    ne->setAttribute ("vel", n.velocity);
                    ne->setAttribute ("ch", n.channel);
                }
            }

            for (const auto& c : project.clips)
            {
                if (c.isPattern())
                {
                    auto* e = root.createNewChildElement ("PatternClip");
                    e->setAttribute ("pattern", c.pattern);
                    e->setAttribute ("track", c.track);
                    e->setAttribute ("beat", c.startBeat);
                    e->setAttribute ("length", c.lengthBeats);
                }
                else if (c.sample != nullptr)
                {
                    auto* e = root.createNewChildElement ("Clip");
                    e->setAttribute ("file", c.sample->file.getFullPathName());
                    e->setAttribute ("track", c.track);
                    e->setAttribute ("beat", c.startBeat);
                }
            }

            if (root.writeTo (f))
            {
                currentFile = f;
                setStatus ("Guardado: " + f.getFullPathName());
            }
            else
            {
                setStatus ("No se pudo guardar el archivo.");
            }
        }

        //==============================================================================
        // Abrir
        void openProject()
        {
            chooser = std::make_unique<juce::FileChooser> (tx ("Abrir proyecto"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                           "*.tapdaw");

            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
                                  {
                                      auto* self = safe.getComponent();
                                      auto f = fc.getResult();

                                      if (self == nullptr || ! f.existsAsFile())
                                          return;

                                      self->readProject (f);
                                  });
        }

        void readEffect (const juce::XmlElement& e, int insert)
        {
            const int pos = e.getIntAttribute ("pos", -1);
            const int kind = e.getIntAttribute ("kind", 0);

            if (pos < 0 || pos >= kNumFxSlots || kind <= 0 || kind >= (int) EffectKind::Count)
                return;

            const bool bypass = e.getIntAttribute ("bypass", 0) != 0;

            if (kind == (int) EffectKind::External)
            {
                if (auto* de = e.getChildByName ("PLUGIN"))
                {
                    juce::PluginDescription desc;

                    if (desc.loadFromXml (*de))
                    {
                        addPluginEffect (desc, insert, pos, e.getStringAttribute ("state"));

                        if (FxSlot* s = engine.slotAt (insert, pos))
                            s->bypass.store (bypass);
                    }
                }

                return;
            }

            if (! isBuiltinEffect ((EffectKind) kind))
                return;

            Effect* fx = engine.setEffect (insert, pos, (EffectKind) kind);

            if (fx == nullptr)
                return;

            const auto& info = effectInfo (fx->kind());

            for (int i = 0; i < info.numParams; ++i)
                fx->set (i, (float) e.getDoubleAttribute ("p" + juce::String (i), (double) info.defaults[i]));

            if (FxSlot* s = engine.slotAt (insert, pos))
                s->bypass.store (bypass);
        }

        void readChannel (const juce::XmlElement& e)
        {
            const int slot = e.getIntAttribute ("slot", -1);

            if (slot < 0 || slot >= kMaxChannels)
                return;

            auto& info = project.channels[(size_t) slot];
            info = ChannelInfo();
            info.used = true;
            info.name = e.getStringAttribute ("name", "Canal");
            info.kind = (ChannelKind) juce::jlimit (0, 2, e.getIntAttribute ("kind", 0));
            info.drumType = juce::jlimit (0, drums::Count - 1, e.getIntAttribute ("drum", 0));

            auto& cs = engine.channels[(size_t) slot];
            cs.insert.store (juce::jlimit (0, kMaxInserts, e.getIntAttribute ("insert", 0)));
            cs.gain.store ((float) e.getDoubleAttribute ("gain", 0.8));
            cs.pan.store ((float) e.getDoubleAttribute ("pan", 0.0));
            cs.mute.store (e.getIntAttribute ("mute", 0) != 0);

            if (info.kind == ChannelKind::External)
            {
                if (auto* de = e.getChildByName ("PLUGIN"))
                {
                    juce::PluginDescription desc;

                    if (desc.loadFromXml (*de))
                    {
                        const juce::String state = e.getStringAttribute ("state");
                        plugins.createInstance (desc, engine.sampleRate(),
                                                [safe = juce::Component::SafePointer<MainComponent> (this), desc, slot, state]
                                                (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
                                                {
                                                    auto* self = safe.getComponent();

                                                    if (self == nullptr)
                                                        return;

                                                    if (instance == nullptr)
                                                        self->setStatus (tx ("No se pudo cargar ") + desc.name + ": " + error);
                                                    else
                                                        self->installPluginChannel (std::move (instance), desc, -1, state, slot);
                                                });
                    }
                }
            }
            else
            {
                auto fx = createInstrument (info.kind == ChannelKind::Synth ? EffectKind::Synth : EffectKind::Drum,
                                            info.drumType, engine.sampleRate());

                if (fx != nullptr)
                {
                    const int n = effectInfo (fx->kind()).numParams;

                    for (int i = 0; i < n; ++i)
                        fx->set (i, (float) e.getDoubleAttribute ("p" + juce::String (i), (double) effectInfo (fx->kind()).defaults[i]));

                    engine.setChannelInstrument (slot, std::move (fx));
                }
            }
        }

        void readProject (const juce::File& f)
        {
            auto xml = juce::parseXML (f);

            if (xml == nullptr || ! xml->hasTagName ("TAPDAWPROJECT") || xml->getIntAttribute ("version", 0) < 3)
            {
                setStatus (tx ("El archivo no es un proyecto válido de esta versión."));
                return;
            }

            resetEngineState();
            project.reset();
            project.patterns.clear();

            engine.bpm.store (juce::jlimit (40.0, 300.0, xml->getDoubleAttribute ("bpm", 120.0)));
            project.numTracks = juce::jlimit (1, kMaxTracks, xml->getIntAttribute ("numTracks", 1));
            project.currentPattern = xml->getIntAttribute ("currentPattern", -1);

            // 1.ª pasada: inserts, pistas, canales y patrones
            for (auto* e = xml->getFirstChildElement(); e != nullptr; e = e->getNextElement())
            {
                if (e->hasTagName ("Insert"))
                {
                    const int i = e->getIntAttribute ("index", -1);

                    if (i < 0 || i >= kNumInserts)
                        continue;

                    auto& st = engine.inserts[(size_t) i];
                    auto& info = project.inserts[(size_t) i];
                    info.name = e->getStringAttribute ("name", info.name);
                    info.colour = (juce::uint32) e->getIntAttribute ("colour", 0);
                    st.gain.store ((float) e->getDoubleAttribute ("gain", 0.8));
                    st.pan.store ((float) e->getDoubleAttribute ("pan", 0.0));
                    st.mute.store (e->getIntAttribute ("mute", 0) != 0);
                    st.solo.store (e->getIntAttribute ("solo", 0) != 0);

                    for (auto* fe = e->getFirstChildElement(); fe != nullptr; fe = fe->getNextElement())
                        if (fe->hasTagName ("Fx"))
                            readEffect (*fe, i);
                }
                else if (e->hasTagName ("Track"))
                {
                    const int i = e->getIntAttribute ("index", -1);

                    if (i < 0 || i >= kMaxTracks)
                        continue;

                    project.tracks[(size_t) i].name = e->getStringAttribute ("name", "Pista " + juce::String (i + 1));
                    project.tracks[(size_t) i].colour = (juce::uint32) e->getIntAttribute ("colour", 0);
                    engine.tracks[(size_t) i].mute.store (e->getIntAttribute ("mute", 0) != 0);
                    engine.tracks[(size_t) i].solo.store (e->getIntAttribute ("solo", 0) != 0);
                    engine.tracks[(size_t) i].insert.store (juce::jlimit (0, kMaxInserts, e->getIntAttribute ("insert", 0)));
                }
                else if (e->hasTagName ("Channel"))
                {
                    readChannel (*e);
                }
                else if (e->hasTagName ("Pattern"))
                {
                    Pattern p;
                    p.id = e->getIntAttribute ("id", 0);
                    p.name = e->getStringAttribute ("name", "Patron");
                    p.lengthBeats = juce::jlimit (4.0, 64.0, e->getDoubleAttribute ("length", 4.0));

                    for (auto* ne = e->getFirstChildElement(); ne != nullptr; ne = ne->getNextElement())
                    {
                        if (! ne->hasTagName ("Note"))
                            continue;

                        Note n;
                        n.pitch = juce::jlimit (0, 127, ne->getIntAttribute ("pitch", 60));
                        n.start = ne->getDoubleAttribute ("start", 0.0);
                        n.length = std::max (0.0625, ne->getDoubleAttribute ("len", 0.25));
                        n.velocity = juce::jlimit (1, 127, ne->getIntAttribute ("vel", 100));
                        n.channel = juce::jlimit (0, kMaxChannels - 1, ne->getIntAttribute ("ch", 0));
                        p.notes.push_back (n);
                    }

                    project.addPatternRaw (p);
                }
            }

            if (project.patterns.empty())
                project.currentPattern = project.newPattern();
            else if (project.findPattern (project.currentPattern) == nullptr)
                project.currentPattern = project.patterns.front().id;

            // 2.ª pasada: clips
            int missing = 0;

            for (auto* e = xml->getFirstChildElement(); e != nullptr; e = e->getNextElement())
            {
                if (e->hasTagName ("Clip"))
                {
                    juce::String err;
                    const Sample* s = library.get (juce::File (e->getStringAttribute ("file")), err);

                    if (s != nullptr)
                        project.add (e->getIntAttribute ("track", 0), e->getDoubleAttribute ("beat", 0.0), s);
                    else
                        ++missing;
                }
                else if (e->hasTagName ("PatternClip"))
                {
                    const int patId = e->getIntAttribute ("pattern", -1);

                    if (project.findPattern (patId) != nullptr)
                        project.addPatternClip (e->getIntAttribute ("track", 0), e->getDoubleAttribute ("beat", 0.0),
                                                e->getDoubleAttribute ("length", 4.0), patId);
                }
            }

            project.numTracks = std::max (project.numTracks, project.maxUsedTrack() + 1);
            currentFile = f;

            for (int i = 0; i < kMaxChannels; ++i)
                if (project.channels[(size_t) i].used)
                {
                    project.selectedChannel = i;
                    break;
                }

            engine.liveChannel.store (project.selectedChannel);
            refreshAllViews();

            setStatus (missing == 0 ? "Abierto: " + f.getFileName()
                                    : "Abierto: " + f.getFileName() + "  (" + juce::String (missing) + " samples no encontrados)");
        }

        //==============================================================================
        SampleLibrary library;     // se declara primero: se destruye el último
        Project project;
        AudioEngine engine;
        PluginManager plugins;

        TransportBar transport;
        BrowserPanel browser;
        PlaylistView playlist;
        ChannelRackPanel rackContent;
        PianoRollPanel rollContent;
        MixerPanel mixerContent;
        FloatingPanel rackPanel, rollPanel, mixerPanel;
        juce::Label status;
        juce::TooltipWindow tooltips;

        std::map<Effect*, std::unique_ptr<juce::DocumentWindow>> editorWindows;
        std::unique_ptr<PluginsWindow> pluginsWindow;
        std::unique_ptr<AudioSettingsWindow> audioWindow;

        std::array<std::unique_ptr<Sample>, 3> previewRing;
        int previewIdx = 0;
        int recordTrack = -1;

        std::unique_ptr<juce::FileChooser> chooser;
        juce::File currentFile;

        bool focusTaken = false;
        int infoCounter = 0;
    };
}
