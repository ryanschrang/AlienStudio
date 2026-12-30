#pragma once
// The standard panel of a new stock device, built from its DeviceText: a knob, menu or switch per parameter.
// StockEffectEditors.h includes this once EffectEditor and Knob are defined; include that file, not this one.

namespace alien::stock {

class DeviceEditor final : public EffectEditor {
public:
    static constexpr int cell = 104, columnsAtMost = 6, tipHeight = 36;

    explicit DeviceEditor(Effect& e)
        : EffectEditor(e, ui::colours::accent, widthFor(*e.deviceText()), heightFor(*e.deviceText())), text(*e.deviceText()) {
        headerNote = locale::tr(e.acceptsMidi() ? locale::Id::devStockInstrument : locale::Id::devStockEffect);
        addAndMakeVisible(tip);
        tip.setText(locale::tr(text.tip), juce::dontSendNotification);
        tip.setTooltip(tip.getText());
        tip.setFont(ui::font(ui::type::caption));
        tip.setColour(juce::Label::textColourId, ui::colours::textDim);
        for (const auto& control : text.controls) add(control);
        finishSetup();
    }
    // The control of each DeviceText row, for tests.
    juce::Component& control(std::size_t row) { return *cells[row].component; }
    std::size_t controlCount() const noexcept { return cells.size(); }
    void resized() override {
        auto area = content();
        tip.setBounds(area.removeFromTop(tipHeight));
        const int columns = columnsFor(text);
        for (std::size_t i = 0, at = 0; i < cells.size(); ++i) {
            const int span = cells[i].span;
            const int column = place(static_cast<int>(at), span, columns) % columns;
            const int row = place(static_cast<int>(at), span, columns) / columns;
            const int wide = text.cellWidth;
            at = static_cast<std::size_t>(place(static_cast<int>(at), span, columns) + span);
            auto box = juce::Rectangle<int>(area.getX() + column * wide, area.getY() + row * cell, span * wide, cell).reduced(4, 2);
            if (cells[i].caption != nullptr) {
                cells[i].caption->setBounds(box.removeFromTop(14));
                box = box.withSizeKeepingCentre(box.getWidth(), 26);
            } else if (cells[i].isSwitch) box = box.withSizeKeepingCentre(box.getWidth(), 28);
            cells[i].component->setBounds(box);
        }
    }

private:
    struct Cell {
        juce::Component* component{};
        std::unique_ptr<juce::Component> owned;   // null for knobs, which EffectEditor owns
        std::unique_ptr<juce::Label> caption;
        std::unique_ptr<Attachments::ComboBoxAttachment> menu;
        std::unique_ptr<Attachments::ButtonAttachment> button;
        bool isSwitch{};
        int span{1};
    };
    // The first cell from `at` with `span` free cells left in its row.
    static int place(int at, int span, int columns) { return at % columns + span > columns ? at + columns - at % columns : at; }
    static int cellsFor(const DeviceText& t, int columns) {
        int at = 0;
        for (const auto& control : t.controls) at = place(at, control.span, columns) + control.span;
        return at;
    }
    static int columnsFor(const DeviceText& t) {
        int total = 0;
        for (const auto& control : t.controls) total += control.span;
        return juce::jlimit(4, columnsAtMost, total);
    }
    static int widthFor(const DeviceText& t) { return 2 * margin + columnsFor(t) * t.cellWidth; }
    static int heightFor(const DeviceText& t) {
        const int rows = (cellsFor(t, columnsFor(t)) + columnsFor(t) - 1) / columnsFor(t);
        return headerHeight + 2 * margin + tipHeight + rows * cell;
    }
    void add(const Control& control) {
        auto* parameter = effect.parameters.getParameter(control.parameter);
        jassert(parameter != nullptr);
        if (parameter == nullptr) return;
        const auto label = locale::tr(control.label);
        Cell item;
        item.span = control.span;
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(parameter)) {
            auto box = std::make_unique<juce::ComboBox>();
            for (int i = 0; i < choice->choices.size(); ++i)
                box->addItem(i < static_cast<int>(control.choices.size()) ? locale::tr(control.choices[static_cast<std::size_t>(i)])
                                                                          : choice->choices[i], i + 1);
            box->setTitle(label);
            box->setTooltip(label);
            item.caption = std::make_unique<juce::Label>(juce::String{}, label);
            item.caption->setFont(ui::font(ui::type::caption));
            item.caption->setJustificationType(juce::Justification::centred);
            addAndMakeVisible(*item.caption);
            addAndMakeVisible(*box);
            item.menu = std::make_unique<Attachments::ComboBoxAttachment>(effect.parameters, control.parameter, *box);
            if (control.describe != nullptr) {   // before follow(), which then redraws the chosen entry
                auto worded = [menu = box.get(), describe = control.describe, last = -1]() mutable {
                    const auto classes = projectScaleClasses.load(std::memory_order_relaxed);
                    if (static_cast<int>(classes) == last) return;
                    last = static_cast<int>(classes);
                    const int chosen = menu->getSelectedItemIndex();
                    for (int i = 0; i < menu->getNumItems(); ++i)
                        if (const auto entry = describe(i, classes); entry.isNotEmpty()) menu->changeItemText(i + 1, entry);
                    menu->setSelectedItemIndex(chosen, juce::dontSendNotification);
                };
                worded();
                followers.push_back(std::move(worded));
            }
            follow(*box, control.parameter);
            item.component = box.get();
            item.owned = std::move(box);
        } else if (dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr) {
            auto button = std::make_unique<juce::TextButton>(label);
            button->setClickingTogglesState(true);
            button->setTooltip(label);
            addAndMakeVisible(*button);
            item.button = std::make_unique<Attachments::ButtonAttachment>(effect.parameters, control.parameter, *button);
            follow(*button, control.parameter);
            item.component = button.get();
            item.owned = std::move(button);
            item.isSwitch = true;
        } else {
            auto& knob = addKnob(control.parameter, label);
            knob.slider.setTitle(label);
            knob.slider.setTooltip(locale::tr(locale::Id::devResetTip).replace("%1", label));
            item.component = &knob;
        }
        cells.push_back(std::move(item));
    }
    const DeviceText& text;
    juce::Label tip;
    std::vector<Cell> cells;
};

} // namespace alien::stock
