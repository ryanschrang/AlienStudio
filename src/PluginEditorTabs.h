#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <vector>

// REQ-15: several plugin editors in one window, one tab each. It takes the size of the tab in front. The owner
// (PluginHost) destroys the pages, so it can contain a plugin that crashes while its editor is destroyed.
namespace alien {

class PluginEditorTabs final : public juce::Component, private juce::ComponentListener {
public:
    static constexpr int barHeight = 28, closeWidth = 90, minimumWidth = 360;

    // `key` names the page's plugin instance.
    std::function<void(const void* key)> onCloseTab;

    PluginEditorTabs() {
        addAndMakeVisible(bar);
        addAndMakeVisible(close);
        close.setName("Close plug-in tab");
        close.onClick = [this] {
            if (onCloseTab && current() >= 0) onCloseTab(keyAt(current()));
        };
        bar.changed = [this] { showCurrent(); };
    }
    ~PluginEditorTabs() override { for (auto& page : pages) if (page.content) page.content->removeComponentListener(this); }

    int size() const noexcept { return static_cast<int>(pages.size()); }
    int current() const { return bar.getCurrentTabIndex(); }
    const void* keyAt(int index) const { return pages[static_cast<std::size_t>(index)].key; }
    juce::String titleAt(int index) const { return bar.getTabNames()[index]; }
    int indexOf(const void* key) const noexcept {
        for (int i = 0; i < size(); ++i) if (keyAt(i) == key) return i;
        return -1;
    }
    juce::Button& closeButton() noexcept { return close; }

    void add(const void* key, const juce::String& title, std::unique_ptr<juce::Component> content) {
        auto* page = content.get();
        pages.push_back({key, std::move(content)});
        addChildComponent(page);
        page->addComponentListener(this);
        bar.addTab(title, juce::Colour(0xff252830), -1);
        bar.setCurrentTabIndex(size() - 1);
        showCurrent();
    }
    bool select(const void* key) {
        const int index = indexOf(key);
        if (index < 0) return false;
        bar.setCurrentTabIndex(index);
        showCurrent();
        return true;
    }
    // Hands a page back to be destroyed and removes its tab.
    std::unique_ptr<juce::Component> take(int index) {
        if (index < 0 || index >= size()) return {};
        const bool wasCurrent = index == current();
        const int previous = current();
        auto content = std::move(pages[static_cast<std::size_t>(index)].content);
        pages.erase(pages.begin() + index);
        content->removeComponentListener(this);
        removeChildComponent(content.get());
        bar.removeTab(index);
        if (size() > 0)
            bar.setCurrentTabIndex(juce::jlimit(0, size() - 1, wasCurrent ? index : previous - (index < previous ? 1 : 0)));
        showCurrent();
        return content;
    }

    void resized() override {
        auto area = getLocalBounds();
        auto top = area.removeFromTop(barHeight);
        close.setBounds(top.removeFromRight(closeWidth).reduced(4, 3));
        bar.setBounds(top);
        for (auto& page : pages) if (page.content) page.content->setTopLeftPosition(0, barHeight);
    }
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff17181c)); }

private:
    struct Bar final : juce::TabbedButtonBar {
        Bar() : juce::TabbedButtonBar(juce::TabbedButtonBar::TabsAtTop) {}
        std::function<void()> changed;
        void currentTabChanged(int, const juce::String&) override { if (changed) changed(); }
    };
    struct Page { const void* key; std::unique_ptr<juce::Component> content; };

    // Only the page in front is visible, so the others stop their timers as a hidden window would.
    void showCurrent() {
        const int front = current();
        for (int i = 0; i < size(); ++i)
            if (auto& content = pages[static_cast<std::size_t>(i)].content) content->setVisible(i == front);
        fit();
    }
    void fit() {
        const int front = current();
        if (front < 0 || front >= size() || !pages[static_cast<std::size_t>(front)].content) return;
        const auto& content = *pages[static_cast<std::size_t>(front)].content;
        setSize(juce::jmax(minimumWidth, content.getWidth()), content.getHeight() + barHeight);
        resized();
    }
    void componentMovedOrResized(juce::Component&, bool, bool wasResized) override { if (wasResized) fit(); }

    Bar bar;
    juce::TextButton close{"Close tab"};
    std::vector<Page> pages;
};

} // namespace alien
