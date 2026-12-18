// TAPDAW - por TAPELAB
// Cuadro emergente para cambiar el nombre de algo (canal, insert...).
#pragma once

#include "Common.h"
#include "Theme.h"

namespace tap
{
    class RenameBox : public juce::Component
    {
    public:
        RenameBox (const juce::String& current, std::function<void (const juce::String&)> applyFn)
            : apply (std::move (applyFn))
        {
            editor.setText (current, false);
            editor.setColour (juce::TextEditor::backgroundColourId, theme::bg);
            editor.setColour (juce::TextEditor::textColourId, theme::text);
            editor.setColour (juce::TextEditor::outlineColourId, theme::line);
            editor.setMultiLine (false);
            editor.onReturnKey = [this]
            {
                const juce::String t = editor.getText().trim();

                if (t.isNotEmpty() && apply)
                    apply (t);

                close();
            };
            editor.onEscapeKey = [this] { close(); };
            addAndMakeVisible (editor);
            setSize (230, 38);
        }

        void resized() override { editor.setBounds (getLocalBounds().reduced (6)); }

        void visibilityChanged() override
        {
            editor.grabKeyboardFocus();
            editor.selectAll();
        }

        // Muestra el cuadro junto al componente indicado.
        static void showFor (juce::Component& target, const juce::String& current,
                             std::function<void (const juce::String&)> applyFn)
        {
            auto box = std::make_unique<RenameBox> (current, std::move (applyFn));
            juce::CallOutBox::launchAsynchronously (std::move (box), target.getScreenBounds(), nullptr);
        }

    private:
        void close()
        {
            if (auto* cob = findParentComponentOfClass<juce::CallOutBox>())
                cob->dismiss();
        }

        juce::TextEditor editor;
        std::function<void (const juce::String&)> apply;
    };
}
