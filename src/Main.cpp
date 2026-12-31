#include <JuceHeader.h>
#include "MainComponent.h"
#include "PluginCheck.h"
#include "Branding.h"
#include "BuildInfo.h"
#include "AppearancePrefs.h"
#include "WindowChrome.h"

// Application entry point: startup splash, main window and lifetime.
class AlienStudioApp : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Alien Studio"; }
    const juce::String getApplicationVersion() override { return alien::build::version(); }
    void initialise(const juce::String& commandLine) override {
        auto args = juce::StringArray::fromTokens(commandLine, true);
        args.removeEmptyStrings();
        if (args.size() == 3 && alien::scan::isScanPluginArgument(args[0])) {
            setApplicationReturnValue(alien::scan::scanBundleInChild(args[1].unquoted(), juce::File(args[2].unquoted())));
            quit(); return;
        }
        // The safety check that runs before a plugin is loaded into a project: a separate process, so a plugin
        // that crashes or hangs while it is tried out cannot take the session down.
        if (args.size() == 5 && args[0] == "--check-vst3") {
            setApplicationReturnValue(alien::check::checkVst3InChild(juce::File(args[1].unquoted()), juce::File(args[2].unquoted()), args[3].unquoted() == "quick", args[4].unquoted() == "editor"));
            quit(); return;
        }
        const auto startupAppearance = alien::prefs::loadAppearance(alien::prefs::appearanceFile());
        alien::locale::setLanguage(startupAppearance.language);
        alien::ui::applyPalette(alien::prefs::resolveTheme(startupAppearance).palette);
        splash = std::make_unique<alien::branding::SplashWindow>(getApplicationVersion());
        splash->onClick = [this, alive = this->alive] { if (*alive) finishStartup(); };
        splash->setMilestone(1, 4, "Loading appearance and keymap", 0.25f);
        splash->showCentred();
        startedAt = juce::Time::getMillisecondCounter();
        // Let the splash paint before the (synchronous) main window construction.
        juce::Timer::callAfterDelay(45, [this, alive = this->alive] {
            if (*alive && splash != nullptr && window == nullptr)
                splash->setMilestone(2, 4, "Preparing 32-track real-time engine", 0.55f);
        });
        juce::Timer::callAfterDelay(90, [this, alive = this->alive] { if (*alive) createMainWindow(); });
    }
    void shutdown() override { *alive = false; splash.reset(); window.reset(); }

    // Closing the window, Alt+F4 or a system shutdown request: offer to save
    // unsaved changes first. The user can cancel.
    void systemRequestedQuit() override {
        if (window != nullptr)
            if (auto* content = dynamic_cast<MainComponent*>(window->getContentComponent())) {
                content->requestQuit([] { juce::JUCEApplication::quit(); });
                return;
            }
        quit();
    }
private:
    static constexpr juce::uint32 minimumSplashMs = 1600;

    void createMainWindow() {
        if (window != nullptr) return;
        if (splash != nullptr) splash->setMilestone(3, 4, "Opening audio and MIDI ports", 0.82f);
        window = std::make_unique<Window>(getApplicationName());
        // Keep it hidden behind the splash. JUCE's Linux peer can map the native
        // window while it is being sized, so hide the peer explicitly as well.
        window->setVisible(false);
        if (auto* peer = window->getPeer()) peer->setVisible(false);
        if (splash != nullptr) splash->setMilestone(4, 4, "Studio ready", 1.0f);
        const auto elapsed = juce::Time::getMillisecondCounter() - startedAt;
        const int remaining = elapsed >= minimumSplashMs ? 0 : static_cast<int>(minimumSplashMs - elapsed);
        juce::Timer::callAfterDelay(remaining, [this, alive = this->alive] { if (*alive) finishStartup(); });
    }

    void finishStartup() {
        if (window == nullptr || startupFinished) return;
        startupFinished = true;
        window->setVisible(true);
        window->toFront(true);
        window->restoreWorkspace();
        if (auto* content = dynamic_cast<MainComponent*>(window->getContentComponent())) content->startBackgroundWork();
        if (splash != nullptr) {
            splash->onDismissed = [this, alive = this->alive] { if (*alive) splash.reset(); };
            splash->dismiss();
        }
    }

    class Window : public juce::DocumentWindow {
    public:
        explicit Window(juce::String name) : juce::DocumentWindow(name, alien::ui::colours::window,
            juce::DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            alien::ui::applyBrandTitleBar(*this);
            setContentOwned(new MainComponent(), true);
            setResizable(true, true);
            setResizeLimits(alien::layout::mainLimits.minWidth, alien::layout::mainLimits.minHeight,
                            alien::layout::mainLimits.maxWidth, alien::layout::mainLimits.maxHeight);
            if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                centreWithSize(juce::jmin(getWidth(), display->userArea.getWidth() - 40),
                               juce::jmin(getHeight(), display->userArea.getHeight() - 40));
            else centreWithSize(getWidth(), getHeight());
           #if ! JUCE_WINDOWS
            // Windows takes the icon from the embedded ICO resource; elsewhere set it here.
            setIcon(alien::branding::artworkAtSize(256));
           #endif
            if (auto* content = dynamic_cast<MainComponent*>(getContentComponent())) {
                content->captureMainWindow = [this] { return geometry.capture(); };
                content->restoreMainWindow = [this](const alien::layout::WindowState& state) {
                    alien::layout::apply(*this, state, alien::layout::mainLimits);
                };
            }
            // Geometry can be restored while hidden; detached peers wait until
            // the startup splash finishes and the main window is visible.
            alien::layout::apply(*this, saved.mainWindow, alien::layout::mainLimits);
        }
        ~Window() override {
            // Capture before DocumentWindow destroys MainComponent and its
            // detached hosts. An interrupted startup must not overwrite preferences.
            if (restored) if (auto* content = dynamic_cast<MainComponent*>(getContentComponent())) content->saveWindowLayout(false);
        }
        void restoreWorkspace() {
            if (restored) return;
            restored = true;
            setFullScreen(saved.mainWindow.maximized);
            if (auto* content = dynamic_cast<MainComponent*>(getContentComponent())) content->restoreWindowLayout(saved);
        }
        // The native window can be recreated, so colour the title bar again when it appears.
        void visibilityChanged() override { DocumentWindow::visibilityChanged(); alien::ui::applyBrandTitleBar(*this); }
        void activeWindowStatusChanged() override {
            if (!isActiveWindow())
                if (auto* content = dynamic_cast<MainComponent*>(getContentComponent())) content->applicationWindowDeactivated();
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    private:
        alien::layout::Tracker geometry{*this};
        alien::layout::State saved = alien::layout::load(alien::layout::defaultFile());
        bool restored{};
    };
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::unique_ptr<Window> window;
    std::unique_ptr<alien::branding::SplashWindow> splash;
    juce::uint32 startedAt{};
    bool startupFinished{};
};
START_JUCE_APPLICATION(AlienStudioApp)
