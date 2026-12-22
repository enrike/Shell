// Shell — editor: top bar, field, right panel, help, toasts, keys and files.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "ui/TopBar.h"
#include "ui/FieldComponent.h"
#include "ui/InspectorComponent.h"
#include "ui/HelpOverlay.h"
#include "ixi/ui/Toast.h"
#include "ixi/standalone/MaximiseButton.h"

class ShellEditor : public juce::AudioProcessorEditor,
                         public juce::FileDragAndDropTarget,
                         private shell::Model::Listener,
                         private juce::Timer
{
public:
    explicit ShellEditor (ShellProcessor&);
    ~ShellEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { maximise.attach (*this, proc.wrapperType); }
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override { dragging = true; fileDragMove (files, x, y); repaint(); }
    void fileDragMove (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override { dragging = false; field.showDropTargets ({}, {}); repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;
    /** Audio files dropped at (x, y) (editor coordinates) on a shape: it gets the first one, or the whole selection
        if it is selected (guide §3). Empty: not on a shape, or no audio file. */
    std::set<int> dropTargetsAt (const juce::StringArray& files, int x, int y);

    // for the tests
    shell::FieldComponent& getField() { return field; }
    shell::InspectorComponent& getInspector() { return inspector; }
    shell::HelpOverlay& getHelp() { return help; }
    shell::TopBar& getTopBar() { return topBar; }
    ixi::Toast& getToast() { return toastView; }
    void openFiles (const juce::Array<juce::File>& files, std::set<int> soundTargets = {});   // empty: the selected shapes

private:
    void timerCallback() override;
    void toast (const juce::String& s) override { toastView.show (s); toastView.toFront (false); }
    void toggleInspector();
    void toggleGuides();
    void toggleSequence();   // Hide Sequence (S)
    void chooseSound (std::set<int> targets);
    void saveSession();
    void importSession();

    ShellProcessor& proc;
    shell::ShellLookAndFeel lnf;
    shell::TopBar topBar;
    shell::FieldComponent field;
    shell::InspectorComponent inspector;
    shell::HelpOverlay help;
    ixi::Toast toastView;
    ixi::MaximiseButton maximise;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastSessionDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    bool inspectorVisible = true, dragging = false, focusedOnce = false;
    bool spaceDown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShellEditor)
};
