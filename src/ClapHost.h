// CLAP plugin hosting (PARITY-38 / T1-09, first slice: audio effects).
//
// ClapPluginFormat is a juce::AudioPluginFormat, so a CLAP effect goes through the same scanner, plugin list, rack,
// sandbox worker and fault guards as a VST3. Compiled only with ALIEN_PLUGINHOST_CLAP (the CLAP C headers are MIT and
// header-only; CMake fetches them).
//
// What it does: lists a .clap file's audio effects and instruments, loads one, runs it (in place of a VST3's
// processBlock), exposes its non-hidden parameters, and saves/restores its state. An instrument is a plugin with the
// "instrument" feature and a note input port: the host turns the block's MIDI into CLAP note events (the CLAP dialect
// when the plugin takes it, raw MIDI otherwise) at their sample offsets, so a CLAP instrument plays wherever a VST3
// instrument does (Channel Rack plugin channels, track instruments). Editor (PARITY-38): a plugin that
// can embed its GUI (the CLAP gui extension, set_parent) gets an editor holding a native child window at the plugin's
// size, resized from either side; one that can only open a floating window of its own gets a small panel that opens,
// shows and hides it. The plugin is told the host's tempo and transport, and parameter values and gestures it sends back
// (a knob moved in its own window) reach the parameter's listeners on the message thread. The host offers only the gui
// host extension. What it does not do yet: other host extensions (params.request_flush included, so a plugin that is not
// processing cannot report a change), note output, sample-accurate parameter timing, 64-bit audio.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace alien::clap {

inline constexpr const char* formatName = "CLAP";

// One loaded .clap library. Opened once per path and shared by every plugin created from it; the entry point is
// initialised on first open and deinitialised when the last user lets go.
struct Library {
    juce::DynamicLibrary dll;
    const clap_plugin_entry_t* entry{};
    juce::String path;

    ~Library() {
        if (entry != nullptr) entry->deinit();
    }

    static juce::File binaryOf(const juce::File& file) {
        if (!file.isDirectory()) return file;   // Windows and Linux: the .clap file is the library
        return file.getChildFile("Contents").getChildFile("MacOS").getChildFile(file.getFileNameWithoutExtension());
    }

    static std::shared_ptr<Library> open(const juce::File& file, juce::String& error) {
        static std::mutex lock;
        static std::vector<std::weak_ptr<Library>> cache;
        const std::lock_guard<std::mutex> guard(lock);
        for (auto it = cache.begin(); it != cache.end();) {
            if (auto existing = it->lock()) {
                if (existing->path == file.getFullPathName()) return existing;
                ++it;
            } else it = cache.erase(it);
        }
        if (!file.exists()) { error = "The file no longer exists."; return {}; }
        auto library = std::make_shared<Library>();
        library->path = file.getFullPathName();
        // Dependencies next to the plugin resolve if its folder is current while it loads (as JUCE does for VST3).
        const auto previous = juce::File::getCurrentWorkingDirectory();
        file.getParentDirectory().setAsCurrentWorkingDirectory();
        const bool loaded = library->dll.open(binaryOf(file).getFullPathName());
        previous.setAsCurrentWorkingDirectory();
        if (!loaded) { error = "The library could not be loaded."; return {}; }
        const auto* entry = static_cast<const clap_plugin_entry_t*>(library->dll.getFunction("clap_entry"));
        if (entry == nullptr || entry->init == nullptr || entry->get_factory == nullptr) {
            error = "The library does not export a CLAP entry point.";
            return {};
        }
        if (!clap_version_is_compatible(entry->clap_version)) { error = "The plugin was built for an older CLAP version."; return {}; }
        if (!entry->init(library->path.toRawUTF8())) { error = "The plugin refused to start."; return {}; }
        library->entry = entry;
        cache.push_back(library);
        return library;
    }

    const clap_plugin_factory_t* factory() const {
        return entry == nullptr ? nullptr : static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    }
};

inline bool hasFeature(const clap_plugin_descriptor_t* d, const char* feature) {
    if (d == nullptr || d->features == nullptr) return false;
    for (const char* const* f = d->features; *f != nullptr; ++f)
        if (std::strcmp(*f, feature) == 0) return true;
    return false;
}

inline int idHash(const char* id) { return juce::String(id).hashCode(); }

// A plugin made from a library, with the host structure it was made with. Destroying it destroys the plugin first.
struct Core {
    std::shared_ptr<Library> library;
    clap_host_t host{};
    const clap_plugin_t* plugin{};
    bool active{};
    bool processing{};
    std::atomic<bool> restartRequested{false};
    std::atomic<bool> callbackRequested{false};
    // The plugin's GUI (main thread). `guiClosed` is set when the plugin or its user closes a floating window, for the editor to
    // see; `guiLost` when the plugin destroyed its GUI, which the host must acknowledge with destroy().
    std::atomic<bool> guiCreated{false}, guiShown{false}, guiClosed{false}, guiShowRequested{false}, guiHideRequested{false};
    std::atomic<bool> guiEmbedded{false}, guiLost{false}, resizeRequested{false};
    std::atomic<uint32_t> requestedWidth{0}, requestedHeight{0};   // physical pixels, as the plugin asked

    static const char* guiApi() noexcept {
       #if JUCE_WINDOWS
        return CLAP_WINDOW_API_WIN32;
       #elif JUCE_MAC
        return CLAP_WINDOW_API_COCOA;
       #else
        return CLAP_WINDOW_API_X11;
       #endif
    }
    // The host side of the gui extension. Member functions, not lambdas in the initialiser: Core is incomplete there (MSVC refuses it).
    static void guiResizeHintsChanged(const clap_host_t*) {}
    // Only an embedded GUI is sized by the host (a floating window sizes itself). Any thread: the editor's timer applies it.
    static bool guiRequestResize(const clap_host_t* h, uint32_t width, uint32_t height) {
        auto& core = *static_cast<Core*>(h->host_data);
        if (!core.guiEmbedded || !core.guiCreated || width == 0 || height == 0) return false;
        core.requestedWidth = width;
        core.requestedHeight = height;
        core.resizeRequested = true;
        return true;
    }
    static bool guiRequestShow(const clap_host_t* h) { static_cast<Core*>(h->host_data)->guiShowRequested = true; return true; }
    static bool guiRequestHide(const clap_host_t* h) { static_cast<Core*>(h->host_data)->guiHideRequested = true; return true; }
    static void guiClosedByPlugin(const clap_host_t* h, bool destroyed) {
        auto& core = *static_cast<Core*>(h->host_data);
        core.guiShown = false; core.guiClosed = true;
        if (destroyed && core.guiCreated.exchange(false)) core.guiLost = true;
    }
    static inline const clap_host_gui_t hostGui = {guiResizeHintsChanged, guiRequestResize, guiRequestShow, guiRequestHide, guiClosedByPlugin};

    // Whether the plugin can open a window of its own on this platform.
    bool floatingGuiSupported() const {
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        return gui != nullptr && gui->is_api_supported != nullptr && gui->create != nullptr && gui->show != nullptr
            && gui->hide != nullptr && gui->destroy != nullptr && gui->is_api_supported(plugin, guiApi(), true);
    }
    // Whether the plugin can draw inside a window the host gives it.
    bool embeddedGuiSupported() const {
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        return gui != nullptr && gui->is_api_supported != nullptr && gui->create != nullptr && gui->destroy != nullptr
            && gui->get_size != nullptr && gui->set_parent != nullptr && gui->show != nullptr && gui->is_api_supported(plugin, guiApi(), false);
    }
    // A new embedded GUI, not yet parented. False if the plugin cannot.
    bool createEmbeddedGui() {
        destroyGui();
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        if (gui == nullptr || !embeddedGuiSupported() || !gui->create(plugin, guiApi(), false)) return false;
        guiCreated = true;
        guiEmbedded = true;
        return true;
    }
    // Opens (creating it the first time) and shows the plugin's window. False if the plugin cannot.
    bool showGui() {
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        if (gui == nullptr || !floatingGuiSupported()) return false;
        if (guiLost.exchange(false)) gui->destroy(plugin);
        if (!guiCreated) {
            if (!gui->create(plugin, guiApi(), true)) return false;
            guiCreated = true;
        }
        if (!gui->show(plugin)) return false;
        guiShown = true; guiClosed = false;
        return true;
    }
    void hideGui() {
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        if (gui != nullptr && guiCreated && guiShown) gui->hide(plugin);
        guiShown = false;
    }
    // The window is gone for good (a plugin must lose its GUI before it is destroyed).
    void destroyGui() {
        const auto* gui = extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        const bool lost = guiLost.exchange(false);
        if (gui != nullptr && (guiCreated || lost)) { if (guiShown && !lost) gui->hide(plugin); gui->destroy(plugin); }
        guiCreated = false; guiShown = false; guiEmbedded = false; resizeRequested = false;
    }

    Core() {
        host.clap_version = CLAP_VERSION;
        host.host_data = this;
        host.name = "Alien Studio";
        host.vendor = "Alien Studio";
        host.url = "";
        host.version = "1";
        host.get_extension = [](const clap_host_t*, const char* id) -> const void* {
            return id != nullptr && std::strcmp(id, CLAP_EXT_GUI) == 0 ? &hostGui : nullptr;
        };
        host.request_restart = [](const clap_host_t* h) { static_cast<Core*>(h->host_data)->restartRequested = true; };
        host.request_process = [](const clap_host_t*) {};
        host.request_callback = [](const clap_host_t* h) { static_cast<Core*>(h->host_data)->callbackRequested = true; };
    }
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    ~Core() {
        if (plugin == nullptr) return;
        destroyGui();
        if (processing && plugin->stop_processing != nullptr) plugin->stop_processing(plugin);
        if (active && plugin->deactivate != nullptr) plugin->deactivate(plugin);
        if (plugin->destroy != nullptr) plugin->destroy(plugin);
    }

    template <class Ext>
    const Ext* extension(const char* id) const {
        return plugin != nullptr && plugin->get_extension != nullptr ? static_cast<const Ext*>(plugin->get_extension(plugin, id)) : nullptr;
    }
};

// A CLAP parameter as a JUCE parameter. The value is normalised 0..1 over the plugin's own range.
// It carries the plugin's parameter id, which is what automation and touched-control features are recorded against.
class Param final : public juce::HostedAudioProcessorParameter {
public:
    Param(std::shared_ptr<Core> c, const clap_param_info_t& info)
        : core(std::move(c)), id(info.id), minimum(info.min_value), maximum(info.max_value), defaultValue(info.default_value),
          stepped((info.flags & CLAP_PARAM_IS_STEPPED) != 0), automatable((info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0),
          name(juce::String::fromUTF8(info.name)) {
        double current = defaultValue;
        if (const auto* params = core->extension<clap_plugin_params_t>(CLAP_EXT_PARAMS))
            if (params->get_value != nullptr) params->get_value(core->plugin, id, &current);
        norm.store(toNorm(current));
    }

    bool inGesture{false};   // message thread: a gesture the plugin began and has not ended

    clap_id clapId() const noexcept { return id; }
    double plainValue() const noexcept { return minimum + norm.load() * (maximum - minimum); }
    bool takeDirty() noexcept { return dirty.exchange(false); }
    // The plugin changed this value itself (a state load, a knob in its window): follow it without queueing a change back.
    // Returns whether the value is a different one.
    bool followPlugin(double plain) noexcept { const float value = toNorm(plain); return norm.exchange(value) != value; }
    // A change the host made that the plugin has not had yet: it wins over what the plugin reports meanwhile.
    bool isDirty() const noexcept { return dirty.load(); }

    juce::String getParameterID() const override { return juce::String(id); }
    bool isAutomatable() const override { return automatable; }

    float getValue() const override { return norm.load(); }
    void setValue(float newValue) override {
        norm.store(juce::jlimit(0.0f, 1.0f, newValue));
        dirty.store(true);
    }
    float getDefaultValue() const override { return toNorm(defaultValue); }
    juce::String getName(int maxLength) const override { return name.substring(0, maxLength); }
    juce::String getLabel() const override { return {}; }
    bool isDiscrete() const override { return stepped; }
    int getNumSteps() const override {
        return stepped && maximum > minimum ? static_cast<int>(maximum - minimum) + 1 : juce::AudioProcessorParameter::getNumSteps();
    }
    juce::String getText(float normalised, int maxLength) const override {
        const double plain = minimum + juce::jlimit(0.0f, 1.0f, normalised) * (maximum - minimum);
        char text[256]{};
        if (const auto* params = core->extension<clap_plugin_params_t>(CLAP_EXT_PARAMS))
            if (params->value_to_text != nullptr && params->value_to_text(core->plugin, id, plain, text, sizeof text))
                return juce::String::fromUTF8(text).substring(0, maxLength);
        return juce::String(plain, 3).substring(0, maxLength);
    }
    float getValueForText(const juce::String& text) const override {
        double plain = text.getDoubleValue();
        if (const auto* params = core->extension<clap_plugin_params_t>(CLAP_EXT_PARAMS))
            if (params->text_to_value != nullptr) params->text_to_value(core->plugin, id, text.toRawUTF8(), &plain);
        return toNorm(plain);
    }

private:
    float toNorm(double plain) const noexcept {
        return maximum > minimum ? static_cast<float>(juce::jlimit(0.0, 1.0, (plain - minimum) / (maximum - minimum))) : 0.0f;
    }

    std::shared_ptr<Core> core;
    clap_id id;
    double minimum, maximum, defaultValue;
    bool stepped, automatable;
    juce::String name;
    std::atomic<float> norm{0.0f};
    std::atomic<bool> dirty{false};
};

inline juce::PluginDescription describe(const clap_plugin_descriptor_t* d, const juce::File& file) {
    juce::PluginDescription description;
    description.name = juce::String::fromUTF8(d->name != nullptr ? d->name : d->id);
    description.descriptiveName = juce::String::fromUTF8(d->description != nullptr && *d->description != 0 ? d->description : d->name);
    description.pluginFormatName = formatName;
    const bool instrument = hasFeature(d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
    description.category = instrument ? "Instrument" : "Fx";
    description.manufacturerName = d->vendor != nullptr ? juce::String::fromUTF8(d->vendor) : juce::String();
    description.version = d->version != nullptr ? juce::String::fromUTF8(d->version) : juce::String();
    description.fileOrIdentifier = file.getFullPathName();
    description.lastFileModTime = file.getLastModificationTime();
    description.lastInfoUpdateTime = juce::Time::getCurrentTime();
    description.uniqueId = description.deprecatedUid = idHash(d->id);
    description.isInstrument = instrument;
    description.numInputChannels = instrument ? 0 : 2;
    description.numOutputChannels = 2;
    return description;
}

// What an instrument's first note input accepts. CLAP lets a plugin take its own note events, raw MIDI, or both.
struct NotePort {
    bool clapDialect{false};
    bool midiDialect{false};
};

inline bool readNotePort(const Core& core, NotePort& out) {
    const auto* ports = core.extension<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
    if (ports == nullptr || ports->count == nullptr || ports->get == nullptr || ports->count(core.plugin, true) < 1) return false;
    clap_note_port_info_t info{};
    if (!ports->get(core.plugin, 0, true, &info)) return false;
    out.clapDialect = (info.supported_dialects & CLAP_NOTE_DIALECT_CLAP) != 0;
    out.midiDialect = (info.supported_dialects & CLAP_NOTE_DIALECT_MIDI) != 0;
    return out.clapDialect || out.midiDialect;
}

// One event of the block's input list. They live in a vector reserved before audio starts, so building the list in
// the audio callback allocates nothing.
union Event {
    clap_event_header_t header;
    clap_event_param_value_t param;
    clap_event_note_t note;
    clap_event_midi_t midi;
};

// The editor of a plugin that opens its own window: a small panel that opens it on creation, shows or hides it on the
// button, and lets it go when the panel closes. Message thread.
class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    Editor(juce::AudioProcessor& processor, std::shared_ptr<Core> c) : juce::AudioProcessorEditor(processor), core(std::move(c)) {
        note.setText("This plug-in draws its own window.", juce::dontSendNotification);
        note.setJustificationType(juce::Justification::centred);
        toggle.setClickingTogglesState(false);
        toggle.onClick = [this] {
            if (core->guiShown) core->hideGui();
            else if (!core->showGui()) note.setText("The plug-in could not open its window.", juce::dontSendNotification);
            refresh();
        };
        addAndMakeVisible(note);
        addAndMakeVisible(toggle);
        setSize(360, 96);
        if (!core->showGui()) note.setText("The plug-in could not open its window.", juce::dontSendNotification);
        refresh();
        startTimerHz(5);
    }
    ~Editor() override {
        processor.editorBeingDeleted(this);   // or the processor keeps a dead editor and never makes another
        stopTimer();
        core->destroyGui();
    }
    void resized() override {
        auto area = getLocalBounds().reduced(12);
        note.setBounds(area.removeFromTop(32));
        toggle.setBounds(area.removeFromTop(28).withSizeKeepingCentre(180, 28));
    }

private:
    void timerCallback() override {
        if (core->guiClosed.exchange(false)) core->guiShown = false;
        if (core->guiShowRequested.exchange(false)) core->showGui();
        if (core->guiHideRequested.exchange(false)) core->hideGui();
        refresh();
    }
    void refresh() { toggle.setButtonText(core->guiShown ? "Hide plug-in window" : "Show plug-in window"); }

    std::shared_ptr<Core> core;
    juce::Label note;
    juce::TextButton toggle;
};

// The editor of a plugin whose GUI lives inside a host window: a native child window of the editor's own window is handed
// to the plugin (set_parent), sized as the plugin asks and following the editor. CLAP allows one set_parent per GUI, so
// moving to another top-level window makes a new GUI. Sizes cross the API in physical pixels (logical on macOS).
// Message thread.
class EmbeddedEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    EmbeddedEditor(juce::AudioProcessor& processor, std::shared_ptr<Core> c) : juce::AudioProcessorEditor(processor), core(std::move(c)) {
        note.setText("The plug-in could not open its window.", juce::dontSendNotification);
        note.setJustificationType(juce::Justification::centred);
        addChildComponent(note);
        sizing = true;
        setSize(360, 96);
        sizing = false;
        if (core->createEmbeddedGui()) {
            const auto* gui = core->extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
            setResizable(gui->can_resize != nullptr && gui->set_size != nullptr && gui->can_resize(core->plugin), false);
            takePluginSize();
        } else note.setVisible(true);
        watcher = std::make_unique<Watcher>(*this);
        startTimerHz(30);
    }
    ~EmbeddedEditor() override {
        processor.editorBeingDeleted(this);
        stopTimer();
        watcher.reset();
        core->destroyGui();
        surface.removeFromDesktop();
    }
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black); }
    void resized() override {
        note.setBounds(getLocalBounds());
        if (!sizing && core->guiCreated) hostResized();
        place();
    }

private:
    struct Surface final : juce::Component {
        Surface() { setOpaque(true); }
        void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black); }
    };
    struct Watcher final : juce::ComponentMovementWatcher {
        explicit Watcher(EmbeddedEditor& e) : juce::ComponentMovementWatcher(&e), editor(e) {}
        void componentMovedOrResized(bool, bool) override { editor.place(); }
        void componentPeerChanged() override { editor.follow(); }
        void componentVisibilityChanged() override { editor.follow(); }
        using juce::ComponentMovementWatcher::componentMovedOrResized;
        using juce::ComponentMovementWatcher::componentVisibilityChanged;
        EmbeddedEditor& editor;
    };

    double scale() const {
       #if JUCE_MAC
        return 1.0;
       #else
        double platform = 1.0;
        if (const auto* peer = getPeer()) platform = peer->getPlatformScaleFactor();
        else if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) platform = display->scale;
        return platform * juce::Component::getApproximateScaleFactorForComponent(this);
       #endif
    }
    int logical(uint32_t physical) const { return juce::jmax(1, juce::roundToInt(physical / scale())); }
    uint32_t physical(int size) const { return static_cast<uint32_t>(juce::jmax(1, juce::roundToInt(size * scale()))); }

    // The editor takes this size without offering it back to the plugin.
    void show(uint32_t width, uint32_t height) {
        const juce::ScopedValueSetter<bool> guard(sizing, true);
        setSize(logical(width), logical(height));
    }
    void takePluginSize() {
        const auto* gui = core->extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        uint32_t width = 0, height = 0;
        if (gui != nullptr && gui->get_size(core->plugin, &width, &height) && width > 0 && height > 0) show(width, height);
    }
    // The host's window gave the editor a new size: offer it, in the plugin's own steps, or go back to the plugin's size.
    void hostResized() {
        const auto* gui = core->extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        uint32_t width = 0, height = 0;
        if (gui == nullptr || !gui->get_size(core->plugin, &width, &height)) return;
        if (logical(width) == getWidth() && logical(height) == getHeight()) return;
        if (isResizable()) {
            auto w = physical(getWidth()), h = physical(getHeight());
            if (gui->adjust_size != nullptr) gui->adjust_size(core->plugin, &w, &h);
            if (gui->set_size(core->plugin, w, h)) { width = w; height = h; }
        }
        show(width, height);
    }
    // Follows the editor on and off the screen.
    void follow() {
        auto* peer = getPeer();
        if (attachedTo != nullptr && (peer == nullptr || peer->getNativeHandle() != attachedTo)) detach();
        if (peer != nullptr && attachedTo == nullptr && isShowing()) attach(*peer);
        if (attachedTo != nullptr) surface.setVisible(isShowing());
        place();
    }
    void attach(juce::ComponentPeer& peer) {
        if (!core->guiCreated && !core->createEmbeddedGui()) { note.setVisible(true); return; }
        const auto* gui = core->extension<clap_plugin_gui_t>(CLAP_EXT_GUI);
        if (gui == nullptr) return;
       #if !JUCE_MAC
        if (gui->set_scale != nullptr) gui->set_scale(core->plugin, scale());
       #endif
        takePluginSize();
        attachedTo = peer.getNativeHandle();
        surface.addToDesktop(0, attachedTo);
        surface.setVisible(true);
        place();
        clap_window_t window{};
        window.api = Core::guiApi();
       #if JUCE_WINDOWS
        window.win32 = surface.getWindowHandle();
       #elif JUCE_MAC
        window.cocoa = surface.getWindowHandle();
       #else
        window.x11 = static_cast<clap_xwnd>(reinterpret_cast<uintptr_t>(surface.getWindowHandle()));
       #endif
        const bool parented = gui->set_parent(core->plugin, &window) && gui->show(core->plugin);
        core->guiShown = parented;
        note.setVisible(!parented);
        if (!parented) surface.setVisible(false);
    }
    void detach() {
        core->destroyGui();
        surface.removeFromDesktop();
        attachedTo = nullptr;
    }
    void place() {
        if (attachedTo == nullptr) return;
        if (const auto* peer = getPeer()) surface.setBounds(peer->getAreaCoveredBy(*this));
    }
    void timerCallback() override {
        if (core->guiLost) core->destroyGui();
        if (core->resizeRequested.exchange(false)) show(core->requestedWidth, core->requestedHeight);
    }

    std::shared_ptr<Core> core;
    juce::Label note;
    Surface surface;
    void* attachedTo{};
    bool sizing{false};
    std::unique_ptr<Watcher> watcher;
};

class Instance final : public juce::AudioPluginInstance, private juce::Timer {
public:
    // Builds the plugin, or returns null with the reason in `error`.
    static std::unique_ptr<Instance> create(const juce::PluginDescription& description, juce::String& error) {
        const juce::File file(description.fileOrIdentifier);
        auto library = Library::open(file, error);
        if (library == nullptr) return {};
        const auto* factory = library->factory();
        if (factory == nullptr || factory->get_plugin_count == nullptr || factory->create_plugin == nullptr) {
            error = "The library offers no plugin factory.";
            return {};
        }
        const clap_plugin_descriptor_t* chosen = nullptr;
        for (uint32_t i = 0; i < factory->get_plugin_count(factory); ++i) {
            const auto* d = factory->get_plugin_descriptor(factory, i);
            if (d != nullptr && d->id != nullptr && idHash(d->id) == description.uniqueId) { chosen = d; break; }
        }
        if (chosen == nullptr) { error = "The plugin is no longer in this file."; return {}; }
        const bool instrument = hasFeature(chosen, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        if (!instrument && !hasFeature(chosen, CLAP_PLUGIN_FEATURE_AUDIO_EFFECT)) {
            error = "Alien Studio hosts CLAP audio effects and instruments; this is neither.";
            return {};
        }
        auto core = std::make_shared<Core>();
        core->library = library;
        core->plugin = factory->create_plugin(factory, &core->host, chosen->id);
        if (core->plugin == nullptr) { error = "The plugin could not be created."; return {}; }
        if (core->plugin->init == nullptr || !core->plugin->init(core->plugin)) {
            // init failed: the plugin is destroyed without deactivate or stop; Core's destructor does exactly that.
            error = "The plugin failed to initialise.";
            return {};
        }
        int inputs = instrument ? 0 : 2, outputs = 2;
        if (const auto* ports = core->extension<clap_plugin_audio_ports_t>(CLAP_EXT_AUDIO_PORTS)) {
            clap_audio_port_info_t info{};
            const bool hasIn = ports->count(core->plugin, true) > 0 && ports->get(core->plugin, 0, true, &info);
            if (instrument) inputs = 0;   // an instrument's audio input (a side-chain, say) is not fed
            else if (hasIn) inputs = static_cast<int>(info.channel_count);
            else { error = "The plugin has no audio input."; return {}; }
            info = {};
            if (ports->count(core->plugin, false) > 0 && ports->get(core->plugin, 0, false, &info)) outputs = static_cast<int>(info.channel_count);
            else { error = "The plugin has no audio output."; return {}; }
        }
        if (inputs < (instrument ? 0 : 1) || inputs > 2 || outputs < 1 || outputs > 2) {
            error = instrument ? "Alien Studio hosts CLAP instruments with a mono or stereo output."
                               : "Alien Studio hosts CLAP effects with a mono or stereo input and output.";
            return {};
        }
        NotePort notes;
        if (instrument) {
            if (!readNotePort(*core, notes)) { error = "The instrument has no note input."; return {}; }
        }
        return std::unique_ptr<Instance>(new Instance(std::move(core), description, inputs, outputs, instrument, notes));
    }

    ~Instance() override {
        stopTimer();
        for (auto* p : params) endGesture(*p);
    }

    const juce::String getName() const override { return description.name; }
    void fillInPluginDescription(juce::PluginDescription& d) const override { d = description; }
    // REQ-30: the plugin's own id, which the description keeps only as a hash.
    juce::String pluginId() const {
        return core != nullptr && core->plugin != nullptr && core->plugin->desc != nullptr
            ? juce::String::fromUTF8(core->plugin->desc->id) : juce::String();
    }
    bool acceptsMidi() const override { return isInstrument; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override {
        if (const auto* tail = core->extension<clap_plugin_tail_t>(CLAP_EXT_TAIL))
            if (tail->get != nullptr && currentRate > 0.0) {
                const auto samples = tail->get(core->plugin);
                return samples == UINT32_MAX ? 1.0e9 : samples / currentRate;
            }
        return 0.0;
    }
    bool hasEditor() const override { return core->embeddedGuiSupported() || core->floatingGuiSupported(); }
    juce::AudioProcessorEditor* createEditor() override {
        if (core->embeddedGuiSupported()) return new EmbeddedEditor(*this, core);
        return core->floatingGuiSupported() ? new Editor(*this, core) : nullptr;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannels() == inputChannels && layout.getMainOutputChannels() == outputChannels;
    }

    void prepareToPlay(double sampleRate, int maximumBlockSize) override {
        releaseResources();
        currentRate = sampleRate;
        const auto* plugin = core->plugin;
        const auto frames = static_cast<uint32_t>(juce::jmax(1, maximumBlockSize));
        if (plugin->activate == nullptr || !plugin->activate(plugin, sampleRate, 1, frames)) {
            DBG("CLAP: activate failed");
            return;
        }
        core->active = true;
        if (plugin->start_processing != nullptr && plugin->start_processing(plugin)) core->processing = true;
        if (const auto* latency = core->extension<clap_plugin_latency_t>(CLAP_EXT_LATENCY))
            if (latency->get != nullptr) setLatencySamples(static_cast<int>(latency->get(plugin)));
        scratch.setSize(inputChannels, static_cast<int>(frames), false, false, true);
        events.reserve(params.size() + maxNoteEvents + releaseRoom);
        held.fill(0);
    }

    void releaseResources() override {
        const auto* plugin = core->plugin;
        if (core->processing && plugin->stop_processing != nullptr) plugin->stop_processing(plugin);
        core->processing = false;
        if (core->active && plugin->deactivate != nullptr) plugin->deactivate(plugin);
        core->active = false;
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        const int frames = buffer.getNumSamples();
        if (!core->active || !core->processing || frames > scratch.getNumSamples() || buffer.getNumChannels() < juce::jmax(inputChannels, outputChannels)) {
            if (isInstrument) buffer.clear();   // an instrument that is not running makes no sound
            return;   // an effect that is not prepared passes the audio through untouched
        }
        // The plugin reads a copy of the input and writes the host buffer: no in-place assumption.
        for (int c = 0; c < inputChannels; ++c) scratch.copyFrom(c, 0, buffer, juce::jmin(c, buffer.getNumChannels() - 1), 0, frames);
        float* inPointers[2] = {inputChannels > 0 ? scratch.getWritePointer(0) : nullptr, inputChannels > 1 ? scratch.getWritePointer(1) : nullptr};
        float* outPointers[2] = {buffer.getWritePointer(0), outputChannels > 1 ? buffer.getWritePointer(1) : nullptr};
        for (int c = outputChannels; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, frames);
        if (isInstrument) buffer.clear();   // a plugin that writes only some frames still leaves silence elsewhere

        events.clear();
        for (auto* p : params) {
            if (!p->takeDirty()) continue;
            Event e{};
            e.param.header.size = sizeof e.param;
            e.param.header.time = 0;
            e.param.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            e.param.header.type = CLAP_EVENT_PARAM_VALUE;
            e.param.header.flags = 0;
            e.param.param_id = p->clapId();
            e.param.note_id = -1; e.param.port_index = -1; e.param.channel = -1; e.param.key = -1;
            e.param.value = p->plainValue();
            events.push_back(e);   // reserved for every parameter: no allocation
        }
        if (isInstrument) addNoteEvents(midi, frames);
        clap_input_events_t in{};
        in.ctx = &events;
        in.size = [](const clap_input_events_t* l) { return static_cast<uint32_t>(static_cast<std::vector<Event>*>(l->ctx)->size()); };
        in.get = [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* {
            auto& v = *static_cast<std::vector<Event>*>(l->ctx);
            return i < v.size() ? &v[i].header : nullptr;
        };
        clap_output_events_t out{};
        out.ctx = this;
        out.try_push = [](const clap_output_events_t* l, const clap_event_header_t* event) {
            if (event != nullptr) static_cast<Instance*>(l->ctx)->takeOutput(*event);
            return true;   // note and other output is not used
        };

        clap_audio_buffer_t inBuffer{};
        inBuffer.data32 = inPointers;
        inBuffer.channel_count = static_cast<uint32_t>(inputChannels);
        clap_audio_buffer_t outBuffer{};
        outBuffer.data32 = outPointers;
        outBuffer.channel_count = static_cast<uint32_t>(outputChannels);

        clap_process_t process{};
        process.steady_time = steadyTime;
        process.frames_count = static_cast<uint32_t>(frames);
        process.audio_inputs = inputChannels > 0 ? &inBuffer : nullptr;
        process.audio_outputs = &outBuffer;
        process.audio_inputs_count = inputChannels > 0 ? 1 : 0;
        process.audio_outputs_count = 1;
        process.in_events = &in;
        process.out_events = &out;
        clap_event_transport_t transport{};
        process.transport = readTransport(transport) ? &transport : nullptr;
        const auto status = core->plugin->process(core->plugin, &process);
        steadyTime += frames;
        if (status == CLAP_PROCESS_ERROR) buffer.clear();
        if (isInstrument) midi.clear();   // the instrument consumed the block's MIDI, as a VST3 instrument does
    }

    void getStateInformation(juce::MemoryBlock& destination) override {
        destination.reset();
        const auto* state = core->extension<clap_plugin_state_t>(CLAP_EXT_STATE);
        if (state == nullptr || state->save == nullptr) return;
        clap_ostream_t stream{};
        stream.ctx = &destination;
        stream.write = [](const clap_ostream_t* s, const void* data, uint64_t size) -> int64_t {
            static_cast<juce::MemoryBlock*>(s->ctx)->append(data, static_cast<size_t>(size));
            return static_cast<int64_t>(size);
        };
        if (!state->save(core->plugin, &stream)) destination.reset();
    }

    void setStateInformation(const void* data, int sizeInBytes) override {
        const auto* state = core->extension<clap_plugin_state_t>(CLAP_EXT_STATE);
        if (state == nullptr || state->load == nullptr || sizeInBytes <= 0) return;
        struct Source { const char* data; size_t size; size_t position; } source{static_cast<const char*>(data), static_cast<size_t>(sizeInBytes), 0};
        clap_istream_t stream{};
        stream.ctx = &source;
        stream.read = [](const clap_istream_t* s, void* out, uint64_t size) -> int64_t {
            auto& src = *static_cast<Source*>(s->ctx);
            const auto n = juce::jmin(static_cast<size_t>(size), src.size - src.position);
            if (n > 0) std::memcpy(out, src.data + src.position, n);
            src.position += n;
            return static_cast<int64_t>(n);
        };
        if (!state->load(core->plugin, &stream)) return;
        // The plugin now holds new values: read them back so the JUCE parameters agree (without queueing them as changes).
        const auto* ext = core->extension<clap_plugin_params_t>(CLAP_EXT_PARAMS);
        if (ext == nullptr || ext->get_value == nullptr) return;
        for (auto* p : params) {
            double plain = 0.0;
            if (ext->get_value(core->plugin, p->clapId(), &plain)) p->followPlugin(plain);
        }
    }

private:
    // Most events a block can carry besides parameter changes; a burst beyond it drops the excess notes and controllers.
    static constexpr size_t maxNoteEvents = 2048;
    // Room kept on top of that for releases only (one for every key of every channel). A release that still does not fit
    // is sent at the start of the next block.
    static constexpr size_t releaseRoom = 16 * 128;
    enum KeyState : uint8_t { keyUp, keyDown, releaseWaiting };

    // What the plugin reported from the audio thread, for the message thread to pass on.
    struct Report {
        enum Kind : uint8_t { value, gestureBegin, gestureEnd };
        int parameter{};
        float normalised{};
        Kind kind{value};
    };
    static constexpr int reportRoom = 1024;

    // The host's playhead as the CLAP transport. False without one: the plugin then runs free.
    bool readTransport(clap_event_transport_t& t) const {
        auto* head = getPlayHead();
        if (head == nullptr) return false;
        const auto position = head->getPosition();
        if (!position.hasValue()) return false;
        const auto beats = [](double v) { return static_cast<clap_beattime>(std::llround(v * static_cast<double>(CLAP_BEATTIME_FACTOR))); };
        const auto time = [](double v) { return static_cast<clap_sectime>(std::llround(v * static_cast<double>(CLAP_SECTIME_FACTOR))); };
        t.header.size = sizeof t;
        t.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        t.header.type = CLAP_EVENT_TRANSPORT;
        const auto bpm = position->getBpm();
        const auto ppq = position->getPpqPosition();
        const auto seconds = position->getTimeInSeconds();
        if (bpm.hasValue()) { t.flags |= CLAP_TRANSPORT_HAS_TEMPO; t.tempo = *bpm; }
        if (ppq.hasValue()) { t.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE; t.song_pos_beats = beats(*ppq); }
        if (seconds.hasValue()) { t.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE; t.song_pos_seconds = time(*seconds); }
        if (const auto meter = position->getTimeSignature()) {
            t.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            t.tsig_num = static_cast<uint16_t>(meter->numerator);
            t.tsig_denom = static_cast<uint16_t>(meter->denominator);
        }
        if (const auto bar = position->getPpqPositionOfLastBarStart()) t.bar_start = beats(*bar);
        if (const auto number = position->getBarCount()) t.bar_number = static_cast<int32_t>(*number);
        if (position->getIsPlaying()) t.flags |= CLAP_TRANSPORT_IS_PLAYING;
        if (position->getIsRecording()) t.flags |= CLAP_TRANSPORT_IS_RECORDING;
        if (const auto loop = position->getLoopPoints(); loop.hasValue() && position->getIsLooping()) {
            t.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
            t.loop_start_beats = beats(loop->ppqStart);
            t.loop_end_beats = beats(loop->ppqEnd);
            // The playhead gives the loop in beats only; seconds are counted from here at this tempo.
            if (seconds.hasValue() && ppq.hasValue() && bpm.hasValue() && *bpm > 0.0) {
                t.loop_start_seconds = time(*seconds + (loop->ppqStart - *ppq) * 60.0 / *bpm);
                t.loop_end_seconds = time(*seconds + (loop->ppqEnd - *ppq) * 60.0 / *bpm);
            }
        }
        return true;
    }

    // Audio thread: no allocation, no lock, no listener.
    void takeOutput(const clap_event_header_t& event) noexcept {
        if (event.space_id != CLAP_CORE_EVENT_SPACE_ID) return;
        Report report;
        clap_id id{};
        double plain = 0.0;
        if (event.type == CLAP_EVENT_PARAM_VALUE && event.size >= sizeof(clap_event_param_value_t)) {
            const auto& e = reinterpret_cast<const clap_event_param_value_t&>(event);
            id = e.param_id; plain = e.value;
        } else if ((event.type == CLAP_EVENT_PARAM_GESTURE_BEGIN || event.type == CLAP_EVENT_PARAM_GESTURE_END)
                   && event.size >= sizeof(clap_event_param_gesture_t)) {
            id = reinterpret_cast<const clap_event_param_gesture_t&>(event).param_id;
            report.kind = event.type == CLAP_EVENT_PARAM_GESTURE_BEGIN ? Report::gestureBegin : Report::gestureEnd;
        } else return;
        const auto found = std::lower_bound(byId.begin(), byId.end(), id, [](const auto& entry, clap_id wanted) { return entry.first < wanted; });
        if (found == byId.end() || found->first != id) return;
        report.parameter = found->second;
        auto& param = *params[static_cast<size_t>(report.parameter)];
        if (report.kind == Report::value) {
            if (param.isDirty() || !param.followPlugin(plain)) return;
            report.normalised = param.getValue();
        }
        const auto write = reportFifo.write(1);
        if (write.blockSize1 > 0) reports[static_cast<size_t>(write.startIndex1)] = report;
        else { missed[static_cast<size_t>(report.parameter)].store(true); anyMissed.store(true); }
    }

    // Message thread.
    static void endGesture(Param& p) {
        if (p.inGesture) { p.inGesture = false; p.endChangeGesture(); }
    }
    void timerCallback() override {
        for (int waiting = reportFifo.getNumReady(); waiting > 0; --waiting) {
            Report report;
            {
                const auto read = reportFifo.read(1);
                if (read.blockSize1 == 0) break;
                report = reports[static_cast<size_t>(read.startIndex1)];
            }
            auto& param = *params[static_cast<size_t>(report.parameter)];
            if (report.kind == Report::value) param.sendValueChangedMessageToListeners(report.normalised);
            else if (report.kind == Report::gestureEnd) endGesture(param);
            else if (!param.inGesture) { param.inGesture = true; param.beginChangeGesture(); }
        }
        // More than the queue holds: pass on where each parameter ended up, and close its gesture (its end may be lost).
        if (!anyMissed.exchange(false)) return;
        for (size_t i = 0; i < params.size(); ++i) {
            if (!missed[i].exchange(false)) continue;
            params[i]->sendValueChangedMessageToListeners(params[i]->getValue());
            endGesture(*params[i]);
        }
    }

    static BusesProperties busesFor(int inputs, int outputs) {
        BusesProperties buses;
        if (inputs > 0) buses = buses.withInput("Input", inputs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(), true);
        return buses.withOutput("Output", outputs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(), true);
    }

    // False when there is no room. Never grows the vector on the audio thread.
    bool push(const Event& e, bool release = false) {
        if (events.size() >= params.size() + maxNoteEvents + (release ? releaseRoom : 0)) return false;
        events.push_back(e);
        return true;
    }

    bool pushNote(uint16_t type, int sample, int channel, int key, double velocity) {
        Event e{};
        e.note.header.size = sizeof e.note;
        e.note.header.time = static_cast<uint32_t>(sample);
        e.note.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        e.note.header.type = type;
        e.note.header.flags = 0;
        e.note.note_id = -1;
        e.note.port_index = 0;
        e.note.channel = static_cast<int16_t>(channel);
        e.note.key = static_cast<int16_t>(key);
        e.note.velocity = velocity;
        return push(e, type == CLAP_EVENT_NOTE_OFF);
    }

    bool pushMidi(const juce::MidiMessage& m, int sample, bool release = false) {
        if (m.getRawDataSize() > 3) return false;   // sysex does not fit a CLAP MIDI event
        Event e{};
        e.midi.header.size = sizeof e.midi;
        e.midi.header.time = static_cast<uint32_t>(sample);
        e.midi.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        e.midi.header.type = CLAP_EVENT_MIDI;
        e.midi.header.flags = 0;
        e.midi.port_index = 0;
        const auto* raw = m.getRawData();
        for (int i = 0; i < m.getRawDataSize(); ++i) e.midi.data[i] = raw[i];
        return push(e, release);
    }

    // Releases a held key. It stays held until the release is accepted.
    void releaseKey(size_t index, int at) {
        const int channel = static_cast<int>(index / 128), key = static_cast<int>(index % 128);
        const bool sent = notePort.clapDialect ? pushNote(CLAP_EVENT_NOTE_OFF, at, channel, key, 0.0)
                                               : pushMidi(juce::MidiMessage::noteOff(channel + 1, key), at, true);
        held[index] = sent ? keyUp : releaseWaiting;
    }

    // The block's MIDI as CLAP events, in time order at their sample offsets.
    void addNoteEvents(const juce::MidiBuffer& midi, int frames) {
        for (size_t i = 0; i < held.size(); ++i)
            if (held[i] == releaseWaiting) releaseKey(i, 0);   // what did not fit the last block
        for (const auto meta : midi) {
            const auto m = meta.getMessage();
            const int at = juce::jlimit(0, juce::jmax(0, frames - 1), meta.samplePosition);
            if (m.isNoteOn() || m.isNoteOff()) {
                const auto index = static_cast<size_t>((m.getChannel() - 1) * 128 + m.getNoteNumber());
                const bool sent = notePort.clapDialect
                    ? pushNote(m.isNoteOn() ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF, at, m.getChannel() - 1, m.getNoteNumber(), m.getFloatVelocity())
                    : pushMidi(m, at, m.isNoteOff());
                if (m.isNoteOn()) { if (sent) held[index] = keyDown; }
                else if (sent) held[index] = keyUp;
                else if (held[index] == keyDown) held[index] = releaseWaiting;
            } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
                if (notePort.clapDialect) {
                    // The CLAP dialect has no all-notes-off: release what is held, so a stop never leaves a stuck note.
                    for (size_t i = 0; i < held.size(); ++i)
                        if (held[i] != keyUp) releaseKey(i, at);
                } else {
                    const bool sent = pushMidi(m, at, true);
                    const auto first = static_cast<size_t>((m.getChannel() - 1) * 128);
                    for (size_t i = first; i < first + 128; ++i)
                        if (held[i] != keyUp) held[i] = sent ? keyUp : releaseWaiting;
                }
            } else if (notePort.midiDialect) {
                pushMidi(m, at);   // controllers, bend, aftertouch: only a plugin that takes MIDI gets them
            }
        }
    }

    Instance(std::shared_ptr<Core> c, juce::PluginDescription d, int inputs, int outputs, bool instrumentMode, NotePort port)
        : juce::AudioPluginInstance(busesFor(inputs, outputs)),
          core(std::move(c)), description(std::move(d)), inputChannels(inputs), outputChannels(outputs), isInstrument(instrumentMode), notePort(port) {
        description.numInputChannels = inputs;
        description.numOutputChannels = outputs;
        if (const auto* ext = core->extension<clap_plugin_params_t>(CLAP_EXT_PARAMS)) {
            if (ext->count != nullptr && ext->get_info != nullptr) {
                for (uint32_t i = 0, n = ext->count(core->plugin); i < n; ++i) {
                    clap_param_info_t info{};
                    if (!ext->get_info(core->plugin, i, &info)) continue;
                    if ((info.flags & (CLAP_PARAM_IS_HIDDEN | CLAP_PARAM_IS_READONLY)) != 0) continue;
                    auto* param = new Param(core, info);
                    byId.emplace_back(info.id, static_cast<int>(params.size()));
                    params.push_back(param);
                    juce::AudioProcessor::addParameter(param);   // the processor owns it (AudioPluginInstance hides its own overload)
                }
            }
        }
        if (!params.empty()) {
            std::sort(byId.begin(), byId.end());
            missed = std::make_unique<std::atomic<bool>[]>(params.size());
            startTimerHz(30);
        }
    }

    std::shared_ptr<Core> core;
    juce::PluginDescription description;
    int inputChannels, outputChannels;
    double currentRate{0.0};
    int64_t steadyTime{0};
    juce::AudioBuffer<float> scratch;
    std::vector<Param*> params;
    std::vector<Event> events;
    std::vector<std::pair<clap_id, int>> byId;   // sorted: the plugin's parameter ids to `params` positions
    juce::AbstractFifo reportFifo{reportRoom};
    std::array<Report, reportRoom> reports{};
    std::unique_ptr<std::atomic<bool>[]> missed;
    std::atomic<bool> anyMissed{false};
    bool isInstrument;
    NotePort notePort;
    std::array<uint8_t, 16 * 128> held{};   // per channel and key: KeyState as the plugin has been told
};

class PluginFormat final : public juce::AudioPluginFormat {
public:
    juce::String getName() const override { return formatName; }

    void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>& results, const juce::String& fileOrIdentifier) override {
        if (!fileMightContainThisPluginType(fileOrIdentifier)) return;
        const juce::File file(fileOrIdentifier);
        juce::String error;
        auto library = Library::open(file, error);
        if (library == nullptr) return;
        const auto* factory = library->factory();
        if (factory == nullptr || factory->get_plugin_count == nullptr || factory->get_plugin_descriptor == nullptr) return;
        for (uint32_t i = 0, n = factory->get_plugin_count(factory); i < n; ++i) {
            const auto* d = factory->get_plugin_descriptor(factory, i);
            // Effects and instruments; a note effect or analyser would be listed and then refuse to load.
            if (d == nullptr || d->id == nullptr || (!hasFeature(d, CLAP_PLUGIN_FEATURE_AUDIO_EFFECT) && !hasFeature(d, CLAP_PLUGIN_FEATURE_INSTRUMENT))) continue;
            results.add(new juce::PluginDescription(describe(d, file)));
        }
    }

    bool fileMightContainThisPluginType(const juce::String& fileOrIdentifier) override {
        const juce::File file(fileOrIdentifier);
        return file.hasFileExtension("clap") && file.exists();
    }
    juce::String getNameOfPluginFromIdentifier(const juce::String& fileOrIdentifier) override {
        return juce::File(fileOrIdentifier).getFileNameWithoutExtension();
    }
    bool pluginNeedsRescanning(const juce::PluginDescription& d) override {
        return juce::File(d.fileOrIdentifier).getLastModificationTime() != d.lastFileModTime;
    }
    bool doesPluginStillExist(const juce::PluginDescription& d) override { return juce::File(d.fileOrIdentifier).exists(); }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }

    juce::StringArray searchPathsForPlugins(const juce::FileSearchPath& directories, bool recursive, bool) override {
        juce::StringArray found;
        for (int i = 0; i < directories.getNumPaths(); ++i) {
            const auto root = directories[i];
            // A Mac bundle is a folder named *.clap; elsewhere a .clap is a file.
            for (const auto& f : root.findChildFiles(juce::File::findFilesAndDirectories, recursive, "*.clap")) found.add(f.getFullPathName());
        }
        return found;
    }
    juce::FileSearchPath getDefaultLocationsToSearch() override {
        juce::FileSearchPath paths;
       #if JUCE_WINDOWS
        paths.add(juce::File(juce::SystemStats::getEnvironmentVariable("CommonProgramFiles", "C:\\Program Files\\Common Files")).getChildFile("CLAP"));
        const auto local = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {});
        if (local.isNotEmpty()) paths.add(juce::File(local).getChildFile("Programs").getChildFile("Common").getChildFile("CLAP"));
       #elif JUCE_MAC
        paths.add(juce::File("/Library/Audio/Plug-Ins/CLAP"));
        paths.add(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Plug-Ins/CLAP"));
       #else
        paths.add(juce::File("/usr/lib/clap"));
        paths.add(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".clap"));
       #endif
        return paths;
    }
    bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&) const override { return false; }

protected:
    void createPluginInstance(const juce::PluginDescription& description, double, int, PluginCreationCallback callback) override {
        juce::String error;
        auto instance = Instance::create(description, error);
        if (instance == nullptr) { callback(nullptr, error.isNotEmpty() ? error : juce::String("Could not load the CLAP plugin")); return; }
        callback(std::move(instance), {});
    }
};

} // namespace alien::clap
