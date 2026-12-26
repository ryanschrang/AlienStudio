#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../AudioClipImport.h"
#include "../AudioImportFormats.h"
#include "../CommandEngine.h"
#include "../MasteringChain.h"
#include "../MasteringSettings.h"
#include "../PluginPanel.h"
#include "../ProjectController.h"
#include "../ReferenceTrack.h"
#include "../SpectrumAnalyser.h"
#include "../ToneEngine.h"
#include "../WavExport.h"
#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace alien {

// UISCALE-08: mastering on the Master FX page, moved out of MainComponent.h (T2-03, FINISH-02): the mastering chain
// menu, the mastering assistant, the project's mastering settings, the reference track (read, measured, level-matched
// and handed to the engine) and the Master spectrum's part of the main timer.
// The export that the assistant listens to stays with the main window: it is asked for through the Host and its
// result comes back to finishMasteringAnalysis.
class MasteringCoordinator final {
public:
    struct Host {
        std::function<bool()> projectBusy;                         // a save, import or export is running
        std::function<void(const juce::File&)> exportForAnalysis;  // render the Song without Master FX, then call finishMasteringAnalysis
        std::function<void()> capturePlugins;                      // the plug-ins' live state goes into the project (before an Undo step)
        std::function<void()> restorePlugins;                      // the running plug-ins follow the project again
        std::function<void(const juce::String&)> songStatus;       // the Song view's status line
        std::function<double()> deviceRate;                        // the audio device's sample rate
    };

    MasteringCoordinator(ToneEngine& toneEngine, ProjectController& projectController, PluginPanel& panel, juce::ThreadPool& workPool)
        : engine(toneEngine), controller(projectController), pluginPanel(panel), audioWorkPool(workPool) {}
    ~MasteringCoordinator() { masterReference.clear(); }

    Host host;

    // The Master FX page's mastering and reference controls call in here.
    void wire() {
        pluginPanel.onMasteringChain = [this] { addMasteringChain(); };
        pluginPanel.onMasteringAssistant = [this] { analyseAndMaster(); };
        pluginPanel.onResetLoudness = [this] { engine.masterLoudness.requestReset(); mixSpectrumAverage.clear(); };
        pluginPanel.spectrumView().onResetMixAverage = [this] { mixSpectrumAverage.clear(); };
        pluginPanel.onReferenceMenu = [this] { showReferenceMenu(); };
        pluginPanel.onMasteringTargetChanged = [this] { if (referenceAudio) publishReference(); };
        pluginPanel.onMasteringSettingsChanged = [this](const alien::mastering::Settings& s) { commitMasteringSettings(s); };
        pluginPanel.onReferenceListen = [this](bool on) {
            // Switching to the reference matches it to the mix as measured so far.
            if (on && referenceAudio != nullptr) publishReference();
            engine.referenceListening.store(on && referenceAudio != nullptr);
            updateReferenceControls();
        };
    }

    // T2-03: the Master spectrum, only while Master FX is on screen (the FFT runs here, not in the audio callback).
    void tickSpectrum() {
        if (!pluginPanel.showsMaster()) return;
        spectrumSamples.resize(alien::spectrum::fftSize);
        if (engine.masterSpectrum.latest(spectrumSamples.data(), alien::spectrum::fftSize))
        {
            const auto frame = alien::spectrum::analyse(spectrumSamples.data(), host.deviceRate());
            pluginPanel.spectrumView().setSpectrum(frame);
            // The mix's long-term balance: only while the mix itself plays and is not silent.
            const bool sounding = std::any_of(frame.db.begin(), frame.db.end(), [](float db) { return db > -100.0f; });
            if (engine.playing.load() && !engine.referenceListening.load() && sounding) mixSpectrumAverage.add(frame);
            pluginPanel.spectrumView().setAverages(mixSpectrumAverage.empty() ? alien::spectrum::Bands{} : mixSpectrumAverage.result(),
                referenceAudio && !referenceSpectrum.db.empty()
                    ? alien::spectrum::shifted(referenceSpectrum, juce::Decibels::gainToDecibels(referenceGain())) : alien::spectrum::Bands{});
        }
    }
    bool referenceLoaded() const noexcept { return referenceAudio != nullptr; }

    // T2-03, FINISH-02: the mastering assistant. It renders the Song without Master FX, then sets the chain from what
    // it measured (finishMasteringAnalysis). Refused up front when the chain would not fit.
    void analyseAndMaster() {
        if(projectBusy() || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        if(const auto why=alien::mastering::assistantRefusal(controller.document());why.isNotEmpty()){pluginPanel.setStatus(why);return;}
        if(controller.document().mastering.target==alien::mastering::Settings::referenceTrackTarget&&!referenceAudio){
            pluginPanel.setStatus("The reference track is not loaded. Load it from Reference..., or choose another target.");return;
        }
        const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("Alien Studio mastering analysis",".wav",false);
        masteringTarget=pluginPanel.masteringAnalysisTarget();   // the target as chosen when the analysis began
        masteringStrength=pluginPanel.assistantStrength(); masteringCharacter=pluginPanel.assistantCharacter();
        pluginPanel.setStatus("Listening to the mix before Master FX...");
        host.exportForAnalysis(file);
    }
    alien::mastering::Target masteringTarget=alien::mastering::targets.front();   // T2-03: the assistant target for the analysis in progress
    alien::mastering::Strength masteringStrength=alien::mastering::strengths[alien::mastering::defaultStrength];
    alien::mastering::ChainPreset masteringCharacter=alien::mastering::chainPresets.front();
    // T2-03: the mastering reference: the decoded file and its measured loudness. The project saves its path and how its
    // level is matched.
    juce::String referenceRequestedPath;   // the project's reference path this session has already tried to read
    std::shared_ptr<const alien::SessionAudioClip> referenceAudio;
    std::optional<double> referenceLufs;
    juce::String referenceName;
    alien::reference::Match referenceMatch=alien::reference::Match::mix;
    std::vector<float> spectrumSamples;   // T2-03: the latest Master samples for the spectrum (message thread)
    alien::spectrum::Average mixSpectrumAverage;   // the mix's tonal balance since the last Reset
    alien::spectrum::Bands referenceSpectrum;      // the reference's average spectrum, measured when it loads
    std::unique_ptr<juce::FileChooser> referenceChooser;
    int referenceRequest=0;
    alien::reference::Matched referenceLevel() const {
        return alien::reference::chooseMatch(referenceMatch, referenceLufs, engine.masterLoudness.integrated(), pluginPanel.masteringAnalysisTarget().lufs);
    }
    float referenceGain() const { return referenceLevel().gain; }
    void publishReference() {
        auto audio=std::make_shared<alien::reference::Audio>();
        audio->clip=referenceAudio; audio->gain=referenceGain();
        engine.referenceMailbox.publish(std::move(audio));
        if(!referenceAudio) engine.referenceListening.store(false);
        updateReferenceControls();
    }
    void updateReferenceControls() {
        juce::String description;
        if(referenceAudio){
            description=referenceName+(referenceLufs?", "+juce::String(*referenceLufs,1)+" LUFS":juce::String(", silent"));
            const auto level=referenceLevel();
            if(level.basis==alien::reference::Match::asIs) description+=", played as it is";
            else {
                description+=", played "+juce::String(juce::Decibels::gainToDecibels(level.gain),1)+" dB to match "
                    +(level.basis==alien::reference::Match::mix?juce::String("your mix"):juce::String("the target"))+" ("+juce::String(level.toLufs,1)+" LUFS)";
                if(referenceMatch==alien::reference::Match::mix && level.basis!=alien::reference::Match::mix)
                    description+="; play the mix first to measure it";
            }
        }
        pluginPanel.setReference(referenceAudio!=nullptr,engine.referenceListening.load(),description);
    }
    void showReferenceMenu() {
        juce::PopupMenu menu;
        menu.addItem(1,referenceAudio?"Load another reference track...":"Load reference track...");
        using M=alien::reference::Match;
        menu.addSectionHeader("Reference level");
        menu.addItem(2,"Match my mix's loudness (measured on Master)",referenceAudio!=nullptr,referenceMatch==M::mix);
        menu.addItem(4,"Match the mastering target",referenceAudio!=nullptr,referenceMatch==M::target);
        menu.addItem(5,"Play it as it is",referenceAudio!=nullptr,referenceMatch==M::asIs);
        menu.addItem(3,"Remove reference",referenceAudio!=nullptr||controller.document().mastering.referencePath.isNotEmpty());
        juce::WeakReference<MasteringCoordinator> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.referenceButton()),[safe](int id){
            if(safe==nullptr)return;
            if(id==1)safe->chooseReference();
            else if(id==2||id==4||id==5){
                auto next=safe->controller.document().mastering;
                next.level=id==2?alien::reference::Match::mix:id==4?alien::reference::Match::target:alien::reference::Match::asIs;
                safe->commitMasteringSettings(next);
            }
            else if(id==3){
                auto next=safe->controller.document().mastering;
                next.referencePath.clear();
                if(next.target==alien::mastering::Settings::referenceTrackTarget)next.target=0;
                if(safe->commitMasteringSettings(next))safe->pluginPanel.setStatus("Reference removed.");
            }
        });
    }
    // One Undo step; the panel and the reference then follow the project.
    bool commitMasteringSettings(const alien::mastering::Settings& settings) {
        const auto result=alien::command::CommandEngine(controller).execute(alien::command::SetMasteringSettings{settings});
        showMasteringSettings();
        if(!result.ok)pluginPanel.setStatus("The mastering settings cannot be changed while the project is busy.");
        return result.ok;
    }
    // Shows the project's mastering settings, after a change, Undo or opening a project, and reads its reference track.
    void showMasteringSettings() {
        const auto& s=controller.document().mastering;
        pluginPanel.setMasteringSettings(s);
        const bool levelChanged=referenceMatch!=s.level;
        referenceMatch=s.level;
        if(s.referencePath!=referenceRequestedPath){
            referenceRequestedPath=s.referencePath;
            ++referenceRequest;   // a read still running is for another project or choice
            clearReference();
            if(s.referencePath.isEmpty())return;
            const juce::File file(s.referencePath);
            if(juce::File::isAbsolutePath(s.referencePath)&&file.existsAsFile())loadReference(file,false);
            else pluginPanel.setStatus("Reference track not found: "+s.referencePath);
        }
        else if(levelChanged&&referenceAudio)publishReference();
    }
    void clearReference() {
        referenceAudio.reset();referenceLufs.reset();referenceName.clear();
        pluginPanel.setReferenceTarget(std::nullopt);
        publishReference();
    }
    void chooseReference() {
        referenceChooser=std::make_unique<juce::FileChooser>("Load a reference track",juce::File{},alien::audio_import::wildcard);
        juce::WeakReference<MasteringCoordinator> safe(this);
        referenceChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe](const juce::FileChooser& chooser){
            const auto file=chooser.getResult();
            if(safe!=nullptr&&file!=juce::File{})safe->loadReference(file,true);
        });
    }
    // Decodes and measures the file on a worker thread; the engine gets it as one immutable snapshot. A file the user
    // chose is saved in the project once it has been read, so one that cannot be read leaves the project as it was.
    void loadReference(const juce::File& file,bool chosen) {
        juce::WeakReference<MasteringCoordinator> safe(this);
        const int request=++referenceRequest;
        pluginPanel.setStatus("Reading and measuring "+file.getFileName()+"...");
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,request,file,chosen]{
            auto decoded=alien::decodeSessionAudioClip(file,false);
            std::optional<double> lufs;
            alien::spectrum::Bands balance;
            std::optional<std::array<double,alien::SpectralBalance48k::count>> tonal;   // T2-03: for Match the reference track
            if(decoded.clip){
                lufs=alien::reference::loudness(*decoded.clip);
                tonal=alien::reference::balance(*decoded.clip);
                const auto& clip=*decoded.clip;
                balance=alien::spectrum::averageOf(clip.left.data(),clip.channels==2&&clip.right.size()==clip.left.size()?clip.right.data():nullptr,clip.left.size(),clip.sampleRate);
            }
            juce::MessageManager::callAsync([safe,request,file,chosen,decoded=std::move(decoded),lufs,balance=std::move(balance),tonal]()mutable{
                if(!safe||safe->referenceRequest!=request)return;
                if(!decoded.clip){safe->pluginPanel.setStatus("Reference not loaded: "+decoded.error);return;}
                if(chosen){
                    auto next=safe->controller.document().mastering;
                    next.referencePath=file.getFullPathName();
                    const auto previous=safe->referenceRequestedPath;
                    safe->referenceRequestedPath=next.referencePath;   // already read: do not read it again
                    if(!safe->commitMasteringSettings(next)){safe->referenceRequestedPath=previous;return;}
                }
                safe->referenceAudio=std::move(decoded.clip); safe->referenceLufs=lufs; safe->referenceName=file.getFileNameWithoutExtension();
                safe->referenceSpectrum=std::move(balance);
                safe->pluginPanel.setReferenceTarget(lufs&&tonal?std::optional(alien::mastering::referenceTarget(*lufs,*tonal)):std::nullopt);
                safe->publishReference();
                safe->pluginPanel.setStatus("Reference loaded. Play, then use Hear reference to switch between it and your mix.");
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(job));
    }

    void finishMasteringAnalysis(bool ok, const juce::String& error, const std::optional<alien::MasterExportLevels>& levels, const juce::String& pluginFailures) {
        const auto tell=[this](const juce::String& text){pluginPanel.setStatus(text);host.songStatus(text);};
        if(!ok){tell("Mastering analysis stopped: "+error);return;}
        if(pluginFailures.isNotEmpty()){tell("Mastering analysis not used: a plugin failed while rendering, so the mix it heard was incomplete: "+pluginFailures.trim().replace("\n"," "));return;}
        const auto& target=masteringTarget;
        const auto suggestion=levels?alien::mastering::suggest(*levels,target,masteringStrength):std::nullopt;
        if(!suggestion){tell("The Song is silent before Master FX, so there was nothing to analyse.");return;}
        const bool replacing=alien::mastering::hasAssistantChain(controller.document());
        const auto result=alien::mastering::add(controller,[this]{host.capturePlugins();},[this]{host.restorePlugins();},suggestion,masteringCharacter);
        tell(result.ok?alien::mastering::describe(*suggestion,target)+(replacing?" The earlier mastering chain was replaced; one Undo brings it back.":" One Undo removes the chain."):result.error);
    }
    // T2-03: EQ, compressor and limiter after what Master FX already holds, as one Undo step.
    void addMasteringChain() {
        if (projectBusy() || controller.isBusy()) {
            pluginPanel.setStatus("Wait for the save, import or export to finish.");
            return;
        }
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < alien::mastering::chainPresets.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, alien::mastering::chainPresets[i].name);
        const auto scope = controller.document().identityScope;
        juce::WeakReference<MasteringCoordinator> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.masteringChainButton()),
            [safe, scope](int selected) {
                if (!safe || selected <= 0 || selected > static_cast<int>(alien::mastering::chainPresets.size())) return;
                if (safe->controller.document().identityScope != scope) return;
                if (safe->projectBusy()) {
                    safe->pluginPanel.setStatus("Wait for the save, import or export to finish.");
                    return;
                }
                const auto& preset = alien::mastering::chainPresets[static_cast<std::size_t>(selected - 1)];
                auto* app = safe.get();
                const auto result = alien::mastering::add(app->controller,
                    [app] { app->host.capturePlugins(); },
                    [app] { app->host.restorePlugins(); }, std::nullopt, preset);
                app->pluginPanel.setStatus(result.ok
                    ? juce::String("Added the ") + preset.name + " mastering chain. One Undo removes it."
                    : result.error);
            });
    }

private:
    bool projectBusy() const { return host.projectBusy && host.projectBusy(); }

    ToneEngine& engine;
    ProjectController& controller;
    PluginPanel& pluginPanel;
    juce::ThreadPool& audioWorkPool;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MasteringCoordinator)
};

}  // namespace alien
