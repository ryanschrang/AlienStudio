#pragma once
#include "CommandPaletteSearch.h"
#include "Keymap.h"
#include "StudioWidgets.h"
#include <array>
#include <functional>
#include <set>
#include <vector>
#include <utility>

namespace alien {

// Window-level menus reuse the existing application actions. State is queried
// when a menu opens AND when a result arrives, so a stale popup cannot start a
// file operation after a recording/export began. All callbacks are message-thread only.
class ApplicationToolbar final : public juce::Component, public juce::MenuBarModel {
public:
    static constexpr int height = 28;
    enum Command {
        newProject = 1000, openProject, save, saveAs, savePortable, exportSong, exportLoop, quit,
        undo, redo, devices, keyboard, playStop, record, metronome, songMode,
        audioSettings, midiSettings, recordingOptions, plugins, recoverTakes, shortcuts, about,
        detachView, dockView, dockAllViews, saveWindowLayout, resetWindowLayout, keepVersionHistory,
        separateAudioStems,
        newEmptyProject, saveTemplate, saveDefaultTemplate, clearDefaultTemplate, clearRecentProjects,
        commandPalette,                          // Help > Command palette... (Ctrl+K), PARITY-23
        scriptConsole, publishSnapshot, openSharedSnapshot,
        presetBrowser = 1100, sampleBrowser, pluginBrowser,
        exportMidi = 1050,
        viewBase = 2000, viewCount = 9,
        versionBase = 2100, versionCount = 20,   // File > Open previous version, newest first (CLOUD-01)
        recentBase = 2200, recentCount = 10,     // File > Open recent, most recent first
        templateBase = 2300, templateCount = 32  // File > New from template
    };
    struct State {
        bool busy{}, recording{}, playing{}, deviceView{}, keyboardVisible{};
        bool metronome{}, songMode{}, hasSong{}, hasLoop{};
        bool viewDetached{}, hasDetachedViews{};
        int view{};
        juce::String undoLabel, redoLabel;
    };
    std::function<State()> queryState;
    // CLOUD-01: whether saves keep versions, and the open project's kept versions (newest first). Asked only
    // when the File menu opens, since it reads the disk.
    struct Versions { bool keep{}; juce::StringArray labels; };
    std::function<Versions()> queryVersions;
    struct RecentProjects { juce::StringArray labels; };
    std::function<RecentProjects()> queryRecentProjects;
    struct Templates { bool hasDefault{}; juce::StringArray labels; };
    std::function<Templates()> queryTemplates;
    std::function<void(int)> onCommand;
    keys::Keymap keymap = keys::Keymap::stock();
    void setKeymap(const keys::Keymap& next) { keymap = next; menuItemsChanged(); }

    ApplicationToolbar() : menus(this) {
        setName("Application settings toolbar");
        addAndMakeVisible(menus);
        menus.setName("Application menus");
        menus.setColour(juce::PopupMenu::backgroundColourId, ui::colours::raised);
        addAndMakeVisible(audio);addAndMakeVisible(midi);
        audio.setName("Open audio settings");midi.setName("Open MIDI settings");
        audio.setTooltip("Audio input/output device, sample rate and buffer size (Ctrl+,)");
        midi.setTooltip("MIDI inputs and controller settings");
        audio.onClick=[this]{menuItemSelected(audioSettings,4);};
        midi.onClick=[this]{menuItemSelected(midiSettings,4);};
        addAndMakeVisible(piano);
        piano.setButtonText("Piano");piano.setName("Show or hide on-screen piano");
        piano.setGlyph(ui::Glyph::piano);piano.setIconOnly(true);
        piano.setClickingTogglesState(true);
        piano.setTooltip("Show the on-screen piano in any workspace");
        piano.onClick=[this]{menuItemSelected(keyboard,2);};
        addAndMakeVisible(detach);
        detach.setButtonText("Detach view");detach.setName("Detach current workspace");
        detach.setGlyph(ui::Glyph::detach);detach.setIconOnly(true);
        detach.onClick=[this]{menuItemSelected(detachView,2);};
    }
    ~ApplicationToolbar() override { menus.setModel(nullptr); }

    juce::StringArray getMenuBarNames() override {return {"File","Edit","View","Transport","Options","Help","Tools"};}
    State currentState() const {return queryState ? queryState() : State{};}
    static bool enabled(int id,const State& s) {
        if(id>=viewBase&&id<viewBase+viewCount)return true;
        const bool idle=!s.busy&&!s.recording;
        if(id>=versionBase&&id<versionBase+versionCount)return idle;
        if(id>=recentBase&&id<recentBase+recentCount)return idle;
        if(id>=templateBase&&id<templateBase+templateCount)return idle;
        switch(id) {
            case newProject:case openProject:case save:case saveAs:case savePortable:
            case newEmptyProject:case saveTemplate:case saveDefaultTemplate:case clearDefaultTemplate:case clearRecentProjects:
            case saveWindowLayout:case resetWindowLayout:return idle;
            case separateAudioStems:case scriptConsole:case publishSnapshot:case openSharedSnapshot:return idle;
            case exportSong:return idle&&s.hasSong;
            case exportLoop:return idle&&s.hasSong&&s.hasLoop;
            case exportMidi:return idle&&s.hasSong;
            case undo:return idle&&s.undoLabel.isNotEmpty();
            case redo:return idle&&s.redoLabel.isNotEmpty();
            case audioSettings:case recordingOptions:case recoverTakes:case songMode:return idle;
            case record:return !s.busy||s.recording;
            case devices:case keyboard:case playStop:case metronome:case midiSettings:
            case plugins:case sampleBrowser:case presetBrowser:case pluginBrowser:case shortcuts:case about:case quit:case commandPalette:
            case keepVersionHistory:return true;
            case detachView:return !s.deviceView&&s.view>=0&&s.view<viewCount;
            case dockView:return !s.deviceView&&s.viewDetached;
            case dockAllViews:return s.hasDetachedViews;
            default:return false;
        }
    }
    juce::PopupMenu getMenuForIndex(int index,const juce::String&) override {return buildMenu(index);}
    // PARITY-23: every menu action a person can run with no arguments, for the command palette. Built from the
    // live menus so labels (Undo ...), shortcuts and enabled state always match what the menus show.
    std::vector<palette::Entry> paletteEntries() const {
        std::vector<palette::Entry> out;std::set<int> seen;
        const auto names=const_cast<ApplicationToolbar*>(this)->getMenuBarNames();
        std::function<void(const juce::PopupMenu&,const juce::String&)> walk=[&](const juce::PopupMenu& menu,const juce::String& group){
            juce::PopupMenu::MenuItemIterator it(menu,false);
            while(it.next()){
                const auto& item=it.getItem();
                if(item.isSeparator||item.isSectionHeader)continue;
                if(auto* sub=item.subMenu.get()){walk(*sub,group+" > "+item.text);continue;}
                if(item.itemID==0||item.text.isEmpty()||!seen.insert(item.itemID).second)continue;
                out.push_back({item.itemID,item.text,group,item.shortcutKeyDescription,item.isEnabled});
            }
        };
        for(int i=0;i<names.size();++i)walk(buildMenu(i),names[i]);
        return out;
    }
    juce::PopupMenu buildMenu(int index) const {
        const auto s=currentState();juce::PopupMenu menu;
        auto item=[&](int id,juce::String text,juce::String shortcut={},bool ticked=false){
            juce::PopupMenu::Item entry(text);entry.itemID=id;entry.isEnabled=enabled(id,s);
            entry.isTicked=ticked;entry.shortcutKeyDescription=shortcut;menu.addItem(std::move(entry));
        };
        switch(index) {
            case 0:
                item(newProject,"New project",keymap.shortcutFor(keys::Action::newProject));
                {
                    const auto templates=queryTemplates?queryTemplates():Templates{};
                    juce::PopupMenu fromTemplate;
                    auto subItem=[&](int id,juce::String text,bool isEnabled){
                        juce::PopupMenu::Item entry(text);entry.itemID=id;entry.isEnabled=isEnabled;
                        fromTemplate.addItem(std::move(entry));
                    };
                    subItem(newEmptyProject,"Empty session",enabled(newEmptyProject,s));
                    if(templates.labels.size()>0){
                        fromTemplate.addSeparator();
                        for(int i=0;i<templates.labels.size()&&i<templateCount;++i)
                            subItem(templateBase+i,templates.labels[i],enabled(templateBase+i,s));
                    }
                    fromTemplate.addSeparator();
                    subItem(saveTemplate,"Save as template...",enabled(saveTemplate,s));
                    subItem(saveDefaultTemplate,"Save as default template",enabled(saveDefaultTemplate,s));
                    subItem(clearDefaultTemplate,"Clear default template",enabled(clearDefaultTemplate,s)&&templates.hasDefault);
                    menu.addSubMenu("New from template",fromTemplate,enabled(newEmptyProject,s));
                }
                item(openProject,"Open project...",keymap.shortcutFor(keys::Action::openProject));
                {
                    const auto recent=queryRecentProjects?queryRecentProjects():RecentProjects{};
                    juce::PopupMenu recentMenu;
                    for(int i=0;i<recent.labels.size()&&i<recentCount;++i){
                        juce::PopupMenu::Item entry(recent.labels[i]);entry.itemID=recentBase+i;entry.isEnabled=enabled(recentBase+i,s);
                        recentMenu.addItem(std::move(entry));
                    }
                    if(recent.labels.size()>0){
                        recentMenu.addSeparator();
                        juce::PopupMenu::Item clearEntry("Clear recent projects");
                        clearEntry.itemID=clearRecentProjects;
                        clearEntry.isEnabled=enabled(clearRecentProjects,s);
                        recentMenu.addItem(std::move(clearEntry));
                    }
                    menu.addSubMenu("Open recent",recentMenu,recent.labels.size()>0&&enabled(recentBase,s));
                }
                menu.addSeparator();item(save,"Save",keymap.shortcutFor(keys::Action::save));item(saveAs,"Save as...",keymap.shortcutFor(keys::Action::saveAs));
                item(savePortable,"Save portable copy...");menu.addSeparator();
                item(publishSnapshot,"Publish shared snapshot...");
                item(openSharedSnapshot,"Open shared snapshot...");
                menu.addSeparator();
                {
                    const auto versions=queryVersions?queryVersions():Versions{};
                    item(keepVersionHistory,"Keep version history",{},versions.keep);
                    juce::PopupMenu earlier;
                    for(int i=0;i<versions.labels.size()&&i<versionCount;++i){
                        juce::PopupMenu::Item entry(versions.labels[i]);entry.itemID=versionBase+i;entry.isEnabled=enabled(versionBase+i,s);
                        earlier.addItem(std::move(entry));
                    }
                    menu.addSubMenu("Open previous version",earlier,versions.labels.size()>0&&enabled(versionBase,s));
                }
                menu.addSeparator();
                item(exportSong,"Export song...");item(exportLoop,"Export loop...");item(exportMidi,"Export MIDI...");
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
                item(separateAudioStems, "Separate audio into stems...");
#endif
                menu.addSeparator();item(quit,"Exit Alien Studio");break;
            case 1:
                item(undo,s.undoLabel.isEmpty()?juce::String("Undo"):"Undo "+s.undoLabel,keymap.shortcutFor(keys::Action::undo));
                item(redo,s.redoLabel.isEmpty()?juce::String("Redo"):"Redo "+s.redoLabel,keymap.shortcutFor(keys::Action::redo));break;
            case 2: {
                const std::array<const char*,viewCount> names{"Steps","Piano Roll","Session","Mixer","Drums","Song","Audio lab","Plugins","Channel Rack"};
                for(int i=0;i<viewCount;++i)item(viewBase+i,names[static_cast<size_t>(i)],{},!s.deviceView&&s.view==i);
                menu.addSeparator();item(presetBrowser,"Factory preset browser...");item(sampleBrowser,"Local sample browser...");item(pluginBrowser,"Plugin browser...");item(devices,"Devices / MIDI input",{},s.deviceView);
                item(keyboard,"Show on-screen keyboard",{},s.keyboardVisible);
                menu.addSeparator();item(detachView,s.viewDetached?"Show detached view":"Detach current view");
                item(dockView,"Dock current view");item(dockAllViews,"Dock all views");
                menu.addSeparator();item(saveWindowLayout,"Save window layout");item(resetWindowLayout,"Reset window layout");break;
            }
            case 3:
                item(playStop,s.playing?"Stop playback":"Start playback");
                item(record,s.recording?"Stop recording":"Record");menu.addSeparator();
                item(metronome,"Metronome",{},s.metronome);item(songMode,"Song mode",{},s.songMode);
                item(recordingOptions,"Recording options...");break;
            case 4:
                item(audioSettings,"Audio settings...",keymap.shortcutFor(keys::Action::audioSettings));item(midiSettings,"MIDI input / controller settings...");
                item(recordingOptions,"Recording options...");item(plugins,"Plugin instruments & FX...");
                menu.addSeparator();item(recoverTakes,"Recover recorded takes...");
                menu.addSeparator();item(shortcuts,"Theme, shortcuts and scaling...");break;
            case 5:item(shortcuts,"Theme, shortcuts and scaling...");item(commandPalette,"Command palette...",keymap.shortcutFor(keys::Action::commandPalette));item(about,"About Alien Studio...");break;
            case 6:item(scriptConsole,"Script Console...");break;
            default:break;
        }
        return menu;
    }
    void menuItemSelected(int id,int) override {
        if(enabled(id,currentState())&&onCommand)onCommand(id);
    }
    void openMenus() { menus.showMenu(0); }
    void refreshState() {
        const auto s=currentState();audio.setEnabled(enabled(audioSettings,s));midi.setEnabled(enabled(midiSettings,s));
        piano.setToggleState(s.keyboardVisible,juce::dontSendNotification);
        piano.setTooltip(s.keyboardVisible?"Hide the on-screen piano":"Show the on-screen piano in any workspace");
        detach.setEnabled(enabled(detachView,s));detach.setToggleState(s.viewDetached,juce::dontSendNotification);
        detach.setTooltip(s.viewDetached?"Bring this detached workspace to the front":"Detach current workspace into its own resizable window");
    }
    void resized() override {
        auto r=getLocalBounds().reduced(8,2);
        midi.setBounds(r.removeFromRight(64));r.removeFromRight(6);
        audio.setBounds(r.removeFromRight(108));r.removeFromRight(8);
        piano.setBounds(r.removeFromRight(34));r.removeFromRight(8);
        detach.setBounds(r.removeFromRight(34));r.removeFromRight(8);
        menus.setBounds(r);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::raised);g.setColour(ui::colours::lineStrong);
        g.fillRect(0,getHeight()-1,getWidth(),1);
    }
private:
    juce::MenuBarComponent menus;
    juce::TextButton audio{"Audio settings"},midi{"MIDI"};
    ui::GlyphButton piano,detach;
};
}
