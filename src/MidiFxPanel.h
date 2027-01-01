#pragma once
// MIDI FX rack (5.4): shows and edits one track's chain of MIDI effects. The panel holds a copy of every track's
// chain; each edit builds the new ChainSettings for the shown track and hands it to onChainChanged, which is wired to
// the SetTrackMidiFx command (so it is undoable and scriptable). The document is the source of truth: setChains()
// brings the panel back in step after any change, including undo.
#include "MidiFx.h"
#include "MidiFxPresets.h"
#include "presets/PresetNames.h"
#include "SessionCapacity.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace alien {
inline constexpr std::size_t midiFxTracks = static_cast<std::size_t>(maxSessionTracks);

// What a parameter reads as: its label when it has them, else the number.
inline juce::String midiFxParamText(const midifx::ParamInfo& info, double value) {
    const int v = static_cast<int>(std::lround(value));
    if (info.names != nullptr) {
        const int index = v - static_cast<int>(info.min);
        if (index >= 0 && index <= static_cast<int>(info.max) - static_cast<int>(info.min)) return info.names[index];
    }
    return juce::String(v);
}

class MidiFxPanel final : public juce::Component {
public:
    MidiFxPanel() {
        setName("Per-track MIDI effects");
        addAndMakeVisible(label); label.setText("MIDI FX", juce::dontSendNotification);
        addAndMakeVisible(track); track.setName("MIDI FX track");
        for (std::size_t i = 0; i < midiFxTracks; ++i) track.addItem("Track " + juce::String(static_cast<int>(i + 1)), static_cast<int>(i + 1));
        track.setSelectedId(1, juce::dontSendNotification);
        track.onChange = [this] { currentTrack = juce::jlimit(0, static_cast<int>(midiFxTracks) - 1, track.getSelectedId() - 1); rebuild(); };
        addAndMakeVisible(addDevice); addDevice.setName("Add MIDI effect"); addDevice.setButtonText("Add effect...");
        addDevice.setTooltip("Add a MIDI effect to the end of this track's chain. Effects run in order, before the instrument.");
        addDevice.onClick = [this] { showAddMenu(); };
        addAndMakeVisible(presets); presets.setName("MIDI FX presets"); presets.setButtonText("Presets...");
        presets.setTooltip("Load a built-in or saved chain onto this track, or save this track's chain as a preset.");
        presets.onClick = [this] { showPresetMenu(); };
        addAndMakeVisible(status); status.setName("MIDI FX status");
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
        rebuild();
    }

    // The track's new chain after an edit. The panel does not keep it: the document answers with setChains().
    std::function<void(int, const midifx::ChainSettings&)> onChainChanged;

    void setChains(const std::array<midifx::ChainSettings, midiFxTracks>& next) {
        if (next == chains) return;
        const auto before = current();
        chains = next;
        const auto after = current();
        if (!sameShape(before, after)) {
            // A button or slider of the old rows may be what asked for this change: let it finish before it is replaced.
            if (rowCallbackDepth > 0) {
                if (!rebuildQueued) {
                    rebuildQueued = true;
                    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MidiFxPanel>(this)] {
                        if (safe == nullptr) return;
                        safe->rebuildQueued = false;
                        safe->rebuild();
                    });
                }
            } else rebuild();
            return;
        }
        if (before == after) return;
        // Only numbers changed (a drag, or undo of one): move the sliders without replacing them.
        for (std::size_t i = 0; i < rows.size(); ++i)
            for (std::size_t s = 0; s < rows[i]->sliders.size(); ++s)
                rows[i]->sliders[s]->setValue(after.devices[i].param[static_cast<std::size_t>(rows[i]->params[s])], juce::dontSendNotification);
    }

    int shownTrack() const noexcept { return currentTrack; }
    void showTrack(int index) {
        currentTrack = juce::jlimit(0, static_cast<int>(midiFxTracks) - 1, index);
        track.setSelectedId(currentTrack + 1, juce::dontSendNotification);
        rebuild();
    }
    const midifx::ChainSettings& chain(int index) const { return chains[static_cast<std::size_t>(index)]; }

    // The edits, used by the controls and by tests. Each sends the whole new chain for the shown track.
    bool addEffect(midifx::Kind kind) {
        auto next = current();
        return next.add(midifx::Device::make(kind)) && publish(next);
    }
    bool removeEffect(int index) { auto next = current(); return next.remove(index) && publish(next); }
    bool moveEffect(int from, int to) { auto next = current(); return next.move(from, to) && publish(next); }
    bool setEnabled(int index, bool on) {
        auto next = current();
        if (index < 0 || index >= next.count) return false;
        next.devices[static_cast<std::size_t>(index)].enabled = on;
        return publish(next);
    }
    bool setParam(int index, int param, float value) {
        auto next = current();
        if (index < 0 || index >= next.count) return false;
        auto& device = next.devices[static_cast<std::size_t>(index)];
        if (param < 0 || param >= midifx::info(device.kind).params) return false;
        device.param[static_cast<std::size_t>(param)] = value;
        device = device.clamped();
        return publish(next);
    }
    int rowCount() const noexcept { return static_cast<int>(rows.size()); }

    // Presets (PARITY-09): whole chains kept in a folder of the person's own, plus a few built in.
    void setPresetFolder(const juce::File& folder) { presetFolder = folder; }
    const juce::File& presetsFolder() const noexcept { return presetFolder; }
    // Puts the preset on the shown track, replacing its chain. The devices get fresh ids (see withFreshIds).
    bool applyPreset(const midifx_presets::Preset& preset) {
        midifx::ChainSettings chain;
        juce::String error;
        if (preset.isFactory()) {
            const auto& factory = midifx_presets::factoryPresets();
            if (preset.factory >= static_cast<int>(factory.size())) return say("That preset is not there.");
            chain = factory[static_cast<std::size_t>(preset.factory)].chain;
        } else if (!midifx_presets::load(preset.file, chain, error)) return say(error);
        chain = midifx_presets::withFreshIds(chain, current());
        if (!publish(chain)) return say("That preset's effects are not valid.");
        return true;
    }
    bool savePreset(const juce::String& name) {
        juce::String error;
        if (!midifx_presets::save(presetFolder, name, current(), error)) return say(error);
        say("Saved the preset \"" + name.trim() + "\".");
        return true;
    }
    bool deletePreset(const midifx_presets::Preset& preset) {
        if (preset.isFactory() || !midifx_presets::remove(preset.file)) return say("That preset could not be deleted.");
        say("Moved the preset \"" + preset.name + "\" to the Recycle Bin.");
        return true;
    }

    static constexpr int rowHeight = 30;
    int idealHeight() const { return headerHeight + juce::jmax(1, static_cast<int>(current().count)) * rowHeight + 4; }

    void resized() override {
        auto r = getLocalBounds();
        auto head = r.removeFromTop(headerHeight - 4);
        label.setBounds(head.removeFromLeft(58));
        track.setBounds(head.removeFromLeft(88).reduced(0, 2));
        head.removeFromLeft(6);
        addDevice.setBounds(head.removeFromLeft(110).reduced(0, 2));
        head.removeFromLeft(6);
        presets.setBounds(head.removeFromLeft(90).reduced(0, 2));
        head.removeFromLeft(8);
        status.setBounds(head);
        r.removeFromTop(4);
        viewport.setBounds(r);
        layoutRows();
    }

private:
    static constexpr int headerHeight = 34;

    struct Row final : public juce::Component {
        juce::ToggleButton on;
        juce::Label title;
        std::vector<std::unique_ptr<juce::Slider>> sliders;
        std::vector<int> params;   // the number each slider sets
        juce::TextButton up, down, remove;
        int paramTotal{};
        void resized() override {
            auto r = getLocalBounds().reduced(0, 2);
            on.setBounds(r.removeFromLeft(24));
            title.setBounds(r.removeFromLeft(100));
            remove.setBounds(r.removeFromRight(26)); r.removeFromRight(2);
            down.setBounds(r.removeFromRight(26)); r.removeFromRight(2);
            up.setBounds(r.removeFromRight(26)); r.removeFromRight(6);
            if (sliders.empty()) return;
            const int gap = 4;
            const int each = juce::jmax(40, (r.getWidth() - gap * (static_cast<int>(sliders.size()) - 1)) / static_cast<int>(sliders.size()));
            for (auto& s : sliders) { s->setBounds(r.removeFromLeft(each)); r.removeFromLeft(gap); }
        }
    };

    // Same devices, same kinds, same on/off: only the numbers may differ.
    static bool sameShape(const midifx::ChainSettings& a, const midifx::ChainSettings& b) {
        if (a.count != b.count) return false;
        for (int i = 0; i < a.count; ++i) {
            const auto& x = a.devices[static_cast<std::size_t>(i)];
            const auto& y = b.devices[static_cast<std::size_t>(i)];
            if (x.kind != y.kind || x.enabled != y.enabled) return false;
            if (x.kind == midifx::Kind::chord && x.param[2] != y.param[2]) return false;   // the mode chooses the sliders
        }
        return true;
    }
    // The numbers a device's row offers. A Chord device shows what its mode uses, the mode first.
    static std::vector<int> shownParams(const midifx::Device& device) {
        if (device.kind == midifx::Kind::chord) {
            const int mode = static_cast<int>(device.param[2]);
            if (mode == midifx::chordCustom) return {2, 3, 4, 5, 1};
            if (mode != midifx::chordShape) return {2, 1};
            return {2, 0, 1};
        }
        std::vector<int> all;
        for (int p = 0; p < midifx::info(device.kind).params; ++p) all.push_back(p);
        return all;
    }
    template <typename F> void fromRow(F&& f) {
        ++rowCallbackDepth;
        f();
        --rowCallbackDepth;
    }

    midifx::ChainSettings current() const { return chains[static_cast<std::size_t>(currentTrack)]; }
    bool publish(const midifx::ChainSettings& next) {
        if (!next.valid()) return false;
        if (onChainChanged) onChainChanged(currentTrack, next);
        return true;
    }

    // Shows a message in place of the chain summary until the next change.
    bool say(const juce::String& text) { status.setText(text, juce::dontSendNotification); return false; }

    void showPresetMenu() {
        juce::PopupMenu menu;
        menu.addItem(1, "Save this chain as...", !current().empty());
        menu.addSeparator();
        menu.addSectionHeader("Built in");
        const auto& factory = midifx_presets::factoryPresets();
        for (std::size_t i = 0; i < factory.size(); ++i) menu.addItem(100 + static_cast<int>(i), preset_names::midiFxName(static_cast<int>(i)));
        const auto saved = midifx_presets::list(presetFolder);
        if (!saved.empty()) {
            menu.addSeparator();
            menu.addSectionHeader("Yours");
            for (std::size_t i = 0; i < saved.size(); ++i) menu.addItem(1000 + static_cast<int>(i), saved[i].name);
            juce::PopupMenu remove;
            for (std::size_t i = 0; i < saved.size(); ++i) remove.addItem(5000 + static_cast<int>(i), saved[i].name);
            menu.addSubMenu("Delete", remove);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(presets), [this, saved](int result) {
            if (result == 1) askPresetName();
            else if (result >= 100 && result < 1000) applyPreset({midifx_presets::factoryPresets()[static_cast<std::size_t>(result - 100)].name, {}, result - 100});
            else if (result >= 1000 && result < 5000 && result - 1000 < static_cast<int>(saved.size())) applyPreset(saved[static_cast<std::size_t>(result - 1000)]);
            else if (result >= 5000 && result - 5000 < static_cast<int>(saved.size())) deletePreset(saved[static_cast<std::size_t>(result - 5000)]);
        });
    }
    void askPresetName() {
        auto* window = new juce::AlertWindow("Save MIDI effects preset", "Name for this chain:", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", "", {});
        window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create([this, safe = juce::Component::SafePointer<MidiFxPanel>(this), window](int result) {
            if (safe == nullptr || result != 1) return;
            savePreset(window->getTextEditorContents("name"));
        }), true);
    }

    void showAddMenu() {
        juce::PopupMenu menu;
        const bool full = current().count >= midifx::maxDevices;
        for (int k = 0; k < midifx::kindCount; ++k)
            menu.addItem(k + 1, midifx::kinds[static_cast<std::size_t>(k)].title, !full);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addDevice), [this](int result) {
            if (result >= 1 && result <= midifx::kindCount) addEffect(static_cast<midifx::Kind>(result - 1));
        });
    }

    void rebuild() {
        rows.clear();
        content.removeAllChildren();
        const auto chain = current();
        for (int i = 0; i < chain.count; ++i) {
            const auto& device = chain.devices[static_cast<std::size_t>(i)];
            const auto& kind = midifx::info(device.kind);
            auto row = std::make_unique<Row>();
            row->setName(juce::String("MIDI effect ") + kind.title);
            row->on.setToggleState(device.enabled, juce::dontSendNotification);
            row->on.setTooltip("Bypass or enable this effect. A bypassed effect passes notes through untouched.");
            row->on.setName(juce::String("Enable ") + kind.title);
            row->on.onClick = [this, i, r = row.get()] { fromRow([&] { setEnabled(i, r->on.getToggleState()); }); };
            row->title.setText(kind.title, juce::dontSendNotification);
            row->title.setColour(juce::Label::textColourId, device.enabled ? juce::Colour(0xffe6eef2) : juce::Colour(0xff7d8b93));
            for (const int p : shownParams(device)) {
                const auto& info = kind.param[static_cast<std::size_t>(p)];
                auto slider = std::make_unique<juce::Slider>(juce::Slider::LinearBar, juce::Slider::NoTextBox);
                slider->setName(juce::String(kind.title) + " " + info.name);
                slider->setRange(info.min, info.max, 1.0);
                slider->setValue(device.param[static_cast<std::size_t>(p)], juce::dontSendNotification);
                slider->setDoubleClickReturnValue(true, info.def);
                slider->setTextValueSuffix("");
                slider->textFromValueFunction = [info](double v) { return juce::String(info.name) + ": " + midiFxParamText(info, v); };
                slider->setTooltip(juce::String(info.name) + " (double-click to reset)");
                slider->onValueChange = [this, i, p, s = slider.get()] { fromRow([&] { setParam(i, p, static_cast<float>(s->getValue())); }); };
                slider->updateText();
                slider->setEnabled(device.enabled);
                row->addAndMakeVisible(*slider);
                row->sliders.push_back(std::move(slider));
                row->params.push_back(p);
            }
            row->up.setButtonText("Up"); row->up.setTooltip("Run this effect earlier in the chain");
            row->down.setButtonText("Dn"); row->down.setTooltip("Run this effect later in the chain");
            row->remove.setButtonText("X"); row->remove.setTooltip("Remove this effect");
            row->up.setEnabled(i > 0);
            row->down.setEnabled(i + 1 < chain.count);
            row->up.onClick = [this, i] { fromRow([&] { moveEffect(i, i - 1); }); };
            row->down.onClick = [this, i] { fromRow([&] { moveEffect(i, i + 1); }); };
            row->remove.onClick = [this, i] { fromRow([&] { removeEffect(i); }); };
            for (auto* c : std::initializer_list<juce::Component*>{&row->on, &row->title, &row->up, &row->down, &row->remove})
                row->addAndMakeVisible(*c);
            content.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
        }
        status.setText(chain.empty() ? "Track " + juce::String(currentTrack + 1) + ": no MIDI effects"
                       : "Track " + juce::String(currentTrack + 1) + ": " + juce::String(chain.count) + " in chain"
                         + (chain.active() ? "" : " (all bypassed)"), juce::dontSendNotification);
        addDevice.setEnabled(chain.count < midifx::maxDevices);
        layoutRows();
    }

    void layoutRows() {
        const int width = juce::jmax(1, viewport.getWidth() - viewport.getScrollBarThickness());
        int y = 0;
        for (auto& row : rows) { row->setBounds(0, y, width, rowHeight); y += rowHeight; }
        content.setSize(width, juce::jmax(y, 1));
    }

    std::array<midifx::ChainSettings, midiFxTracks> chains{};
    int currentTrack{};
    int rowCallbackDepth{};
    bool rebuildQueued{};
    juce::Label label, status;
    juce::ComboBox track;
    juce::TextButton addDevice, presets;
    juce::File presetFolder{midifx_presets::defaultFolder()};
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Row>> rows;
};

} // namespace alien
