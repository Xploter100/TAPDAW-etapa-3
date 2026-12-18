// TAPDAW - por TAPELAB
// Punto de entrada: pantalla de inicio (disco de vinilo girando + sonido de inicio) y ventana principal.

#include "Common.h"
#include "Theme.h"
#include "VinylLogo.h"
#include "MainComponent.h"

#include <BinaryData.h>      // el sonido de inicio va dentro del programa (Assets/startup.wav)

//==============================================================================
// Sonido de inicio: suena UNA sola vez mientras se ve el disco.
// Usa su propio dispositivo de audio, que se cierra antes de abrir la ventana principal.
class StartupSound
{
public:
    StartupSound()
    {
        formats.registerBasicFormats();

        auto stream = std::make_unique<juce::MemoryInputStream> (BinaryData::startup_wav, (size_t) BinaryData::startup_wavSize, false);
        reader.reset (formats.createReaderFor (std::move (stream)));

        if (reader == nullptr)
            return;

        source = std::make_unique<juce::AudioFormatReaderSource> (reader.get(), false);
        source->setLooping (false);
        player.setSource (source.get());

        deviceManager.initialise (0, 2, nullptr, true);
        deviceManager.addAudioCallback (&player);
    }

    ~StartupSound()
    {
        deviceManager.removeAudioCallback (&player);
        player.setSource (nullptr);
    }

private:
    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formats;
    std::unique_ptr<juce::AudioFormatReader> reader;
    std::unique_ptr<juce::AudioFormatReaderSource> source;
    juce::AudioSourcePlayer player;
};

//==============================================================================
// Pantalla de inicio: solo el disco, sin fondo. Gira rápido a la derecha y luego
// despacio a la izquierda, en bucle, mientras carga el programa.
class SplashDisc : public juce::Component,
                   private juce::Timer
{
public:
    SplashDisc()
    {
        setOpaque (false);
        setInterceptsMouseClicks (false, false);
        setSize (kSize, kSize);

        addToDesktop (juce::ComponentPeer::windowIsTemporary
                      | juce::ComponentPeer::windowIgnoresMouseClicks
                      | juce::ComponentPeer::windowIsSemiTransparent);
        centreWithSize (kSize, kSize);
        setAlwaysOnTop (true);
        setVisible (true);

        lastMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    void paint (juce::Graphics& g) override
    {
        tap::drawVinyl (g, getLocalBounds().toFloat().reduced (10.0f), angle);
    }

private:
    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float dt = (float) juce::jlimit (0.0, 0.1, (now - lastMs) * 0.001);
        lastMs = now;

        clock = std::fmod (clock + dt, kCycle);

        // Velocidad angular objetivo (rad/s): + = derecha, - = izquierda
        const float target = clock < kFastTime ? 13.0f : -2.4f;
        velocity += (target - velocity) * std::min (1.0f, dt * 7.0f);   // cambio suave
        angle += velocity * dt;

        repaint();
    }

    static constexpr int kSize = 280;
    static constexpr float kCycle = 2.6f;       // segundos por vuelta del bucle
    static constexpr float kFastTime = 1.0f;    // segundos girando rápido a la derecha

    double lastMs = 0.0;
    float clock = 0.0f, velocity = 0.0f, angle = 0.0f;
};

//==============================================================================
class TAPDAWApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return "TAPDAW"; }
    const juce::String getApplicationVersion() override    { return "0.3.0"; }
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

        // Primero se enseña el disco (con su sonido); la ventana principal se abre cuando el sonido ya terminó.
        splash = std::make_unique<SplashDisc>();
        startupSound = std::make_unique<StartupSound>();

        juce::Timer::callAfterDelay (3300, []
        {
            if (auto* app = dynamic_cast<TAPDAWApplication*> (juce::JUCEApplication::getInstance()))
                app->openMainWindow();
        });
    }

    void shutdown() override
    {
        startupSound = nullptr;
        splash = nullptr;
        mainWindow = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : juce::DocumentWindow (name, tap::theme::bg, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new tap::MainComponent(), false);
            setResizable (true, true);

            // El tamaño se adapta a la pantalla: así la barra de título (cerrar, maximizar,
            // minimizar) siempre queda a la vista, incluso con la ventana maximizada.
            const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            const juce::Rectangle<int> area = display != nullptr ? display->userArea
                                                                 : juce::Rectangle<int> (0, 0, 1280, 720);

            const int w = std::max (640, std::min (1280, area.getWidth() - 40));
            const int h = std::max (480, std::min (780, area.getHeight() - 60));

            setResizeLimits (std::min (1100, w), std::min (620, h), area.getWidth(), area.getHeight());

            if (auto* constrainer = getConstrainer())
                constrainer->setMinimumOnscreenAmounts (0x10000, 0x10000, 0x10000, 0x10000);

            centreWithSize (w, h);
            setVisible (true);

            // Icono de la ventana y de la barra de tareas: el disco de vinilo
            if (auto* peer = getPeer())
                peer->setIcon (tap::makeVinylIcon (256));
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

    void openMainWindow()
    {
        if (mainWindow != nullptr)
            return;

        startupSound = nullptr;     // se cierra el dispositivo del sonido de inicio antes de abrir el del programa
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
        splash = nullptr;
    }

private:
    tap::TapLookAndFeel lookAndFeel;
    std::unique_ptr<SplashDisc> splash;
    std::unique_ptr<StartupSound> startupSound;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (TAPDAWApplication)
