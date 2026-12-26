#pragma once
// A layout probe for tests (UISCALE-06). Give it a component and a size: it lays the component out and
// reports every visible child, at any depth, that
//   - falls outside its parent's bounds (the part outside is clipped on screen),
//   - has no width or no height (it is visible to the code but not on screen), or
//   - is a control that partly covers a sibling control.
// No window is needed. Typical use:
//     for (const auto& f : alien::test::layout::probe(view, 960, 446)) std::cerr << f.text() << '\n';
//
// What it deliberately leaves alone, to stay free of false alarms:
//   - the content of a juce::Viewport, which is meant to be larger than the viewport and scrolled;
//   - the insides of stock JUCE controls (a slider's text box, a combo box's label, a list box's rows);
//   - overlaps that involve anything but two controls the user operates (buttons, sliders, combo boxes,
//     text editors), and overlaps where one control lies wholly inside the other (a button drawn on a
//     larger one is a design, not an accident).
#include <juce_gui_basics/juce_gui_basics.h>
#include <typeinfo>
#include <vector>

namespace alien::test::layout {

enum class Problem { outside, empty, overlap };

inline const char* name(Problem p) {
    return p == Problem::outside ? "outside" : p == Problem::empty ? "empty" : "overlap";
}

// What a person would call the component: its name, its text, or failing those its type.
inline juce::String describe(const juce::Component& c) {
    if (auto* b = dynamic_cast<const juce::Button*>(&c)) {
        if (b->getButtonText().isNotEmpty()) return "button \"" + b->getButtonText() + "\"";
        if (c.getName().isNotEmpty()) return "button \"" + c.getName() + "\"";
    }
    if (auto* l = dynamic_cast<const juce::Label*>(&c); l != nullptr && l->getText().isNotEmpty())
        return "label \"" + l->getText().upToFirstOccurrenceOf("\n", false, false) + "\"";
    juce::String kind = dynamic_cast<const juce::Slider*>(&c) ? "slider"
                      : dynamic_cast<const juce::ComboBox*>(&c) ? "combo box"
                      : dynamic_cast<const juce::TextEditor*>(&c) ? "text editor" : "";
    if (c.getName().isNotEmpty()) return (kind.isEmpty() ? juce::String() : kind + " ") + "\"" + c.getName() + "\"";
    if (c.getComponentID().isNotEmpty()) return (kind.isEmpty() ? juce::String() : kind + " ") + "#" + c.getComponentID();
    if (c.getTitle().isNotEmpty()) return (kind.isEmpty() ? juce::String() : kind + " ") + "\"" + c.getTitle() + "\"";
    if (kind.isNotEmpty()) return kind;
    // MSVC writes "class alien::Foo", other compilers a mangled name; either is enough to find the class.
    return juce::String(typeid(c).name()).replace("class ", "").replace("struct ", "");
}

struct Finding {
    Problem problem{};
    juce::String where;        // the parents, outermost first, below the probed component
    juce::String what;         // the component
    juce::String other;        // overlap only: the sibling it covers
    juce::Rectangle<int> bounds, limit;   // the component, and its parent's area (or the sibling's bounds)

    // Without numbers, so a known issue still matches when a pixel moves.
    juce::String key() const {
        return juce::String(name(problem)) + ": " + (where.isEmpty() ? juce::String() : where + " > ") + what
             + (other.isEmpty() ? juce::String() : " / " + other);
    }
    juce::String text() const {
        return key() + "  [" + bounds.toString() + (problem == Problem::overlap ? " over " : " in ") + limit.toString() + "]";
    }
};

// Stock controls lay out their own insides; the probe treats them as one piece.
inline bool isStockControl(const juce::Component& c) {
    return dynamic_cast<const juce::Button*>(&c) || dynamic_cast<const juce::Slider*>(&c)
        || dynamic_cast<const juce::ComboBox*>(&c) || dynamic_cast<const juce::Label*>(&c)
        || dynamic_cast<const juce::TextEditor*>(&c) || dynamic_cast<const juce::ScrollBar*>(&c)
        || dynamic_cast<const juce::ListBox*>(&c) || dynamic_cast<const juce::TreeView*>(&c)
        || dynamic_cast<const juce::TableHeaderComponent*>(&c) || dynamic_cast<const juce::MenuBarComponent*>(&c);
}
// The controls the overlap rule looks at.
inline bool isOperated(const juce::Component& c) {
    return dynamic_cast<const juce::Button*>(&c) || dynamic_cast<const juce::Slider*>(&c)
        || dynamic_cast<const juce::ComboBox*>(&c) || dynamic_cast<const juce::TextEditor*>(&c);
}
// True when `child` is what a viewport scrolls: larger than its parent on purpose.
inline bool isScrolledContent(const juce::Component& parent, const juce::Component& child) {
    for (auto* p = &parent; p != nullptr; p = p->getParentComponent()) {
        if (auto* viewport = dynamic_cast<const juce::Viewport*>(p)) return viewport->getViewedComponent() == &child;
        if (p != &parent) break;   // a viewport keeps its content one level down, in its clip holder
    }
    return false;
}

inline void walk(const juce::Component& parent, const juce::String& where, std::vector<Finding>& found) {
    const auto area = parent.getLocalBounds();
    for (int i = 0; i < parent.getNumChildComponents(); ++i) {
        const auto* child = parent.getChildComponent(i);
        if (!child->isVisible()) continue;
        const auto bounds = child->getBounds();
        const bool scrolled = isScrolledContent(parent, *child);
        if (bounds.getWidth() <= 0 || bounds.getHeight() <= 0)
            found.push_back({Problem::empty, where, describe(*child), {}, bounds, area});
        else if (!scrolled && !area.contains(bounds))
            found.push_back({Problem::outside, where, describe(*child), {}, bounds, area});
        if (isOperated(*child))
            for (int j = i + 1; j < parent.getNumChildComponents(); ++j) {
                const auto* sibling = parent.getChildComponent(j);
                if (!sibling->isVisible() || !isOperated(*sibling)) continue;
                const auto other = sibling->getBounds();
                if (bounds.intersects(other) && !bounds.contains(other) && !other.contains(bounds))
                    found.push_back({Problem::overlap, where, describe(*child), describe(*sibling), bounds, other});
            }
        if (!isStockControl(*child) && bounds.getWidth() > 0 && bounds.getHeight() > 0)
            walk(*child, where.isEmpty() ? describe(*child) : where + " > " + describe(*child), found);
    }
}

// Lays `component` out at width x height and returns what is wrong, in tree order.
// The message loop runs briefly first, for views that finish their layout from a posted message.
inline std::vector<Finding> probe(juce::Component& component, int width, int height) {
    component.setSize(width, height);
    component.resized();   // also when the size did not change
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    std::vector<Finding> found;
    walk(component, {}, found);
    return found;
}

} // namespace alien::test::layout
