#pragma once
#include "ApplicationToolbar.h"
#include <set>

static void applicationToolbarChecks() {
    using Menu=alien::ApplicationToolbar;
    Menu toolbar;Menu::State state;std::vector<int> commands;
    toolbar.queryState=[&]{return state;};toolbar.onCommand=[&](int id){commands.push_back(id);};
    require(!state.keyboardVisible,"on-screen piano starts hidden");
    require(toolbar.getMenuBarNames()==juce::StringArray{"File","Edit","View","Transport","Options","Help","Tools"},"named application menus");
    auto entry=[&](int index,int id) {
        auto menu=toolbar.getMenuForIndex(index,{});
        juce::PopupMenu::MenuItemIterator iterator(menu);
        while(iterator.next())if(iterator.getItem().itemID==id)return juce::PopupMenu::Item(iterator.getItem());
        require(false,"expected command is present in its menu");return juce::PopupMenu::Item{};
    };
    require(entry(2,Menu::sampleBrowser).isEnabled, "sample browser accessible from View menu");
    require(entry(2,Menu::pluginBrowser).isEnabled && entry(2,Menu::pluginBrowser).text=="Plugin browser...", "plugin browser accessible from View menu");
    require(entry(6,Menu::scriptConsole).isEnabled,"Script Console is available in Tools");
    toolbar.menuItemSelected(Menu::scriptConsole,6);
    require(commands==std::vector<int>{Menu::scriptConsole},"Script Console command dispatches");
    commands.clear();
    require(entry(0,Menu::save).isEnabled,"save available while idle");
    require(!entry(0,Menu::exportSong).isEnabled,"empty song cannot be exported from menu");
    require(!entry(0,Menu::exportMidi).isEnabled,"empty song cannot export MIDI from menu");
    require(!entry(1,Menu::undo).isEnabled,"empty undo disabled");
    require(entry(2,Menu::detachView).isEnabled&&!entry(2,Menu::dockView).isEnabled&&!entry(2,Menu::dockAllViews).isEnabled,"only Detach is available for docked view");
    require(entry(2,Menu::saveWindowLayout).isEnabled && entry(2,Menu::resetWindowLayout).isEnabled, "layout save/reset available in View menu");
    state.undoLabel="Move clip";state.redoLabel="Delete marker";
    require(entry(1,Menu::undo).text=="Undo Move clip"&&entry(1,Menu::undo).isEnabled,"undo shows current project operation");
    require(entry(1,Menu::redo).text=="Redo Delete marker","redo shows current project operation");
    state.hasSong=true;state.hasLoop=true;
    require(entry(0,Menu::exportSong).isEnabled&&entry(0,Menu::exportLoop).isEnabled,"song and loop export enabled with source");
    require(entry(0,Menu::exportMidi).isEnabled,"MIDI export enabled with song regions");
    commands.clear();toolbar.menuItemSelected(Menu::exportMidi,0);
    require(commands==std::vector<int>{Menu::exportMidi},"MIDI export command dispatches");
    commands.clear();
    state.view=alien::views::song;state.metronome=true;state.songMode=true;
    require(entry(2,Menu::commandForView(alien::views::song)).isTicked&&!entry(2,Menu::commandForView(alien::views::session)).isTicked,"View reflects active Song tab");
    require(Menu::commandForView(alien::views::song)==Menu::viewBase+4&&Menu::viewForCommand(Menu::viewBase+7)==alien::views::rack
            &&Menu::viewForCommand(Menu::viewBase+8).empty()&&Menu::viewForCommand(Menu::devices).empty()&&Menu::commandForView("nowhere")==0,
            "View menu commands map to view ids and back, in menu order");
    require(entry(3,Menu::metronome).isTicked&&entry(3,Menu::songMode).isTicked,"transport toggles reflect live state");
    state.deviceView=true;state.keyboardVisible=false;
    require(!entry(2,Menu::detachView).isEnabled,"Devices page is not a detachable editor tab");
    require(entry(2,Menu::devices).isTicked&&!entry(2,Menu::commandForView(alien::views::song)).isTicked&&!entry(2,Menu::keyboard).isTicked,"devices and hidden keyboard reflected independently");
    state.playing=true;state.recording=true;
    require(entry(3,Menu::playStop).text=="Stop playback"&&entry(3,Menu::record).text=="Stop recording","transport command labels match playback and recording");
    require(!entry(4,Menu::audioSettings).isEnabled&&!entry(0,Menu::newProject).isEnabled,"recording blocks device changes and project replacement");
    require(!entry(2,Menu::saveWindowLayout).isEnabled && !entry(2,Menu::resetWindowLayout).isEnabled, "layout commands refuse while recording");
    require(!entry(6,Menu::scriptConsole).isEnabled,"Script Console refuses while recording");
    require(!entry(0,Menu::publishSnapshot).isEnabled && !entry(0,Menu::openSharedSnapshot).isEnabled,
            "publishing and opening shared snapshots refuse while recording");
    state.busy=true;
    require(entry(3,Menu::record).isEnabled,"stopping an active take remains available while busy");
    toolbar.menuItemSelected(Menu::record,3);require(commands==std::vector<int>{Menu::record},"stop-take command dispatches");
    // A menu opened before an asynchronous operation began must recheck state.
    commands.clear();toolbar.menuItemSelected(Menu::save,0);toolbar.menuItemSelected(Menu::exportMidi,0);toolbar.menuItemSelected(Menu::undo,1);
    toolbar.menuItemSelected(Menu::audioSettings,4);toolbar.menuItemSelected(Menu::saveWindowLayout,2);
    toolbar.menuItemSelected(Menu::resetWindowLayout,2);toolbar.menuItemSelected(Menu::scriptConsole,6);toolbar.menuItemSelected(999999,0);
    require(commands.empty(),"stale/unknown menu commands are rejected at selection time");
    state={};state.hasSong=true;state.hasLoop=true;state.undoLabel="Edit";state.redoLabel="Edit";
    state.viewDetached=true;state.hasDetachedViews=true;
    {   // CLOUD-01: Keep version history, and File > Open previous version listing the kept versions newest first.
        Menu::Versions versions;toolbar.queryVersions=[&]{return versions;};
        auto earlier=[&]{
            std::vector<juce::PopupMenu::Item> items;bool submenuEnabled=false;
            auto menu=toolbar.getMenuForIndex(0,{});
            for(juce::PopupMenu::MenuItemIterator top(menu);top.next();)
                if(top.getItem().text=="Open previous version"){
                    submenuEnabled=top.getItem().isEnabled;
                    if(auto* sub=top.getItem().subMenu.get())for(juce::PopupMenu::MenuItemIterator it(*sub);it.next();)items.push_back(it.getItem());
                }
            return std::make_pair(submenuEnabled,items);
        };
        require(!entry(0,Menu::keepVersionHistory).isTicked&&entry(0,Menu::keepVersionHistory).isEnabled,"version history is offered, off");
        require(!earlier().first&&earlier().second.empty(),"no kept versions: the submenu is greyed out");
        versions.keep=true;versions.labels={"2026-12-06 14:03:22","2026-12-06 13:00:00"};
        const auto [enabled,items]=earlier();
        require(entry(0,Menu::keepVersionHistory).isTicked&&enabled&&items.size()==2&&items[0].text=="2026-12-06 14:03:22"
                &&items[0].itemID==Menu::versionBase&&items[1].itemID==Menu::versionBase+1,"the kept versions are listed newest first");
        commands.clear();toolbar.menuItemSelected(Menu::versionBase+1,0);toolbar.menuItemSelected(Menu::keepVersionHistory,0);
        require((commands==std::vector<int>{Menu::versionBase+1,Menu::keepVersionHistory}),"choosing a version or the toggle reaches the callback");
        state.busy=true;commands.clear();toolbar.menuItemSelected(Menu::versionBase,0);
        require(commands.empty()&&!earlier().first,"no version opens while the project is busy");
        state.busy=false;commands.clear();
        toolbar.queryVersions={};
    }
    {   // CLOUD-01: File > Backup folder. Off, it only offers to choose one.
        juce::String folder;toolbar.queryBackupFolder=[&]{return folder;};
        auto backup=[&]{
            std::vector<juce::PopupMenu::Item> items;auto menu=toolbar.getMenuForIndex(0,{});
            for(juce::PopupMenu::MenuItemIterator top(menu);top.next();)
                if(top.getItem().text=="Backup folder")
                    if(auto* sub=top.getItem().subMenu.get())for(juce::PopupMenu::MenuItemIterator it(*sub);it.next();)if(!it.getItem().isSeparator)items.push_back(it.getItem());
            return items;
        };
        auto items=backup();
        require(items.size()==1&&items[0].itemID==Menu::chooseBackupFolder&&items[0].isEnabled,"no backup folder: only choosing one is offered");
        folder="E:\\Backups";items=backup();
        require(items.size()==5&&items[0].text==folder&&items[0].isSectionHeader,"the chosen folder is shown, as text only");
        require(items[2].itemID==Menu::backUpNow&&items[3].itemID==Menu::openBackupFolder&&items[4].itemID==Menu::stopBackups&&items[2].isEnabled&&items[3].isEnabled&&items[4].isEnabled,"and the rest can be used");
        state.busy=true;items=backup();commands.clear();toolbar.menuItemSelected(Menu::backUpNow,0);toolbar.menuItemSelected(Menu::stopBackups,0);
        require(!items[2].isEnabled&&items[4].isEnabled&&commands==std::vector<int>{Menu::stopBackups},"backing up now waits for the project; turning it off does not");
        state.busy=false;commands.clear();toolbar.queryBackupFolder={};
    }
    {   // File > Open recent and File > New from template submenus
        Menu::RecentProjects recent;toolbar.queryRecentProjects=[&]{return recent;};
        Menu::Templates templates;toolbar.queryTemplates=[&]{return templates;};
        auto subMenu=[&](const juce::String& name){
            std::vector<juce::PopupMenu::Item> items;bool submenuEnabled=false;
            auto menu=toolbar.getMenuForIndex(0,{});
            for(juce::PopupMenu::MenuItemIterator top(menu);top.next();)
                if(top.getItem().text==name){
                    submenuEnabled=top.getItem().isEnabled;
                    if(auto* sub=top.getItem().subMenu.get())
                        for(juce::PopupMenu::MenuItemIterator it(*sub);it.next();)
                            if(!it.getItem().isSeparator)items.push_back(it.getItem());
                }
            return std::make_pair(submenuEnabled,items);
        };
        auto findItem=[](const std::vector<juce::PopupMenu::Item>& items,int id){
            for(const auto& it:items)if(it.itemID==id)return it;
            require(false,"expected submenu item is present");return juce::PopupMenu::Item{};
        };

        // Empty recent list disables "Open recent"
        require(!subMenu("Open recent").first&&subMenu("Open recent").second.empty(),"empty recent list disables Open recent submenu");
        recent.labels={"Song (FolderA)","Song (FolderB)"};
        const auto [recentEnabled,recentItems]=subMenu("Open recent");
        require(recentEnabled&&recentItems.size()==3
                &&recentItems[0].itemID==Menu::recentBase&&recentItems[0].text=="Song (FolderA)"&&recentItems[0].isEnabled
                &&recentItems[1].itemID==Menu::recentBase+1&&recentItems[1].text=="Song (FolderB)"&&recentItems[1].isEnabled
                &&recentItems[2].itemID==Menu::clearRecentProjects&&recentItems[2].text=="Clear recent projects"&&recentItems[2].isEnabled,
                "Open recent lists recent projects most-recent-first plus Clear recent projects");
        commands.clear();
        toolbar.menuItemSelected(Menu::recentBase+1,0);
        toolbar.menuItemSelected(Menu::clearRecentProjects,0);
        require((commands==std::vector<int>{Menu::recentBase+1,Menu::clearRecentProjects}),"recent project and clear actions dispatch");

        // New from template when idle, without and with custom/default templates
        const auto [tmplEmptyEnabled,tmplEmptyItems]=subMenu("New from template");
        require(tmplEmptyEnabled&&tmplEmptyItems.size()==8
                &&findItem(tmplEmptyItems,Menu::newEmptyProject).isEnabled
                &&findItem(tmplEmptyItems,Menu::saveTemplate).isEnabled
                &&findItem(tmplEmptyItems,Menu::saveDefaultTemplate).isEnabled
                &&!findItem(tmplEmptyItems,Menu::clearDefaultTemplate).isEnabled,
                "New from template enables empty/save and disables Clear default template when unset");

        templates.hasDefault=true;
        templates.labels={"Ambient","Club 134"};
        const auto [tmplEnabled,tmplItems]=subMenu("New from template");
        require(tmplEnabled&&tmplItems.size()==10
                &&findItem(tmplItems,Menu::templateBase).text=="Ambient"&&findItem(tmplItems,Menu::templateBase).isEnabled
                &&findItem(tmplItems,Menu::templateBase+1).text=="Club 134"&&findItem(tmplItems,Menu::templateBase+1).isEnabled
                &&findItem(tmplItems,Menu::clearDefaultTemplate).isEnabled,
                "New from template lists custom templates and enables Clear default template when set");
        commands.clear();
        toolbar.menuItemSelected(Menu::newEmptyProject,0);
        toolbar.menuItemSelected(Menu::templateBase+1,0);
        toolbar.menuItemSelected(Menu::saveTemplate,0);
        toolbar.menuItemSelected(Menu::saveDefaultTemplate,0);
        toolbar.menuItemSelected(Menu::clearDefaultTemplate,0);
        require((commands==std::vector<int>{Menu::newEmptyProject,Menu::templateBase+1,Menu::saveTemplate,Menu::saveDefaultTemplate,Menu::clearDefaultTemplate}),
                "every template command dispatches its own ID");

        // REQ-37: the four genre templates are offered and dispatch
        for(int genre:{Menu::genreEdm,Menu::genrePop,Menu::genreRock,Menu::genrePunk}){
            require(findItem(tmplItems,genre).isEnabled,"genre template is offered");
            commands.clear();toolbar.menuItemSelected(genre,0);
            require((commands==std::vector<int>{genre}),"genre template dispatches its own ID");
        }

        // Busy and recording reject submenu selections and disable submenus
        for(bool rec:{false,true}){
            state.busy=!rec;state.recording=rec;commands.clear();
            require(!subMenu("Open recent").first&&!subMenu("New from template").first,"busy/recording disables Open recent and New from template");
            toolbar.menuItemSelected(Menu::recentBase,0);
            toolbar.menuItemSelected(Menu::clearRecentProjects,0);
            toolbar.menuItemSelected(Menu::newEmptyProject,0);
            toolbar.menuItemSelected(Menu::templateBase,0);
            toolbar.menuItemSelected(Menu::saveTemplate,0);
            toolbar.menuItemSelected(Menu::saveDefaultTemplate,0);
            toolbar.menuItemSelected(Menu::clearDefaultTemplate,0);
            require(commands.empty(),"busy/recording rejects stale recent and template commands");
        }
        state.busy=false;state.recording=false;commands.clear();
        toolbar.queryRecentProjects={};toolbar.queryTemplates={};
    }
    require(entry(2,Menu::detachView).text=="Show detached view"&&entry(2,Menu::dockView).isEnabled&&entry(2,Menu::dockAllViews).isEnabled,"View menu exposes raise and docking actions for detached windows");
    {   // PARITY-23: the command palette indexes every menu action, from the live menus
        state={};state.hasSong=true;state.hasLoop=true;
        Menu::RecentProjects recent;recent.labels={"Song (FolderA)"};toolbar.queryRecentProjects=[&]{return recent;};
        Menu::Templates templates;templates.hasDefault=true;templates.labels={"Ambient"};toolbar.queryTemplates=[&]{return templates;};
        auto find=[](const std::vector<alien::palette::Entry>& entries,int id)->const alien::palette::Entry* {
            for(const auto& e:entries)if(e.id==id)return &e;
            return nullptr;
        };
        // Expected set: every id with text in any menu or submenu, counted once.
        std::set<int> expected;
        std::function<void(const juce::PopupMenu&)> collect=[&](const juce::PopupMenu& menu){
            for(juce::PopupMenu::MenuItemIterator it(menu,false);it.next();){
                const auto& item=it.getItem();
                if(item.isSeparator||item.isSectionHeader)continue;
                if(auto* sub=item.subMenu.get()){collect(*sub);continue;}
                if(item.itemID!=0&&item.text.isNotEmpty())expected.insert(item.itemID);
            }
        };
        for(int index=0;index<toolbar.getMenuBarNames().size();++index)collect(toolbar.getMenuForIndex(index,{}));
        auto entries=toolbar.paletteEntries();
        std::set<int> got;
        for(const auto& e:entries){
            require(got.insert(e.id).second,"palette entry ids are unique (recording options appears in two menus)");
            require(e.id!=0&&e.label.isNotEmpty()&&e.group.isNotEmpty(),"palette entries have an id, a label and a group");
        }
        require(got==expected&&entries.size()==expected.size(),"every menu item appears exactly once in the palette");
        require(find(entries,Menu::recentBase)&&find(entries,Menu::templateBase)&&find(entries,Menu::clearRecentProjects),
                "recent projects and templates are in the palette");
        const auto* np=find(entries,Menu::newProject);
        require(np&&np->label=="New project"&&np->group=="File"&&np->shortcut=="Ctrl+N"&&np->enabled,"New project: label, File group, Ctrl+N");
        const auto* console=find(entries,Menu::scriptConsole);
        require(console&&console->group=="Tools"&&console->enabled,"Script Console appears in the command palette");
        const auto* rec=find(entries,Menu::recordingOptions);
        require(rec&&rec->group=="Transport","recording options keeps its first (Transport) menu");
        const auto* about=find(entries,Menu::about);
        require(about&&about->group=="Help"&&about->label=="About Alien Studio..."&&about->shortcut.isEmpty(),"About: Help group, no shortcut");
        require(find(entries,Menu::playStop)&&find(entries,Menu::playStop)->group=="Transport","Transport items are grouped Transport");
        // Help > User manual / What's New open the shipped PDFs, so they work while busy or recording too.
        for(int id:{int(Menu::userManual),int(Menu::whatsNew)}){
            const auto* doc=find(entries,id);
            require(doc&&doc->group=="Help"&&doc->shortcut.isEmpty(),"help documents are in the Help menu");
            Menu::State busy;busy.busy=true;busy.recording=true;
            require(Menu::enabled(id,busy),"help documents open while busy or recording");
        }
        require(find(entries,Menu::userManual)->label=="User manual"&&find(entries,Menu::whatsNew)->label=="What's New",
                "help document labels");
        const auto* r0=find(entries,Menu::recentBase);
        require(r0&&r0->group=="File > Open recent"&&r0->label=="Song (FolderA)"&&r0->enabled,"recent project carries its submenu in the group");
        const auto* t0=find(entries,Menu::templateBase);
        require(t0&&t0->group=="File > New from template"&&t0->label=="Ambient","template carries its submenu in the group");
        require(find(entries,Menu::saveTemplate)->group=="File > New from template","submenu command carries its submenu in the group");
        // Disabled state mirrors enabled(), and the label tracks the live undo text.
        state.undoLabel={};state.redoLabel={};
        entries=toolbar.paletteEntries();
        require(find(entries,Menu::undo)->label=="Undo"&&!find(entries,Menu::undo)->enabled&&find(entries,Menu::undo)->shortcut=="Ctrl+Z",
                "Undo with nothing to undo is disabled");
        state.undoLabel="Move clip";
        entries=toolbar.paletteEntries();
        require(find(entries,Menu::undo)->enabled&&find(entries,Menu::undo)->label.contains("Move clip"),"Undo with a label is enabled and shows it");
        for(const auto& e:entries)require(e.enabled==Menu::enabled(e.id,state),"palette enabled flag mirrors enabled()");
        state.recording=true;
        entries=toolbar.paletteEntries();
        for(const auto& e:entries)require(e.enabled==Menu::enabled(e.id,state),"palette enabled flag mirrors enabled() while recording");
        require(!find(entries,Menu::save)->enabled&&!find(entries,Menu::recentBase)->enabled,"save and recent projects are disabled while recording");
        // PARITY-23: the palette's own menu item.
        for(auto [rec2,busy]:{std::pair{false,false},std::pair{true,false},std::pair{false,true},std::pair{true,true}}){
            state={};state.recording=rec2;state.busy=busy;
            entries=toolbar.paletteEntries();
            const auto* cp=find(entries,Menu::commandPalette);
            require(cp&&cp->label=="Command palette..."&&cp->group=="Help"&&cp->shortcut=="Ctrl+K"&&cp->enabled,
                    "Command palette item is in Help with Ctrl+K and always enabled");
            commands.clear();toolbar.menuItemSelected(Menu::commandPalette,5);
            require(commands==std::vector<int>{Menu::commandPalette},"Command palette item reaches the callback even when busy or recording");
        }
        toolbar.queryRecentProjects={};toolbar.queryTemplates={};
        state={};state.hasSong=true;state.hasLoop=true;state.undoLabel="Edit";state.redoLabel="Edit";
        state.viewDetached=true;state.hasDetachedViews=true;commands.clear();
    }
    std::set<int> ids;
    for(int index=0;index<toolbar.getMenuBarNames().size();++index) {
        auto menu=toolbar.getMenuForIndex(index,{});
        require(menu.getNumItems()>0,"every named menu has actions");
        juce::PopupMenu::MenuItemIterator iterator(menu);
        while(iterator.next()) {const auto& item=iterator.getItem();if(item.itemID>0) {
            require(item.isEnabled,"idle example enables all actions");ids.insert(item.itemID);
            const auto before=commands.size();toolbar.menuItemSelected(item.itemID,index);
            require(commands.size()==before+1&&commands.back()==item.itemID,"every listed action reaches callback with its own ID");
        }}
    }
    require(ids.size()==60&&ids.count(Menu::sessionPlayers)==1&&ids.count(Menu::exportDdp)==1,"all application commands and eight views are reachable");
    for(int index:{-1,toolbar.getMenuBarNames().size(),99})require(toolbar.getMenuForIndex(index,{}).getNumItems()==0,"invalid menu index is empty");
    for(int width:{960,1180,1280,1920}) {
        toolbar.setSize(width,Menu::height);
        for(auto* child:toolbar.getChildren()) {
            require(toolbar.getLocalBounds().contains(child->getBounds()),"toolbar control stays inside minimum/wide window");
            for(auto* other:toolbar.getChildren())if(child!=other)require(!child->getBounds().intersects(other->getBounds()),"toolbar controls do not overlap");
        }
    }
    juce::Button* audio=nullptr;juce::Button* midi=nullptr;juce::Button* piano=nullptr;
    for(auto* child:toolbar.getChildren())if(auto* b=dynamic_cast<juce::Button*>(child)) {
        if(b->getName()=="Open audio settings")audio=b;
        if(b->getName()=="Open MIDI settings")midi=b;
        if(b->getName()=="Show or hide on-screen piano")piano=b;
    }
    require(audio&&midi,"audio and MIDI quick-access buttons exist");
    commands.clear();toolbar.refreshState();clickButton(*audio);clickButton(*midi);
    require(commands==std::vector<int>{Menu::audioSettings,Menu::midiSettings},"quick-access buttons dispatch settings commands");
    require(piano&&!piano->getToggleState(),"piano icon starts unlit while piano is hidden");
    toolbar.onCommand=[&](int id){commands.push_back(id);if(id==Menu::keyboard)state.keyboardVisible=!state.keyboardVisible;toolbar.refreshState();};
    for(const auto& item:Menu::viewMenu) {
        state.view=item.view;state.keyboardVisible=false;toolbar.refreshState();
        clickButton(*piano);
        require(state.keyboardVisible&&piano->getToggleState()&&entry(2,Menu::keyboard).isTicked,"piano icon reveals panel in every workspace and lights up");
        toolbar.menuItemSelected(Menu::keyboard,2);
        require(!state.keyboardVisible&&!piano->getToggleState(),"View menu hides piano and unlights the icon");
    }
    state.recording=true;toolbar.refreshState();require(!audio->isEnabled()&&midi->isEnabled(),"audio quick access disabled during recording without blocking MIDI page");
    require(piano->isEnabled(),"piano toggle remains usable while recording");
    std::cout<<"PASS: application menus, action dispatch, state labels/checkmarks, stale-menu guards, quick settings and layout\n";
}

static void renderToolbarPreview(const juce::File& file) {
    alien::ui::StudioLookAndFeel theme;juce::Component shell;
    alien::ApplicationToolbar toolbar;alien::TopBar transport;
    shell.setLookAndFeel(&theme);shell.addAndMakeVisible(toolbar);shell.addAndMakeVisible(transport);
    shell.setSize(1280,alien::ApplicationToolbar::height+alien::TopBar::height);
    toolbar.setBounds(0,0,1280,alien::ApplicationToolbar::height);
    transport.setBounds(0,alien::ApplicationToolbar::height,1280,alien::TopBar::height);
    transport.setActiveView(alien::views::song);transport.setSongMode(true);
    auto image=shell.createComponentSnapshot(shell.getLocalBounds());
    auto output=file.createOutputStream();require(output!=nullptr,"toolbar preview output");
    output->setPosition(0);output->truncate();juce::PNGImageFormat png;
    require(png.writeImageToStream(image,*output),"toolbar preview rendered");
    shell.setLookAndFeel(nullptr);
}
