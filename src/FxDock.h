#pragma once

#include "StudioTheme.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace alien {

// A compact, model-driven view of the selected mixer rack. No processor or
// editor pointers live here. The owner resolves every action by instance ID.
class FxDock final : public juce::Component {
public:
    enum class Action { open, bypass, remove, earlier, later };
    struct Destination {
        int address{-1};
        juce::String name;
        bool operator==(const Destination&) const = default;
    };
    struct Parameter {
        juce::String id, name, text;
        float value{};
        bool enabled{};
        bool operator==(const Parameter&) const = default;
    };
    struct Effect {
        int slot{};
        std::uint64_t instance{};
        juce::String name, detail, health;
        bool bypass{}, editable{}, canMoveEarlier{}, canMoveLater{};
        float wet{1.0f};
        std::array<Parameter, 2> parameters;
        bool sameControls(const Effect& other) const {
            return instance == other.instance && parameters[0].id == other.parameters[0].id
                && parameters[1].id == other.parameters[1].id;
        }
    };
    struct Reading { float value{}; juce::String text; };

    FxDock() {
        for (auto* c : std::array<juce::Component*, 4>{&destination, &add, &status, &viewport})
            addAndMakeVisible(c);
        destination.setName("FX dock destination");
        destination.setTooltip("Choose the selected track or another mixer FX rack.");
        destination.onChange = [this] { if (onDestination) onDestination(); };
        add.setName("Add effect in FX dock");
        add.setTooltip("Add a stock or scanned audio effect to this rack.");
        add.onClick = [this] { if (onAdd) onAdd(add); };
        status.setName("FX dock status");
        status.setJustificationType(juce::Justification::centredLeft);
        viewport.setName("FX device chain");
        viewport.setViewedComponent(&strip, false);
        viewport.setScrollBarsShown(false, true);
        viewport.setScrollBarThickness(10);
        strip.addAndMakeVisible(empty);
        empty.setText("Add an effect to start the chain.", juce::dontSendNotification);
        empty.setJustificationType(juce::Justification::centredLeft);
    }

    std::function<void()> onDestination;
    std::function<void(juce::Component&)> onAdd;
    std::function<void(int, int, std::uint64_t, Action)> onAction;
    std::function<void(int, int, std::uint64_t, float, bool)> onMix;
    std::function<void(int, int, std::uint64_t)> onCancelMix;
    std::function<void(int, std::uint64_t, const juce::String&, float)> onParameter;

    int requestedDestination() const { return destination.getSelectedId() - 2; }
    int displayedDestination() const { return displayed; }
    void setDestinations(const std::vector<Destination>& choices) {
        if (choices == destinations) return;
        const int selected = destination.getSelectedId();
        destinations = choices;
        destination.clear(juce::dontSendNotification);
        for (const auto& item : destinations) destination.addItem(item.name, item.address + 2);
        destination.setSelectedId(destination.indexOfItemId(selected) >= 0 ? selected : 1, juce::dontSendNotification);
    }
    void setRack(int address, const std::vector<Effect>& effects, bool editable, const juce::String& chainStatus) {
        const bool changedRack = displayed != address;
        bool rebuild = changedRack || effects.size() != cards.size();
        if (!rebuild) for (std::size_t i = 0; i < effects.size(); ++i)
            if (!cards[i]->model.sameControls(effects[i])) { rebuild = true; break; }
        if (rebuild || !editable) cancelMixDrags();
        displayed = address;
        add.setEnabled(editable);
        if (rebuild) {
            cards.clear();
            for (const auto& effect : effects) {
                auto card = std::make_unique<Card>(*this, effect);
                strip.addAndMakeVisible(*card);
                cards.push_back(std::move(card));
            }
            if (changedRack) viewport.setViewPosition(0, 0);
        } else for (std::size_t i = 0; i < effects.size(); ++i) cards[i]->update(effects[i]);
        empty.setVisible(cards.empty());
        setStatus(chainStatus);
        resized();
    }
    void setStatus(const juce::String& value) {
        status.setText(value, juce::dontSendNotification);
        status.setTooltip(value);
    }
    void updateReadings(const std::function<std::optional<Reading>(std::uint64_t, const juce::String&)>& read) {
        const auto view = viewport.getViewArea();
        for (auto& card : cards) if (view.intersects(card->getBounds()))
            card->updateReadings(read);
    }

    void visibilityChanged() override { if (!isVisible()) cancelMixDrags(); }
    void resized() override {
        auto area = getLocalBounds().reduced(10, 6);
        auto header = area.removeFromTop(28);
        destination.setBounds(header.removeFromLeft(std::min(220, header.getWidth() / 2)));
        header.removeFromLeft(6);
        add.setBounds(header.removeFromLeft(86));
        header.removeFromLeft(8);
        status.setBounds(header);
        area.removeFromTop(6);
        viewport.setBounds(area);
        const int contentWidth = std::max(area.getWidth(), static_cast<int>(cards.size()) * (cardWidth + cardGap));
        const int contentHeight = std::max(0, area.getHeight() - (contentWidth > area.getWidth() ? viewport.getScrollBarThickness() : 0));
        strip.setSize(contentWidth, contentHeight);
        empty.setBounds(strip.getLocalBounds().reduced(10));
        for (std::size_t i = 0; i < cards.size(); ++i)
            cards[i]->setBounds(static_cast<int>(i) * (cardWidth + cardGap), 0, cardWidth, contentHeight);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        g.setColour(ui::colours::line);
        g.fillRect(0, 0, getWidth(), 1);
    }

private:
    static constexpr int cardWidth = 252, cardGap = 8;
    struct Card final : juce::Component {
        Card(FxDock& parent, const Effect& value) : model(value), dock(parent) {
            for (auto* c : std::array<juce::Component*, 9>{&title, &detail, &toggle, &open, &earlier, &later, &remove, &mix, &mixLabel})
                addAndMakeVisible(c);
            title.setJustificationType(juce::Justification::centredLeft);
            title.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            detail.setFont(juce::FontOptions(11.0f));
            toggle.setClickingTogglesState(false);
            toggle.onClick = [this] { act(Action::bypass); };
            open.onClick = [this] { act(Action::open); };
            earlier.onClick = [this] { act(Action::earlier); };
            later.onClick = [this] { act(Action::later); };
            remove.onClick = [this] { act(Action::remove); };
            earlier.setTooltip("Move this effect earlier in the FX order");
            later.setTooltip("Move this effect later in the FX order");
            remove.setTooltip("Remove this effect");
            open.setTooltip("Open the full effect editor");
            mixLabel.setText("Mix", juce::dontSendNotification);
            setKnob(mix);
            mix.setRange(0, 100, 1);
            mix.setDoubleClickReturnValue(true, 100);
            mix.setTextValueSuffix("%");
            mix.onDragStart = [this] { mixDragging = true; };
            mix.onDragEnd = [this] { mixDragging = false; sendMix(true); };
            mix.onValueChange = [this] { sendMix(!mixDragging); };
            for (std::size_t i = 0; i < knobs.size(); ++i) {
                auto& knob = knobs[i];
                setKnob(knob);
                knob.setRange(0, 1, 0.001);
                addAndMakeVisible(knob);
                addAndMakeVisible(knobLabels[i]);
                addAndMakeVisible(knobValues[i]);
                knob.onValueChange = [this, i] {
                    if (dock.onParameter && model.parameters[i].enabled)
                        dock.onParameter(dock.displayed, model.instance, model.parameters[i].id, static_cast<float>(knobs[i].getValue()));
                };
            }
            update(value);
        }
        void update(const Effect& value) {
            model = value;
            setName("FX " + model.name);
            title.setText(model.name, juce::dontSendNotification);
            title.setTooltip(model.name);
            detail.setText(model.health.isNotEmpty() ? model.health : model.detail, juce::dontSendNotification);
            detail.setTooltip(detail.getText());
            toggle.setButtonText(model.bypass ? "Off" : "On");
            toggle.setToggleState(!model.bypass, juce::dontSendNotification);
            toggle.setName("Bypass " + model.name);
            toggle.setTooltip(model.bypass ? "Enable this effect" : "Bypass this effect");
            open.setName("Open " + model.name);
            earlier.setName("Move earlier: " + model.name);
            later.setName("Move later: " + model.name);
            remove.setName("Remove " + model.name);
            mix.setName("Dry/wet " + model.name);
            toggle.setEnabled(model.editable);
            remove.setEnabled(model.editable);
            earlier.setEnabled(model.editable && model.canMoveEarlier);
            later.setEnabled(model.editable && model.canMoveLater);
            open.setEnabled(model.editable && model.health.isEmpty());
            mix.setEnabled(model.editable);
            if (!mixDragging) {
                mix.setValue(model.wet * 100.0, juce::dontSendNotification);
                mixLabel.setText("Mix " + juce::String(juce::roundToInt(mix.getValue())) + "%", juce::dontSendNotification);
            }
            for (std::size_t i = 0; i < knobs.size(); ++i) {
                const auto& parameter = model.parameters[i];
                const bool present = parameter.id.isNotEmpty();
                knobs[i].setVisible(present);
                knobLabels[i].setVisible(present);
                knobValues[i].setVisible(present);
                knobs[i].setEnabled(model.editable && parameter.enabled);
                knobs[i].setName(model.name + " " + parameter.name);
                knobs[i].setTooltip(parameter.name);
                knobLabels[i].setText(parameter.name, juce::dontSendNotification);
                knobLabels[i].setTooltip(parameter.name);
                if (!knobs[i].isMouseButtonDown()) {
                    knobs[i].setValue(parameter.value, juce::dontSendNotification);
                    knobValues[i].setText(parameter.text, juce::dontSendNotification);
                }
            }
            repaint();
        }
        void updateReadings(const std::function<std::optional<Reading>(std::uint64_t, const juce::String&)>& read) {
            for (std::size_t i = 0; i < knobs.size(); ++i) {
                if (!model.parameters[i].enabled) continue;
                if (const auto reading = read(model.instance, model.parameters[i].id)) {
                    if (!knobs[i].isMouseButtonDown()) knobs[i].setValue(reading->value, juce::dontSendNotification);
                    knobValues[i].setText(reading->text, juce::dontSendNotification);
                }
            }
        }
        void resized() override {
            auto area = getLocalBounds().reduced(8, 5);
            auto head = area.removeFromTop(24);
            toggle.setBounds(head.removeFromRight(42));
            head.removeFromRight(6);
            title.setBounds(head);
            detail.setBounds(area.removeFromTop(16));
            auto footer = area.removeFromBottom(24);
            open.setBounds(footer.removeFromLeft(78));
            footer.removeFromLeft(4);
            remove.setBounds(footer.removeFromRight(66));
            footer.removeFromRight(4);
            later.setBounds(footer.removeFromRight(33));
            footer.removeFromRight(4);
            earlier.setBounds(footer.removeFromRight(33));
            const int columnWidth = area.getWidth() / 3;
            auto mixColumn = area.removeFromLeft(columnWidth);
            mixLabel.setBounds(mixColumn.removeFromTop(14));
            mix.setBounds(mixColumn.reduced(3, 0));
            for (std::size_t i = 0; i < knobs.size(); ++i) {
                auto column = area.removeFromLeft(columnWidth);
                knobLabels[i].setBounds(column.removeFromTop(14));
                knobValues[i].setBounds(column.removeFromBottom(14));
                knobs[i].setBounds(column.reduced(3, 0));
            }
        }
        void paint(juce::Graphics& g) override {
            const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(ui::colours::raised);
            g.fillRoundedRectangle(bounds, 6);
            g.setColour(model.bypass ? ui::colours::line : ui::colours::accent.withAlpha(0.65f));
            g.drawRoundedRectangle(bounds, 6, 1);
        }
        void cancelMixDrag() {
            if (!mixDragging) return;
            mixDragging = false;
            if (dock.onCancelMix) dock.onCancelMix(dock.displayed, model.slot, model.instance);
            mix.setValue(model.wet * 100.0, juce::dontSendNotification);
        }
        Effect model;
    private:
        static void setKnob(juce::Slider& slider) {
            slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        }
        void act(Action action) {
            if (dock.onAction) dock.onAction(dock.displayed, model.slot, model.instance, action);
        }
        void sendMix(bool commit) {
            mixLabel.setText("Mix " + juce::String(juce::roundToInt(mix.getValue())) + "%", juce::dontSendNotification);
            if (dock.onMix) dock.onMix(dock.displayed, model.slot, model.instance, static_cast<float>(mix.getValue() / 100.0), commit);
        }
        FxDock& dock;
        juce::Label title, detail, mixLabel;
        juce::TextButton toggle, open{"Editor"}, earlier{"<"}, later{">"}, remove{"Remove"};
        juce::Slider mix;
        std::array<juce::Slider, 2> knobs;
        std::array<juce::Label, 2> knobLabels, knobValues;
        bool mixDragging{};
    };

    void cancelMixDrags() {
        for (auto& card : cards) card->cancelMixDrag();
    }
    int displayed{-1};
    juce::ComboBox destination;
    juce::TextButton add{"+ FX"};
    juce::Label status, empty;
    juce::Component strip;
    juce::Viewport viewport;
    std::vector<Destination> destinations;
    std::vector<std::unique_ptr<Card>> cards;
};

} // namespace alien
