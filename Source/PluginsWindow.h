// TAPDAW - por TAPELAB
// Ventana «Plugins»: lista de plugins instalados y botón para actualizar el listado.
// Los plugins que aparecen por primera vez en el último escaneo se marcan en amarillo.
#pragma once

#include "Common.h"
#include "Theme.h"
#include "PluginHost.h"

namespace tap
{
    class PluginsContent : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::Timer
    {
    public:
        explicit PluginsContent (PluginManager& pm)
            : manager (pm), list ("plugins", this)
        {
            title.setText ("Plugins instalados", juce::dontSendNotification);
            title.setColour (juce::Label::textColourId, theme::text);
            title.setFont (title.getFont().withHeight (16.0f).boldened());
            addAndMakeVisible (title);

            updateBtn.setButtonText ("Actualizar listado");
            updateBtn.onClick = [this]
            {
                manager.startScan();
                refresh();
            };
            addAndMakeVisible (updateBtn);

            status.setColour (juce::Label::textColourId, theme::textDim);
            addAndMakeVisible (status);

            list.setRowHeight (40);
            list.setColour (juce::ListBox::backgroundColourId, theme::bg);
            addAndMakeVisible (list);

            refresh();
            startTimer (250);
        }

        void refresh()
        {
            rows.clear();

            for (const auto& d : manager.known.getTypes())
                rows.push_back (d);

            std::sort (rows.begin(), rows.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
            {
                return a.name.compareIgnoreCase (b.name) < 0;
            });

            list.updateContent();
            list.repaint();
            updateStatus();
        }

        void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            auto top = r.removeFromTop (32);
            updateBtn.setBounds (top.removeFromRight (160));
            title.setBounds (top);
            r.removeFromTop (4);
            status.setBounds (r.removeFromTop (22));
            r.removeFromTop (6);
            list.setBounds (r);
        }

    private:
        void updateStatus()
        {
            juce::String s;

            if (manager.isScanning())
                s = tx ("Escaneando: ") + manager.currentScanName();
            else if (rows.empty())
                s = tx ("No hay plugins en la lista. Pulsa «Actualizar listado» para buscarlos (VST3).");
            else
                s = juce::String ((int) rows.size()) + " plugins" + (manager.newIds.empty() ? juce::String()
                    : "  -  " + juce::String ((int) manager.newIds.size()) + tx (" nuevos (en amarillo)"));

            if (status.getText() != s)
                status.setText (s, juce::dontSendNotification);

            updateBtn.setEnabled (! manager.isScanning());
        }

        void timerCallback() override
        {
            const bool scanning = manager.isScanning();

            if (scanning != wasScanning)
            {
                wasScanning = scanning;
                refresh();
            }
            else
            {
                updateStatus();
            }
        }

        int getNumRows() override { return (int) rows.size(); }

        void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
        {
            if (row < 0 || row >= (int) rows.size())
                return;

            const auto& d = rows[(size_t) row];
            const bool isNew = manager.newIds.count (d.createIdentifierString()) > 0;
            const juce::Colour yellow (0xffffd23f);

            g.setColour (selected ? theme::panelHi : (row % 2 == 0 ? theme::bg : theme::lane));
            g.fillRect (0, 0, width, height);

            if (isNew)
            {
                g.setColour (yellow.withAlpha (0.16f));
                g.fillRect (0, 0, width, height);
                g.setColour (yellow);
                g.fillRect (0, 0, 4, height);
            }

            g.setColour (isNew ? yellow : theme::text);
            g.setFont (g.getCurrentFont().withHeight (14.0f).boldened());
            g.drawText (d.name, 14, 3, width - 28, 18, juce::Justification::centredLeft, true);

            g.setColour (isNew ? yellow.withAlpha (0.8f) : theme::textDim);
            g.setFont (11.5f);
            g.drawText (d.manufacturerName + "  -  " + d.pluginFormatName + "  -  " + (d.isInstrument ? juce::String ("Instrumento") : juce::String ("Efecto")),
                        14, 21, width - 28, 16, juce::Justification::centredLeft, true);
        }

        PluginManager& manager;
        juce::Label title, status;
        juce::TextButton updateBtn;
        juce::ListBox list;
        std::vector<juce::PluginDescription> rows;
        bool wasScanning = false;
    };

    class PluginsWindow : public juce::DocumentWindow
    {
    public:
        PluginsWindow (PluginManager& pm, std::function<void()> closed)
            : juce::DocumentWindow ("Plugins - TAPDAW", theme::panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
              onClose (std::move (closed))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new PluginsContent (pm), false);
            setResizable (true, false);
            setResizeLimits (420, 320, 1200, 1000);
            centreWithSize (600, 520);
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            if (onClose)
                onClose();
        }

    private:
        std::function<void()> onClose;
    };
}
