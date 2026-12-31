#pragma once
#include "AccessibleCanvas.h"
#include "PatternSuggest.h"

#include "Articulations.h"
#include "UiLocale.h"
#include "StepInput.h"
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PianoRollSequence.h"
#include "PianoRollProcessing.h"
#include "PianoRollGroove.h"
#include "PianoRollGrooveFile.h"
#include "PianoRollClipboard.h"
#include "PianoRollGhostNotes.h"
#include "PianoRollChordStamp.h"
#include "SongChord.h"
#include "MusicalContext.h"
#include "ChordName.h"
#include "PianoRollHarmonize.h"
#include "PianoRollProgression.h"
#include "PianoRollEuclidean.h"
#include "PianoRollSeedMelody.h"
#include "PianoRollBassLine.h"
#include "PianoRollShapeMelody.h"
#include "PianoRollScale.h"
#include "PianoRollPitchRows.h"
#include "ExternalFileDrop.h"
#include "MidiClipDrag.h"
#include "PianoRollNoteInsert.h"
#include "NoteLabel.h"
#include "StarterPack.h"
#include <algorithm>
#include <bitset>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace alien {

// Message-thread editor. Publishing snapshots and playing notes belong to the
// owner; drawing and pointer gestures never access the audio engine directly.
class PianoRollEditor final : public juce::Component, public juce::TooltipClient, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget, public ui::AccessibleCanvas, private juce::ScrollBar::Listener {
public:
    PianoRollEditor() {
        setName("Piano roll note editor");
        describeCanvas(*this, "Piano roll");
        setDescription("Four bar MIDI note grid with a piano keyboard and a lane for velocity or MPE pressure, bend and slide");
        setHelpText("Left-click empty space to draw a note; right-click or right-drag over notes to erase them. "
                    "New notes reuse the last edited note length and velocity. Drag to move; drag its right edge to resize. "
                    "Ctrl-click toggles note selection; Shift-drag empty space to select a group. "
                    "Delete erases selected notes. Arrow keys move selected notes; "
                    "Shift Left or Right changes their length; Shift Up or Down transposes an octave. "
                    "The Edit menu transposes by semitone or octave. Ctrl A selects all, Ctrl Z undoes, "
                    "and Ctrl Y redoes. Ctrl C copies, Ctrl V pastes at the amber cursor, and Ctrl D duplicates. "
                    "Click the ruler to place the amber edit cursor; Edit > Split selected notes at cursor cuts crossing notes there. "
                    "Edit > Ghost notes shows other clips' notes, dimmed and read-only, behind this clip; "
                    "Edit them with this clip lets you edit those clips' notes too. "
                    "Edit > Import MIDI clip adds a MIDI file's notes, or a Starter Pack clip's, at the amber cursor. "
                    "Edit > Capture MIDI adds what you just played on the keyboard or a MIDI controller, without recording, at the amber cursor. "
                    "Alt C opens chord stamps; Alt L opens scale guides; Alt I inverts, Alt V reverses, and Alt A arpeggiates. Tab moves between controls.");
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);

        addAndMakeVisible(snapLabel);
        show(snapLabel, TextId::rollSnap);
        snapLabel.attachToComponent(&snap, true);
        addAndMakeVisible(snap);
        snap.setName("Piano roll grid snap");
        snap.setTooltip("Snap note starts and ends to straight, triplet or free timing");
        snap.addItem("1/16", 1);
        snap.addItem("1/8", 2);
        snap.addItem("1/4", 4);
        snap.addItem("1/32", 3);
        snap.addItem("1/64", 5);
        snap.addItem("1/32T", 6);
        snap.addItem("1/16T", 7);
        snap.addItem("1/8T", 8);
        addChoice(snap, TextId::rollOff, 9);
        snap.setSelectedId(1, juce::dontSendNotification);
        snap.onChange = [this] { repaint(); };

        addAndMakeVisible(velocityLabel);
        show(velocityLabel, TextId::rollVelocity);
        velocityLabel.attachToComponent(&velocity, true);
        addAndMakeVisible(velocity);
        velocity.setName("Selected note velocity");
        velocity.setTooltip("Set the velocity of every selected note, from 1 to 127");
        velocity.setSliderStyle(juce::Slider::LinearHorizontal);
        velocity.setWantsKeyboardFocus(true);
        velocity.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 24);
        velocity.setRange(1, 127, 1);
        velocity.setValue(102, juce::dontSendNotification);
        velocity.setEnabled(false);
        velocity.onValueChange = [this] {
            const bool singleEdit = !editOpen;
            if (singleEdit) beginEdit();
            setSelectedVelocity(static_cast<float>(velocity.getValue() / 127.0));
            if (singleEdit) endEdit();
        };
        velocity.onDragStart = [this] { beginEdit(); };
        velocity.onDragEnd = [this] { endEdit(); };

        addAndMakeVisible(probabilityLabel);
        show(probabilityLabel, TextId::rollChance);
        probabilityLabel.attachToComponent(&probability, true);
        addAndMakeVisible(probability);
        probability.setName("Selected note probability");
        probability.setTooltip("Set the playback probability of every selected note, from 0 to 100 percent");
        probability.setSliderStyle(juce::Slider::LinearHorizontal);
        probability.setWantsKeyboardFocus(true);
        probability.setTextBoxStyle(juce::Slider::TextBoxRight, false, 38, 24);
        probability.setRange(0, 100, 1);
        probability.setValue(100, juce::dontSendNotification);
        probability.setEnabled(false);
        probability.onValueChange = [this] {
            const bool singleEdit = !editOpen;
            if (singleEdit) beginEdit();
            setSelectedProbability(static_cast<float>(probability.getValue() / 100.0));
            if (singleEdit) endEdit();
        };
        probability.onDragStart = [this] { beginEdit(); };
        probability.onDragEnd = [this] { endEdit(); };

        addAndMakeVisible(clearButton);
        show(clearButton, TextId::rollClear);
        clearButton.setName("Clear piano roll notes");
        clearButton.setTooltip("Remove all notes from the piano roll");
        clearButton.onClick = [this] { clearAllNotes(); };
        addAndMakeVisible(exampleButton);
        show(exampleButton, TextId::rollLoadExample);
        exampleButton.setName("Load example piano roll melody");
        exampleButton.setTooltip("Add an original example to an empty loop; clear existing notes first");
        exampleButton.onClick = [this] { loadExample(); };
        configureButton(editActionsButton, TextId::rollEdit, "Piano roll edit actions");
        editActionsButton.setTooltip("Select all, Copy, Paste, Duplicate, Transpose, Split selected notes at the amber cursor, and Ghost notes");
        editActionsButton.onClick = [this] { showEditMenu(); };

        addAndMakeVisible(tools);
        tools.setName("Piano roll processing tool");
        addChoice(tools, TextId::rollStrum, 1);
        addChoice(tools, TextId::rollChop, 2);
        addChoice(tools, TextId::rollRandomize, 3);
        addChoice(tools, TextId::rollQuantize, 4);
        addChoice(tools, TextId::rollChordStamp, 5);
        addChoice(tools, TextId::rollScale, 6);
        addChoice(tools, TextId::rollInvertUp, 7);
        addChoice(tools, TextId::rollInvertDown, 8);
        addChoice(tools, TextId::rollReverse, 9);
        addChoice(tools, TextId::rollArpeggiate, 10);
        addChoice(tools, TextId::rollChordProgression, 11);
        addChoice(tools, TextId::rollEuclideanRhythm, 12);
        addChoice(tools, TextId::rollSeedMelody, 13);   // MIDI-05
        addChoice(tools, TextId::rollLegato, 14);        // MIDI-05
        addChoice(tools, TextId::rollFlam, 15);          // MIDI-05
        addChoice(tools, TextId::rollRecombine, 16);     // MIDI-05
        addChoice(tools, TextId::rollShapeMelody, 17);  // MIDI-05
        addChoice(tools, TextId::rollConnect, 18);       // MIDI-05
        addChoice(tools, TextId::rollTimeWarp, 19);     // MIDI-05
        addChoice(tools, TextId::rollVelocityRamp, 20); // MIDI-05
        addChoice(tools, TextId::rollPitchMirror, 21);  // MIDI-05: runs at once, like Reverse
        addChoice(tools, TextId::rollDouble, 22);        // MIDI-05
        addChoice(tools, TextId::rollStretch, 23);       // MIDI-05
        tools.addItem("Bass line", 24);     // INTEL-01: from the Song chords
        tools.addItem("Suggest a pattern", 25);   // INTEL-01: what fits this clip
        tools.setSelectedId(1, juce::dontSendNotification);
        tools.setTooltip("Choose a note processing tool, then open its settings");
        tools.onChange = [this] {
            if (!panelOpen) return;
            const auto tool = tools.getSelectedId();
            if (isImmediateTool(tool)) { closeToolPanel(); runImmediateTool(tool); }
            else { configureToolPanel(); resized(); }
        };
        addChildComponent(progressionMode);
        progressionMode.setName("Progression scale");
        addChoice(progressionMode, TextId::rollMajor, 1);
        addChoice(progressionMode, TextId::rollNaturalMinor, 2);
        addChoice(progressionMode, TextId::rollProjectScale, 3);
        addChoice(progressionMode, TextId::rollSongChords, 4);   // INTEL-01: the chord track's chords over the clip, as block chords
        progressionMode.setSelectedId(1, juce::dontSendNotification);
        progressionMode.setTooltip("Diatonic triads. Project scale uses the saved key and a seven-note scale. Tonic sets the octave in Project scale mode.");
        for (std::size_t i = 0; i < progressionDegrees.size(); ++i) {
            auto& degree = progressionDegrees[i];
            addChildComponent(degree);
            degree.setName("Progression chord " + juce::String(static_cast<int>(i + 1)));
            for (int d = 1; d <= 7; ++d) degree.addItem("Degree " + juce::String(d), d);
            degree.setSelectedId(progressionSettings.degrees[i], juce::dontSendNotification);
            degree.setTooltip("Choose scale degree for chord " + juce::String(static_cast<int>(i + 1)));
        }
        configureButton(toolButton, TextId::rollEditTool, "Open piano roll processing settings");
        toolButton.onClick = [this] {
            const auto tool = tools.getSelectedId();
            if (isImmediateTool(tool)) runImmediateTool(tool); else openToolPanel(tool);
        };
        configureButton(undoButton, TextId::undo, "Undo piano roll edit");
        undoButton.setTooltip("Undo the last piano roll edit (Ctrl Z)");
        undoButton.onClick = [this] { undo(); };
        configureButton(redoButton, TextId::redo, "Redo piano roll edit");
        redoButton.setTooltip("Redo a piano roll edit (Ctrl Y)");
        redoButton.onClick = [this] { redo(); };

        addChildComponent(panelTitle);
        addChildComponent(panelHelp);
        panelTitle.setName("Piano roll processing settings title");
        panelHelp.setName("Piano roll processing settings help");
        panelHelp.setText("240 ticks = one 1/16 note. Changes apply to selected notes only.", juce::dontSendNotification);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            addChildComponent(parameters[i]);
            addChildComponent(parameterLabels[i]);
            parameters[i].setSliderStyle(juce::Slider::LinearHorizontal);
            parameters[i].setWantsKeyboardFocus(true);
            parameters[i].setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 25);
            parameterLabels[i].setJustificationType(juce::Justification::centredRight);
            parameterLabels[i].setFont(juce::FontOptions(12.0f));
        }
        addChildComponent(seed);
        addChildComponent(seedLabel);
        seed.setName("Processing random seed");
        seed.setTooltip("The same seed and notes reproduce the same randomized result");
        seed.setSliderStyle(juce::Slider::IncDecButtons);
        seed.setWantsKeyboardFocus(true);
        seed.setTextBoxStyle(juce::Slider::TextBoxRight, false, 125, 25);
        seed.setRange(1, 999999999, 1);
        seed.onValueChange = [this] { refreshChordPreview(); };
        show(seedLabel, TextId::rollRandomSeed);
        seedLabel.setJustificationType(juce::Justification::centredRight);
        addChildComponent(descending);
        addChildComponent(recombineMode);   // MIDI-05 Recombine: what the selected notes trade, and how
        recombineMode.setName("Recombine mode");
        addChoice(recombineMode, TextId::rollShufflePitches, 1);
        addChoice(recombineMode, TextId::rollRotatePitches, 2);
        addChoice(recombineMode, TextId::rollShuffleVelocities, 3);
        recombineMode.setSelectedId(1, juce::dontSendNotification);
        recombineMode.setTooltip("Selected notes keep their timing and trade pitches or velocities. Rotate moves each pitch later along the notes.");
        recombineMode.onChange = [this] { updateRecombineControls(); };
        addChildComponent(shapeContour);   // MIDI-05 Shape melody: the contour the melody follows
        shapeContour.setName("Shape melody contour");
        for (const auto& item : { std::pair{TextId::rollRise, 1}, {TextId::rollFall, 2}, {TextId::rollArch, 3}, {TextId::rollValley, 4}, {TextId::rollWave, 5} })
            addChoice(shapeContour, item.first, item.second);
        shapeContour.setSelectedId(3, juce::dontSendNotification);
        shapeContour.setTooltip("The line the melody follows over its steps, from the lowest pitch up to an octave and a fifth above it.");
        addChildComponent(seedMelodyPitches);   // MIDI-05 Seed melody: which pitches the melody may use
        seedMelodyPitches.setName("Seed melody pitches");
        addChoice(seedMelodyPitches, TextId::rollAnyPitch, 1);
        addChoice(seedMelodyPitches, TextId::rollProjectScale, 2);
        addChoice(seedMelodyPitches, TextId::rollSongChordTones, 3);
        seedMelodyPitches.setTooltip("Which pitches the melody may use. Song chord tones uses the project scale, or any pitch, where there is no chord.");
        addChildComponent(bassStyle);   // INTEL-01 Bass line: which pattern the bass plays
        bassStyle.setName("Bass line style");
        bassStyle.addItem("Quarter notes", 1);
        bassStyle.addItem("Root and fifth", 2);
        bassStyle.addItem("Eighth notes", 3);
        bassStyle.addItem("Walking", 4);
        bassStyle.setSelectedId(1, juce::dontSendNotification);
        bassStyle.setTooltip("The bass pattern: the chord's root on every beat, the root then the fifth, eighth notes, or a walking line.");
        addChildComponent(bassFills);
        bassFills.setName("Bass line fills");
        bassFills.setButtonText("Fill before chord changes");
        bassFills.setTooltip("Makes the last beat before a chord change two eighth notes that lead into the new chord.");
        addChildComponent(euclideanPitchMode);
        euclideanPitchMode.setName("Euclidean pitch mode");
        addChoice(euclideanPitchMode, TextId::rollMidiPitch, 1);
        addChoice(euclideanPitchMode, TextId::rollSnapToProjectScale, 2);
        addChoice(euclideanPitchMode, TextId::rollScaleDegree, 3);
        addChoice(euclideanPitchMode, TextId::rollSongChordTones, 4);   // INTEL-01: each hit on the Song chord at its step
        euclideanPitchMode.onChange = [this] { updateEuclideanPitchControls(); };
        addChildComponent(euclideanDegree);
        euclideanDegree.setName("Euclidean scale degree");
        euclideanDegree.setTooltip("Choose a degree of the current project scale.");
        for (int degree = 1; degree <= 12; ++degree)
            euclideanDegree.addItem("Degree " + juce::String(degree), degree);
        addChildComponent(euclideanOctave);
        euclideanOctave.setName("Euclidean tonic octave");
        euclideanOctave.setTooltip("Choose the octave of the project tonic. C4 is MIDI 60.");
        euclideanOctave.setSliderStyle(juce::Slider::LinearHorizontal);
        euclideanOctave.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 22);
        euclideanOctave.setRange(-1, 9, 1);
        addChildComponent(randomizeChords);
        show(randomizeChords, TextId::rollSongChords);
        randomizeChords.setName("Randomize follow Song chords");
        randomizeChords.setTooltip("In a Song clip, keep each randomized pitch on the tones of the Song chord where the note starts (the project scale, if on, where there is no chord).");
        addChildComponent(doubleScale);   // MIDI-06 Double: count the Interval in scale steps (a diatonic harmonizer)
        show(doubleScale, TextId::rollScaleSteps);
        doubleScale.setName("Double follow project scale");
        doubleScale.setTooltip("Count the Interval in steps of the project scale (2 is a third, 5 a sixth, 7 an octave), so every copy stays in the key. Offered once a project scale is defined.");
        addChildComponent(connectScale);   // MIDI-05 Connect: keep passing notes in the project scale
        show(connectScale, TextId::rollProjectScale);
        connectScale.setName("Connect follow project scale");
        connectScale.setTooltip("Move each passing note to the nearest pitch of the project scale. Offered once a project scale is defined.");
        addChildComponent(randomizeScale);
        show(randomizeScale, TextId::rollProjectScale);
        randomizeScale.setName("Randomize follow project scale");
        randomizeScale.setTooltip("Keep randomized pitches in the current project scale and within the chosen semitone range. Undefined key leaves pitches chromatic.");
        show(descending, TextId::rollHighToLow);
        descending.setName("Strum from high pitch to low pitch");
        addChildComponent(chordTypeLabel);
        addChildComponent(chordType);
        show(chordTypeLabel, TextId::rollChord);
        chordTypeLabel.setJustificationType(juce::Justification::centredRight);
        chordType.setName("Chord stamp type");
        for (const auto& item : std::initializer_list<std::pair<TextId, int>> {
                 {TextId::rollMajor, 1}, {TextId::rollMinor, 2}, {TextId::rollDiminished, 3}, {TextId::rollAugmented, 4},
                 {TextId::rollSuspended2, 5}, {TextId::rollSuspended4, 6}, {TextId::rollDominant7, 7},
                 {TextId::rollMajor7, 8}, {TextId::rollMinor7, 9} }) addChoice(chordType, item.first, item.second);
        for (const auto& item : std::initializer_list<std::pair<const char*, int>> {
                 {"Major 6", 10}, {"Minor 6", 11}, {"Diminished 7", 12}, {"Half-diminished 7", 13},
                 {"Minor-major 7", 14}, {"7sus4", 15} }) chordType.addItem(item.first, item.second);
        for (int q = 15; q < timeline::chordQualityCount; ++q) chordType.addItem(timeline::chordQualityName(static_cast<ChordType>(q)), q + 1);   // REQ-43
        chordType.setSelectedId(1, juce::dontSendNotification);
        chordType.onChange = [this] { updateChordInversionRange(); refreshChordPreview(); };
        addChildComponent(useSongChord);
        show(useSongChord, TextId::rollUseSongChord);
        useSongChord.setName("Use Song chord for stamp");
        useSongChord.setTooltip("Use the Song chord at the first occurrence of the cursor in this placement. Root (MIDI) chooses the octave.");
        useSongChord.onClick = [this] { updateChordSource(); refreshChordPreview(); };
        addChildComponent(scaleChord);   // MIDI-06 Chord Stamp: the triad the project scale gives the root
        scaleChord.setButtonText("Chord from scale");
        scaleChord.setName("Chord stamp follows project scale");
        scaleChord.setTooltip("Stamp the triad the project scale gives the Root note (C in C major is major, D is minor, B is diminished). The root must be in the scale. Offered once a seven-note project scale is defined.");
        scaleChord.onClick = [this] { updateChordSource(); refreshChordPreview(); };
        addChildComponent(previewChordButton);
        show(previewChordButton, TextId::rollPreview);
        previewChordButton.setName("Preview chord stamp");
        previewChordButton.setTooltip("Toggle to audition the chord without adding notes");
        previewChordButton.onClick = [this] {
            if (previewChordButton.getToggleState()) startChordPreview();
            else releaseChordPreview(false);
        };
        addChildComponent(scaleRootLabel);
        addChildComponent(scaleRoot);
        show(scaleRootLabel, TextId::rollRoot);
        scaleRootLabel.setJustificationType(juce::Justification::centredRight);
        scaleRoot.setName("Scale root note");
        for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
            scaleRoot.addItem(juce::String(scalePitchClassName(pitchClass)), pitchClass + 1);
        scaleRoot.setSelectedId(1, juce::dontSendNotification);
        addChildComponent(scaleTypeLabel);
        addChildComponent(scaleType);
        show(scaleTypeLabel, TextId::rollScale);
        scaleTypeLabel.setJustificationType(juce::Justification::centredRight);
        scaleType.setName("Scale type");
        for (const auto& item : std::initializer_list<std::pair<TextId, int>> {
                 {TextId::rollMajor, 1}, {TextId::rollNaturalMinor, 2}, {TextId::rollHarmonicMinor, 3}, {TextId::rollMelodicMinor, 4},
                 {TextId::rollDorian, 5}, {TextId::rollMixolydian, 6}, {TextId::rollMajorPentatonic, 7},
                 {TextId::rollMinorPentatonic, 8} })
            addChoice(scaleType, item.first, item.second);
        scaleType.addItem("Blues", 9);
        addChoice(scaleType, TextId::rollChromatic, 10);
        scaleType.setSelectedId(1, juce::dontSendNotification);
        addChildComponent(scaleHighlight);
        show(scaleHighlight, TextId::rollHighlightScale);
        scaleHighlight.setName("Highlight selected scale");
        scaleHighlight.setToggleState(false, juce::dontSendNotification);
        addChildComponent(scaleSnap);
        show(scaleSnap, TextId::rollSnapNotePitches);
        scaleSnap.setName("Snap piano roll notes to scale");
        // INTEL-01: in a Song clip, new and moved notes can snap to the tones of the Song chord where they are.
        addChildComponent(chordSnap);
        show(chordSnap, TextId::rollSnapToSongChords);
        chordSnap.setName("Snap piano roll notes to Song chords");
        chordSnap.setTooltip("In a Song clip, new and moved notes land on the tones of the Song chord at their position (the scale snap, if on, where there is no chord).");
        for (auto* control : std::initializer_list<juce::Component*> { &scaleRoot, &scaleType, &scaleHighlight, &scaleSnap, &followProjectScale, &useProjectScale, &chordSnap })
            control->setWantsKeyboardFocus(true);
        scaleRoot.onChange = [this] { updateScaleSettings(); };
        scaleType.onChange = [this] { updateScaleSettings(); };
        scaleHighlight.onClick = [this] { updateScaleSettings(); };
        scaleSnap.onClick = [this] { updateScaleSettings(); };
        addChildComponent(followProjectScale); show(followProjectScale, TextId::rollFollowProjectScale); followProjectScale.setName("Follow project scale");
        followProjectScale.onClick = [this] { applyScaleContext(); };
        addChildComponent(useProjectScale); show(useProjectScale, TextId::rollUseAsProjectScale); useProjectScale.setName("Use as project scale");
        useProjectScale.onClick = [this] {
            const auto scope = projectScaleScope;
            const ProjectMusicalScale requested{true, scaleSettings.rootPitchClass, scaleSettings.type};
            if (scope != 0 && onProjectScaleRequested && onProjectScaleRequested(requested.rootPitchClass, requested.type, scope) && scope == projectScaleScope) {
                projectMusicalScale = requested; followProjectScale.setToggleState(true, juce::dontSendNotification); applyScaleContext();
                statusMessage = "Project key and scale saved";
            } else statusMessage = "Project scale unchanged; finish the current operation and try again";
            repaint();
        };
        addChildComponent(projectScaleSummary);
        addChildComponent(applyButton);
        show(applyButton, TextId::rollApply);
        applyButton.setName("Apply piano roll processing");
        applyButton.onClick = [this] { applyTool(); };
        addChildComponent(cancelButton);
        show(cancelButton, TextId::rollCancel);
        cancelButton.setName("Cancel piano roll processing");
        cancelButton.onClick = [this] { closeToolPanel(); };
        for (auto& parameter : parameters)
            parameter.onValueChange = [this] { refreshChordPreview(); };
        history.reserve(historyLimit);

        addAndMakeVisible(pitchScroll);
        pitchScroll.setName("Piano roll pitch range");
        pitchScroll.setTitle("Piano roll pitch range");
        pitchScroll.setSingleStepSize(1);
        pitchScroll.addListener(this);
        configureButton(pitchViewButton, TextId::rollAll, "Piano roll rows shown");
        pitchViewButton.setTooltip("Rows: all notes, only the pitches notes use, or the notes of the scale chosen in the Scale tool "
                                   "(Alt L). Hiding rows never changes notes; notes outside the scale stay visible.");
        pitchViewButton.onClick = [this] { showPitchViewMenu(); };
        refreshRows();

        for (auto* label : { &snapLabel, &velocityLabel, &probabilityLabel }) {
            label->setColour(juce::Label::textColourId, juce::Colour(0xff9ea3ab));
            label->setMinimumHorizontalScale(toolbarLeastScale);   // a narrow toolbar narrows the letters before it cuts a word
        }
        velocity.setColour(juce::Slider::thumbColourId, juce::Colour(0xfff2f4f6));
        velocity.setColour(juce::Slider::trackColourId, juce::Colour(0xff4fe0b6));
        pitchScroll.setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff31343b));
        updateSelection();
    }

    // Every control given its text by show() or addChoice(), in the current language; menus read it as they are built.
    void applyLanguage() {
        for (const auto& shown : shownTexts) {
            const auto text = tr(shown.id);
            if (auto* box = dynamic_cast<juce::ComboBox*>(shown.control)) {
                const bool chosen = box->getSelectedId() == shown.choice;   // asked first: the box knows its choice by its text
                box->changeItemText(shown.choice, text);
                if (chosen) {
                    box->setSelectedId(0, juce::dontSendNotification);
                    box->setSelectedId(shown.choice, juce::dontSendNotification);
                }
            } else if (auto* button = dynamic_cast<juce::Button*>(shown.control)) button->setButtonText(text);
            else if (auto* label = dynamic_cast<juce::Label*>(shown.control)) label->setText(text, juce::dontSendNotification);
        }
        resized();
        repaint();
    }

    ~PianoRollEditor() override {
        releaseAudition();
        pitchScroll.removeListener(this);
    }

    std::function<void()> onChange;
    std::function<bool(int, ScaleType, std::uint32_t)> onProjectScaleRequested;
    void setProjectScaleContext(ProjectMusicalScale value, std::uint32_t scope) {
        if (!value.valid()) return;
        if (projectScaleScope != scope) grooves.clear();
        projectMusicalScale = value; projectScaleScope = scope; applyScaleContext();
    }
    bool followsProjectScale() const noexcept { return followProjectScale.getToggleState(); }
    // Called once per finished edit gesture (and after this editor's own
    // undo/redo), so the owner can record a project-wide undo step.
    std::function<void()> onEditCommitted;
    // REQ-10: the shown clip's track list; empty and unavailable for a Channel Rack channel.
    std::function<void()> onEditArticulations;
    // MIDI-05: assigns a groove to the whole track the roll edits (an amount of 0 removes it). Unset on a roll with no track.
    std::function<void(const ClipGroove&)> onTrackGroove;
    void setArticulations(std::vector<alien::Articulation> list, bool available) { articulationList = std::move(list); articulationsAvailable = available; }
    // Positive velocity starts a preview; zero releases that same pitch.
    std::function<void(int, float)> onAudition;
    std::function<std::optional<timeline::SongChord>(std::int64_t, std::int64_t)> songChordAtCursor;
    // INTEL-01: shows the pattern suggestions. Unset: a popup menu. The tests answer for the user.
    std::function<void(juce::PopupMenu, std::function<void(int)>)> suggestMenuLauncher;
    void setSongChordAvailable(bool available) {
        songChordAvailable = available;
        chordSnap.setEnabled(available);
        progressionMode.setItemEnabled(4, available);
        if (!available && progressionMode.getSelectedId() == 4) progressionMode.setSelectedId(1, juce::dontSendNotification);
        randomizeChords.setEnabled(available);
        if (!available && useSongChord.getToggleState()) {
            useSongChord.setToggleState(false, juce::dontSendNotification);
            if (panelOpen && tools.getSelectedId() == 5) closeToolPanel();
        }
        updateChordSource();
    }
    // The user picked another ghost-note source; the owner answers with setGhostClips.
    std::function<void(GhostNoteSource)> onGhostSourceChanged;

    // Ghost notes are drawn only: no selection, hit-testing, history or onChange.
    GhostNoteSource getGhostSource() const noexcept { return ghostSource; }
    void setGhostSource(GhostNoteSource source) {
        if (ghostSource == source) return;
        ghostSource = source;
        if (source == GhostNoteSource::off) ghostClips.clear();
        if (onGhostSourceChanged) onGhostSourceChanged(source);
        repaint();
    }
    std::span<const PianoRollGhostClip> getGhostClips() const noexcept { return ghostClips; }
    void setGhostClips(std::vector<PianoRollGhostClip> clips) {
        ghostClips = ghostSource == GhostNoteSource::off ? std::vector<PianoRollGhostClip> {} : std::move(clips);
        refreshRows();
        repaint();
    }
    // Multi-clip editing: the owner merges the shown clips into the pattern it gives setPattern and splits each
    // edit back into them (PianoRollMultiClip.h). The editor only keeps the switch, colours notes by clip and says
    // how many clips it is editing.
    std::function<void(bool)> onMultiClipChanged;
    bool isMultiClipEditing() const noexcept { return multiClip; }
    void setMultiClipEditing(bool on) {
        if (multiClip == on) return;
        multiClip = on;
        if (onMultiClipChanged) onMultiClipChanged(on);
        repaint();
    }
    // The colour of a note that belongs to another clip (nullopt: the opened clip's own colour).
    std::function<std::optional<juce::Colour>(std::uint32_t)> noteTint;

    // The piano keyboard (PROD-06). Keys are named with their octave (C4 is MIDI 60): every key, or only the Cs.
    enum class KeyLabels { cNotes, all };
    KeyLabels getKeyLabels() const noexcept { return keyLabels; }
    void setKeyLabels(KeyLabels labels) { if (keyLabels != labels) { keyLabels = labels; repaint(); } }
    // What a key shows: the note being auditioned, a note sounding under the playhead, or a selected note, each in
    // its note's colour (another clip's colour when editing several), or nothing.
    enum class KeyState { none, selected, sounding, auditioned };
    struct KeyLight { KeyState state{KeyState::none}; juce::Colour colour; };
    KeyLight keyLight(int pitch) const {
        if (pitch < 0 || pitch > 127) return {};
        if (pitch == auditionPitch) return {KeyState::auditioned, juce::Colour(0xff4fe0b6)};
        KeyLight light;
        const bool playing = std::isfinite(playhead) && playhead >= 0 && playhead < pattern.loopSteps;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
            const auto& note = pattern.notes[i];
            if (note.pitch != pitch) continue;
            const auto colour = noteColour(note.id);
            if (playing && playhead >= note.startStep && playhead < note.startStep + note.lengthSteps)
                return {KeyState::sounding, colour.brighter(0.45f)};
            if (light.state == KeyState::none && selection.contains(note.id)) light = {KeyState::selected, colour};
        }
        return light;
    }
    // Pitch rows (PROD-06): every pitch, the pitches notes (and ghost notes) use, or the selected scale's notes plus
    // any pitch a note uses. Switching hides rows only; notes are never changed, and none is ever hidden.
    PitchView getPitchView() const noexcept { return pitchView; }
    void setPitchView(PitchView view) {
        if (view == pitchView) return;
        releaseAudition();
        endEdit();
        drag = Drag::none;
        pitchView = view;
        show(pitchViewButton, view == PitchView::all ? TextId::rollAll : view == PitchView::used ? TextId::rollUsed : TextId::rollScale);
        refreshRows();
        if (const auto* note = pattern.find(activeId)) revealPitch(note->pitch);
        statusMessage = view == PitchView::all ? juce::String("Showing all notes")
            : view == PitchView::used ? (pattern.notes.size() == 0 && ghostNoteCount() == 0 ? juce::String("No notes yet: showing all notes")
                                                                                     : "Showing the " + juce::String(rows.count) + " pitches in use")
            : "Showing " + scaleName() + " notes; notes outside the scale stay visible";
        repaint();
    }
    const ScaleSettings& getScaleSettings() const noexcept { return scaleSettings; }
    void setScaleSettings(const ScaleSettings& settings) {
        localScaleSettings = settings;
        applyScaleContext();
    }
    // The pitches whose rows are on screen, top to bottom.
    std::vector<int> shownPitches() const {
        std::vector<int> shown;
        for (int row = juce::jmin(topRow(), rows.count - 1); row >= firstRow; --row) shown.push_back(rows.pitches[static_cast<std::size_t>(row)]);
        return shown;
    }
    // INTEL-01: the Song chords a Song clip plays under, as stretches of its loop (steps) with the chord's pitch classes,
    // from the shared musical context. None for a Session clip, or a Song clip where the chord track is empty.
    struct ChordSpan { int start{}, end{}; std::uint16_t classes{}; int root{}; ChordType quality{ChordType::major}; ChordShape shape{}; bool operator==(const ChordSpan&) const = default; };
    std::vector<ChordSpan> songChordSpans() const {
        std::vector<ChordSpan> spans;
        if (!songChordAtCursor) return spans;
        const auto loop = static_cast<std::int64_t>(pattern.loopSteps) * PianoRollPattern::ticksPerStep;
        for (int step = 0; step < pattern.loopSteps; ++step) {
            const auto chord = songChordAtCursor(static_cast<std::int64_t>(step) * PianoRollPattern::ticksPerStep, loop);
            if (!chord) continue;
            const auto classes = music::chordClasses(chord->root, chord->quality);
            if (!spans.empty() && spans.back().end == step && spans.back().classes == classes && spans.back().root == chord->root
                && spans.back().quality == chord->quality && spans.back().shape == chord->shape) ++spans.back().end;
            else spans.push_back({step, step + 1, classes, chord->root, chord->quality, chord->shape});
        }
        return spans;
    }
    // INTEL-01: the Song chord's pitch classes at each whole step of the loop (0 where there is no chord).
    std::vector<std::uint16_t> songChordClassesByStep() const {
        std::vector<std::uint16_t> classes(static_cast<std::size_t>(pattern.loopSteps), 0);
        for (const auto& span : songChordSpans())
            for (int step = span.start; step < span.end && step < pattern.loopSteps; ++step) classes[static_cast<std::size_t>(step)] = span.classes;
        return classes;
    }
    // INTEL-01: the Song chord's root pitch class at each whole step of the loop (-1 where there is no chord).
    std::vector<int> songChordRootsByStep() const {
        std::vector<int> roots(static_cast<std::size_t>(pattern.loopSteps), -1);
        for (const auto& span : songChordSpans())
            for (int step = span.start; step < span.end && step < pattern.loopSteps; ++step) roots[static_cast<std::size_t>(step)] = span.root;
        return roots;
    }
    // INTEL-01: the pitch a note at `step` takes when Snap to Song chords is on and a Song chord is there (moving
    // `direction`: +1 up, -1 down, 0 placing), or nothing so the scale snap (or no snap) applies.
    std::optional<int> songChordPitch(int pitch, double step, int direction = 0) const {
        if (!chordSnap.getToggleState() || !songChordAvailable || !songChordAtCursor) return std::nullopt;
        const auto loop = static_cast<std::int64_t>(pattern.loopSteps) * PianoRollPattern::ticksPerStep;
        const auto tick = static_cast<std::int64_t>(PianoRollPattern::toTicks(std::fmod(std::max(0.0, step), static_cast<double>(pattern.loopSteps))));
        const auto chord = songChordAtCursor(tick, loop);
        if (!chord) return std::nullopt;
        const auto classes = music::chordClasses(chord->root, chord->quality);
        return juce::jlimit(lowestPitch, highestPitch, music::nextIn(pitch, classes, direction));
    }
    // A key's and its row's place in the selected scale, shown when highlighting the scale or showing its rows.
    ScaleRole keyScale(int pitch) const {
        return scaleSettings.highlight || pitchView == PitchView::scale ? scaleRole(pitch, scaleSettings) : ScaleRole::none;
    }
    void setEditingClipCount(int clips) { if (editingClips != clips) { editingClips = clips; updateSelection(); } }
    int editingClipCount() const noexcept { return editingClips; }
    std::size_t ghostNoteCount() const {
        return forEachGhostNote(ghostClips, pattern.loopSteps, [](const PianoRollGhostNote&) {});
    }

    const PianoRollPattern& getPattern() const noexcept { return pattern; }

    // REQ-38: the step grid edits these notes. Every editSteps up to endStepEdit is one edit, reported and undone
    // like a drag in the roll. False, changing nothing, while locked or when `edit` changed nothing.
    bool editSteps(const std::function<bool(PianoRollPattern&)>& edit) {
        if (locked) return false;
        beginEdit();
        if (!edit(pattern)) return false;
        selection.clear();
        activeId = 0;
        changed();
        return true;
    }
    void endStepEdit() { endEdit(); }
    std::function<void()> onPatternChanged;             // any change to the notes shown
    std::function<void(double)> onPlayheadChanged;

    // MIDI clip import (BROWSE-01). With this set, the Edit menu offers "Import MIDI clip..." and the Starter
    // Pack's clips; the owner reads the chosen file (MidiClipImport.h) and answers with importNotes, so the
    // editor itself never parses MIDI files.
    std::function<void(const juce::File&)> onImportMidiFile;
    static constexpr int exportMidiActionId = 52;
    std::function<void(const juce::File&)> onExportMidiFile;
    // MusicXML clip I/O (C1). Same importNotes path as MIDI; the owner parses/writes MusicXmlClip.h.
    static constexpr int importMusicXmlActionId = 53;
    static constexpr int exportMusicXmlActionId = 54;
    std::function<void(const juce::File&)> onImportMusicXmlFile;
    std::function<void(const juce::File&)> onExportMusicXmlFile;
    std::function<juce::String()> queryExportName;
    // PARITY-29: Session/Song audio extract (AudioGrooveExtract.h) lands in the same Groove Pool as MIDI extract.
    bool addGrooveToPool(juce::String name, const groove::Template& value) {
        if (grooves.size() >= maxGrooves) { showStatus("No changes: the Groove Pool is full."); return false; }
        if (name.isEmpty()) name = "Audio groove";
        const auto label = juce::String(static_cast<int>(grooves.size() + 1)) + ". " + name;
        grooves.push_back({label, value});
        showStatus("Added " + label + " to the Groove Pool.");
        return true;
    }
    bool groovePoolHasRoom() const noexcept { return grooves.size() < maxGrooves; }
    // PARITY-29: the pool's names and grooves, for the Song's "Groove audio".
    std::vector<std::pair<juce::String, groove::Template>> groovePool() const {
        std::vector<std::pair<juce::String, groove::Template>> list;
        for (const auto& g : grooves) list.emplace_back(g.name, g.value);
        return list;
    }
    // Capture MIDI (MIDI-04). With this set, the Edit menu offers "Capture MIDI"; the owner turns what was just
    // played into notes (MidiCapture.h) and answers with importNotes, like an import.
    std::function<void()> onCaptureMidi;
    juce::File starterFolder = starterPack::folder();   // where the Starter Pack's clips are; tests point it elsewhere
    // Adds `notes` (timed from their own start) at the amber cursor, keeping the notes already there, as one
    // undoable edit, and selects them. With `grow` the clip's loop first lengthens to hold them, in the same
    // edit, so one undo restores both; without it notes past the clip's end are left out (see insertNotes).
    NoteInsertResult importNotes(std::span<const PianoRollNote> notes, const LoopGrowth* grow = nullptr,
                                 std::span<const MidiControllerPoint> controllers = {}, int* controllerCount = nullptr) {
        if (controllerCount) *controllerCount = 0;
        if (locked) return {};
        prepareClipboardAction();
        beginEdit();
        if (!controllerLanesAvailable) controllers = {};
        const int originalLoop = pattern.loopSteps;
        auto result = insertNotes(pattern, notes, insertionStep, grow);
        int addedControllers = 0;
        const int offset = PianoRollPattern::toTicks(insertionStep);
        if (grow && !controllers.empty() && pattern.controllers.size() < PianoRollPattern::maxControllerPoints)
            pattern.loopSteps = grownLoopSteps(pattern, insertionStep, *grow);
        for (auto point : controllers) {
            point.tick += offset;
            if (pattern.setControllerPoint(point)) ++addedControllers;
        }
        if (!result.changed() && addedControllers == 0) pattern.loopSteps = originalLoop;
        if (pattern.loopSteps != originalLoop) { result.loopFrom = originalLoop; result.loopTo = pattern.loopSteps; }
        if (controllerCount) *controllerCount = addedControllers;
        if (result.changed()) {
            selection = result.selection;
            activeId = selection.count != 0 ? selection.ids[0] : 0;
        }
        if (result.changed() || addedControllers != 0 || !samePianoRollPattern(editBefore.pattern, pattern)) changed();
        endEdit();
        return result;
    }
    // Step recording: each key or chord played is written at the amber cursor, one snap long, when the last key is
    // released, and the cursor moves on (back to the start after the loop's end). One undo step each.
    bool isStepRecording() const noexcept { return stepRecording; }
    std::function<void(bool)> onStepRecordingChanged;
    void setStepRecording(bool on) {
        if (on == stepRecording || (on && locked)) return;
        stepRecording = on;
        stepChord.clear();
        statusMessage = on ? "Step recording: play notes or chords. Right arrow adds a rest, Left arrow steps back." : "";
        if (onStepRecordingChanged) onStepRecordingChanged(on);
        repaint();
    }
    void stepNote(int pitch, float velocity) {
        if (!stepRecording || locked) return;
        if (velocity > 0.0f) { stepChord.press(pitch, velocity); return; }
        const auto chord = stepChord.release(pitch);
        if (chord.empty()) return;
        std::vector<PianoRollNote> notes;
        for (const auto& key : chord) {
            PianoRollNote note;
            note.pitch = key.pitch; note.velocity = std::min(1.0f, key.velocity); note.lengthSteps = stepLength();
            notes.push_back(note);
        }
        prepareClipboardAction();
        beginEdit();
        const auto result = insertNotes(pattern, notes, insertionStep);
        if (result.changed()) {
            selection = result.selection;
            activeId = selection.count != 0 ? selection.ids[0] : 0;
            advanceStep(1);
            changed();
        }
        endEdit();
        repaint();
    }
    // Moves the cursor one step on (a rest) or back, wrapping around the loop.
    void advanceStep(int direction) {
        const double end = static_cast<double>(pattern.loopSteps);
        double next = insertionStep + direction * stepLength();
        if (next >= end - 1.0e-9) next = 0.0;
        else if (next < 0.0) next = std::max(0.0, end - stepLength());
        setInsertionStep(next);
    }
    // A MIDI clip dragged from the sample browser (MidiClipDrag.h) drops at the snapped step under the pointer:
    // the amber cursor moves there and the owner imports it as Import MIDI clip... would.
    bool isInterestedInDragSource(const SourceDetails& details) override {
        return onImportMidiFile != nullptr && mididrag::decode(details.description) != juce::File{};
    }
    void itemDragEnter(const SourceDetails& details) override { itemDragMove(details); }
    void itemDragMove(const SourceDetails& details) override {
        const double step = locked ? -1.0 : dropStepAt(details.localPosition);
        if (step != midiDropStep) { midiDropStep = step; repaint(); }
    }
    void itemDragExit(const SourceDetails&) override { if (midiDropStep >= 0) { midiDropStep = -1; repaint(); } }
    void itemDropped(const SourceDetails& details) override {
        const auto file = mididrag::decode(details.description);
        const double step = dropStepAt(details.localPosition);
        itemDragExit(details);
        if (file == juce::File{} || !onImportMidiFile) return;
        if (locked) { showStatus("No changes: this clip cannot be edited right now, so the MIDI clip was not imported."); return; }
        setInsertionStep(step);
        onImportMidiFile(file);
    }
    // A file dragged in from Explorer takes the same route as one from the sample browser.
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return onImportMidiFile != nullptr && filedrop::anyMidi(files); }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { fileDragMove(files, x, y); }
    void fileDragMove(const juce::StringArray& files, int x, int y) override {
        if (files.size() == 1) itemDragMove(filedrop::details(filedrop::midiPayload(files), x, y));
    }
    void fileDragExit(const juce::StringArray&) override { itemDragExit(filedrop::details({}, 0, 0)); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        if (files.size() != 1) { itemDragExit(filedrop::details({}, 0, 0)); showStatus(filedrop::oneFileMessage); return; }
        itemDropped(filedrop::details(filedrop::midiPayload(files), x, y));
    }
    double midiDropTarget() const noexcept { return midiDropStep; }
    // A message for the status line, until the next edit replaces it.
    void showStatus(const juce::String& text) { statusMessage = text; repaint(); }
    juce::String getStatus() const { return statusMessage; }

    std::span<const std::uint32_t> getSelectedIds() const noexcept { return { selection.ids.data(), selection.count }; }
    void setSelection(std::span<const std::uint32_t> ids) {
        selection.clear();
        for (const auto id : ids) if (pattern.find(id) != nullptr) selection.add(id);
        activeId = selection.count != 0 ? selection.ids[0] : 0;
        updateSelection();
    }
    bool canUndo() const noexcept { return historyPosition != 0; }
    // Shared by the Edit menu and octave keyboard command; one history entry.
    void transposeSelectedNotes(int semitones) {
        if (locked) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = processTranspose(pattern, selection, semitones);
        selection = result.selection;
        if (result.changed()) {
            changed();
            if (const auto* moved = pattern.find(activeId)) revealPitch(moved->pitch);
        }
        endEdit();
        if (!result.changed()) {
            statusMessage = selection.count == 0 ? "Select notes before transposing."
                : result.status == ProcessingStatus::invalidInput
                    ? "No changes: transposition would exceed MIDI pitches 0-127."
                    : "No changes: the selected pitches are unchanged.";
            updateSelection();
        }
    }
    // MIDI-06: Edit menu and Alt+Up/Down; moves by degrees of the Piano Roll's scale (the project scale when following).
    ProjectMusicalScale transposeScale() const noexcept { return { true, scaleSettings.rootPitchClass, scaleSettings.type }; }
    bool canTransposeInScale() const noexcept { return selection.count != 0 && scaleSettings.type != ScaleType::chromatic; }
    void transposeSelectedNotesInScale(int steps) {
        if (locked) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = processTransposeInScale(pattern, selection, steps, transposeScale());
        selection = result.selection;
        if (result.changed()) {
            changed();
            if (const auto* moved = pattern.find(activeId)) revealPitch(moved->pitch);
        }
        endEdit();
        if (result.changed())
            statusMessage = "Moved " + juce::String(steps > 0 ? "up " : "down ") + juce::String(std::abs(steps))
                + (std::abs(steps) == 1 ? " step of " : " steps of ") + scaleName();
        else {
            statusMessage = selection.count == 0 ? "Select notes before transposing."
                : scaleSettings.type == ScaleType::chromatic ? "No changes: choose a scale other than chromatic to move by scale steps."
                : result.status == ProcessingStatus::invalidInput
                    ? "No changes: transposition would exceed MIDI pitches 0-127."
                    : "No changes: the selected pitches are unchanged.";
            updateSelection();
        }
    }
    // REQ-45: Edit menu; chords in the project key under the selected melody. One history entry.
    void harmonizeSelectedNotes() {
        if (locked || selection.count == 0) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = harmonizeSelection(pattern, selection, projectMusicalScale);
        if (result.changed()) {
            selection = result.selection;
            changed();
        }
        endEdit();
        statusMessage = tr(result.changed() ? TextId::rollHarmonized : TextId::rollHarmonizeNothing);
        if (!result.changed()) updateSelection();
    }
    // MIDI-08 part 2: Edit menu; the selected notes drop their recorded MPE expression. One history entry.
    bool canClearExpression() const noexcept { return selection.count != 0 && anyExpression(pattern, selection); }
    void clearSelectedExpression() {
        if (locked) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = processClearExpression(pattern, selection);
        selection = result.selection;
        if (result.changed()) changed();
        endEdit();
        statusMessage = result.changed() ? "Cleared the MPE expression of the selected notes."
            : selection.count == 0 ? "Select notes before clearing their MPE expression."
            : "No changes: the selected notes have no MPE expression.";
        if (!result.changed()) updateSelection();
    }
    // MIDI-08 part 4: Edit menu > MPE expression; draws a ready-made shape onto the selected notes. One history entry.
    void applyExpressionShape(ExpressionShape shape) {
        if (locked) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = processShapeExpression(pattern, selection, shape);
        selection = result.selection;
        if (result.changed()) changed();
        endEdit();
        statusMessage = result.changed() ? tr(TextId::rollMpeExpression) + ": " + shapeName(shape)
            : selection.count == 0 ? juce::String("Select notes before giving them MPE expression.")
            : juce::String("No changes: the selected notes already have that shape.");
        if (!result.changed()) updateSelection();
    }
    // MIDI-08 part 5: the lane under the grid shows the notes' velocity or one part of their MPE expression; in an
    // expression lane, dragging across notes draws their expression curve (see processDrawExpression).
    enum class NoteLane { velocity, pressure, bend, slide };
    NoteLane getNoteLane() const noexcept { return noteLane; }
    // REQ-06: up to four lanes stacked under the notes. getNoteLane() is the one last used; setNoteLane changes it.
    static constexpr std::size_t maxNoteLanes = 4;
    std::span<const NoteLane> shownNoteLanes() const noexcept { return shownLanes; }
    bool addNoteLane() {
        if (shownLanes.size() >= maxNoteLanes) return false;
        const int candidates[]{0, controllerLaneFirst + 1, controllerLaneFirst + 11, controllerLaneFirst + 64, 1};
        for (const int candidate : candidates) {
            const auto lane = static_cast<NoteLane>(candidate);
            if (candidate >= controllerLaneFirst && !controllerLanesAvailable) continue;
            if (std::find(shownLanes.begin(), shownLanes.end(), lane) != shownLanes.end()) continue;
            endEdit(); drag = Drag::none;
            shownLanes.push_back(lane);
            activeLane = shownLanes.size() - 1;
            noteLane = lane;
            repaint();
            return true;
        }
        return false;
    }
    // Hides the lane last used; its data stays in the clip.
    bool removeNoteLane() {
        if (shownLanes.size() <= 1) return false;
        endEdit(); drag = Drag::none;
        shownLanes.erase(shownLanes.begin() + static_cast<std::ptrdiff_t>(activeLane));
        activeLane = std::min(activeLane, shownLanes.size() - 1);
        noteLane = shownLanes[activeLane];
        repaint();
        return true;
    }
    // PARITY-06: how a press or drag writes into a controller lane.
    enum class ControllerDraw { freehand, steps, line };
    void setControllerDraw(ControllerDraw mode) {
        if (drag == Drag::expression) { drag = Drag::none; endEdit(); }
        controllerDraw = mode;
        cancelLine();
    }
    ControllerDraw getControllerDraw() const noexcept { return controllerDraw; }
    void setNoteLane(NoteLane lane) {
        if (!controllerLanesAvailable && static_cast<int>(lane) >= controllerLaneFirst) return;
        if (static_cast<int>(lane) < 0 || static_cast<int>(lane) > controllerLaneFirst + MidiControllerPoint::polyPressureLast || lane == noteLane) return;
        if (drag == Drag::expression) { drag = Drag::none; endEdit(); }
        if (const auto at = std::find(shownLanes.begin(), shownLanes.end(), lane); at != shownLanes.end())
            activeLane = static_cast<std::size_t>(at - shownLanes.begin());
        else shownLanes[activeLane] = lane;
        noteLane = lane;
        statusMessage = juce::String("Lane: ") + noteLaneName(lane)
            + (activeController() >= 0 ? ". Draw in the lane. Right-click a point to delete it."
                : lane == NoteLane::velocity ? "" : ". Drag across notes to draw it; with notes selected, only those change.");
        repaint();
    }
    static constexpr int controllerLaneFirst = 4;
    void setControllerLanesAvailable(bool available) {
        controllerLanesAvailable = available;
        if (available) return;
        if (activeController() >= 0) setNoteLane(NoteLane::velocity);
        std::erase_if(shownLanes, [](NoteLane lane) { return static_cast<int>(lane) >= controllerLaneFirst; });
        activeLane = static_cast<std::size_t>(std::find(shownLanes.begin(), shownLanes.end(), noteLane) - shownLanes.begin());
    }
    int activeController() const noexcept { return static_cast<int>(noteLane) - controllerLaneFirst; }
    // The ready-made MPE shapes are a fixed list, so each has an id (expressionShapeName() stays English for the tests).
    static juce::String shapeName(ExpressionShape shape) {
        static_assert(expressionShapeCount == 7 && static_cast<int>(TextId::rollShapeDarken) - static_cast<int>(TextId::rollShapeSwell) == 6,
                      "one catalogue id per MPE shape, in the order of ExpressionShape");
        return tr(static_cast<TextId>(static_cast<int>(TextId::rollShapeSwell) + static_cast<int>(shape)));
    }
    static juce::String noteLaneName(NoteLane lane) {
        const int controller = static_cast<int>(lane) - controllerLaneFirst;
        switch (controller) {
        case 1: return tr(TextId::rollCc1Modulation);
        case 7: return tr(TextId::rollCc7Volume);
        case 11: return tr(TextId::rollCc11Expression);
        case 64: return tr(TextId::rollCc64Sustain);
        case MidiControllerPoint::pitchBend: return tr(TextId::rollPitchBend);
        case MidiControllerPoint::channelPressure: return tr(TextId::rollChannelPressure);
        case MidiControllerPoint::programChange: return tr(TextId::rollProgramChange);
        default:
            if (MidiControllerPoint::isPolyPressure(controller))
                return "Key pressure " + noteName(MidiControllerPoint::polyKey(controller));
            if (controller >= 0) return "CC " + juce::String(controller);
            break;
        }
        switch (lane) {
        case NoteLane::velocity: return tr(TextId::rollVelocity);
        case NoteLane::pressure: return tr(TextId::rollMpePressure);
        case NoteLane::bend: return tr(TextId::rollMpePitchBend);
        case NoteLane::slide: return tr(TextId::rollMpeSlide);
        default: return {};
        }
        return "";
    }
    // One drawn line, from (fromStep, fromValue) to (toStep, toValue), lane values 0 (bottom) to 1 (top), as one
    // undo step. The velocity lane draws nothing here.
    void drawExpression(double fromStep, double fromValue, double toStep, double toValue) {
        if (locked || noteLane == NoteLane::velocity || activeController() >= 0) return;
        prepareClipboardAction();
        beginEdit();
        const bool drew = drawExpressionLine(fromStep, fromValue, toStep, toValue);
        endEdit();
        if (!drew) updateSelection();
    }
    bool canRedo() const noexcept { return historyPosition < history.size(); }
    void splitSelectedNotes() {
        if (locked) return;
        prepareClipboardAction();
        beginEdit();
        const auto result = processSplit(pattern, selection, insertionStep);
        selection = result.selection;
        if (result.changed()) changed();
        endEdit();
        if (!result.changed()) {
            statusMessage = result.status == ProcessingStatus::capacityExceeded
                ? "No changes: splitting these notes would exceed the note limit. Select fewer notes or delete notes first."
                : selection.count == 0 ? "Select notes before splitting."
                : "No changes: place the amber cursor inside a selected note using the ruler.";
            updateSelection();
        }
    }
    bool isProcessingPanelOpen() const noexcept { return panelOpen; }
    double getInsertionStep() const noexcept { return insertionStep; }
    void setInsertionStep(double step) {
        if (!std::isfinite(step)) return;
        insertionStep = PianoRollPattern::fromTicks(PianoRollPattern::toTicks(
            juce::jlimit(0.0, static_cast<double>(pattern.loopSteps), step)));
        if (useSongChord.getToggleState()) {
            updateChordInversionRange();
            refreshChordPreview();
        }
        statusMessage.clear();
        repaint();
        summaryMayHaveChanged(*this);
    }
    void undo() {
        endEdit();
        if (!canUndo()) return;
        restore(history[--historyPosition].before);
        if (onEditCommitted) onEditCommitted();
    }
    void redo() {
        endEdit();
        if (!canRedo()) return;
        restore(history[historyPosition++].after);
        if (onEditCommitted) onEditCommitted();
    }

    // What the edit now being reported by onChange did beyond the notes; empty at any other time.
    PianoRollEditDetails editDetails() const noexcept { return details; }
    // Set by an owner that keeps the controller lanes itself (multi-clip editing): the selected notes' points for
    // Copy and Duplicate, or nullopt to take them from the pattern as usual.
    std::function<std::optional<std::vector<MidiControllerPoint>>(const PianoRollSelection&)> selectionControllers;

    void setPattern(const PianoRollPattern& replacement) {
        if (!replacement.valid()) return;
        releaseAudition();
        ++grooveTargetRevision;
        pattern = replacement;
        lineAnchor.reset();
        selection.clear();
        activeId = 0;
        insertionStep = 0.0;
        drag = Drag::none;
        editOpen = false;
        history.clear();
        historyPosition = 0;
        changed();
    }

    // Removes every note as one undoable piano-roll edit (the toolbar Clear button).
    // Session cell deletion reloads the editor through setPattern instead.
    void clearAllNotes() {
        if (pattern.notes.size() == 0) return;
        releaseAudition();
        beginEdit();
        pattern.clear();
        selection.clear();
        activeId = 0;
        insertionStep = 0.0;
        drag = Drag::none;
        changed();
        endEdit();
    }

    void setPlayheadStep(double step) {
        if (playhead == step) return;
        const auto before = soundingPitches();
        const double previous = playhead;
        playhead = step;
        if (onPlayheadChanged) onPlayheadChanged(step);
        // Only the strip the line left and the one it entered change, plus the keyboard when another note sounds.
        const auto a = areas();
        for (const double at : {previous, playhead})
            if (std::isfinite(at) && at >= 0 && at < pattern.loopSteps)
                repaint(static_cast<int>(std::floor(stepX(at, a))) - 3, 0, 8, getHeight());
        if (soundingPitches() != before) repaint(a.piano);
    }
    // The pitches with a note under the playhead; the keyboard lights their keys.
    std::bitset<128> soundingPitches() const {
        std::bitset<128> pitches;
        if (!(std::isfinite(playhead) && playhead >= 0 && playhead < pattern.loopSteps)) return pitches;
        for (const auto& note : pattern.notes)
            if (note.pitch >= 0 && note.pitch < 128 && playhead >= note.startStep && playhead < note.startStep + note.lengthSteps)
                pitches.set(static_cast<std::size_t>(note.pitch));
        return pitches;
    }

    // Read-only while a take is being recorded into the clip that is open, so an
    // edit cannot collide with the notes being captured.
    void setLocked(bool lock) {
        if (locked == lock) return;
        locked = lock;
        if (lock) {
            releaseAudition();
            endEdit();
            if (hasKeyboardFocus(true)) giveAwayKeyboardFocus();
        }
        setInterceptsMouseClicks(!lock, !lock);
        setAlpha(lock ? 0.8f : 1.0f);
    }
    bool isLocked() const noexcept { return locked; }

    void releaseAudition() {
        releasePreviewNote();
        releaseChordPreview(true);
        if (drag == Drag::audition) drag = Drag::none;
    }

    void resized() override {
        layoutToolbar();
        panelTitle.setBounds(20, 48, getWidth() - 40, 24);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const int x = 16 + static_cast<int>(i) * ((getWidth() - 32) / 3);
            const int width = (getWidth() - 32) / 3;
            parameterLabels[i].setBounds(x, 78, 106, 26);
            parameters[i].setBounds(x + 112, 78, width - 120, 26);
        }
        if (tools.getSelectedId() == 5) {
            chordTypeLabel.setBounds(16, 113, 72, 26);
            chordType.setBounds(94, 113, 180, 26);
            seedLabel.setBounds(282, 113, 72, 26);
            seed.setBounds(360, 113, 110, 26);
            previewChordButton.setBounds(480, 113, 88, 28);
            useSongChord.setBounds(580, 113, 150, 26);
            scaleChord.setBounds(740, 113, 150, 26);
        } else if (tools.getSelectedId() == 11) {
            const int available = getWidth() - 220;
            const int modeWidth = juce::jmin(140, available / 4);
            progressionMode.setBounds(16, 113, modeWidth, 26);
            const int degreeWidth = (available - modeWidth - 24) / 4;
            for (std::size_t i = 0; i < progressionDegrees.size(); ++i)
                progressionDegrees[i].setBounds(24 + modeWidth + static_cast<int>(i) * degreeWidth, 113, degreeWidth - 6, 26);
        } else if (tools.getSelectedId() == 6) {
            scaleRootLabel.setBounds(16, 78, 54, 26);
            scaleRoot.setBounds(76, 78, 92, 26);
            scaleTypeLabel.setBounds(178, 78, 54, 26);
            scaleType.setBounds(238, 78, 170, 26);
            scaleHighlight.setBounds(424, 78, 140, 26);
            scaleSnap.setBounds(572, 78, 160, 26);
            chordSnap.setBounds(740, 78, 170, 26);
            followProjectScale.setBounds(16, 113, 170, 26);
            useProjectScale.setBounds(194, 113, 170, 26);
            projectScaleSummary.setBounds(380, 113, juce::jmax(0, getWidth() - 580), 26);
        } else if (tools.getSelectedId() == 24) {
            bassStyle.setBounds(16, 113, 190, 26);
            bassFills.setBounds(216, 113, 210, 26);
        } else if (tools.getSelectedId() == 18) {
            connectScale.setBounds(16, 113, 170, 26);
        } else if (tools.getSelectedId() == 22) {
            doubleScale.setBounds(16, 113, 170, 26);
        } else if (tools.getSelectedId() == 17) {
            shapeContour.setBounds(16, 113, 150, 26);
            seedMelodyPitches.setBounds(174, 113, 190, 26);
        } else if (tools.getSelectedId() == 16) {
            recombineMode.setBounds(16, 113, 190, 26);
            seedLabel.setBounds(214, 113, 96, 26);
            seed.setBounds(316, 113, 190, 26);
        } else if (tools.getSelectedId() == 13) {
            seedLabel.setBounds(16, 113, 106, 26);
            seed.setBounds(128, 113, 190, 26);
            seedMelodyPitches.setBounds(336, 113, 190, 26);
        } else if (tools.getSelectedId() == 12) {
            euclideanPitchMode.setBounds(16, 113, 170, 26);
            euclideanDegree.setBounds(194, 113, 106, 26);
            seedLabel.setBounds(310, 113, 82, 26);
            seed.setBounds(398, 113, 108, 26);
            euclideanOctave.setBounds(seed.getBounds());
        } else {
            seedLabel.setBounds(16, 113, 106, 26);
            seed.setBounds(128, 113, 190, 26);
            descending.setBounds(336, 113, 150, 26);
            randomizeScale.setBounds(336, 113, 170, 26);
            randomizeChords.setBounds(514, 113, 150, 26);
        }
        applyButton.setBounds(getWidth() - 184, 113, 78, 28);
        cancelButton.setBounds(getWidth() - 98, 113, 78, 28);
        panelHelp.setBounds(20, 145, getWidth() - 40, 22);
        const auto a = areas();
        pitchScroll.setBounds(a.grid.getRight() + 4, a.grid.getY(), 12, a.grid.getHeight());
        pitchViewButton.setBounds(a.piano.getX(), a.ruler.getY() + 1, a.piano.getWidth(), a.ruler.getHeight() - 2);
    }

    // The toolbar row (UISCALE-11). The title, then every label and button as wide as its text in the current
    // language, left to right from the Edit button. A row that is too narrow first takes width from the sliders and
    // drop-downs, then narrows everything in step, so nothing reaches the Edit button or leaves the editor.
    static constexpr float toolbarLeastScale = 0.6f;
    static juce::Font titleFont() { return juce::Font(juce::FontOptions(15.0f, juce::Font::bold)); }
    static juce::String toolbarTitle() { return tr(TextId::viewPianoRoll).toUpperCase(); }
    static int textWidth(const juce::Font& font, const juce::String& text) {
        return static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(font, text)));
    }
    static int labelWidthFor(const juce::Label& label) {
        return textWidth(label.getFont(), label.getText()) + label.getBorderSize().getLeftAndRight() + 2;
    }
    int buttonWidthFor(juce::TextButton& button, int least) {
        return juce::jmax(least, textWidth(getLookAndFeel().getTextButtonFont(button, 28), button.getButtonText()) + 18);
    }
    int toolbarStart() const {
        const auto font = titleFont();
        return juce::jmax(104, 12 + juce::jmax(textWidth(font, toolbarTitle()), textWidth(font, tr(TextId::rollStepRec))) + 8);
    }
    void layoutToolbar() {
        struct Item { juce::Component* control; int width; int least; };   // least: how narrow a slider or drop-down may get
        const auto fixed = [](juce::Component& c, int width) { return Item{&c, width, width}; };
        std::array<Item, 13> items{{
            fixed(editActionsButton, buttonWidthFor(editActionsButton, 40)),
            fixed(snapLabel, labelWidthFor(snapLabel)), {&snap, 76, 52},
            fixed(velocityLabel, labelWidthFor(velocityLabel)), {&velocity, 96, 64},
            fixed(probabilityLabel, labelWidthFor(probabilityLabel)), {&probability, 96, 62},
            fixed(clearButton, buttonWidthFor(clearButton, 52)),
            fixed(exampleButton, buttonWidthFor(exampleButton, 88)),
            {&tools, 104, 72},
            fixed(toolButton, buttonWidthFor(toolButton, 47)),
            fixed(undoButton, buttonWidthFor(undoButton, 43)),
            fixed(redoButton, buttonWidthFor(redoButton, 43)) }};
        const int gap = 4, start = toolbarStart();
        const int room = juce::jmax(0, getWidth() - 8 - start - gap * static_cast<int>(items.size() - 1));
        int total = 0, spare = 0;
        for (const auto& item : items) { total += item.width; spare += item.width - item.least; }
        if (total > room && spare > 0) {
            const int give = juce::jmin(total - room, spare);
            total = 0;
            for (auto& item : items) { item.width -= (item.width - item.least) * give / spare; total += item.width; }
        }
        const double scale = total > room && total > 0 ? static_cast<double>(room) / total : 1.0;
        // Twice: a label attached to its slider or drop-down is moved by JUCE when that control moves, so the
        // labels get their own place again once every control has its own.
        for (int pass = 0; pass < 2; ++pass) {
            int x = start;
            for (const auto& item : items) {
                const int width = static_cast<int>(item.width * scale);
                item.control->setBounds(x, 8, width, 28);
                x += width + gap;
            }
        }
    }

    void paint(juce::Graphics& g) override {
        const auto a = areas();
        g.fillAll(juce::Colour(0xff16171b));
        g.setColour(juce::Colour(0xff4fe0b6));
        g.setFont(titleFont());
        if (stepRecording) g.setColour(juce::Colour(0xffff6b6b));
        g.drawText(stepRecording ? tr(TextId::rollStepRec) : toolbarTitle(), 12, 7, toolbarStart() - 16, 29, juce::Justification::centredLeft);

        if (panelOpen) {
            g.setColour(juce::Colour(0xff1d1f24));
            g.fillRoundedRectangle(10.0f, 44.0f, static_cast<float>(getWidth() - 20), 128.0f, 5.0f);
            g.setColour(juce::Colour(0xff363940));
            g.drawRoundedRectangle(10.0f, 44.0f, static_cast<float>(getWidth() - 20), 128.0f, 5.0f, 1.0f);
        }

        g.setColour(juce::Colour(0xff1d1f24));
        g.fillRect(a.ruler);
        g.setFont(juce::FontOptions(10.5f));
        const auto rowHeight = rowSize(a);
        for (int screenRow = 0; screenRow < visiblePitches; ++screenRow) {
            const auto row = topRow() - screenRow;
            const auto y = a.grid.getY() + screenRow * rowHeight;
            const juce::Rectangle<float> rowBounds(static_cast<float>(a.grid.getX()), y,
                                                  static_cast<float>(a.grid.getWidth()), rowHeight);
            const juce::Rectangle<float> key(static_cast<float>(a.piano.getX()), y,
                                             static_cast<float>(a.piano.getWidth()), rowHeight);
            if (row >= rows.count) {   // fewer rows than fit: the space above the highest is left empty
                g.setColour(juce::Colour(0xff131417));
                g.fillRect(rowBounds);
                g.fillRect(key);
                continue;
            }
            const auto pitch = rows.pitches[static_cast<std::size_t>(row)];
            const auto role = keyScale(pitch);
            g.setColour(role == ScaleRole::root ? juce::Colour(0xff1f3530)
                              : role == ScaleRole::tone ? juce::Colour(0xff1c2a27)
                              : role == ScaleRole::outside && pitchView == PitchView::scale ? juce::Colour(0xff2a1e21)
                              : isBlack(pitch) ? juce::Colour(0xff17181c) : juce::Colour(0xff1e2025));
            g.fillRect(rowBounds);
            g.setColour(pitch % 12 == 0 ? juce::Colour(0xff33363d) : juce::Colour(0xff222429));
            g.drawHorizontalLine(juce::roundToInt(y + rowHeight),
                                 static_cast<float>(a.grid.getX()), static_cast<float>(a.grid.getRight()));
            // Hidden pitches between this row and the one above: a brighter line marks the fold.
            const bool folded = row + 1 < rows.count && rows.pitches[static_cast<std::size_t>(row + 1)] != pitch + 1;
            const auto light = keyLight(pitch);
            const bool lit = light.state != KeyState::none;
            g.setColour(lit && !isBlack(pitch) ? light.colour : juce::Colour(0xffe2e4e7));
            g.fillRect(key);
            if (isBlack(pitch)) {
                g.setColour(lit ? light.colour.darker(0.35f) : juce::Colour(0xff1a1b1f));
                g.fillRect(key.withWidth(key.getWidth() * 0.72f));
            }
            // The scale's root, its other notes and (in Scale rows) a note's pitch outside it, as on the grid.
            if (role != ScaleRole::none) {
                g.setColour(role == ScaleRole::root ? juce::Colour(0xff4fe0b6)
                            : role == ScaleRole::tone ? juce::Colour(0xff2f7f69) : juce::Colour(0xffd9645a));
                if (role != ScaleRole::outside || pitchView == PitchView::scale)
                    g.fillRect(key.withWidth(role == ScaleRole::root ? 5.0f : 3.0f));
            }
            g.setColour(juce::Colour(0xffa6abb2));
            g.drawHorizontalLine(juce::roundToInt(y + rowHeight), key.getX(), key.getRight());
            if (folded) {
                g.setColour(juce::Colour(0xff565b64));
                g.drawHorizontalLine(juce::roundToInt(y), key.getX(), static_cast<float>(a.grid.getRight()));
            }
            // Every key's name when there is room for it, or only the Cs; with rows hidden the keys no longer say
            // which pitches they are by their place, so every key is named.
            if (pitch % 12 == 0 || ((keyLabels == KeyLabels::all || pitchView != PitchView::all) && rowHeight >= 8.0f)) {
                g.setColour(isBlack(pitch) && !lit ? juce::Colour(0xffc4c8ce) : juce::Colour(0xff4a4f57));
                g.setFont(juce::FontOptions(juce::jmin(10.5f, rowHeight - 1.0f)));
                g.drawText(noteName(pitch), (isBlack(pitch) ? key.withWidth(key.getWidth() * 0.72f) : key).reduced(3.0f, 0.0f),
                           juce::Justification::centredRight);
                g.setFont(juce::FontOptions(10.5f));
            }
        }

        // INTEL-01: the Song chords' tones, as faint bands on their rows for as long as each chord lasts (its root
        // brighter), so notes can be placed on the harmony the chord track holds.
        {
            const auto rowHeight = rowSize(a);
            for (const auto& span : songChordSpans()) {
                const float left = stepX(span.start, a), right = stepX(span.end, a);
                for (int screenRow = 0; ; ++screenRow) {
                    const auto row = topRow() - screenRow;
                    if (row < firstRow || row < 0) break;
                    const auto y = a.grid.getY() + screenRow * rowHeight;
                    if (y > static_cast<float>(a.grid.getBottom())) break;
                    if (row >= rows.count) continue;
                    const int pitch = rows.pitches[static_cast<std::size_t>(row)];
                    if (((span.classes >> (pitch % 12)) & 1u) == 0) continue;
                    g.setColour(pitch % 12 == span.root ? juce::Colour(0x3384c6ff) : juce::Colour(0x1f84c6ff));
                    g.fillRect(juce::Rectangle<float>(left, y, right - left, rowHeight));
                }
            }
        }
        for (int step = 0; step <= pattern.loopSteps; ++step) {
            const auto x = stepX(step, a);
            const bool bar = step % 16 == 0;
            const bool beat = step % 4 == 0;
            g.setColour(bar ? juce::Colour(0xff41454d) : beat ? juce::Colour(0xff2d3036)
                                                                        : juce::Colour(0xff222429));
            g.drawVerticalLine(juce::roundToInt(x), static_cast<float>(a.grid.getY()),
                               static_cast<float>(a.grid.getBottom()));
            if (step < pattern.loopSteps && beat) {
                g.setColour(bar ? juce::Colour(0xffe8eaed) : juce::Colour(0xff8a9098));
                g.drawText(bar ? juce::String(step / 16 + 1)
                               : juce::String(step / 16 + 1) + "." + juce::String((step % 16) / 4 + 1),
                           juce::roundToInt(x) + 4, a.ruler.getY(),
                           juce::roundToInt(stepSize(a) * 4) - 4, a.ruler.getHeight(),
                           juce::Justification::centredLeft);
            }
        }
        forEachGhostNote(ghostClips, pattern.loopSteps, [&](const PianoRollGhostNote& ghost) { paintGhost(g, ghost, a); });
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (!selection.contains(pattern.notes[i].id)) paintNote(g, pattern.notes[i], a, false);
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (selection.contains(pattern.notes[i].id)) paintNote(g, pattern.notes[i], a, true);
        // Names go on after every block, so a name beside a short note is not covered by another.
        for (const auto& [id, label] : noteLabels()) {
            const auto* note = pattern.find(id);
            const auto tint = noteTint ? noteTint(id) : std::nullopt;
            const auto chosen = ui::noteColourFor(note->pitch);
            const auto fill = tint ? *tint : chosen.value_or(juce::Colour(0xff3fc9a2));
            drawNoteLabel(g, label, !label.inside ? juce::Colour(0xffe8eaed)
                : chosen || tint ? noteInk(selection.contains(id) ? fill.brighter(0.55f) : fill) : juce::Colour(0xff073b2c));
        }
        if (drag == Drag::marquee) {
            g.setColour(juce::Colour(0x304ce3cb));
            g.fillRect(marquee);
            g.setColour(juce::Colour(0xff4fe0b6));
            g.drawRect(marquee, 1.0f);
        }

        const auto lastUsed = noteLane;
        for (std::size_t index = 0; index < shownLanes.size(); ++index) {
            noteLane = shownLanes[index];
            auto lane = a;
            lane.velocity = a.lanes.withHeight(a.velocity.getHeight()).translated(0, a.velocity.getHeight() * static_cast<int>(index));
            g.setColour(juce::Colour(0xff131417));
            g.fillRect(lane.velocity);
            g.setFont(juce::FontOptions(10.5f));
            g.setColour(juce::Colour(0xff686d75));
            g.drawText(noteLaneName(noteLane), lane.piano.getX(), lane.velocity.getY() + 3, lane.piano.getWidth(), 16,
                       juce::Justification::centredLeft);
            g.setColour(juce::Colour(0xff4a4e55));
            g.drawText("Choose lane", lane.piano.getX(), lane.velocity.getY() + 17, lane.piano.getWidth(), 14, juce::Justification::centredLeft);
            for (int level = 0; level <= 2; ++level) {
                g.setColour(juce::Colour(0xff24262b));
                const auto y = velocityY(level / 2.0f, lane);
                g.drawHorizontalLine(juce::roundToInt(y), static_cast<float>(lane.velocity.getX()),
                                     static_cast<float>(lane.velocity.getRight()));
            }
            if (activeController() >= 0) {
                juce::Graphics::ScopedSaveState saved(g);
                g.reduceClipRegion(lane.velocity);
                paintControllerLane(g, lane);
            } else {
                for (const auto& note : pattern.notes)
                    if (!selection.contains(note.id)) paintLaneNote(g, note, lane, false);
                for (const auto& note : pattern.notes)
                    if (selection.contains(note.id)) paintLaneNote(g, note, lane, true);
            }
            if (index > 0) {
                g.setColour(juce::Colour(0xff2c2e34));
                g.drawHorizontalLine(lane.velocity.getY(), static_cast<float>(a.piano.getX()), static_cast<float>(lane.velocity.getRight()));
            }
        }
        noteLane = lastUsed;

        const auto cursorX = juce::jlimit(static_cast<float>(a.grid.getX()) + 1.0f,
                                        static_cast<float>(a.grid.getRight()) - 1.0f, stepX(insertionStep, a));
        g.setColour(juce::Colour(0x75ffcc74));
        g.drawLine(cursorX, static_cast<float>(a.ruler.getBottom()), cursorX,
                   static_cast<float>(a.grid.getBottom()), 1.0f);
        if (midiDropStep >= 0) {   // where a dragged MIDI clip would start
            const auto dropX = juce::jlimit(static_cast<float>(a.grid.getX()) + 1.0f, static_cast<float>(a.grid.getRight()) - 1.0f,
                                            stepX(midiDropStep, a));
            g.setColour(juce::Colour(0xffffcc74));
            g.drawLine(dropX, static_cast<float>(a.ruler.getY()), dropX, static_cast<float>(a.grid.getBottom()), 2.0f);
        }
        juce::Path cursorMarker;
        cursorMarker.addTriangle(cursorX - 4.0f, static_cast<float>(a.ruler.getY()) + 2.0f,
                                 cursorX + 4.0f, static_cast<float>(a.ruler.getY()) + 2.0f,
                                 cursorX, static_cast<float>(a.ruler.getY()) + 9.0f);
        g.setColour(juce::Colour(0xffffcc74));
        g.fillPath(cursorMarker);

        if (std::isfinite(playhead) && playhead >= 0 && playhead < pattern.loopSteps) {
            const auto x = stepX(playhead, a);
            g.setColour(juce::Colour(0xffe8eaed));
            g.drawLine(x, static_cast<float>(a.ruler.getY()), x,
                       static_cast<float>(a.lanes.getBottom()), 1.8f);
        }
        g.setColour(hasKeyboardFocus(false) ? juce::Colour(0xff4fe0b6) : juce::Colour(0xff2c2e34));
        g.drawRect(a.grid);
        g.setFont(juce::FontOptions(11.0f));
        g.setColour(juce::Colour(0xff9ea3ab));
        juce::String status = juce::String(pattern.loopSteps / 16.0, 0) + "-bar loop  |  "
            + noteName(rows.pitches[static_cast<std::size_t>(firstRow)]) + " - "
            + noteName(rows.pitches[static_cast<std::size_t>(juce::jmin(topRow(), rows.count - 1))])
            + (pitchView == PitchView::used ? juce::String(" (used rows)") : pitchView == PitchView::scale ? " (" + scaleName() + " rows)" : juce::String()) + "  |  "
            + juce::String(static_cast<int>(pattern.notes.size())) + "/" + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + " notes";
        status += "  |  " + juce::String(static_cast<int>(selection.count)) + " selected";
        if (selection.count >= 3) {   // REQ-46: the chord the selected notes spell, if they spell one.
            music::ChordNotes chosen;
            for (const auto& note : pattern.notes)
                if (selection.contains(note.id)) chosen.add(note.pitch);
            if (const auto chord = chosen.reading(projectMusicalScale); !chord.empty())
                status += "  |  " + locale::tr(locale::Id::chordReadoutLabel) + " " + juce::String::fromUTF8(chord.c_str());
        }
        status += "  |  Edit cursor: step " + juce::String(insertionStep + 1.0, 3);
        if (editingClips > 1) status += "  |  editing " + juce::String(editingClips) + " clips";
        if (pattern.groove.on()) status += "  |  Groove on: notes play shifted, shown as written";
        if (ghostSource != GhostNoteSource::off) {
            const auto ghosts = static_cast<int>(ghostNoteCount());
            status += "  |  " + juce::String(ghosts) + (ghosts == 1 ? " ghost note" : " ghost notes");
        }
        if (const auto* note = pattern.find(activeId))
            status += "  |  " + noteName(note->pitch) + ": step " + juce::String(note->startStep + 1, 3)
                   + ", length " + juce::String(note->lengthSteps, 3) + ", velocity "
                   + juce::String(juce::roundToInt(note->velocity * 127.0f)) + ", chance "
                   + juce::String(juce::roundToInt(note->probability * 100.0f)) + "%";
        if (statusMessage.isNotEmpty()) status = statusMessage;
        g.drawText(status, 12, a.lanes.getBottom() + 4, getWidth() - 24, 17,
                   juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff686d75));
        if (!compactPanel())
            g.drawText("Click: add  |  Right-click or right-drag: erase  |  Shift-drag: select  |  Ctrl C / V / D: clipboard  |  Alt S/U/R/Q/C/L/I/V/A: tools",
                       12, a.lanes.getBottom() + 21, getWidth() - 24, 17, juce::Justification::centredLeft);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        endEdit();
        grabKeyboardFocus();
        if (const auto all = areas(); e.position.y >= all.lanes.getY() && e.position.y < all.lanes.getBottom()) {
            activeLane = std::min(shownLanes.size() - 1, static_cast<std::size_t>((e.position.y - all.lanes.getY()) / all.velocity.getHeight()));
            noteLane = shownLanes[activeLane];
            repaint();
        }
        const auto a = areas();
        drag = Drag::none;
        statusMessage.clear();
        if (a.ruler.contains(e.getPosition()) && !e.mods.isPopupMenu()) {
            setInsertionStep(snapStep(e.position.x, a));
            return;
        }
        if (a.piano.contains(e.getPosition())) {
            if (!e.mods.isPopupMenu()) {
                drag = Drag::audition;
                preview(pitchAt(e.position.y, a));
            }
            return;
        }
        if (e.position.x < a.velocity.getX() && e.position.y >= a.velocity.getY() && e.position.y < a.velocity.getBottom()
            && !e.mods.isPopupMenu()) {   // MIDI-08 part 5: the lane's name switches what it shows
            juce::Component::SafePointer<PianoRollEditor> safe(this);
            buildLaneMenu().showMenuAsync(juce::PopupMenu::Options{}, [safe](int action) {
                if (safe) safe->chooseLane(action);
            });
            return;
        }
        if (a.velocity.contains(e.getPosition()) && noteLane != NoteLane::velocity) {
            if (locked) return;
            if (e.mods.isPopupMenu()) {
                if (activeController() >= 0) eraseControllerAt(e.position, a);
                return;
            }
            expressionFrom = { laneStep(e.position.x, a), laneValue(e.position.y, a) };
            if (lineToolActive()) { clickLine(expressionFrom); return; }
            beginEdit();
            drag = Drag::expression;
            if (activeController() >= 0) drawControllerLine(expressionFrom, expressionFrom);
            else drawExpressionLine(expressionFrom.first, expressionFrom.second, expressionFrom.first, expressionFrom.second);
            repaint();
            return;
        }
        if (a.velocity.contains(e.getPosition())) {
            const auto hit = hitVelocity(e.position.x, a);
            if (hit != 0 && !selection.contains(hit)) selectOnly(hit);
            activeId = hit;
            if (hit != 0 && !e.mods.isPopupMenu()) {
                beginEdit();
                if (e.mods.isAltDown()) {
                    drag = Drag::velocityDeviation;
                    deviationDragStart = pattern.find(hit)->performance.velocityDeviation;
                } else {
                    drag = Drag::velocity;
                    changeVelocity(e.position.y, a);
                }
            }
            updateSelection();
            return;
        }
        if (!a.grid.contains(e.getPosition())) return;
        const auto hit = hitNote(e.position, a);
        if (e.mods.isPopupMenu()) {   // REQ-28: erase what is under the pointer, and keep erasing while it is held
            beginEdit();
            if (hit != 0) {
                if (!selection.contains(hit)) selectOnly(hit);
                for (std::size_t i = 0; i < selection.count; ++i) pattern.erase(selection.ids[i]);
                selection.clear();
                activeId = 0;
                changed();
            }
            drag = Drag::erase;
            dragOrigin = e.position;
            return;
        }
        dragOrigin = e.position;
        if (hit == 0 && e.mods.isShiftDown()) {
            setInsertionStep(snapStep(e.position.x, a));
            marqueeBase = e.mods.isCtrlDown() || e.mods.isCommandDown() ? selection : PianoRollSelection {};
            selection = marqueeBase;
            activeId = selection.count != 0 ? selection.ids[0] : 0;
            marquee = {};
            drag = Drag::marquee;
        } else if (hit == 0) {
            beginEdit();
            setInsertionStep(snapStep(e.position.x, a));
            const auto clickedPitch = pitchAt(e.position.y, a);
            const auto chordPitch = songChordPitch(clickedPitch, insertionStep);
            const auto createdPitch = chordPitch ? *chordPitch : scaleSettings.snap ? snapPitchToScale(clickedPitch, scaleSettings) : clickedPitch;
            const auto created = pattern.add(createdPitch, insertionStep,
                                             rememberedLength > 0.0 ? rememberedLength : (snapSteps() > 0.0 ? snapSteps() : 1.0),
                                             rememberedVelocity, rememberedProbability);
            selectOnly(created);
            if (created != 0) {
                dragPattern = pattern;
                dragOriginal = *pattern.find(created);
                drag = Drag::move;
                dragCreated = true;
                holdRows();
                changed();
            } else {
                endEdit();
                updateSelection();
            }
        } else if (e.mods.isCtrlDown() || e.mods.isCommandDown()) {
            selection.toggle(hit);
            activeId = selection.contains(hit) ? hit : selection.count != 0 ? selection.ids[0] : 0;
        } else {
            if (!selection.contains(hit)) selectOnly(hit);
            activeId = hit;
        }
        if (hit != 0 && selection.contains(hit)) {
            const auto* note = pattern.find(hit);
            dragOriginal = *note;
            dragPattern = pattern;
            beginEdit();
            const auto bounds = noteBounds(*note, a);
            drag = e.position.x >= bounds.getRight() - juce::jmin(6.0f, bounds.getWidth() * 0.4f)
                 ? Drag::resize : Drag::move;
            dragCreated = false;
            holdRows();
        }
        updateSelection();
    }

    void mouseDoubleClick(const juce::MouseEvent&) override {}

    void mouseDrag(const juce::MouseEvent& e) override {
        const auto a = areas();
        if (drag == Drag::audition) {
            if (a.piano.contains(e.getPosition())) preview(pitchAt(e.position.y, a));
            else releaseAudition();
            return;
        }
        if (drag == Drag::marquee) {
            marquee = juce::Rectangle<float>(dragOrigin, e.position).getIntersection(a.grid.toFloat());
            selection = marqueeBase;
            for (std::size_t i = 0; i < pattern.notes.size(); ++i)
                if (noteBounds(pattern.notes[i], a).intersects(marquee)) selection.add(pattern.notes[i].id);
            activeId = selection.count != 0 ? selection.ids[0] : 0;
            updateSelection();
            return;
        }
        if (drag == Drag::erase) {
            // Walk the line from the last position, so a fast drag does not jump over notes.
            const int samples = 1 + static_cast<int>(dragOrigin.getDistanceFrom(e.position) / 2.0f);
            bool erased = false;
            for (int i = 1; i <= samples; ++i) {
                const auto p = dragOrigin + (e.position - dragOrigin) * (static_cast<float>(i) / static_cast<float>(samples));
                if (!a.grid.contains(p.roundToInt())) continue;
                if (const auto hit = hitNote(p, a); hit != 0) erased = pattern.erase(hit) || erased;
            }
            dragOrigin = e.position;
            if (erased) {
                selection.retain(pattern);
                if (pattern.find(activeId) == nullptr) activeId = selection.count != 0 ? selection.ids[0] : 0;
                changed();
            }
            return;
        }
        if (drag == Drag::velocity) { changeVelocity(e.position.y, a); return; }
        if (drag == Drag::velocityDeviation) {
            const int deviation = std::clamp(deviationDragStart - juce::roundToInt(
                127.0f * e.getDistanceFromDragStartY() / std::max(1, a.velocity.getHeight() - 18)), 0, 127);
            setSelectedPerformance([deviation](auto& value) { value.velocityDeviation = deviation; });
            return;
        }
        if (drag == Drag::expression) {   // MIDI-08 part 5: a line from the last position, so a fast drag leaves no gaps
            const std::pair<double, double> to { laneStep(e.position.x, a), laneValue(e.position.y, a) };
            if (activeController() >= 0) drawControllerLine(expressionFrom, to);
            else drawExpressionLine(expressionFrom.first, expressionFrom.second, to.first, to.second);
            expressionFrom = to;
            repaint();
            return;
        }
        const auto* current = pattern.find(activeId);
        if (current == nullptr) return;
        const auto delta = (e.position.x - dragOrigin.x) / stepSize(a);
        if (drag == Drag::move) {
            moveSelection(dragPattern,
                snapTime(dragOriginal.startStep + delta) - dragOriginal.startStep,
                pitchDeltaForRows(dragRows, dragOriginal.pitch, -juce::roundToInt((e.position.y - dragOrigin.y) / rowSize(a))), true);
        } else if (drag == Drag::resize) {
            const auto end = snapTime(dragOriginal.startStep + dragOriginal.lengthSteps + delta);
            resizeSelection(dragPattern, end - dragOriginal.startStep - dragOriginal.lengthSteps);
        }
    }

    void mouseUp(const juce::MouseEvent& e) override {
        // The line tool also takes one press, drag and release.
        if (lineAnchor && lineToolActive() && e.getDistanceFromDragStart() > 4) {
            const auto a = areas();
            if (a.velocity.contains(e.mouseDownPosition.roundToInt()) && !e.mods.isPopupMenu())
                clickLine({ laneStep(e.position.x, a), laneValue(e.position.y, a) });
        }
        releaseAudition();
        drag = Drag::none;
        endEdit();
        releaseRows();
        repaint();
        summaryMayHaveChanged(*this);
    }

    void mouseExit(const juce::MouseEvent&) override { releaseAudition(); }

    // The names written on the shown notes, by note id.
    std::vector<std::pair<std::uint32_t, NoteLabel>> noteLabels() const {
        const auto a = areas();
        std::vector<const PianoRollNote*> shown;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (rowOnScreen(rows.rowOf(pattern.notes[i].pitch))) shown.push_back(&pattern.notes[i]);
        std::sort(shown.begin(), shown.end(), [](const auto* x, const auto* y) {
            return x->pitch != y->pitch ? x->pitch < y->pitch : x->startStep < y->startStep;
        });
        std::vector<std::pair<std::uint32_t, NoteLabel>> labels;
        for (std::size_t i = 0; i < shown.size(); ++i) {
            const bool followed = i + 1 < shown.size() && shown[i + 1]->pitch == shown[i]->pitch;
            const float freeRight = followed ? noteBounds(*shown[i + 1], a).getX() : static_cast<float>(a.grid.getRight());
            if (const auto label = layoutNoteLabel(noteBounds(*shown[i], a), freeRight, noteName(shown[i]->pitch)))
                labels.push_back({shown[i]->id, *label});
        }
        return labels;
    }

    // A block too small for any text still says which note it is under the pointer.
    juce::String getTooltip() override {
        const auto* note = pattern.find(hitNote(getMouseXYRelative().toFloat(), areas()));
        return note != nullptr ? noteName(note->pitch) : juce::String();
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto a = areas();
        if (const auto* note = pattern.find(hitNote(e.position, a))) {
            const auto bounds = noteBounds(*note, a);
            setMouseCursor(e.position.x >= bounds.getRight() - juce::jmin(6.0f, bounds.getWidth() * 0.4f)
                               ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
        } else setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override {
        if (wheel.deltaY == 0.0f) return;
        if (event.mods.isCtrlDown()) {
            const auto a = areas();
            const int pitchUnderPointer = pitchAt(event.position.y, a);
            const int oldRows = visiblePitches;
            const double verticalFraction = juce::jlimit(0.0, 0.999999,
                static_cast<double>(event.position.y - a.grid.getY()) / a.grid.getHeight());
            const int screenRow = juce::jlimit(0, oldRows - 1, static_cast<int>(verticalFraction * oldRows));
            visiblePitches = juce::jlimit(8, 48, visiblePitches + (wheel.deltaY > 0 ? -2 : 2));
            const int row = rows.rowOf(pitchUnderPointer);
            const int newScreenRow = juce::jlimit(0, visiblePitches - 1, static_cast<int>(verticalFraction * visiblePitches));
            if (row >= 0) firstRow = juce::jlimit(0, juce::jmax(0, rows.count - visiblePitches), row - visiblePitches + 1 + newScreenRow);
            updatePitchScroll();
            resized();
            repaint();
        } else setFirstRow(firstRow + (wheel.deltaY > 0 ? 3 : -3));
    }

    // ---- screen readers (UISCALE-03) ----
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return makeCanvasHandler(*this); }
    // "2 of 12 notes selected, active note E4 at step 5, edit cursor at step 1".
    juce::String accessibleSummary() const override {
        const auto total = static_cast<int>(pattern.notes.size());
        auto text = total == 0 ? juce::String("No notes")
                               : juce::String(static_cast<int>(selection.count)) + " of " + ui::spokenCount(total, "note", "notes") + " selected";
        if (const auto* note = selection.count != 0 ? pattern.find(activeId) : nullptr)
            text += ", active note " + noteName(note->pitch) + " at step " + ui::spokenNumber(note->startStep + 1.0);
        return text + ", edit cursor at step " + ui::spokenNumber(insertionStep + 1.0);
    }
    juce::String accessibleTransientDetail() const override {
        return std::isfinite(playhead) && playhead >= 0 && playhead < pattern.loopSteps
            ? "Playing step " + juce::String(static_cast<int>(playhead) + 1) : juce::String();
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (locked || !hasKeyboardFocus(true)) return false;
        const auto code = key.getKeyCode();
        const auto letter = code >= 'a' && code <= 'z' ? code - 'a' + 'A' : code;
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        bool textEntry = false;
        for (auto* c = focused; c != nullptr && c != this; c = c->getParentComponent())
            textEntry = textEntry || dynamic_cast<juce::TextEditor*>(c) != nullptr;
        if (lineAnchor && code == juce::KeyPress::escapeKey && !textEntry) { cancelLine(); return true; }
        if (panelOpen && code == juce::KeyPress::escapeKey && !textEntry) { closeToolPanel(); return true; }
        if (key.getModifiers().isAltDown() && !key.getModifiers().isCtrlDown()
            && !key.getModifiers().isCommandDown()) {
            if ((code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) && !textEntry
                && !key.getModifiers().isShiftDown()) {
                transposeSelectedNotesInScale(code == juce::KeyPress::upKey ? 1 : -1);
                return true;
            }
            const auto tool = letter == 'S' ? 1 : letter == 'U' ? 2 : letter == 'R' ? 3
                            : letter == 'Q' ? 4 : letter == 'C' ? 5 : letter == 'L' ? 6
                            : letter == 'I' ? (key.getModifiers().isShiftDown() ? 8 : 7)
                            : letter == 'V' ? 9 : letter == 'A' ? 10 : 0;
            if (tool != 0 && !textEntry) {
                if (isImmediateTool(tool)) runImmediateTool(tool); else openToolPanel(tool);
                return true;
            }
            return false;
        }
        if ((key.getModifiers().isCtrlDown() || key.getModifiers().isCommandDown())
            && !key.getModifiers().isAltDown() && !textEntry) {
            if (letter == 'Z') { if (key.getModifiers().isShiftDown()) redo(); else undo(); return true; }
            if (letter == 'Y') { redo(); return true; }
            if (letter == 'A') { selection.selectAll(pattern); activeId = selection.count ? selection.ids[0] : 0; updateSelection(); return true; }
            if (letter == 'C') { copyNotes(); return true; }
            if (letter == 'V') { pasteNotes(); return true; }
            if (letter == 'D') { duplicateNotes(); return true; }
            return false;
        }
        if (!hasKeyboardFocus(false)
            || (key.getModifiers().isAnyModifierKeyDown() && !key.getModifiers().isShiftDown())) return false;
        if (code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey) {
            setFirstRow(firstRow + (code == juce::KeyPress::pageUpKey ? 12 : -12));
            return true;
        }
        if (stepRecording && !key.getModifiers().isShiftDown()
            && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)) {
            advanceStep(code == juce::KeyPress::rightKey ? 1 : -1);
            repaint();
            return true;
        }
        const auto* note = pattern.find(activeId);
        if (note == nullptr) return false;
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
            eraseSelected();
            return true;
        }
        if (code != juce::KeyPress::leftKey && code != juce::KeyPress::rightKey
            && code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
        if (key.getModifiers().isShiftDown()
            && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)) {
            transposeSelectedNotes(code == juce::KeyPress::upKey ? 12 : -12);
            return true;
        }
        beginEdit();
        const auto before = pattern;
        if (key.getModifiers().isShiftDown() && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)) {
            resizeSelection(before, code == juce::KeyPress::rightKey ? (snapSteps() > 0 ? snapSteps() : PianoRollPattern::timeQuantum)
                                                                      : -(snapSteps() > 0 ? snapSteps() : PianoRollPattern::timeQuantum));
        } else {
            moveSelection(before,
                code == juce::KeyPress::rightKey ? (snapSteps() > 0 ? snapSteps() : PianoRollPattern::timeQuantum)
                    : code == juce::KeyPress::leftKey ? -(snapSteps() > 0 ? snapSteps() : PianoRollPattern::timeQuantum) : 0,
                pitchDeltaForRows(rows, note->pitch, code == juce::KeyPress::upKey ? 1 : code == juce::KeyPress::downKey ? -1 : 0), false);
            if (const auto* moved = pattern.find(activeId)) revealPitch(moved->pitch);
        }
        endEdit();
        return true;
    }

    void focusLost(FocusChangeType) override { releaseAudition(); endEdit(); drag = Drag::none; releaseRows(); repaint(); }
    void focusGained(FocusChangeType) override { repaint(); }
    void visibilityChanged() override { if (!isShowing()) { releaseAudition(); endEdit(); drag = Drag::none; } }

private:
    struct Areas { juce::Rectangle<int> ruler, piano, grid, velocity, lanes; };
    enum class Drag { none, move, resize, velocity, velocityDeviation, audition, marquee, expression, erase };
    int deviationDragStart{};
    ControllerDraw controllerDraw{ControllerDraw::freehand};
    std::optional<std::pair<double, double>> lineAnchor;   // the line tool's first click: step, value 0..1
    int lineAnchorController{-1};
    bool dragCreated{};   // the move drag is placing a note this click made
    static constexpr int lowestPitch = 0, highestPitch = 127, defaultVisiblePitches = 24;
    int visiblePitches { defaultVisiblePitches };
    bool compactPanel() const { return panelOpen && getHeight() < 378; }

    Areas areas() const {
        const int panelOffset = panelOpen ? 136 : 0;
        const int gridX = 64, gridY = 68 + panelOffset, gridWidth = juce::jmax(64, getWidth() - gridX - 26);
        const int velocityHeight = compactPanel() ? 50 : 76;
        const int footerHeight = compactPanel() ? 24 : 44;
        const int count = static_cast<int>(shownLanes.size());
        const int lanesHeight = juce::jmin(velocityHeight * count, juce::jmax(velocityHeight, (getHeight() - gridY - footerHeight - 6) * 3 / 5));
        const int laneHeight = lanesHeight / count;
        const int gridHeight = juce::jmax(48, getHeight() - gridY - laneHeight * count - footerHeight - 6);
        const int lanesY = gridY + gridHeight + 6;
        return { { gridX, 44 + panelOffset, gridWidth, 24 }, { 10, gridY, 54, gridHeight },
                 { gridX, gridY, gridWidth, gridHeight },
                 { gridX, lanesY + laneHeight * static_cast<int>(activeLane), gridWidth, laneHeight },
                 { gridX, lanesY, gridWidth, laneHeight * count } };
    }
    float stepSize(const Areas& a) const { return a.grid.getWidth() / static_cast<float>(juce::jmax(1, pattern.loopSteps)); }
    float rowSize(const Areas& a) const { return a.grid.getHeight() / static_cast<float>(visiblePitches); }
    float stepX(double step, const Areas& a) const { return a.grid.getX() + static_cast<float>(step) * stepSize(a); }
    // Rows count up from the lowest shown pitch; firstRow is the row at the bottom of the grid.
    int topRow() const { return firstRow + visiblePitches - 1; }
    bool rowOnScreen(int row) const { return row >= firstRow && row <= topRow() && row < rows.count; }
    int pitchAt(float y, const Areas& a) const {
        const auto row = juce::jlimit(firstRow, juce::jmin(topRow(), rows.count - 1),
                                      topRow() - static_cast<int>(std::floor((y - a.grid.getY()) / rowSize(a))));
        return rows.pitches[static_cast<std::size_t>(row)];
    }
    // The pitch change that moves a note at pitch by deltaRows rows (semitones when every row is shown).
    static int pitchDeltaForRows(const PitchRows& on, int pitch, int deltaRows) {
        const auto row = on.rowOf(pitch);
        if (deltaRows == 0 || row < 0) return 0;
        return on.pitches[static_cast<std::size_t>(juce::jlimit(0, on.count - 1, row + deltaRows))] - pitch;
    }
    juce::String scaleName() const {
        return juce::String(scalePitchClassName(scaleSettings.rootPitchClass)) + " " + scaleType.getText();
    }
    double snapSteps() const {
        switch (snap.getSelectedId()) {
            case 1: return 1.0;        // 1/16
            case 2: return 2.0;        // 1/8
            case 3: return 1.0 / 2.0;  // 1/32
            case 4: return 4.0;        // 1/4
            case 5: return 1.0 / 4.0;  // 1/64
            case 6: return 1.0 / 3.0;  // 1/32T
            case 7: return 2.0 / 3.0;  // 1/16T
            case 8: return 4.0 / 3.0;  // 1/8T
            default: return 0.0;       // Off: retain the editor's 960 PPQ time resolution
        }
    }
    double snapTime(double step) const {
        const auto interval = snapSteps();
        return interval > 0.0 ? std::ceil(step / interval - 0.5) * interval
                              : PianoRollPattern::fromTicks(PianoRollPattern::toTicks(step));
    }
    // The snapped step a drop at `point` lands on; a point left or right of the grid lands on its first or last step.
    double dropStepAt(juce::Point<int> point) const {
        const auto a = areas();
        return snapStep(juce::jlimit(a.grid.getX(), a.grid.getRight() - 1, point.x) + 0.5f, a);
    }
    double snapStep(float x, const Areas& a) const {
        const double step = (x - a.grid.getX()) / stepSize(a);
        const auto interval = snapSteps();
        const double snapped = interval > 0.0 ? std::floor(step / interval) * interval : snapTime(step);
        return juce::jlimit(0.0, static_cast<double>(pattern.loopSteps), snapped);
    }
    static bool isBlack(int pitch) {
        const auto p = pitch % 12;
        return p == 1 || p == 3 || p == 6 || p == 8 || p == 10;
    }
    static juce::String noteName(int pitch) {
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String(names[pitch % 12]) + juce::String(pitch / 12 - 1);
    }
    static const char* scalePitchClassName(int pitchClass) {
        static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[juce::jlimit(0, 11, pitchClass)];
    }
    juce::Rectangle<float> noteBounds(const PianoRollNote& note, const Areas& a) const {
        const auto row = rows.rowOf(note.pitch);
        if (row < 0) return { -1.0e4f, -1.0e4f, 0.0f, 0.0f };   // a hidden row (only while rows are being rebuilt)
        return { stepX(note.startStep, a) + 1.0f,
                 a.grid.getY() + (topRow() - row) * rowSize(a) + 1.0f,
                 juce::jmax(2.0f, static_cast<float>(note.lengthSteps) * stepSize(a) - 2.0f), juce::jmax(2.0f, rowSize(a) - 2.0f) };
    }
    std::uint32_t hitNote(juce::Point<float> position, const Areas& a) const {
        if (!a.grid.toFloat().contains(position)) return 0;
        if (const auto* note = pattern.find(activeId))
            if (noteBounds(*note, a).contains(position)) return activeId;
        for (auto i = pattern.notes.size(); i > 0; --i)
            if (noteBounds(pattern.notes[i - 1], a).contains(position)) return pattern.notes[i - 1].id;
        return 0;
    }
    float velocityX(const PianoRollNote& note, const Areas& a) const { return stepX(note.startStep, a) + 3.0f; }
    static float velocityY(float value, const Areas& a) {
        return a.velocity.getBottom() - 8.0f - value * (a.velocity.getHeight() - 18.0f);
    }
    std::uint32_t hitVelocity(float x, const Areas& a) const {
        const auto radius = juce::jmax(7.0f, stepSize(a) * 0.45f);
        if (const auto* note = pattern.find(activeId))
            if (std::abs(velocityX(*note, a) - x) <= radius) return activeId;
        auto distance = radius;
        std::uint32_t found = 0;
        for (auto i = pattern.notes.size(); i > 0; --i) {
            const auto delta = std::abs(velocityX(pattern.notes[i - 1], a) - x);
            if (delta <= distance) { distance = delta; found = pattern.notes[i - 1].id; }
        }
        return found;
    }
    // A note's colour: another clip's when editing several, otherwise the piano roll's own.
    juce::Colour noteColour(std::uint32_t id) const {
        const auto tint = noteTint ? noteTint(id) : std::nullopt;
        if (tint) return *tint;
        const auto* note = pattern.find(id);
        const auto chosen = note != nullptr ? ui::noteColourFor(note->pitch) : std::nullopt;
        return chosen.value_or(juce::Colour(0xff3fc9a2));
    }
    void paintNote(juce::Graphics& g, const PianoRollNote& note, const Areas& a, bool isSelected) const {
        if (!rowOnScreen(rows.rowOf(note.pitch))) return;
        const auto bounds = noteBounds(note, a);
        const auto opacity = 0.25f + 0.75f * note.probability;
        const auto tint = noteTint ? noteTint(note.id) : std::nullopt;   // a note of another clip being edited
        const auto chosen = ui::noteColourFor(note.pitch);   // the user's colour for this note name
        const auto soundColour = chosen ? *chosen : note.performance.channel == 0 ? juce::Colour(0xff3fc9a2)
            : juce::Colour::fromHSV((note.performance.channel - 1) / 16.0f, 0.62f, 0.84f, 1.0f);
        g.setColour((isSelected ? soundColour.brighter(0.55f) : tint.value_or(soundColour)).withMultipliedAlpha(opacity));
        g.fillRoundedRectangle(bounds, 2.0f);
        g.setColour(isSelected ? juce::Colour(0xffffffff) : chosen ? chosen->brighter(0.6f) : juce::Colour(0xff7af0cf));
        if (bounds.getWidth() > 4.0f && bounds.getHeight() > 4.0f) g.drawRoundedRectangle(bounds.reduced(0.5f), 1.5f, 1.0f);
        g.setColour(juce::Colour(0xff073b2c));
        g.drawVerticalLine(juce::roundToInt(bounds.getRight() - 3.0f), bounds.getY() + 2.0f, bounds.getBottom() - 2.0f);
        if (note.performance.portamento && bounds.getWidth() > 7.0f) {
            g.drawLine(bounds.getX() + 3.0f, bounds.getBottom() - 3.0f,
                       bounds.getRight() - 3.0f, bounds.getY() + 3.0f, 1.4f);
        }
        if (note.expression.present && bounds.getWidth() > 6.0f && bounds.getHeight() > 4.0f) {
            // MIDI-08 part 2: the recorded pressure, low to high inside the note.
            juce::Path pressure;
            const auto inner = bounds.reduced(1.5f);
            const int count = note.expression.curveCount != 0 ? note.expression.curveCount : NoteExpression::points;
            for (int k = 0; k < count; ++k) {
                const double fraction = note.expression.curveCount != 0
                    ? note.expression.curve[static_cast<std::size_t>(k)].position / 65535.0
                    : static_cast<double>(k) / (NoteExpression::points - 1);
                const float x = inner.getX() + inner.getWidth() * static_cast<float>(fraction);
                const float y = inner.getBottom() - inner.getHeight() * static_cast<float>(expressionLaneAt(note.expression, ExpressionLane::pressure, fraction));
                if (k == 0) pressure.startNewSubPath(x, y); else pressure.lineTo(x, y);
            }
            g.setColour(juce::Colour(0xccffd36b));
            g.strokePath(pressure, juce::PathStrokeType(1.2f));
            g.setColour(juce::Colour(0xff073b2c));
        }
    }
    void paintGhost(juce::Graphics& g, const PianoRollGhostNote& ghost, const Areas& a) const {
        if (!rowOnScreen(rows.rowOf(ghost.pitch))) return;
        const PianoRollNote shape { 0, ghost.pitch, ghost.startStep, ghost.lengthSteps };
        const auto bounds = noteBounds(shape, a);
        g.setColour(juce::Colour(0x389ea3ab));
        g.fillRoundedRectangle(bounds, 2.0f);
        g.setColour(juce::Colour(0x709ea3ab));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 1.5f, 1.0f);
    }
    void paintLaneNote(juce::Graphics& g, const PianoRollNote& note, const Areas& a, bool isSelected) const {
        if (noteLane == NoteLane::velocity) { paintVelocity(g, note, a, isSelected); return; }
        // MIDI-08 part 5: the note's expression curve across its length; a note without expression shows its neutral
        // line faintly.
        const auto lane = expressionLane();
        juce::Path line;
        const int count = note.expression.curveCount != 0 ? note.expression.curveCount : NoteExpression::points;
        for (int k = 0; k < count; ++k) {
            const double fraction = note.expression.curveCount != 0
                ? note.expression.curve[static_cast<std::size_t>(k)].position / 65535.0
                : static_cast<double>(k) / (NoteExpression::points - 1);
            const float x = stepX(note.startStep + note.lengthSteps * fraction, a);
            const float y = velocityY(static_cast<float>(expressionLaneAt(note.expression, lane, fraction)), a);
            if (k == 0) line.startNewSubPath(x, y); else line.lineTo(x, y);
            if (note.expression.present) g.fillEllipse(x - 1.8f, y - 1.8f, 3.6f, 3.6f);
        }
        const auto colour = isSelected ? juce::Colour(0xffffd36b) : juce::Colour(0xffc9a24f);
        g.setColour(note.expression.present ? colour : colour.withAlpha(0.3f));
        g.strokePath(line, juce::PathStrokeType(isSelected ? 2.0f : 1.3f));
    }
    juce::Point<float> controllerPosition(MidiControllerPoint point, const Areas& a) const {
        return {stepX(PianoRollPattern::fromTicks(point.tick), a),
                velocityY(static_cast<float>(point.value) / MidiControllerPoint::maxValue(point.controller), a)};
    }
    void paintControllerLane(juce::Graphics& g, const Areas& a) const {
        juce::Path line;
        g.setColour(juce::Colour(0xff4fe0b6));
        for (auto point : pattern.controllers) {
            if (point.controller != activeController()) continue;
            const auto pos = controllerPosition(point, a);
            if (line.isEmpty()) line.startNewSubPath(pos);
            else line.lineTo(pos);
            g.fillEllipse(pos.x - 2.0f, pos.y - 2.0f, 4.0f, 4.0f);
        }
        g.strokePath(line, juce::PathStrokeType(1.4f));
        if (lineAnchor && lineToolActive() && lineAnchorController == activeController()) {
            const juce::Point<float> at{stepX(lineAnchor->first, a),
                                        velocityY(static_cast<float>(lineAnchor->second), a)};
            g.drawEllipse(at.x - 4.0f, at.y - 4.0f, 8.0f, 8.0f, 1.4f);
        }
    }
    bool lineToolActive() const {
        return controllerDraw == ControllerDraw::line && activeController() >= 0
            && activeController() != MidiControllerPoint::programChange;
    }
    void cancelLine() {
        lineAnchor.reset();
        statusMessage.clear();
        repaint();
    }
    // The first call marks the start; the second draws from it, as one undo step.
    void clickLine(std::pair<double, double> at) {
        if (!lineAnchor || lineAnchorController != activeController()) {
            lineAnchor = at;
            lineAnchorController = activeController();
            statusMessage = "Click the end of the line. Escape cancels.";
        } else {
            beginEdit();
            drawControllerLine(*lineAnchor, at);
            endEdit();
            cancelLine();
        }
        repaint();
    }
    void eraseControllerAt(juce::Point<float> position, const Areas& a) {
        const MidiControllerPoint* nearest = nullptr;
        float distance = 6.0f;
        for (const auto& point : pattern.controllers) {
            if (point.controller != activeController()) continue;
            const auto candidate = position.getDistanceFrom(controllerPosition(point, a));
            if (candidate < distance) { nearest = &point; distance = candidate; }
        }
        if (!nearest) return;
        beginEdit();
        pattern.eraseControllerPoint(*nearest);
        changed();
        endEdit();
    }
    void drawControllerLine(std::pair<double, double> from, std::pair<double, double> to) {
        const auto tickAt = [this](double step) {
            return std::min(PianoRollPattern::toTicks(step), pattern.loopSteps * PianoRollPattern::ticksPerStep - 1);
        };
        const int first = tickAt(from.first), last = tickAt(to.first);
        const int controller = activeController();
        // A program is picked, not swept: one point on the sixteenth under the pointer.
        if (controller == MidiControllerPoint::programChange) {
            const int tick = last / PianoRollPattern::ticksPerStep * PianoRollPattern::ticksPerStep;
            if (pattern.setControllerPoint({tick, controller, juce::roundToInt(to.second * 127.0)})) changed();
            return;
        }
        if (controllerDraw == ControllerDraw::steps) {
            const double grid = snapSteps() > 0.0 ? snapSteps() : 1.0;   // Snap off: sixteenths
            if (pattern.drawControllerSteps(controller, first, from.second, last, to.second,
                                            PianoRollPattern::toTicks(grid))) changed();
            return;
        }
        const int steps = (std::abs(last - first) + 14) / 15;
        bool edited = false;
        if (last != first) {
            const auto begin = std::lower_bound(pattern.controllers.begin(), pattern.controllers.end(),
                std::min(first, last), [](const auto& point, int tick) { return point.tick < tick; });
            for (auto it = begin; it != pattern.controllers.end() && it->tick <= std::max(first, last); ++it) {
                if (it->controller != controller) continue;
                const double fraction = static_cast<double>(it->tick - first) / (last - first);
                const int value = juce::roundToInt(std::lerp(from.second, to.second, fraction)
                    * MidiControllerPoint::maxValue(controller));
                edited |= it->value != value;
                it->value = value;
            }
        }
        for (int i = 0; i <= steps; ++i) {
            const double fraction = steps == 0 ? 1.0 : static_cast<double>(i) / steps;
            const int tick = juce::roundToInt(std::lerp(static_cast<double>(first), static_cast<double>(last), fraction));
            const double value = std::lerp(from.second, to.second, fraction);
            edited |= pattern.setControllerPoint({tick, controller, juce::roundToInt(value * MidiControllerPoint::maxValue(controller))});
        }
        if (edited) changed();
    }
    ExpressionLane expressionLane() const noexcept {
        return noteLane == NoteLane::pressure ? ExpressionLane::pressure : noteLane == NoteLane::bend ? ExpressionLane::bend : ExpressionLane::slide;
    }
    double laneStep(float x, const Areas& a) const {
        return juce::jlimit(0.0, static_cast<double>(pattern.loopSteps), static_cast<double>((x - a.grid.getX()) / stepSize(a)));
    }
    static double laneValue(float y, const Areas& a) {
        return juce::jlimit(0.0, 1.0, static_cast<double>((a.velocity.getBottom() - 8.0f - y) / (a.velocity.getHeight() - 18.0f)));
    }
    bool drawExpressionLine(double fromStep, double fromValue, double toStep, double toValue) {
        const auto result = processDrawExpression(pattern, selection, expressionLane(), fromStep, fromValue, toStep, toValue);
        if (result.changed()) {
            statusMessage = juce::String("Drew ") + noteLaneName(noteLane) + (selection.count != 0 ? " on the selected notes." : ".");
            changed();
        }
        return result.changed();
    }
    void paintVelocity(juce::Graphics& g, const PianoRollNote& note, const Areas& a, bool isSelected) const {
        const auto x = velocityX(note, a), y = velocityY(note.velocity, a);
        g.setColour(isSelected ? juce::Colour(0xffb8f7e4) : juce::Colour(0xff3fc9a2));
        g.drawLine(x, velocityY(0.0f, a), x, y, isSelected ? 2.4f : 1.4f);
        g.fillEllipse(x - 2.5f, y - 2.5f, 5.0f, 5.0f);
        if (note.performance.velocityDeviation > 0) {
            const float amount = note.performance.velocityDeviation / 127.0f;
            const auto top = velocityY(std::min(1.0f, note.velocity + amount), a);
            const auto bottom = velocityY(std::max(1.0f / 127.0f, note.velocity - amount), a);
            g.setColour(juce::Colour(0xffe9b05a));
            g.drawLine(x, top, x, bottom);
            g.drawLine(x - 3, top, x + 3, top);
            g.drawLine(x - 3, bottom, x + 3, bottom);
        }
    }
    template<class Edit>
    void setSelectedPerformance(Edit edit) {
        if (locked) return;
        bool didChange = false;
        for (auto& note : pattern.notes) {
            if (!selection.contains(note.id)) continue;
            const auto previous = note.performance;
            edit(note.performance);
            didChange |= note.performance != previous;
        }
        if (didChange) changed();
    }
    void changeVelocity(float y, const Areas& a) {
        const auto value = juce::jlimit(1.0f / 127.0f, 1.0f,
            (a.velocity.getBottom() - 8.0f - y) / (a.velocity.getHeight() - 18.0f));
        setSelectedVelocity(value);
    }
    void setSelectedVelocity(float value) {
        bool edited = false;
        for (std::size_t i = 0; i < selection.count; ++i)
            if (const auto* note = pattern.find(selection.ids[i]))
                if (note->velocity != value) edited = pattern.setVelocity(note->id, value) || edited;
        if (edited) changed();
    }
    void setSelectedProbability(float value) {
        bool edited = false;
        for (std::size_t i = 0; i < selection.count; ++i)
            if (const auto* note = pattern.find(selection.ids[i]))
                if (note->probability != value) edited = pattern.setProbability(note->id, value) || edited;
        if (edited) changed();
    }
    void eraseSelected() {
        if (selection.count == 0) return;
        beginEdit();
        for (std::size_t i = 0; i < selection.count; ++i) pattern.erase(selection.ids[i]);
        selection.clear();
        activeId = 0;
        drag = Drag::none;
        changed();
        endEdit();
    }
    void selectOnly(std::uint32_t id) {
        selection.clear();
        if (pattern.find(id) != nullptr) selection.add(id);
        activeId = selection.count != 0 ? id : 0;
    }
    void updateSelection() {
        selection.retain(pattern);
        if (!selection.contains(activeId)) activeId = selection.count != 0 ? selection.ids[0] : 0;
        const auto* note = pattern.find(activeId);
        velocity.setEnabled(note != nullptr);
        if (note != nullptr) velocity.setValue(juce::roundToInt(note->velocity * 127.0f), juce::dontSendNotification);
        probability.setEnabled(note != nullptr);
        if (note != nullptr) probability.setValue(juce::roundToInt(note->probability * 100.0f), juce::dontSendNotification);
        clearButton.setEnabled(pattern.notes.size() != 0);
        exampleButton.setEnabled(pattern.notes.size() == 0);
        undoButton.setEnabled(canUndo());
        redoButton.setEnabled(canRedo());
        applyButton.setEnabled(tools.getSelectedId() == 5 || tools.getSelectedId() == 6 || tools.getSelectedId() == 11 || tools.getSelectedId() == 12 || tools.getSelectedId() == 13 || tools.getSelectedId() == 17 || tools.getSelectedId() == 24 || selection.count != 0);
        if (panelOpen)
            panelTitle.setText(tools.getSelectedId() == 5
                               ? "Chord stamp at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 11 ? "Chord progression at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 12 ? "Euclidean rhythm at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 13 ? "Seed melody at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 24 ? "Bass line at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 17 ? "Shape melody at step " + juce::String(insertionStep + 1.0, 3)
                               : tools.getSelectedId() == 6 ? "Scale highlighting and snapping"
                               : tools.getText() + " selected notes  |  "
                                 + juce::String(static_cast<int>(selection.count)) + " selected",
                               juce::dontSendNotification);
        repaint();
        summaryMayHaveChanged(*this);
    }
    void changed() {
        if (const auto* note = pattern.find(activeId)) {
            rememberedLength = note->lengthSteps;
            rememberedVelocity = note->velocity;
            rememberedProbability = note->probability;
        }
        refreshRows();
        updateSelection();
        if (onChange) onChange();
        if (onPatternChanged) onPatternChanged();
    }
    void preview(int pitch) {
        if (pitch == auditionPitch) return;
        releasePreviewNote();
        auditionPitch = pitch;
        if (onAudition) onAudition(pitch, 0.8f);
        repaint();
    }
    void releasePreviewNote() {
        const auto note = auditionPitch;
        auditionPitch = -1;
        if (note >= 0 && onAudition) onAudition(note, 0.0f);
        if (note >= 0) repaint();
    }
    void loadExample() {
        if (pattern.notes.size() != 0) return;
        beginEdit();
        static constexpr int pitches[] { 60, 64, 67, 64, 62, 65, 69, 65, 64, 67, 71, 67, 62, 65, 67, 60 };
        for (int i = 0; i < 16; ++i)
            pattern.add(pitches[i], i * 4, i == 15 ? 4 : 3, i % 4 == 0 ? 0.86f : 0.65f);
        selectOnly(pattern.notes.size() != 0 ? pattern.notes[0].id : 0);
        changed();
        endEdit();
    }

    void moveSelection(const PianoRollPattern& original, double deltaTime, int deltaPitch, bool alignAnchor) {
        double earliest = -original.loopSteps, latest = original.loopSteps;
        int minimumPitch = -127, maximumPitch = 127;
        for (std::size_t i = 0; i < selection.count; ++i) if (const auto* note = original.find(selection.ids[i])) {
            earliest = std::max(earliest, -note->startStep);
            latest = std::min(latest, original.loopSteps - note->startStep - note->lengthSteps);
            minimumPitch = std::max(minimumPitch, lowestPitch - note->pitch);
            maximumPitch = std::min(maximumPitch, highestPitch - note->pitch);
        }
        // Each note limits the same group offset so relative chord timing,
        // pitch intervals and durations stay intact at the clip boundaries.
        deltaTime = juce::jlimit(earliest, latest, deltaTime);
        if (alignAnchor) if (const auto* anchor = original.find(activeId)) {
            const auto interval = snapSteps();
            if (interval > 0.0) {
                const auto firstGrid = std::ceil((anchor->startStep + earliest) / interval) * interval;
                const auto lastGrid = std::floor((anchor->startStep + latest) / interval) * interval;
                if (firstGrid <= lastGrid)
                    deltaTime = juce::jlimit(firstGrid, lastGrid, snapTime(anchor->startStep + deltaTime)) - anchor->startStep;
            }
        }
        deltaPitch = juce::jlimit(minimumPitch, maximumPitch, deltaPitch);
        const bool chordSnapping = chordSnap.getToggleState() && songChordAvailable;
        if ((scaleSettings.snap || chordSnapping) && deltaPitch != 0)
            if (const auto* anchor = original.find(activeId)) {
                const auto target = juce::jlimit(lowestPitch, highestPitch, anchor->pitch + deltaPitch);
                const auto direction = deltaPitch > 0 ? 1 : -1;
                const auto chordPitch = songChordPitch(target, anchor->startStep + deltaTime, direction);
                const auto snapped = chordPitch ? *chordPitch : scaleSettings.snap ? snapPitchToScale(target, scaleSettings, direction) : target;
                const auto snappedDelta = snapped - anchor->pitch;
                deltaPitch = snappedDelta >= minimumPitch && snappedDelta <= maximumPitch ? snappedDelta : 0;
            }
        bool edited = false;
        for (std::size_t i = 0; i < selection.count; ++i) {
            const auto* note = original.find(selection.ids[i]);
            const auto* current = pattern.find(selection.ids[i]);
            if (note == nullptr || current == nullptr) continue;
            const auto start = PianoRollPattern::fromTicks(PianoRollPattern::toTicks(note->startStep + deltaTime));
            const auto pitch = note->pitch + deltaPitch;
            if (current->startStep != start || current->pitch != pitch)
                edited = pattern.move(note->id, pitch, start) || edited;
        }
        if (edited) {
            // PARITY-06: from the gesture's own start each time, so a drag never eats the points it passes over.
            // A note still being placed by the click that made it takes none with it.
            if (drag != Drag::move || !dragCreated) {
                pattern.controllers = original.controllers;
                followNotes(original, pattern);
            }
            changed();
        }
    }
    void resizeSelection(const PianoRollPattern& original, double deltaLength) {
        double minimum = -original.loopSteps, maximum = original.loopSteps;
        for (std::size_t i = 0; i < selection.count; ++i) if (const auto* note = original.find(selection.ids[i])) {
            minimum = std::max(minimum, PianoRollPattern::minLength - note->lengthSteps);
            maximum = std::min(maximum, original.loopSteps - note->startStep - note->lengthSteps);
        }
        deltaLength = juce::jlimit(minimum, maximum, deltaLength);
        bool edited = false;
        for (std::size_t i = 0; i < selection.count; ++i) {
            const auto* note = original.find(selection.ids[i]);
            const auto* current = pattern.find(selection.ids[i]);
            if (note == nullptr || current == nullptr) continue;
            const auto length = PianoRollPattern::fromTicks(PianoRollPattern::toTicks(note->lengthSteps + deltaLength));
            if (current->lengthSteps != length) edited = pattern.resize(note->id, length) || edited;
        }
        if (edited) changed();
    }

    struct Snapshot {
        PianoRollPattern pattern;
        PianoRollSelection selection;
        std::uint32_t active {};
        double insertion {};
    };
    struct HistoryEntry { Snapshot before, after; };
    static constexpr std::size_t historyLimit = 64;
    Snapshot snapshot() const { return { pattern, selection, activeId, insertionStep }; }
    void beginEdit() {
        if (editOpen) return;
        editBefore = snapshot();
        editOpen = true;
        statusMessage.clear();
    }
    void endEdit() {
        if (!editOpen) return;
        editOpen = false;
        if (samePianoRollPattern(editBefore.pattern, pattern)) return;
        history.resize(historyPosition);
        if (history.size() == historyLimit) { history.erase(history.begin()); --historyPosition; }
        history.push_back({ editBefore, snapshot() });
        historyPosition = history.size();
        updateSelection();
        if (onEditCommitted) onEditCommitted();
    }
    void restore(const Snapshot& state) {
        releaseAudition();
        drag = Drag::none;
        pattern = state.pattern;
        selection = state.selection;
        activeId = state.active;
        insertionStep = state.insertion;
        statusMessage.clear();
        changed();
    }

    static constexpr int controllerMenuBase = 20000;
    static constexpr int addLaneMenuId = 20900, removeLaneMenuId = 20901;
    static constexpr int drawMenuBase = 20910;
    juce::PopupMenu buildLaneMenu() const {
        juce::PopupMenu lanes;
        for (int i = 0; i < controllerLaneFirst; ++i)
            lanes.addItem(noteLaneBase + i, noteLaneName(static_cast<NoteLane>(i)), true, static_cast<int>(noteLane) == i);
        lanes.addSeparator();
        lanes.addItem(addLaneMenuId, tr(TextId::rollAddLane), shownLanes.size() < maxNoteLanes);
        lanes.addItem(removeLaneMenuId, tr(TextId::rollRemoveThisLane), shownLanes.size() > 1);
        if (!controllerLanesAvailable) return lanes;
        const auto addController = [this](juce::PopupMenu& target, int cc) {
            target.addItem(controllerMenuBase + cc, noteLaneName(static_cast<NoteLane>(cc + controllerLaneFirst)),
                           true, activeController() == cc);
        };
        lanes.addSeparator();
        juce::PopupMenu draw;
        const TextId drawNames[] { TextId::rollFreehand, TextId::rollStepsOnTheGrid, TextId::rollLineClickToClick };
        for (int i = 0; i < 3; ++i)
            draw.addItem(drawMenuBase + i, tr(drawNames[i]), true, static_cast<int>(controllerDraw) == i);
        lanes.addSubMenu(tr(TextId::rollDrawControllers), draw);
        lanes.addSeparator();
        for (int controller : {1, 7, 11, 64, MidiControllerPoint::pitchBend, MidiControllerPoint::channelPressure,
                               MidiControllerPoint::programChange}) addController(lanes, controller);
        juce::PopupMenu pressureKeys;   // PARITY-41: one lane per key, an octave to a submenu
        for (int first = 0; first < 128; first += 12) {
            juce::PopupMenu octave;
            const int last = std::min(first + 11, 127);
            for (int key = first; key <= last; ++key) addController(octave, MidiControllerPoint::polyPressure(key));
            pressureKeys.addSubMenu(noteName(first) + " - " + noteName(last), octave,
                                    true, nullptr, MidiControllerPoint::isPolyPressure(activeController())
                                        && MidiControllerPoint::polyKey(activeController()) / 12 == first / 12);
        }
        lanes.addSubMenu(tr(TextId::rollKeyPressure), pressureKeys);
        for (int first = 0; first < MidiControllerPoint::pitchBend; first += 16) {
            juce::PopupMenu group;
            for (int controller = first; controller < first + 16; ++controller) addController(group, controller);
            lanes.addSubMenu("CC " + juce::String(first) + "-" + juce::String(first + 15), group);
        }
        return lanes;
    }
    bool chooseLane(int action) {
        if (action >= drawMenuBase && action <= drawMenuBase + static_cast<int>(ControllerDraw::line)) {
            setControllerDraw(static_cast<ControllerDraw>(action - drawMenuBase));
            return true;
        }
        if (action == addLaneMenuId) { addNoteLane(); return true; }
        if (action == removeLaneMenuId) { removeNoteLane(); return true; }
        if (action >= controllerMenuBase && action <= controllerMenuBase + MidiControllerPoint::polyPressureLast) {
            setNoteLane(static_cast<NoteLane>(action - controllerMenuBase + controllerLaneFirst));
            return true;
        }
        if (action >= noteLaneBase && action < noteLaneBase + controllerLaneFirst) {
            setNoteLane(static_cast<NoteLane>(action - noteLaneBase));
            return true;
        }
        return false;
    }

public:
    juce::PopupMenu buildEditMenu() {
        juce::PopupMenu menu;
        const auto add = [&menu](int id, const juce::String& label, const char* shortcut, bool enabled) {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.shortcutKeyDescription = shortcut;
            item.isEnabled = enabled;
            menu.addItem(std::move(item));
        };
        add(stepRecordAction, tr(TextId::rollStepRecording), "", !locked);
        if (stepRecording) {   // tick the entry just added
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (it.getItem().itemID == stepRecordAction) it.getItem().isTicked = true;
        }
        menu.addSeparator();
        add(1, tr(TextId::rollSelectAll), "Ctrl+A", pattern.notes.size() != 0);
        menu.addSeparator();
        add(2, tr(TextId::rollCopy), "Ctrl+C", selection.count != 0);
        add(3, tr(TextId::rollPaste), "Ctrl+V", !clipboard.empty());
        add(4, tr(TextId::rollDuplicate), "Ctrl+D", selection.count != 0);
        menu.addSeparator();
        add(5, tr(TextId::rollTransposeUpASemitone), "", selection.count != 0);
        add(6, tr(TextId::rollTransposeDownASemitone), "", selection.count != 0);
        add(7, tr(TextId::rollTransposeUpAnOctave), "Shift+Up", selection.count != 0);
        add(8, tr(TextId::rollTransposeDownAnOctave), "Shift+Down", selection.count != 0);
        add(10, tr(TextId::rollTransposeUpAScaleStep) + " (" + scaleName() + ")", "Alt+Up", canTransposeInScale());
        add(11, tr(TextId::rollTransposeDownAScaleStep) + " (" + scaleName() + ")", "Alt+Down", canTransposeInScale());
        menu.addSeparator();
        add(9, tr(TextId::rollSplitSelectedNotesAtCursor), "", selection.count != 0);
        add(13, tr(TextId::rollHarmonize), "", selection.count != 0 && !locked);
        const bool canEditPerformance = selection.count != 0 && !locked;
        add(slideAction, tr(TextId::rollToggleSlideNotes), "", canEditPerformance);
        juce::PopupMenu channels;
        channels.addItem(colourAction, tr(TextId::rollTrackDefault));
        for (int channel = 1; channel <= 16; ++channel)
            channels.addItem(colourAction + channel, tr(TextId::rollMidiChannel) + " " + juce::String(channel));
        menu.addSubMenu(tr(TextId::rollNoteColourAndMidiChannel), channels, canEditPerformance);
        juce::PopupMenu switches;
        switches.addItem(noArticulationAction, tr(TextId::rollNone), canEditPerformance);
        for (int i = 0; i < static_cast<int>(articulationList.size()); ++i) {
            const auto& a = articulationList[static_cast<std::size_t>(i)];
            switches.addItem(articulationAction + i, a.name + " (" + tr(TextId::rollKey) + " " + juce::String(a.key) + ")", canEditPerformance);   // the name is the user's own
        }
        switches.addSeparator();
        switches.addItem(editArticulationsAction, tr(TextId::rollEditList));
        menu.addSubMenu(tr(TextId::rollArticulation), switches, articulationsAvailable);
        add(resetDeviationAction, tr(TextId::rollResetVelocityDeviation), "", canEditPerformance);
        {
            juce::PopupMenu pool;
            const bool singleClip = editingClips == 1 && !pattern.notes.empty();
            pool.addItem(extractGrooveAction, tr(TextId::rollExtractGrooveFromClip), singleClip && grooves.size() < maxGrooves);
            for (std::size_t i = 0; i < grooves.size(); ++i)
                pool.addItem(grooveActionBase + static_cast<int>(i), "Commit " + grooves[i].name + "...", singleClip && !locked);
            // PARITY-29 part 2: a groove the clip carries and plays live, leaving its notes as written.
            for (std::size_t i = 0; i < grooves.size(); ++i)
                pool.addItem(liveGrooveActionBase + static_cast<int>(i), "Play " + grooves[i].name + " live...", singleClip && !locked);
            // PARITY-29: groove files (.agr) carry a groove between projects.
            pool.addSeparator();
            for (std::size_t i = 0; i < grooves.size(); ++i)
                pool.addItem(saveGrooveActionBase + static_cast<int>(i), "Save " + grooves[i].name + " to file...");
            pool.addItem(loadGrooveAction, "Load groove from file...", grooves.size() < maxGrooves);
            pool.addSeparator();
            // MIDI-05: a groove every MIDI clip on the track plays, saved in the project; a clip's own live groove wins.
            for (std::size_t i = 0; i < grooves.size(); ++i)
                pool.addItem(trackGrooveActionBase + static_cast<int>(i), "Play " + grooves[i].name + " on the whole track...", static_cast<bool>(onTrackGroove));
            pool.addItem(removeTrackGrooveAction, "Remove the track's groove", static_cast<bool>(onTrackGroove));
            pool.addSeparator();
            pool.addItem(editLiveGrooveAction, tr(TextId::rollEditLiveGroove), editingClips == 1 && !locked && pattern.groove.on());
            pool.addItem(bakeLiveGrooveAction, tr(TextId::rollBakeTheLiveGrooveIntoTheNotes), editingClips == 1 && !locked && pattern.groove.on());
            pool.addItem(removeLiveGrooveAction, tr(TextId::rollRemoveTheLiveGroove), editingClips == 1 && !locked && !(pattern.groove == ClipGroove{}));
            if (!grooves.empty()) {
                pool.addSeparator();
                pool.addItem(clearGroovesAction, tr(TextId::rollClearGroovePool));
            }
            menu.addSubMenu(tr(TextId::rollGroovePool), pool);
        }
        {   // MIDI-08 part 4
            juce::PopupMenu shapes;
            for (int i = 0; i < expressionShapeCount; ++i)
                shapes.addItem(expressionShapeBase + i, shapeName(static_cast<ExpressionShape>(i)), selection.count != 0 && !locked);
            shapes.addSeparator();
            shapes.addItem(12, tr(TextId::rollClearMpeExpression), canClearExpression());
            menu.addSubMenu(tr(TextId::rollMpeExpression), shapes, selection.count != 0);
        }
        menu.addSubMenu(tr(TextId::rollLaneBelowTheNotes), buildLaneMenu());
        menu.addSeparator();
        if (onCaptureMidi) add(51, tr(TextId::rollCaptureMidi), "", !locked);
        if (onImportMidiFile) {
            add(50, tr(TextId::rollImportMidiClip), "", !locked);
            menu.addSubMenu(tr(TextId::rollImportFromStarterPack), starterClipMenu(), !locked);
        }
        if (onImportMusicXmlFile) add(importMusicXmlActionId, tr(TextId::rollImportMusicxmlClip), "", !locked);
        if (onExportMidiFile) add(exportMidiActionId, tr(TextId::rollExportMidiClip), "", !pattern.empty());
        if (onExportMusicXmlFile) add(exportMusicXmlActionId, tr(TextId::rollExportMusicxmlClip), "", !pattern.empty());
        if (onImportMidiFile || onExportMidiFile || onImportMusicXmlFile || onExportMusicXmlFile) menu.addSeparator();
        juce::PopupMenu labels;
        labels.addItem(30, tr(TextId::rollCNotesOnly), true, keyLabels == KeyLabels::cNotes);
        labels.addItem(31, tr(TextId::rollAllNotes), true, keyLabels == KeyLabels::all);
        menu.addSubMenu(tr(TextId::rollKeyboardLabels), labels);
        juce::PopupMenu shown;
        shown.addItem(40, tr(TextId::rollAllNotes), true, pitchView == PitchView::all);
        shown.addItem(41, tr(TextId::rollUsedNotes), true, pitchView == PitchView::used);
        shown.addItem(42, tr(TextId::rollScaleNotes), true, pitchView == PitchView::scale);
        menu.addSubMenu(tr(TextId::rollShowRows), shown);
        juce::PopupMenu ghosts;
        ghosts.addItem(20, tr(TextId::rollOff), true, ghostSource == GhostNoteSource::off);
        ghosts.addItem(21, tr(TextId::rollOtherClipsInThisScene), true, ghostSource == GhostNoteSource::sameScene);
        ghosts.addItem(22, tr(TextId::rollThisTracksClipsInOtherScenes), true, ghostSource == GhostNoteSource::sameTrack);
        ghosts.addSeparator();
        ghosts.addItem(23, tr(TextId::rollEditThemWithThisClip), ghostSource != GhostNoteSource::off, multiClip);
        menu.addSubMenu(tr(TextId::rollGhostNotes), ghosts);
        return menu;
    }

private:
    void showEditMenu() {
        endEdit();
        releaseAudition();
        drag = Drag::none;
        // A real focus transition also releases held computer-piano keys before
        // a popup can receive their key-up events outside the editor hierarchy.
        editActionsButton.grabKeyboardFocus();
        grabKeyboardFocus();
        auto menu = buildEditMenu();
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(editActionsButton).withMinimumWidth(200),
            [safe](int action) {
                if (safe == nullptr) return;
                if (action == 1) {
                    safe->selection.selectAll(safe->pattern);
                    safe->activeId = safe->selection.count != 0 ? safe->selection.ids[0] : 0;
                    safe->updateSelection();
                } else if (action == 2) safe->copyNotes();
                else if (action == 3) safe->pasteNotes();
                else if (action == 4) safe->duplicateNotes();
                else if (action >= 5 && action <= 8)
                    safe->transposeSelectedNotes(action == 5 ? 1 : action == 6 ? -1 : action == 7 ? 12 : -12);
                else if (action == 9) safe->splitSelectedNotes();
                else if (action == 10 || action == 11) safe->transposeSelectedNotesInScale(action == 10 ? 1 : -1);
                else if (action == 12) safe->clearSelectedExpression();
                else if (action == 13) safe->harmonizeSelectedNotes();
                else if (safe->chooseLane(action)) return;
                else if (action >= expressionShapeBase && action < expressionShapeBase + expressionShapeCount)
                    safe->applyExpressionShape(static_cast<ExpressionShape>(action - expressionShapeBase));
                else if (action >= 20 && action <= 22)
                    safe->setGhostSource(action == 20 ? GhostNoteSource::off
                                         : action == 21 ? GhostNoteSource::sameScene : GhostNoteSource::sameTrack);
                else if (action == 23) safe->setMultiClipEditing(!safe->multiClip);
                else if (action == 30 || action == 31) safe->setKeyLabels(action == 30 ? KeyLabels::cNotes : KeyLabels::all);
                else if (action >= 40 && action <= 42) safe->setPitchView(static_cast<PitchView>(action - 40));
                else if (action == 50) safe->chooseMidiFile();
                else if (action == 51) safe->captureMidi();
                else if (action == exportMidiActionId) safe->chooseMidiExportFile();
                else if (action == importMusicXmlActionId) safe->chooseMusicXmlFile();
                else if (action == exportMusicXmlActionId) safe->chooseMusicXmlExportFile();
                else if (action == editArticulationsAction) { if (safe->onEditArticulations) safe->onEditArticulations(); }
                else if (action >= noArticulationAction && action < articulationAction + alien::articulations::maxCount) {
                    const int i = action - articulationAction;
                    if (i >= static_cast<int>(safe->articulationList.size())) return;
                    const int key = i < 0 ? -1 : safe->articulationList[static_cast<std::size_t>(i)].key;
                    safe->beginEdit();
                    safe->setSelectedPerformance([=](auto& value) { value.keySwitch = static_cast<std::int8_t>(key); });
                    safe->endEdit();
                }
                else if (action == slideAction || action == resetDeviationAction
                        || (action >= colourAction && action <= colourAction + 16)) {
                    safe->beginEdit();
                    const auto* active = safe->pattern.find(safe->activeId);
                    const bool slide = active == nullptr || !active->performance.portamento;
                    safe->setSelectedPerformance([=](auto& value) {
                        if (action == slideAction) value.portamento = slide;
                        else if (action == resetDeviationAction) value.velocityDeviation = 0;
                        else value.channel = action - colourAction;
                    });
                    safe->endEdit();
                }
                else if (action == extractGrooveAction) safe->extractClipGroove();
                else if (action == loadGrooveAction) safe->chooseGrooveToLoad();
                else if (action >= saveGrooveActionBase && action < saveGrooveActionBase + static_cast<int>(maxGrooves))
                    safe->chooseGrooveToSave(static_cast<std::size_t>(action - saveGrooveActionBase));
                else if (action == clearGroovesAction) { safe->grooves.clear(); safe->showStatus("Groove Pool cleared."); }
                else if (action >= grooveActionBase && action < grooveActionBase + static_cast<int>(maxGrooves))
                    safe->askCommitGroove(static_cast<std::size_t>(action - grooveActionBase), false);
                else if (action >= liveGrooveActionBase && action < liveGrooveActionBase + static_cast<int>(maxGrooves))
                    safe->askCommitGroove(static_cast<std::size_t>(action - liveGrooveActionBase), true);
                else if (action >= trackGrooveActionBase && action < trackGrooveActionBase + static_cast<int>(maxGrooves))
                    safe->askCommitGroove(static_cast<std::size_t>(action - trackGrooveActionBase), true, true);
                else if (action == removeTrackGrooveAction) { if (safe->onTrackGroove) safe->onTrackGroove(ClipGroove{}); }
                else if (action == editLiveGrooveAction) safe->askEditLiveGroove();
                else if (action == bakeLiveGrooveAction) safe->bakeLiveGroove();
                else if (action == removeLiveGrooveAction) safe->removeLiveGroove();
                else if (action >= starterClipBase) safe->importStarterClip(static_cast<std::size_t>(action - starterClipBase));
                if (action != 0) safe->grabKeyboardFocus();
            });
    }
    static constexpr int slideAction = 170, resetDeviationAction = 171, colourAction = 180;
    static constexpr int editArticulationsAction = 9000, noArticulationAction = 9001, articulationAction = 9002;
    std::vector<alien::Articulation> articulationList;
    bool articulationsAvailable{};
    static constexpr int extractGrooveAction = 80, clearGroovesAction = 81, bakeLiveGrooveAction = 82, removeLiveGrooveAction = 83, editLiveGrooveAction = 84,
                         grooveActionBase = 100, liveGrooveActionBase = 140, loadGrooveAction = 85, saveGrooveActionBase = 200,
                         trackGrooveActionBase = 240, removeTrackGrooveAction = 86;
    static constexpr std::size_t maxGrooves = 32;
    struct NamedGroove { juce::String name; groove::Template value; };
    std::vector<NamedGroove> grooves;
    std::uint64_t grooveTargetRevision{};

    void chooseGrooveToSave(std::size_t index) {
        if (index >= grooves.size()) return;
        auto stem = juce::File::createLegalFileName(grooves[index].name.trim()).trimCharactersAtStart(". ").trimCharactersAtEnd(". ");
        if (stem.isEmpty()) stem = "Groove";
        const auto suggested = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(stem + groove::grooveFileExtension);
        midiChooser = std::make_unique<juce::FileChooser>("Save groove", suggested, juce::String("*") + groove::grooveFileExtension);
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        const auto saved = grooves[index];
        midiChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, saved](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                auto file = chooser.getResult();
                if (!file.hasFileExtension(groove::grooveFileExtension)) file = file.withFileExtension(groove::grooveFileExtension);
                juce::String error;
                safe->showStatus(groove::saveGrooveFile(file, saved.name, saved.value, error) ? "Saved " + saved.name + " to " + file.getFileName() + "." : "No changes: " + error);
            });
    }
    void chooseGrooveToLoad() {
        if (grooves.size() >= maxGrooves) return;
        midiChooser = std::make_unique<juce::FileChooser>("Load groove", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                          juce::String("*") + groove::grooveFileExtension);
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        midiChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& chooser) {
                if (safe == nullptr || !chooser.getResult().existsAsFile()) return;
                safe->addGrooveFromFile(chooser.getResult());
            });
    }
    void addGrooveFromFile(const juce::File& file) {
        juce::String name, error;
        groove::Template loaded;
        if (grooves.size() >= maxGrooves) { showStatus("No changes: the Groove Pool is full."); return; }
        if (!groove::loadGrooveFile(file, name, loaded, error)) { showStatus("No changes: " + error); return; }
        const auto label = juce::String(static_cast<int>(grooves.size() + 1)) + ". " + name;
        grooves.push_back({label, loaded});
        showStatus("Added " + label + " to the Groove Pool.");
    }

    void extractClipGroove() {
        if (editingClips != 1 || grooves.size() >= maxGrooves) return;
        if (const auto extracted = groove::extract(pattern)) {
            auto name = queryExportName ? queryExportName() : juce::String{};
            if (name.isEmpty()) name = "Groove";
            const auto label = juce::String(static_cast<int>(grooves.size() + 1)) + ". " + name;
            grooves.push_back({label, *extracted});
            showStatus("Added " + label + " to the Groove Pool.");
        }
    }

    // Writes the clip's live groove into its notes and drops it, as one Undo step.
    void bakeLiveGroove() {
        if (locked || editingClips != 1 || !pattern.groove.on()) return;
        beginEdit();
        const auto shaper = pattern.groove;
        for (auto& note : pattern.notes) note = shaper.shape(note, pattern.loopSteps);
        pattern.groove = {};
        changed();
        endEdit();
        showStatus("The live groove is now in the notes.");
    }
    // Changes the percentages of the groove the clip already plays; its template stays.
    void askEditLiveGroove() {
        if (locked || editingClips != 1 || !pattern.groove.on()) return;
        const auto current = pattern.groove;
        auto* dialog = new juce::AlertWindow("Edit Live Groove", "The template stays; change how much of it plays.", juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("timing", juce::String(current.timing), "Timing %");
        dialog->addTextEditor("velocity", juce::String(current.velocity), "Velocity %");
        dialog->addTextEditor("random", juce::String(current.random), "Humanize %");
        dialog->addTextEditor("amount", juce::String(current.amount), "Groove Amount %");
        for (const auto* field : {"timing", "velocity", "random", "amount"})
            dialog->getTextEditor(field)->setInputRestrictions(3, "0123456789");
        dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, dialog, current](int action) {
            if (!safe || action != 1 || safe->locked || safe->editingClips != 1 || !(safe->pattern.groove == current)) return;
            const auto percent = [dialog](const char* field) {
                const auto value = dialog->getTextEditorContents(field);
                return value.isNotEmpty() && value.containsOnly("0123456789") ? value.getIntValue() : -1;
            };
            auto edited = current;
            edited.timing = percent("timing"); edited.velocity = percent("velocity"); edited.random = percent("random"); edited.amount = percent("amount");
            if (!edited.valid()) { safe->showStatus("Enter percentages from 0 to 100."); return; }
            if (edited == current) { safe->showStatus("The groove is unchanged."); return; }
            safe->beginEdit();
            safe->pattern.groove = edited;
            safe->changed();
            safe->endEdit();
        }), true);
    }
    void removeLiveGroove() {
        if (locked || editingClips != 1 || pattern.groove == ClipGroove{}) return;
        beginEdit();
        pattern.groove = {};
        changed();
        endEdit();
        showStatus("The live groove is removed; the notes were never changed.");
    }
    // `live`: the clip carries the groove and plays it, notes untouched; otherwise Commit writes it into the notes.
    // `track`: the groove goes to the whole track (onTrackGroove) instead of this clip.
    void askCommitGroove(std::size_t index, bool live, bool track = false) {
        if (track ? !onTrackGroove || index >= grooves.size()
                  : (locked || editingClips != 1 || index >= grooves.size() || (!live && pattern.notes.empty()))) return;
        const auto selectedGroove = grooves[index].value;
        const auto revision = grooveTargetRevision;
        auto* dialog = new juce::AlertWindow(track ? "Play Groove on Track" : live ? "Play Groove Live" : "Commit Groove", grooves[index].name, juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("timing", "100", "Timing %");
        dialog->addTextEditor("velocity", "100", "Velocity %");
        dialog->addTextEditor("random", "0", "Humanize %");
        dialog->addTextEditor("amount", "100", "Groove Amount %");
        for (const auto* field : {"timing", "velocity", "random", "amount"})
            dialog->getTextEditor(field)->setInputRestrictions(3, "0123456789");
        dialog->addButton(live ? "Apply" : "Commit", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, dialog, selectedGroove, revision, live, track](int action) {
            if (!safe || action != 1 || revision != safe->grooveTargetRevision) return;
            if (track ? !safe->onTrackGroove : (safe->locked || safe->editingClips != 1)) return;
            const auto percent = [dialog](const char* field) {
                const auto value = dialog->getTextEditorContents(field);
                return value.isNotEmpty() && value.containsOnly("0123456789") ? value.getIntValue() : -1;
            };
            const groove::Settings entered{percent("timing"), percent("velocity"), percent("random"), percent("amount")};
            if (track) {
                if (!entered.valid()) { safe->showStatus("Enter percentages from 0 to 100."); return; }
                const auto carried = groove::toClipGroove(selectedGroove, entered);
                if (!carried.valid()) { safe->showStatus("That groove cannot be played on a track."); return; }
                safe->onTrackGroove(carried);
                return;
            }
            if (live) {
                if (!entered.valid()) { safe->showStatus("Enter percentages from 0 to 100."); return; }
                const auto carried = groove::toClipGroove(selectedGroove, entered);
                if (!carried.valid()) { safe->showStatus("That groove cannot be played live."); return; }
                if (safe->pattern.groove == carried) { safe->showStatus("The clip already plays that groove."); return; }
                safe->beginEdit();
                safe->pattern.groove = carried;
                safe->changed();
                safe->endEdit();
                safe->showStatus("The clip now plays the groove live; its notes are as written.");
                return;
            }
            if (safe->pattern.groove.on()) safe->showStatus("The clip's live groove was replaced by this Commit.");
            const auto adjusted = groove::apply(safe->pattern, selectedGroove, entered);
            if (!adjusted) { safe->showStatus("Enter percentages from 0 to 100."); return; }
            if (samePianoRollPattern(safe->pattern, *adjusted)) { safe->showStatus("Groove made no changes."); return; }
            safe->beginEdit();
            safe->pattern = *adjusted;
            safe->changed();
            safe->endEdit();
        }), true);
    }

    static constexpr int starterClipBase = 1000;
    static constexpr int expressionShapeBase = 60;   // MIDI-08 part 4: Edit menu > MPE expression items
    static constexpr int noteLaneBase = 70;          // MIDI-08 part 5: Edit menu > Lane below the notes
    // Edit > Import from Starter Pack: one submenu per folder ("Chord Progressions/Major" nests). The list is
    // read when the menu opens, so a pack added or removed while running is noticed.
    juce::PopupMenu starterClipMenu() {
        starterClips = starterPack::midiClips(starterFolder);
        juce::PopupMenu menu;
        std::map<juce::String, juce::PopupMenu> folders;
        juce::StringArray order;
        for (std::size_t i = 0; i < starterClips.size(); ++i) {
            const auto& clip = starterClips[i];
            folders[clip.category].addItem(starterClipBase + static_cast<int>(i), clip.file.getFileNameWithoutExtension());
            order.addIfNotAlreadyThere(clip.category);
        }
        // "Chord Progressions/Major" and ".../Minor" go under one "Chord Progressions" submenu.
        std::map<juce::String, juce::PopupMenu> parents;
        juce::StringArray top;
        for (const auto& category : order) {
            const auto parent = category.upToFirstOccurrenceOf("/", false, false);
            if (category.contains("/")) parents[parent].addSubMenu(category.fromFirstOccurrenceOf("/", false, false), folders[category]);
            else parents[parent] = folders[category];
            top.addIfNotAlreadyThere(parent);
        }
        for (const auto& parent : top) menu.addSubMenu(parent, parents[parent]);
        if (starterClips.empty()) menu.addItem(starterClipBase - 1, "Starter Pack not found next to Alien Studio", false);
        return menu;
    }
    void captureMidi() { if (!locked && onCaptureMidi) onCaptureMidi(); }
    void importStarterClip(std::size_t index) {
        if (index < starterClips.size() && onImportMidiFile) onImportMidiFile(starterClips[index].file);
    }
    void chooseMidiFile() {
        const auto midi = starterFolder.getChildFile("MIDI");
        midiChooser = std::make_unique<juce::FileChooser>("Import a MIDI clip at the cursor", midi.isDirectory() ? midi : juce::File{}, "*.mid;*.midi");
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        midiChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult().existsAsFile() && safe->onImportMidiFile)
                    safe->onImportMidiFile(chooser.getResult());
            });
    }
    void chooseMidiExportFile() {
        if (pattern.empty() || !onExportMidiFile) return;
        const auto rawName = queryExportName ? queryExportName() : juce::String("Clip");
        auto stem = juce::File::createLegalFileName(rawName.trim()).trimCharactersAtStart(". ").trimCharactersAtEnd(". ");
        if (stem.isEmpty()) stem = "Clip";
        const auto suggested = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(stem + ".mid");
        midiChooser = std::make_unique<juce::FileChooser>("Export MIDI clip", suggested, "*.mid");
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        midiChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult() != juce::File{} && safe->onExportMidiFile)
                    safe->onExportMidiFile(chooser.getResult());
            });
    }
    void chooseMusicXmlFile() {
        midiChooser = std::make_unique<juce::FileChooser>("Import a MusicXML clip at the cursor",
                                                          juce::File{}, "*.musicxml;*.xml");
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        midiChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult().existsAsFile() && safe->onImportMusicXmlFile)
                    safe->onImportMusicXmlFile(chooser.getResult());
            });
    }
    void chooseMusicXmlExportFile() {
        if (pattern.empty() || !onExportMusicXmlFile) return;
        const auto rawName = queryExportName ? queryExportName() : juce::String("Clip");
        auto stem = juce::File::createLegalFileName(rawName.trim()).trimCharactersAtStart(". ").trimCharactersAtEnd(". ");
        if (stem.isEmpty()) stem = "Clip";
        const auto suggested = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(stem + ".musicxml");
        midiChooser = std::make_unique<juce::FileChooser>("Export MusicXML clip", suggested, "*.musicxml");
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        midiChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult() != juce::File{} && safe->onExportMusicXmlFile)
                    safe->onExportMusicXmlFile(chooser.getResult());
            });
    }
    void prepareClipboardAction() {
        endEdit();
        releaseAudition();
        drag = Drag::none;
    }
    void copyNotes() {
        prepareClipboardAction();
        const auto points = ownerControllers();
        const auto result = clipboard.copy(pattern, selection, points ? &*points : nullptr);
        if (result.status == ClipboardStatus::copied)
            statusMessage = "Copied " + juce::String(static_cast<int>(clipboard.size()))
                + " selected notes. Click the ruler or empty grid to choose where Ctrl+V pastes.";
        else reportClipboardFailure(result.status);
        repaint();
    }
    void pasteNotes() {
        prepareClipboardAction();
        beginEdit();
        finishClipboardEdit(clipboard.paste(pattern, insertionStep, controllerLanesAvailable), clipboard);
    }
    void duplicateNotes() {
        prepareClipboardAction();
        beginEdit();
        const auto points = ownerControllers();
        PianoRollClipboard block;
        const auto result = duplicatePianoRollSelection(pattern, selection,
            snapSteps() > 0.0 ? snapSteps() : PianoRollPattern::timeQuantum, controllerLanesAvailable,
            points ? &*points : nullptr, &block);
        finishClipboardEdit(result, block);
    }
    std::optional<std::vector<MidiControllerPoint>> ownerControllers() const {
        return selectionControllers ? selectionControllers(selection) : std::nullopt;
    }
    void finishClipboardEdit(const ClipboardResult& result, const PianoRollClipboard& block) {
        if (result.changed()) {
            selection = result.selection;
            activeId = selection.count != 0 ? selection.ids[0] : 0;
            const auto interval = snapSteps();
            insertionStep = juce::jlimit(0.0, static_cast<double>(pattern.loopSteps),
                interval > 0.0 ? std::ceil(result.endStep / interval) * interval : result.endStep);
            details = {false, &block, result.startStep};
            changed();
            details = {};
            endEdit();
        } else {
            endEdit();
            reportClipboardFailure(result.status);
            repaint();
        }
    }
    void reportClipboardFailure(ClipboardStatus status) {
        if (status == ClipboardStatus::capacityExceeded)
            statusMessage = juce::String("No changes: copying these notes would exceed the ") + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + "-note limit. Delete notes or copy a smaller selection.";
        else if (status == ClipboardStatus::tooManyPoints)
            statusMessage = "No changes: the pasted controller points would exceed the clip's limit. Delete points or copy a shorter block.";
        else if (status == ClipboardStatus::outOfBounds)
            statusMessage = "No changes: the copied block would extend beyond the loop. Choose an earlier paste position.";
        else if (status == ClipboardStatus::emptyClipboard)
            statusMessage = "Copy selected notes with Ctrl+C before pasting. This piano roll uses its own note clipboard.";
        else if (status == ClipboardStatus::emptySelection)
            statusMessage = "Select notes with Ctrl-click, Shift-drag empty grid space, or use Ctrl+A before copying or duplicating.";
        else
            statusMessage = "No changes: the note selection or paste position is invalid.";
    }

    // Translated text comes from the UiLocale catalogue by id. show() and addChoice() set it and remember which id each
    // control shows, so applyLanguage() can set it again; nothing is looked up by the wording on screen.
    using TextId = alien::locale::Id;
    struct ShownText { juce::Component* control; int choice; TextId id; };   // choice: a drop-down item id, else 0
    static juce::String tr(TextId id) { return alien::locale::tr(id); }
    void remember(juce::Component& control, int choice, TextId id) {
        for (auto& shown : shownTexts)
            if (shown.control == &control && shown.choice == choice) { shown.id = id; return; }
        shownTexts.push_back({&control, choice, id});
    }
    void show(juce::Label& label, TextId id) { label.setText(tr(id), juce::dontSendNotification); remember(label, 0, id); }
    void show(juce::Button& button, TextId id) { button.setButtonText(tr(id)); remember(button, 0, id); }
    void addChoice(juce::ComboBox& box, TextId id, int choice) { box.addItem(tr(id), choice); remember(box, choice, id); }
    void configureButton(juce::TextButton& button, TextId text, const char* name) {
        addAndMakeVisible(button);
        show(button, text);
        button.setName(name);
    }
    void configureButton(juce::TextButton& button, const char* text, const char* name) {
        addAndMakeVisible(button);
        button.setButtonText(text);
        button.setName(name);
    }
    void forget(juce::Component& control) {
        std::erase_if(shownTexts, [&control](const ShownText& shown) { return shown.control == &control; });
    }
    // A parameter label that has an id follows the language; the others read as written.
    void configureParameter(std::size_t index, TextId text, const char* name, double minimum, double maximum, double value) {
        configureParameter(index, "", name, minimum, maximum, value);
        show(parameterLabels[index], text);
    }
    void configureParameter(std::size_t index, const char* text, const char* name,
                            double minimum, double maximum, double value) {
        auto& slider = parameters[index];
        forget(parameterLabels[index]);
        parameterLabels[index].setText(text, juce::dontSendNotification);
        slider.setName(name);
        slider.setRange(minimum, maximum, 1.0);
        slider.setSkewFactor(1.0);
        if (maximum > 960.0) slider.setSkewFactorFromMidPoint(240.0);
        else if (maximum == 960.0) slider.setSkewFactorFromMidPoint(120.0);
        slider.setValue(value, juce::dontSendNotification);
        slider.setVisible(true);
        parameterLabels[index].setVisible(true);
    }
    void configureToolPanel() {
        releaseChordPreview(true);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            parameters[i].setVisible(false);
            parameterLabels[i].setVisible(false);
        }
        const auto tool = tools.getSelectedId();
        panelTitle.setText(tool == 5 ? "Chord stamp at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 11 ? "Chord progression at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 12 ? "Euclidean rhythm at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 13 ? "Seed melody at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 24 ? "Bass line at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 17 ? "Shape melody at step " + juce::String(insertionStep + 1.0, 3)
                                    : tool == 6 ? "Scale highlighting and snapping"
                                    : tool == 10 ? "Arpeggiate selected chords"
                                    : tools.getText() + " selected notes  |  " + juce::String(static_cast<int>(selection.count))
                                      + " selected", juce::dontSendNotification);
        panelHelp.setText(tool == 5 ? "Choose a voicing, preview it, then add the chord as one undoable edit."
                                    : tool == 11 ? "Four diatonic triads. 16 steps = one bar. Inserts at the cursor; existing notes are kept. Undo removes all four."
                                    : tool == 24 ? "A bass line from the Song chord track: each chord's root low in the register, from the lowest pitch up. Inserts at the cursor; keeps existing notes. Needs Song chords."
                                    : tool == 13 ? "A melody from the seed (the same seed gives the same melody), up to an octave and a fifth above the lowest pitch. Inserts at the cursor; keeps existing notes."
                                    : tool == 12 ? "One sixteenth per step; half-step notes at velocity 102. Hits <= steps; rotation < steps. Inserts at cursor; keeps existing notes."
                                    : tool == 6 ? "Changes apply immediately. Snap affects newly drawn notes and pitch moves; existing notes stay unchanged."
                                    : tool == 10 ? "Sequence notes sharing a start time. Rate and gate use the 240-tick sixteenth grid."
                                    : tool == 23 ? "Scales the selected notes' timing and lengths from the first selected start: 200% plays them at half time, 50% at double time. Notes must still fit in the clip."
                                    : tool == 22 ? "Adds a copy of each selected note Interval semitones away (12 is an octave up), at Velocity percent of the note. With Scale steps on, the Interval counts project scale steps instead (2 is a third), so copies stay in the key. Copies onto notes already there are skipped."
                                    : tool == 20 ? "Fades the selected notes' velocities in a straight line from From at the first start to To at the last. Notes starting together get the same velocity."
                                    : tool == 19 ? "Speeds up or slows down the selected notes along a curve. The first start and the last end stay put. Above zero slows down; below zero speeds up."
                                    : tool == 18 ? "Fills the gaps between selected notes with passing notes, one every Rate, stepping toward the next note. New notes join the selection."
                                    : tool == 17 ? "A melody following the contour, one note every few cells, up to an octave and a fifth above the lowest pitch. Inserts at the cursor; keeps existing notes."
                                    : tool == 16 ? "Selected notes keep their timing and lengths and trade pitches or velocities, in time order. Same seed, same result."
                                    : tool == 15 ? "Adds a quieter grace note just before each selected note, ending where it starts. Notes too near the clip start are skipped."
                                    : tool == 14 ? "Each selected note runs on to the next selected note's start, less the gap. Notes at the last start keep their length."
                                    : "240 ticks = one 1/16 note. Changes apply to selected notes only.",
                          juce::dontSendNotification);
        show(applyButton, tool == 6 ? TextId::rollDone : TextId::rollApply);
        seed.setVisible(tool == 1 || tool == 3 || tool == 5 || tool == 12 || tool == 13 || tool == 16);
        seedMelodyPitches.setVisible(tool == 13 || tool == 17);
        bassStyle.setVisible(tool == 24);
        bassFills.setVisible(tool == 24);
        shapeContour.setVisible(tool == 17);
        recombineMode.setVisible(tool == 16);
        seedMelodyPitches.setItemEnabled(2, projectMusicalScale.defined && projectMusicalScale.valid());
        seedMelodyPitches.setItemEnabled(3, songChordAvailable);
        seedLabel.setVisible(seed.isVisible());
        descending.setVisible(tool == 1 || tool == 10);
        euclideanPitchMode.setVisible(tool == 12);
        if (tool != 12) updateEuclideanPitchControls();
        randomizeScale.setVisible(tool == 3);
        doubleScale.setVisible(tool == 22);
        doubleScale.setEnabled(projectMusicalScale.defined && projectMusicalScale.valid());
        if (!doubleScale.isEnabled()) doubleScale.setToggleState(false, juce::dontSendNotification);
        connectScale.setVisible(tool == 18);
        connectScale.setEnabled(projectMusicalScale.defined && projectMusicalScale.valid());
        if (!connectScale.isEnabled()) connectScale.setToggleState(false, juce::dontSendNotification);
        randomizeChords.setVisible(tool == 3);
        randomizeChords.setEnabled(songChordAvailable);
        seed.setTooltip(tool == 12 ? "MIDI pitch for generated notes, optionally snapped to the project scale" : "The same seed and notes reproduce the same randomized result");
        progressionMode.setVisible(tool == 11);
        for (auto& degree : progressionDegrees) degree.setVisible(tool == 11);
        chordType.setVisible(tool == 5);
        chordTypeLabel.setVisible(tool == 5);
        previewChordButton.setVisible(tool == 5);
        updateChordSource();
        for (auto* control : std::initializer_list<juce::Component*> {
                 &scaleRoot, &scaleRootLabel, &scaleType, &scaleTypeLabel, &scaleHighlight, &scaleSnap, &followProjectScale, &useProjectScale, &projectScaleSummary })
            control->setVisible(tool == 6);
        chordSnap.setVisible(tool == 6);
        chordSnap.setEnabled(songChordAvailable);
        if (tool == 1) {
            show(descending, TextId::rollHighToLow);
            descending.setName("Strum from high pitch to low pitch");
            seed.setName("Processing random seed");
            show(seedLabel, TextId::rollRandomSeed);
            seed.setRange(1, 999999999, 1);
            configureParameter(0, "Delay (ticks)", "Strum delay ticks", 0, 960, strumSettings.delaySteps * 240.0);
            configureParameter(1, TextId::rollVelocityVariation, "Strum velocity variation percent", 0, 100, strumSettings.velocityVariation * 100.0);
            seed.setValue(strumSettings.seed, juce::dontSendNotification);
            descending.setToggleState(strumSettings.descending, juce::dontSendNotification);
        } else if (tool == 2) {
            configureParameter(0, "Slice (ticks)", "Chop slice ticks", 1, 61440, chopSettings.divisionSteps * 240.0);
            configureParameter(1, "Gate (%)", "Chop gate percent", 5, 100, chopSettings.gate * 100.0);
        } else if (tool == 3) {
            seed.setName("Processing random seed");
            show(seedLabel, TextId::rollRandomSeed);
            seed.setRange(1, 999999999, 1);
            configureParameter(0, "Timing +/- ticks", "Randomize timing ticks", 0, 960, randomizeSettings.timingSteps * 240.0);
            configureParameter(1, TextId::rollVelocityVariation, "Randomize velocity variation percent", 0, 100, randomizeSettings.velocityVariation * 100.0);
            configureParameter(2, "Pitch +/- st", "Randomize pitch semitones", 0, 24, randomizeSettings.pitchSemitones);
            seed.setValue(randomizeSettings.seed, juce::dontSendNotification);
        } else if (tool == 4) {
            configureParameter(0, "Grid (ticks)", "Quantize grid ticks", 1, 61440, quantizeSettings.gridSteps * 240.0);
            configureParameter(1, "Strength (%)", "Quantize strength percent", 0, 100, quantizeSettings.strength * 100.0);
            configureParameter(2, "Swing (%)", "Quantize swing percent", 0, 75, quantizeSettings.swing * 100.0);
        } else if (tool == 5) {
            configureParameter(0, "Root (MIDI)", "Chord root MIDI note", 0, 127, chordSettings.root);
            configureParameter(1, "Length (ticks)", "Chord stamp length ticks", 1, 61440, chordSettings.lengthSteps * 240.0);
            configureParameter(2, TextId::rollVelocity, "Chord stamp velocity", 1, 127, chordSettings.velocity * 127.0f);
            seed.setName("Chord inversion");
            show(seedLabel, TextId::rollInversion);
            seed.setRange(0, 3, 1);
            seed.setValue(chordSettings.inversion, juce::dontSendNotification);
            chordType.setSelectedId(static_cast<int>(chordSettings.type) + 1, juce::dontSendNotification);
            updateChordSource();
        } else if (tool == 24) {
            configureParameter(0, "Steps", "Bass line steps", 1, 64, bassLineSettings.steps);
            configureParameter(1, "Lowest (MIDI)", "Bass line lowest MIDI pitch", 0, bassLineHighestLowest, bassLineSettings.lowest);
            configureParameter(2, TextId::rollVelocity, "Bass line velocity", 1, 127, bassLineSettings.velocity);
            bassStyle.setSelectedId(static_cast<int>(bassLineSettings.style) + 1, juce::dontSendNotification);
            bassFills.setToggleState(bassLineSettings.fills, juce::dontSendNotification);
        } else if (tool == 13) {
            configureParameter(0, "Steps", "Seed melody steps", 1, 64, seedMelodySettings.steps);
            configureParameter(1, "Density (%)", "Seed melody density percent", 0, 100, seedMelodySettings.density);
            configureParameter(2, "Lowest (MIDI)", "Seed melody lowest MIDI pitch", 0, 127 - seedMelodySpan, seedMelodySettings.lowest);
            seed.setName("Seed melody random seed");
            show(seedLabel, TextId::rollRandomSeed);
            seed.setRange(1, 999999999, 1);
            seed.setValue(seedMelodySettings.seed, juce::dontSendNotification);
            seed.setTooltip("The same seed and settings give the same melody");
            int pitches = static_cast<int>(seedMelodySettings.pitches) + 1;
            if (!seedMelodyPitches.isItemEnabled(pitches)) pitches = 1;
            seedMelodyPitches.setSelectedId(pitches, juce::dontSendNotification);
        } else if (tool == 12) {
            configureParameter(0, "Steps", "Euclidean steps", 1, 64, euclideanSettings.steps);
            configureParameter(1, "Hits", "Euclidean hits", 0, 64, euclideanSettings.hits);
            configureParameter(2, "Rotate right", "Euclidean rotation", 0, 63, euclideanSettings.rotation);
            seed.setName("Euclidean MIDI pitch");
            seed.setRange(0, 127, 1); seed.setValue(euclideanSettings.pitch, juce::dontSendNotification);
            euclideanPitchMode.setSelectedId(euclideanSettings.scaleDegree ? 3 : euclideanSettings.followProjectScale ? 2 : 1,
                                            juce::dontSendNotification);
            const auto choice = euclideanSettings.scaleDegree.value_or(EuclideanScaleDegree{});
            euclideanDegree.setSelectedId(choice.degree, juce::dontSendNotification);
            euclideanOctave.setValue(choice.octave, juce::dontSendNotification);
            updateEuclideanPitchControls();
        } else if (tool == 6) {
            syncScaleControls();
        } else if (tool == 11) {
            configureParameter(0, "Tonic (MIDI)", "Progression tonic MIDI note", 0, 127, progressionSettings.tonic);
            configureParameter(1, "Steps / chord", "Progression chord length steps", 1, 64, progressionSettings.chordSteps);
            configureParameter(2, TextId::rollVelocity, "Progression velocity", 1, 127, progressionSettings.velocity * 127.0f);
            progressionMode.setSelectedId(progressionUsesProjectScale ? 3 : progressionSettings.minor ? 2 : 1, juce::dontSendNotification);
            for (std::size_t i = 0; i < progressionDegrees.size(); ++i)
                progressionDegrees[i].setSelectedId(progressionSettings.degrees[i], juce::dontSendNotification);
        } else if (tool == 23) {
            configureParameter(0, "Amount (%)", "Stretch amount percent", 25, 400, stretchSettings.factor * 100.0);
        } else if (tool == 22) {
            configureParameter(0, "Interval (st)", "Double interval semitones", -24, 24, doubleSettings.semitones);
            configureParameter(1, TextId::rollVelocityPercent, "Double velocity percent", 5, 100, doubleSettings.velocity * 100.0);
        } else if (tool == 20) {
            configureParameter(0, "From", "Velocity ramp from", 1, 127, velocityRampSettings.from);
            configureParameter(1, "To", "Velocity ramp to", 1, 127, velocityRampSettings.to);
        } else if (tool == 19) {
            configureParameter(0, "Amount (%)", "Time warp amount percent", -100, 100, timeWarpSettings.amount * 100.0);
        } else if (tool == 18) {
            configureParameter(0, "Rate (ticks)", "Connect rate ticks", 1, 960, connectSettings.rateSteps * 240.0);
            configureParameter(1, TextId::rollVelocityPercent, "Connect velocity percent", 10, 100, connectSettings.velocity * 100.0);
        } else if (tool == 17) {
            configureParameter(0, "Steps", "Shape melody steps", 1, 64, shapeMelodySettings.steps);
            configureParameter(1, "Note every", "Shape melody cells per note", 1, 8, shapeMelodySettings.every);
            configureParameter(2, "Lowest (MIDI)", "Shape melody lowest MIDI pitch", 0, 127 - seedMelodySpan, shapeMelodySettings.lowest);
            shapeContour.setSelectedId(static_cast<int>(shapeMelodySettings.contour) + 1, juce::dontSendNotification);
            int pitches = static_cast<int>(shapeMelodySettings.pitches) + 1;
            if (!seedMelodyPitches.isItemEnabled(pitches)) pitches = 1;
            seedMelodyPitches.setSelectedId(pitches, juce::dontSendNotification);
        } else if (tool == 16) {
            configureParameter(0, "Rotate by", "Recombine rotate notes", 1, 63, recombineSettings.rotate);
            seed.setName("Recombine random seed");
            show(seedLabel, TextId::rollRandomSeed);
            seed.setRange(1, 999999999, 1);
            seed.setValue(recombineSettings.seed, juce::dontSendNotification);
            recombineMode.setSelectedId(static_cast<int>(recombineSettings.mode) + 1, juce::dontSendNotification);
            updateRecombineControls();
        } else if (tool == 15) {
            configureParameter(0, "Before (ticks)", "Flam before ticks", 1, 480, flamSettings.beforeSteps * 240.0);
            configureParameter(1, TextId::rollVelocityPercent, "Flam velocity percent", 5, 100, flamSettings.velocity * 100.0);
            configureParameter(2, "Pitch (st)", "Flam pitch semitones", -12, 12, flamSettings.semitones);
        } else if (tool == 14) {
            configureParameter(0, "Gap (ticks)", "Legato gap ticks", 0, 960, legatoSettings.gapSteps * 240.0);
        } else if (tool == 10) {
            configureParameter(0, "Rate (ticks)", "Arpeggiate rate ticks", 1, 3840, arpeggiateSettings.rateSteps * 240.0);
            configureParameter(1, "Gate (%)", "Arpeggiate gate percent", 5, 100, arpeggiateSettings.gate * 100.0);
            show(descending, TextId::rollHighToLow);
            descending.setName("Arpeggiate from high pitch to low pitch");
            descending.setToggleState(arpeggiateSettings.descending, juce::dontSendNotification);
        }
        updateSelection();
    }
    void openToolPanel(int tool) {
        endEdit();
        releaseAudition();
        drag = Drag::none;
        tools.setSelectedId(tool, juce::dontSendNotification);
        statusMessage.clear();
        panelOpen = true;
        for (auto* child : std::initializer_list<juce::Component*> { &panelTitle, &panelHelp, &applyButton, &cancelButton })
            child->setVisible(true);
        configureToolPanel();
        resized();
        repaint();
        if (tool == 6) scaleRoot.grabKeyboardFocus(); else parameters[0].grabKeyboardFocus();
    }
    void updateEuclideanPitchControls() {
        const bool active = panelOpen && tools.getSelectedId() == 12;
        euclideanPitchMode.setItemEnabled(4, songChordAvailable);
        if (!songChordAvailable && euclideanPitchMode.getSelectedId() == 4) euclideanPitchMode.setSelectedId(1, juce::dontSendNotification);
        const bool useDegree = active && euclideanPitchMode.getSelectedId() == 3;
        euclideanDegree.setVisible(useDegree);
        euclideanOctave.setVisible(useDegree);
        if (!active) return;
        seed.setVisible(!useDegree);
        show(seedLabel, useDegree ? TextId::rollTonicOctave : TextId::rollPitchMidi);
        for (int degree = 1; degree <= 12; ++degree)
            euclideanDegree.setItemEnabled(degree, euclideanDegreePitch(projectMusicalScale, {degree, 4}).has_value());
    }
    // MIDI-05 Recombine: Rotate uses the Rotate by count, the shuffles the seed.
    void updateRecombineControls() {
        if (!panelOpen || tools.getSelectedId() != 16) return;
        const bool rotate = recombineMode.getSelectedId() == 2;
        parameters[0].setVisible(rotate);
        parameterLabels[0].setVisible(rotate);
        seed.setVisible(!rotate);
        seedLabel.setVisible(!rotate);
    }
    void closeToolPanel() {
        releaseChordPreview(true);
        panelOpen = false;
        progressionMode.setVisible(false);
        for (auto& degree : progressionDegrees) degree.setVisible(false);
        for (auto* child : std::initializer_list<juce::Component*> { &panelTitle, &panelHelp, &applyButton,
                                                                 &cancelButton, &seed, &seedLabel, &descending, &euclideanPitchMode, &seedMelodyPitches, &bassStyle, &bassFills, &recombineMode, &shapeContour,
                                                                 &euclideanDegree, &euclideanOctave, &randomizeScale, &randomizeChords, &connectScale, &doubleScale,
                                                                 &chordType, &chordTypeLabel, &previewChordButton, &useSongChord, &scaleChord,
                                                                 &scaleRoot, &scaleRootLabel, &scaleType, &scaleTypeLabel,
                                                                 &scaleHighlight, &scaleSnap, &followProjectScale, &useProjectScale, &projectScaleSummary, &chordSnap })
            child->setVisible(false);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            parameters[i].setVisible(false);
            parameterLabels[i].setVisible(false);
        }
        resized();
        repaint();
        grabKeyboardFocus();
    }
    void applyTool() {
        endEdit();
        if (tools.getSelectedId() == 6) {
            closeToolPanel();
            return;
        }
        beginEdit();
        if (tools.getSelectedId() == 17) {   // MIDI-05 Shape melody
            shapeMelodySettings = {static_cast<int>(parameters[0].getValue()), static_cast<int>(parameters[1].getValue()),
                static_cast<int>(parameters[2].getValue()), static_cast<ShapeContour>(std::clamp(shapeContour.getSelectedId() - 1, 0, 4)),
                static_cast<SeedMelodyPitches>(std::clamp(seedMelodyPitches.getSelectedId() - 1, 0, 2))};
            const auto chords = shapeMelodySettings.pitches == SeedMelodyPitches::songChords && songChordAvailable
                ? songChordClassesByStep() : std::vector<std::uint16_t>{};
            const auto result = insertShapeMelody(pattern, insertionStep, shapeMelodySettings, projectMusicalScale, chords.empty() ? nullptr : &chords);
            if (result.changed()) {
                selection = result.selection; activeId = selection.ids[0]; changed(); endEdit(); closeToolPanel();
            } else {
                endEdit();
                statusMessage = result.status == SeedMelodyStatus::outOfBounds
                    ? "No changes: the melody does not fit after the cursor. Reduce Steps or move the cursor."
                    : result.status == SeedMelodyStatus::capacityExceeded ? "No changes: the melody exceeds the clip note limit."
                    : result.status == SeedMelodyStatus::noScale ? "No changes: define a project scale first, or choose Any pitch."
                    : "No changes: check Steps, Note every and the lowest pitch.";
                panelHelp.setText(statusMessage, juce::dontSendNotification); updateSelection();
            }
            return;
        }
        if (tools.getSelectedId() == 24) {   // INTEL-01 Bass line
            bassLineSettings = {static_cast<int>(parameters[0].getValue()), static_cast<int>(parameters[1].getValue()),
                static_cast<int>(parameters[2].getValue()), static_cast<BassStyle>(std::clamp(bassStyle.getSelectedId() - 1, 0, 3)), bassFills.getToggleState()};
            const auto roots = songChordAvailable ? songChordRootsByStep() : std::vector<int>{};
            const auto result = insertBassLine(pattern, insertionStep, bassLineSettings, roots.empty() ? nullptr : &roots);
            if (result.changed()) {
                selection = result.selection; activeId = selection.ids[0]; changed(); endEdit(); closeToolPanel();
            } else {
                endEdit();
                statusMessage = result.status == BassLineStatus::noChords ? "No changes: the Song has no chords for this clip. Add chords on the chord track first."
                    : result.status == BassLineStatus::outOfBounds ? "No changes: the bass line does not fit after the cursor. Reduce Steps or move the cursor."
                    : result.status == BassLineStatus::capacityExceeded ? "No changes: the bass line exceeds the clip note limit."
                    : "No changes: check Steps, the lowest pitch and Velocity.";
                panelHelp.setText(statusMessage, juce::dontSendNotification); updateSelection();
            }
            return;
        }
        if (tools.getSelectedId() == 13) {   // MIDI-05 Seed melody
            seedMelodySettings = {static_cast<int>(parameters[0].getValue()), static_cast<int>(parameters[1].getValue()),
                static_cast<int>(parameters[2].getValue()), static_cast<std::uint32_t>(seed.getValue()),
                static_cast<SeedMelodyPitches>(std::clamp(seedMelodyPitches.getSelectedId() - 1, 0, 2))};
            const auto chords = seedMelodySettings.pitches == SeedMelodyPitches::songChords && songChordAvailable
                ? songChordClassesByStep() : std::vector<std::uint16_t>{};
            const auto result = insertSeedMelody(pattern, insertionStep, seedMelodySettings, projectMusicalScale, chords.empty() ? nullptr : &chords);
            if (result.changed()) {
                selection = result.selection; activeId = selection.ids[0]; changed(); endEdit(); closeToolPanel();
            } else {
                endEdit();
                statusMessage = result.status == SeedMelodyStatus::outOfBounds
                    ? "No changes: the melody does not fit after the cursor. Reduce Steps or move the cursor."
                    : result.status == SeedMelodyStatus::capacityExceeded ? "No changes: the melody exceeds the clip note limit."
                    : result.status == SeedMelodyStatus::unchanged ? "No changes: zero density generates no notes."
                    : result.status == SeedMelodyStatus::noScale ? "No changes: define a project scale first, or choose Any pitch."
                    : "No changes: check Steps, Density and the lowest pitch.";
                panelHelp.setText(statusMessage, juce::dontSendNotification); updateSelection();
            }
            return;
        }
        if (tools.getSelectedId() == 12) {
            euclideanSettings = {static_cast<int>(parameters[0].getValue()), static_cast<int>(parameters[1].getValue()),
                static_cast<int>(parameters[2].getValue()), static_cast<int>(seed.getValue()), euclideanPitchMode.getSelectedId() == 2};
            if (euclideanPitchMode.getSelectedId() == 3)
                euclideanSettings.scaleDegree = EuclideanScaleDegree{euclideanDegree.getSelectedId(), static_cast<int>(euclideanOctave.getValue())};
            const auto chords = euclideanPitchMode.getSelectedId() == 4 && songChordAvailable ? songChordClassesByStep() : std::vector<std::uint16_t>{};
            const auto result = insertEuclidean(pattern, insertionStep, euclideanSettings, projectMusicalScale, chords.empty() ? nullptr : &chords);
            if (result.changed()) {
                selection = result.selection; activeId = selection.ids[0]; changed(); endEdit(); closeToolPanel();
            } else {
                endEdit();
                statusMessage = result.status == EuclideanStatus::outOfBounds
                    ? "No changes: the full rhythm does not fit after the cursor. Reduce Steps or move the cursor."
                    : result.status == EuclideanStatus::capacityExceeded ? "No changes: the rhythm exceeds the clip note limit."
                    : result.status == EuclideanStatus::unchanged ? "No changes: zero hits generates no notes."
                    : result.status == EuclideanStatus::invalidScaleDegree ? "No changes: define a project scale and choose a degree and octave within MIDI range."
                    : "No changes: Hits must be <= Steps and rotation must be < Steps.";
                panelHelp.setText(statusMessage, juce::dontSendNotification); updateSelection();
            }
            return;
        }
        if (tools.getSelectedId() == 11 && progressionMode.getSelectedId() == 4) {
            // INTEL-01: the Song chords over this clip, each a block chord in the tonic's octave for as long as it lasts.
            std::vector<ClipChord> chords;
            if (songChordAvailable)
                for (const auto& span : songChordSpans())
                    chords.push_back({static_cast<double>(span.start), static_cast<double>(span.end - span.start), span.root, span.quality, span.shape});
            const auto result = insertClipChords(pattern, chords, static_cast<int>(parameters[0].getValue()), static_cast<float>(parameters[2].getValue() / 127.0));
            if (result.changed()) { selection = result.selection; activeId = selection.ids[0]; changed(); endEdit(); closeToolPanel(); }
            else {
                endEdit();
                statusMessage = chords.empty() ? "No changes: there are no Song chords over this clip."
                    : result.status == ChordStampStatus::capacityExceeded ? "No changes: the chords exceed the clip note limit."
                    : "No changes: choose a lower tonic so every chord fits the MIDI range.";
                panelHelp.setText(statusMessage, juce::dontSendNotification);
            }
            return;
        }
        if (tools.getSelectedId() == 11) {
            progressionSettings.tonic = static_cast<int>(parameters[0].getValue());
            progressionSettings.chordSteps = parameters[1].getValue();
            progressionSettings.velocity = static_cast<float>(parameters[2].getValue() / 127.0);
            progressionSettings.minor = progressionMode.getSelectedId() == 2;
            progressionUsesProjectScale = progressionMode.getSelectedId() == 3;
            for (std::size_t i = 0; i < progressionDegrees.size(); ++i)
                progressionSettings.degrees[i] = progressionDegrees[i].getSelectedId();
            const auto scale = progressionUsesProjectScale ? std::optional{projectMusicalScale} : std::nullopt;
            const auto result = insertProgression(pattern, insertionStep, progressionSettings, scale);
            if (result.changed()) {
                selection = result.selection;
                activeId = selection.ids[0];
                changed();
                endEdit();
                closeToolPanel();
            } else {
                endEdit();
                statusMessage = scale && !supportsProgressionScale(*scale)
                    ? "No changes: set a seven-note project scale in the Scale tool."
                    : result.status == ChordStampStatus::outOfBounds
                    ? "No changes: four chords do not fit after the cursor. Shorten Steps / chord or move the cursor."
                    : result.status == ChordStampStatus::capacityExceeded
                    ? "No changes: the progression exceeds the clip note limit."
                    : "No changes: choose a lower tonic so every chord fits the MIDI range.";
                panelHelp.setText(statusMessage, juce::dontSendNotification);
                updateSelection();
            }
            return;
        }
        if (tools.getSelectedId() == 5) {
            releaseChordPreview(true);
            updateChordInversionRange();
            chordSettings = currentChordSettings();
            const auto resolved = resolvedChordSettings();
            const auto result = resolved ? stampChord(pattern, insertionStep, *resolved) : ChordStampResult{};
            if (result.changed()) {
                selection = result.selection;
                activeId = selection.ids[0];
                changed();
                endEdit();
                closeToolPanel();
            } else {
                endEdit();
                const auto message = !resolved ? (scaleChord.getToggleState() && !useSongChord.getToggleState()
                        ? juce::String("No changes: the root is not a note of the project scale.")
                        : juce::String("No changes: no Song chord at the cursor in this placement."))
                    : result.status == ChordStampStatus::capacityExceeded
                    ? juce::String("No changes: the chord would exceed the ") + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + "-note limit."
                    : result.status == ChordStampStatus::outOfBounds
                    ? "No changes: the chord duration extends beyond the loop."
                    : "No changes: the root, inversion, length or velocity is invalid.";
                panelHelp.setText(message, juce::dontSendNotification);
                statusMessage = message;
                updateSelection();
            }
            return;
        }
        ProcessingResult result;
        const auto value = [this](std::size_t i) { return parameters[i].getValue(); };
        const auto randomSeed = static_cast<std::uint32_t>(seed.getValue());
        if (tools.getSelectedId() == 1) {
            strumSettings = { value(0) / 240.0, static_cast<float>(value(1) / 100.0), descending.getToggleState(), randomSeed };
            result = processStrum(pattern, selection, strumSettings);
        } else if (tools.getSelectedId() == 2) {
            chopSettings = { value(0) / 240.0, value(1) / 100.0 };
            result = processChop(pattern, selection, chopSettings);
        } else if (tools.getSelectedId() == 3) {
            randomizeSettings = { value(0) / 240.0, static_cast<float>(value(1) / 100.0), static_cast<int>(value(2)), randomSeed };
            const auto chords = randomizeChords.getToggleState() && songChordAvailable ? songChordClassesByStep() : std::vector<std::uint16_t>{};
            result = processRandomize(pattern, selection, randomizeSettings,
                randomizeScale.getToggleState() ? projectMusicalScale : ProjectMusicalScale{}, chords.empty() ? nullptr : &chords);
        } else if (tools.getSelectedId() == 4) {
            quantizeSettings = { value(0) / 240.0, value(1) / 100.0, value(2) / 100.0 };
            result = processQuantize(pattern, selection, quantizeSettings);
        } else if (tools.getSelectedId() == 23) {   // MIDI-05 Stretch
            stretchSettings = { value(0) / 100.0 };
            result = processStretch(pattern, selection, stretchSettings);
        } else if (tools.getSelectedId() == 22) {   // MIDI-05 Double
            doubleSettings = { static_cast<int>(value(0)), value(1) / 100.0 };
            result = processDouble(pattern, selection, doubleSettings,
                                   doubleScale.getToggleState() ? projectMusicalScale : ProjectMusicalScale{});
        } else if (tools.getSelectedId() == 20) {   // MIDI-05 Velocity ramp
            velocityRampSettings = { static_cast<int>(value(0)), static_cast<int>(value(1)) };
            result = processVelocityRamp(pattern, selection, velocityRampSettings);
        } else if (tools.getSelectedId() == 19) {   // MIDI-05 Time warp
            timeWarpSettings = { value(0) / 100.0 };
            result = processTimeWarp(pattern, selection, timeWarpSettings);
        } else if (tools.getSelectedId() == 18) {   // MIDI-05 Connect
            connectSettings = { value(0) / 240.0, value(1) / 100.0 };
            result = processConnect(pattern, selection, connectSettings,
                                    connectScale.getToggleState() ? projectMusicalScale : ProjectMusicalScale{});
        } else if (tools.getSelectedId() == 16) {   // MIDI-05 Recombine
            recombineSettings = { static_cast<RecombineMode>(std::clamp(recombineMode.getSelectedId() - 1, 0, 2)),
                                  static_cast<int>(value(0)), static_cast<std::uint32_t>(seed.getValue()) };
            result = processRecombine(pattern, selection, recombineSettings);
        } else if (tools.getSelectedId() == 15) {   // MIDI-05 Flam
            flamSettings = { value(0) / 240.0, value(1) / 100.0, static_cast<int>(value(2)) };
            result = processFlam(pattern, selection, flamSettings);
        } else if (tools.getSelectedId() == 14) {   // MIDI-05 Legato
            legatoSettings = { value(0) / 240.0 };
            result = processLegato(pattern, selection, legatoSettings);
        } else {
            arpeggiateSettings = { value(0) / 240.0, value(1) / 100.0, descending.getToggleState() };
            result = processArpeggiate(pattern, selection, arpeggiateSettings);
        }
        selection = result.selection;
        if (result.changed()) {
            details.scaleTimes = tools.getSelectedId() == 23 || tools.getSelectedId() == 19;   // Stretch, Time warp
            changed();
            details = {};
            endEdit();
            closeToolPanel();
        } else {
            endEdit();
            const auto message = result.status == ProcessingStatus::capacityExceeded
                ? juce::String("No changes: processing would exceed the ") + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + "-note limit. Increase slice length or select fewer notes."
                : tools.getSelectedId() == 15 && result.status == ProcessingStatus::invalidInput
                ? "No changes: a grace note would fall outside the MIDI pitch range. Choose a smaller Pitch offset."
                : tools.getSelectedId() == 23 && result.status == ProcessingStatus::invalidInput
                ? "No changes: the stretched notes would run past the end of the clip. Choose a smaller Amount or lengthen the clip."
                : tools.getSelectedId() == 22 && result.status == ProcessingStatus::invalidInput
                ? "No changes: choose an Interval other than zero that keeps every copy within the MIDI pitch range."
                : result.status == ProcessingStatus::invalidInput ? "No changes: the processing settings are invalid."
                : tools.getSelectedId() == 23 ? "No changes: select notes and choose an Amount other than 100%."
                : tools.getSelectedId() == 22 ? "No changes: every copy would land on a note already there."
                : tools.getSelectedId() == 20 ? "No changes: select notes at more than one time whose velocities differ from the ramp."
                : tools.getSelectedId() == 19 ? "No changes: select notes at more than one time and choose an Amount other than zero."
                : tools.getSelectedId() == 18 ? "No changes: there are no gaps of at least the Rate between the selected notes."
                : tools.getSelectedId() == 16 ? "No changes: select two or more notes with different pitches or velocities, or try another seed."
                : tools.getSelectedId() == 15 ? "No changes: every selected note is too near the clip start for a grace note."
                : "No changes: selected notes already match these settings.";
            panelHelp.setText(message, juce::dontSendNotification);
            statusMessage = message;
            updateSelection();
        }
    }
    // Tools without settings run as soon as they are chosen.
    static bool isImmediateTool(int tool) noexcept { return (tool >= 7 && tool <= 9) || tool == 21 || tool == 25; }
    // INTEL-01: lists the generators that fit this clip; choosing one opens it, ready for Apply.
    void showPatternSuggestions() {
        tools.setSelectedId(25, juce::dontSendNotification);
        music::PatternContext context;
        context.scale = projectMusicalScale;
        context.loopSteps = pattern.loopSteps;
        context.chordsOverClip = songChordAvailable && !songChordSpans().empty();
        const auto suggestions = music::suggestPatterns(context, pattern);
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < suggestions.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, juce::String(suggestions[i].title) + "  -  " + juce::String(suggestions[i].reason));
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        std::function<void(int)> chosen = [safe, suggestions, context](int id) {
            if (safe != nullptr && id > 0 && id <= static_cast<int>(suggestions.size()))
                safe->openSuggestedPattern(suggestions[static_cast<std::size_t>(id - 1)], context.chordsOverClip);
        };
        if (suggestMenuLauncher) suggestMenuLauncher(std::move(menu), std::move(chosen));
        else menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tools), std::move(chosen));
    }
    void openSuggestedPattern(const music::PatternSuggestion& suggestion, bool chords) {
        using Kind = music::PatternKind;
        if (suggestion.kind == Kind::bassLine) { bassLineSettings.style = suggestion.bass; openToolPanel(24); return; }
        if (suggestion.kind == Kind::seedMelody) {
            seedMelodySettings.pitches = chords ? SeedMelodyPitches::songChords : SeedMelodyPitches::projectScale;
            openToolPanel(13); return;
        }
        if (suggestion.kind == Kind::euclidean) {
            euclideanSettings.steps = 16; euclideanSettings.hits = suggestion.hits; euclideanSettings.rotation = suggestion.rotation;
            openToolPanel(12); return;
        }
        progressionMode.setSelectedId(suggestion.kind == Kind::chords ? 4 : 3, juce::dontSendNotification);
        openToolPanel(11);
    }
    void runImmediateTool(int tool) {
        if (tool == 25) { showPatternSuggestions(); return; }
        endEdit();
        releaseAudition();
        drag = Drag::none;
        tools.setSelectedId(tool, juce::dontSendNotification);
        beginEdit();
        ProcessingResult result;
        if (tool == 7) result = processInvertChord(pattern, selection, false);
        else if (tool == 8) result = processInvertChord(pattern, selection, true);
        // MIDI-06: Pitch mirror counts scale steps while the Piano Roll follows a defined project scale.
        else if (tool == 21) result = processPitchMirror(pattern, selection,
                                                         followsProjectScale() && projectMusicalScale.defined ? projectMusicalScale : ProjectMusicalScale{});
        else result = processReverse(pattern, selection);
        selection = result.selection;
        if (result.changed()) {
            changed();
            endEdit();
        } else {
            endEdit();
            statusMessage = selection.count == 0 ? "Select notes before using " + tools.getItemText(tool - 1)
                                                  : tool == 21 ? "No changes: select notes at more than one pitch to mirror."
                                                  : "No changes: the selected notes cannot be transformed further.";
            updateSelection();
        }
        grabKeyboardFocus();
    }
    ChordStampSettings currentChordSettings() const {
        return { static_cast<int>(parameters[0].getValue()),
                 static_cast<ChordType>(juce::jlimit(1, timeline::chordQualityCount, chordType.getSelectedId()) - 1),
                 static_cast<int>(seed.getValue()), parameters[1].getValue() / 240.0,
                 static_cast<float>(parameters[2].getValue() / 127.0) };
    }
    std::optional<timeline::SongChord> currentSongChord() const {
        if (!songChordAtCursor) return std::nullopt;
        return songChordAtCursor(PianoRollPattern::toTicks(insertionStep),
                                 pattern.loopSteps * PianoRollPattern::ticksPerStep);
    }
    std::optional<ChordStampSettings> resolvedChordSettings() const {
        auto settings = currentChordSettings();
        if (!useSongChord.getToggleState()) {
            if (!scaleChord.getToggleState()) return settings;
            const auto type = scaleChordType(projectMusicalScale, settings.root);
            if (!type) return std::nullopt;
            settings.type = *type;
            return settings;
        }
        const auto chord = currentSongChord();
        if (!chord) return std::nullopt;
        settings.root = settings.root / 12 * 12 + chord->root;
        settings.type = chord->quality;
        return settings;
    }
    void updateChordSource() {
        const bool active = panelOpen && tools.getSelectedId() == 5;
        useSongChord.setVisible(active && songChordAvailable);
        scaleChord.setVisible(active);
        scaleChord.setEnabled(supportsProgressionScale(projectMusicalScale) && !useSongChord.getToggleState());
        if (!scaleChord.isEnabled()) scaleChord.setToggleState(false, juce::dontSendNotification);
        if (!active) return;
        chordType.setEnabled(!useSongChord.getToggleState() && !scaleChord.getToggleState());
        parameterLabels[0].setText(useSongChord.getToggleState() ? "Octave via MIDI" : "Root (MIDI)", juce::dontSendNotification);
        updateChordInversionRange();
    }
    void updateChordInversionRange() {
        ChordStampSettings settings;
        settings.type = static_cast<ChordType>(juce::jlimit(1, timeline::chordQualityCount, chordType.getSelectedId()) - 1);
        if (useSongChord.getToggleState()) {
            const auto chord = currentSongChord();
            if (chord) settings.type = chord->quality;
        }
        const auto count = chordPitches(settings).count;
        seed.setRange(0, static_cast<double>(count > 0 ? count - 1 : 0), 1);
    }
    void releaseChordPreview(bool clearToggle) {
        for (std::size_t i = 0; i < previewedChordCount; ++i)
            if (onAudition) onAudition(previewedChordPitches[i], 0.0f);
        previewedChordCount = 0;
        if (clearToggle) previewChordButton.setToggleState(false, juce::dontSendNotification);
    }
    void startChordPreview() {
        releaseChordPreview(false);
        updateChordInversionRange();
        const auto settings = resolvedChordSettings();
        const auto pitches = settings ? chordPitches(*settings) : ChordPitches{};
        if (pitches.count == 0) {
            if (!settings) panelHelp.setText("No Song chord at the cursor in this placement.", juce::dontSendNotification);
            previewChordButton.setToggleState(false, juce::dontSendNotification);
            return;
        }
        previewedChordPitches = pitches.values;
        previewedChordCount = pitches.count;
        for (std::size_t i = 0; i < previewedChordCount; ++i)
            if (onAudition) onAudition(previewedChordPitches[i], settings->velocity);
    }
    void refreshChordPreview() {
        if (panelOpen && tools.getSelectedId() == 5 && previewChordButton.getToggleState())
            startChordPreview();
    }
    void applyScaleContext() {
        updateEuclideanPitchControls();
        scaleSettings = localScaleSettings;
        const bool following = followProjectScale.getToggleState() && projectMusicalScale.defined;
        if (following) { scaleSettings.rootPitchClass = projectMusicalScale.rootPitchClass; scaleSettings.type = projectMusicalScale.type; }
        syncScaleControls(); scaleRoot.setEnabled(!following); scaleType.setEnabled(!following);
        useProjectScale.setEnabled(projectScaleScope != 0);
        projectScaleSummary.setText(projectMusicalScale.defined
            ? "Project: " + juce::String(scalePitchClassName(projectMusicalScale.rootPitchClass)) + " " + scaleType.getItemText(static_cast<int>(projectMusicalScale.type))
            : juce::String("No project scale defined"), juce::dontSendNotification);
        updateChordSource();   // MIDI-06: Chord from scale follows the project scale
        refreshRows(); repaint();
    }
    void updateScaleSettings() {
        if (!followProjectScale.getToggleState() || !projectMusicalScale.defined) {
            localScaleSettings.rootPitchClass = juce::jlimit(1, 12, scaleRoot.getSelectedId()) - 1;
            localScaleSettings.type = static_cast<ScaleType>(juce::jlimit(1, 10, scaleType.getSelectedId()) - 1);
        }
        localScaleSettings.highlight = scaleHighlight.getToggleState(); localScaleSettings.snap = scaleSnap.getToggleState();
        applyScaleContext();
        statusMessage = scaleName() + (scaleSettings.snap ? " scale snap on" : " scale highlight");
    }
    void showPitchViewMenu() {
        juce::PopupMenu menu;
        menu.addItem(1, tr(TextId::rollAllNotes), true, pitchView == PitchView::all);
        menu.addItem(2, tr(TextId::rollUsedNotes), true, pitchView == PitchView::used);
        menu.addItem(3, tr(TextId::rollScaleNotes) + " (" + scaleName() + ")", true, pitchView == PitchView::scale);
        juce::Component::SafePointer<PianoRollEditor> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(pitchViewButton), [safe](int choice) {
            if (safe == nullptr || choice == 0) return;
            safe->setPitchView(static_cast<PitchView>(choice - 1));
            safe->grabKeyboardFocus();
        });
    }
    void syncScaleControls() {
        scaleRoot.setSelectedId(scaleSettings.rootPitchClass + 1, juce::dontSendNotification);
        scaleType.setSelectedId(static_cast<int>(scaleSettings.type) + 1, juce::dontSendNotification);
        scaleHighlight.setToggleState(scaleSettings.highlight, juce::dontSendNotification);
        scaleSnap.setToggleState(scaleSettings.snap, juce::dontSendNotification);
    }
    // Rebuilds the row list from the notes, ghost notes, view and scale, keeping the lowest shown pitch in place.
    void refreshRows() {
        std::bitset<128> used = heldRows;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            if (pattern.notes[i].pitch >= 0 && pattern.notes[i].pitch <= 127) used.set(static_cast<std::size_t>(pattern.notes[i].pitch));
        forEachGhostNote(ghostClips, pattern.loopSteps, [&](const PianoRollGhostNote& ghost) {
            if (ghost.pitch >= 0 && ghost.pitch <= 127) used.set(static_cast<std::size_t>(ghost.pitch));
        });
        const auto next = pitchRows(pitchView, used, scaleSettings);
        if (next == rows) return;
        const auto anchor = rows.count != 0 ? rows.pitches[static_cast<std::size_t>(juce::jlimit(0, rows.count - 1, firstRow))] : firstRow;
        rows = next;
        firstRow = juce::jlimit(0, juce::jmax(0, rows.count - visiblePitches), rows.rowAtOrAbove(anchor));
        pitchScroll.setRangeLimits(0, juce::jmax(rows.count, visiblePitches), juce::dontSendNotification);
        updatePitchScroll();
        repaint();
    }
    // A drag keeps the rows it started on, so its notes can be dragged back to where they were.
    void holdRows() {
        dragRows = rows;
        for (int row = 0; row < rows.count; ++row) heldRows.set(static_cast<std::size_t>(rows.pitches[static_cast<std::size_t>(row)]));
    }
    void releaseRows() {
        if (heldRows.none()) return;
        heldRows.reset();
        refreshRows();
    }
    void revealPitch(int pitch) {
        const auto row = rows.rowOf(pitch);
        if (row < 0) return;
        if (row < firstRow) setFirstRow(row);
        else if (row > topRow()) setFirstRow(row - visiblePitches + 1);
    }
    void setFirstRow(int row) {
        const auto next = juce::jlimit(0, juce::jmax(0, rows.count - visiblePitches), row);
        if (next == firstRow) return;
        releaseAudition();
        firstRow = next;
        updatePitchScroll();
        repaint();
    }
    void updatePitchScroll() {
        pitchScroll.setCurrentRange(rows.count - 1 - topRow(), visiblePitches, juce::dontSendNotification);
    }
    void scrollBarMoved(juce::ScrollBar*, double newStart) override {
        setFirstRow(rows.count - juce::roundToInt(newStart) - visiblePitches);
    }

    PianoRollPattern pattern;
    ProjectMusicalScale projectMusicalScale;
    std::uint32_t projectScaleScope{};
    ScaleSettings localScaleSettings;
    juce::ToggleButton followProjectScale;
    juce::TextButton useProjectScale;
    juce::Label projectScaleSummary;
    juce::ComboBox snap, tools, chordType, scaleRoot, scaleType;
    juce::Label snapLabel, velocityLabel, probabilityLabel, chordTypeLabel, scaleRootLabel, scaleTypeLabel;
    std::vector<ShownText> shownTexts;
    juce::Slider velocity, probability;
    juce::TextButton clearButton, exampleButton, editActionsButton, pitchViewButton, toolButton, undoButton, redoButton, applyButton, cancelButton;
    juce::Label panelTitle, panelHelp, seedLabel;
    std::array<juce::Label, 3> parameterLabels;
    std::array<juce::Slider, 3> parameters;
    juce::Slider seed;
    juce::ToggleButton descending, previewChordButton, useSongChord, scaleChord, scaleHighlight, scaleSnap, randomizeScale, chordSnap, randomizeChords, connectScale, doubleScale;
    bool songChordAvailable{};
    juce::ComboBox euclideanPitchMode, euclideanDegree;
    juce::ComboBox seedMelodyPitches;   // MIDI-05
    juce::ComboBox bassStyle;           // INTEL-01
    juce::ToggleButton bassFills;
    juce::ComboBox recombineMode;       // MIDI-05
    juce::ComboBox shapeContour;        // MIDI-05
    juce::Slider euclideanOctave;
    juce::ScrollBar pitchScroll { true };
    PianoRollSelection selection, marqueeBase;
    PianoRollEditDetails details;
    PianoRollClipboard clipboard;
    std::vector<starterPack::MidiClip> starterClips;   // what the last Starter Pack menu offered
    std::unique_ptr<juce::FileChooser> midiChooser;
    double midiDropStep{-1};   // the step a MIDI clip dragged over the editor would land on, or -1
    GhostNoteSource ghostSource { GhostNoteSource::off };
    bool multiClip{false};
    KeyLabels keyLabels{KeyLabels::cNotes};
    int editingClips{1};
    std::vector<PianoRollGhostClip> ghostClips;
    std::uint32_t activeId {};
    PianoRollPattern dragPattern;
    PianoRollNote dragOriginal {};
    juce::Point<float> dragOrigin;
    juce::Rectangle<float> marquee;
    Drag drag { Drag::none };
    bool controllerLanesAvailable{true};
    NoteLane noteLane { NoteLane::velocity };            // MIDI-08 part 5
    std::vector<NoteLane> shownLanes{NoteLane::velocity};   // REQ-06; shownLanes[activeLane] == noteLane
    std::size_t activeLane{};
    std::pair<double, double> expressionFrom {};          // where an expression drag last drew (step, lane value)
    std::vector<HistoryEntry> history;
    std::size_t historyPosition {};
    Snapshot editBefore;
    bool editOpen {}, panelOpen {}, locked {};
    static constexpr int stepRecordAction = 9001;
    bool stepRecording{};
    step::Chord stepChord;
    double stepLength() const { const double snapped = snapSteps(); return snapped > 0.0 ? snapped : 1.0; }
    juce::String statusMessage;
    StrumSettings strumSettings;
    ChopSettings chopSettings;
    RandomizeSettings randomizeSettings;
    QuantizeSettings quantizeSettings;
    ArpeggiateSettings arpeggiateSettings;
    EuclideanSettings euclideanSettings;
    SeedMelodySettings seedMelodySettings;   // MIDI-05
    BassLineSettings bassLineSettings;       // INTEL-01
    LegatoSettings legatoSettings;           // MIDI-05
    FlamSettings flamSettings;               // MIDI-05
    RecombineSettings recombineSettings;     // MIDI-05
    ShapeMelodySettings shapeMelodySettings; // MIDI-05
    ConnectSettings connectSettings;         // MIDI-05
    TimeWarpSettings timeWarpSettings;       // MIDI-05
    VelocityRampSettings velocityRampSettings; // MIDI-05
    DoubleSettings doubleSettings;           // MIDI-05
    StretchSettings stretchSettings;         // MIDI-05
    ProgressionSettings progressionSettings;
    bool progressionUsesProjectScale{};
    juce::ComboBox progressionMode;
    std::array<juce::ComboBox, 4> progressionDegrees;
    ChordStampSettings chordSettings;
    ScaleSettings scaleSettings;
    std::array<int, 8> previewedChordPitches {};
    std::size_t previewedChordCount {};
    PitchView pitchView { PitchView::all };
    PitchRows rows, dragRows;
    std::bitset<128> heldRows;   // pitches kept as rows while a drag is under way
    int firstRow { 48 }, auditionPitch { -1 };
    double playhead { -1.0 }, insertionStep {}, rememberedLength {};
    float rememberedVelocity { 0.8f };
    float rememberedProbability { 1.0f };
};

} // namespace alien
