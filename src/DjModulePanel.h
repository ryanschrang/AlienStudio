#pragma once
// DJ-01: the window behind Tools > DJ module...: says whether the optional DJ module is running and, when it
// is not, why and what to do. The decks and mixer arrive in DJ-02; this is the home they grow into.
#include "DjModuleLoader.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::dj {

class DjModulePanel final : public juce::Component {
public:
    DjModulePanel(const LoadResult& result, const std::optional<AlienDjInfo>& info) {
        juce::String heading, detail;
        if (result.status == LoadStatus::loaded && info) {
            heading = juce::String::fromUTF8(info->name) + " " + juce::String::fromUTF8(info->version);
            detail = "The DJ module is installed and running.\n\nDecks, the mixer and DJ effects arrive in a later update.";
        } else {
            heading = "DJ module not available";
            detail = juce::String::fromUTF8(result.message.c_str());
        }
        title.setText(heading, juce::dontSendNotification);
        title.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        title.setColour(juce::Label::textColourId, ui::colours::text);
        body.setText(detail + "\n\nFile: " + juce::String(result.file.u8string().c_str()), juce::dontSendNotification);
        body.setJustificationType(juce::Justification::topLeft);
        body.setMinimumHorizontalScale(1.0f);
        body.setColour(juce::Label::textColourId, ui::colours::text);
        addAndMakeVisible(title);
        addAndMakeVisible(body);
        setSize(520, 220);
    }
    void resized() override {
        auto area = getLocalBounds().reduced(18);
        title.setBounds(area.removeFromTop(30));
        area.removeFromTop(8);
        body.setBounds(area);
    }

private:
    juce::Label title, body;
};

}  // namespace alien::dj
