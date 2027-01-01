#include "WavExport.h"
#include "RackSounds.h"
#include <cstdlib>
#include <iostream>
static void check(bool ok,const char* message) { if(!ok){std::cerr<<message<<'\n';std::exit(1);} }
static void require_(bool ok,const char* message) { check(ok,message); }
// The mailbox hands a 16 MiB snapshot to the audio thread as a pointer swap.
static std::shared_ptr<alien::ArrangementPlayback> songOfBars(int bars) {
    auto song=std::make_shared<alien::ArrangementPlayback>(); song->timeline.setLengthBars(bars); return song;
}
static void mailboxTests() {
    alien::ArrangementMailbox box;
    require_(box.consume()==nullptr,"nothing is delivered before the first publish");
    auto first=songOfBars(4); require_(first->timeline.placeBars(0,0,0,2),"place a region");
    const alien::ArrangementPlayback* firstAddress=first.get();
    require_(box.publish(std::shared_ptr<const alien::ArrangementPlayback>(first)),"publish a shared snapshot");
    first.reset();
    const auto* got=box.consume();
    require_(got==firstAddress && got->timeline.regions.size()==1,"the audio thread reads the published object itself, not a copy");
    require_(box.consume()==nullptr && box.current()==got,"a snapshot is delivered once and stays current");
    auto second=songOfBars(8);
    auto third=songOfBars(12);
    const alien::ArrangementPlayback* thirdAddress=third.get();
    require_(box.publish(std::shared_ptr<const alien::ArrangementPlayback>(second)) && box.publish(std::shared_ptr<const alien::ArrangementPlayback>(third)),"publish twice before consuming");
    require_(box.consume()==thirdAddress && box.consume()==nullptr,"only the newest snapshot is delivered");
    // The reader still holds the third snapshot; earlier ones must be released by publishing, never by the reader.
    std::weak_ptr<const alien::ArrangementPlayback> weakSecond=second;
    second.reset(); third.reset();
    require_(box.current()==thirdAddress,"reader's snapshot stays alive while it is current");
    for(int i=0;i<4;++i) { auto next=songOfBars(5+i); box.publish(std::shared_ptr<const alien::ArrangementPlayback>(next)); }
    require_(weakSecond.expired(),"superseded snapshots are freed by the publishing thread");
    // T1-04 D6: a snapshot the reader has left goes once the reader has begun a later block, not two publishes later.
    {
        alien::ArrangementMailbox retiring;
        auto older=songOfBars(4), newer=songOfBars(6);
        std::weak_ptr<const alien::ArrangementPlayback> weakOlder=older, weakNewer=newer;
        require_(retiring.publish(std::shared_ptr<const alien::ArrangementPlayback>(older)) && retiring.consume()==older.get(),"the reader takes the first snapshot");
        older.reset();
        require_(retiring.publish(std::shared_ptr<const alien::ArrangementPlayback>(newer)),"publish its replacement");
        newer.reset();
        require_(!weakOlder.expired(),"the snapshot being read is kept");
        require_(retiring.consume()!=nullptr && !weakOlder.expired(),"a snapshot the reader has just left is kept: its block may still read it");
        retiring.collect();
        require_(!weakOlder.expired(),"collecting before the reader's next block keeps it");
        require_(retiring.consume()==nullptr && retiring.collect()==0 && weakOlder.expired(),"after the reader's next block it is freed, with nothing else held");
        require_(!weakNewer.expired() && retiring.current()==weakNewer.lock().get(),"the current snapshot is never freed");
        // A publish that needs the left snapshot's slot before the reader's next block waits for that block too.
        auto third=songOfBars(8), fourth=songOfBars(10);
        std::weak_ptr<const alien::ArrangementPlayback> weakThird=third;
        retiring.publish(std::shared_ptr<const alien::ArrangementPlayback>(third)); third.reset();
        require_(retiring.consume()!=nullptr,"the reader moves to the third");
        retiring.publish(std::shared_ptr<const alien::ArrangementPlayback>(fourth)); fourth.reset();
        retiring.publish(std::shared_ptr<const alien::ArrangementPlayback>(songOfBars(12)));
        require_(!weakNewer.expired(),"a snapshot left in this block survives publishes that reuse its slot");
        require_(retiring.consume()!=nullptr && retiring.collect()<=1 && weakNewer.expired() && !weakThird.expired(),
                 "it goes once the reader begins its next block; the one it just left waits");
        retiring.consume(); retiring.collect();
        require_(weakThird.expired(),"and that one goes a block later");
    }
    auto invalid=songOfBars(5);
    alien::timeline::Region beyond; beyond.id=1; beyond.row=0; beyond.source=0; beyond.start=0; beyond.length=9*alien::timeline::ticksPerBar;
    invalid->timeline.regions.push_back(beyond);   // runs past the end of the song
    const auto count=box.publishedCount();
    require_(!box.publish(*invalid) && !box.publish(std::shared_ptr<const alien::ArrangementPlayback>{}) && box.publishedCount()==count,"invalid or empty snapshots are rejected");
}

struct Wav { int frames{}; juce::AudioBuffer<float> samples; };
static Wav readWav(const juce::File& file) {
    juce::WavAudioFormat format; Wav wav;
    std::unique_ptr<juce::AudioFormatReader> r(format.createReaderFor(file.createInputStream().release(),true));
    check(r!=nullptr && r->sampleRate==48000 && r->numChannels==2 && r->bitsPerSample==24,"exported WAV is 48 kHz stereo 24-bit");
    wav.frames=static_cast<int>(r->lengthInSamples); wav.samples.setSize(2,wav.frames);
    r->read(&wav.samples,0,wav.frames,0,true,true); return wav;
}
static double energyOf(const Wav& wav,int from,int to) {
    double sum=0; const float* data=wav.samples.getReadPointer(0);
    for(int i=std::max(0,from);i<std::min(to,wav.frames);++i) sum+=static_cast<double>(data[i])*data[i];
    return sum;
}

// Rack patterns on the timeline are part of the export, and an exported range is that part of the song.
static void rackAndRangeExportTests() {
    using namespace alien::timeline;
    auto project=std::make_unique<alien::SessionProjectData>();
    check(project->channelRack.setStepOn(0,0,0,true) && project->channelRack.setStepOn(0,0,8,true),"program a kick pattern");
    auto song=std::make_unique<alien::ArrangementPlayback>();
    song->timeline.setLengthBars(4);
    Region rackRegion; rackRegion.row=rackRowBase; rackRegion.source=0; rackRegion.start=1*ticksPerBar; rackRegion.length=ticksPerBar;
    check(song->timeline.place(rackRegion),"place the pattern on bar two");
    song->timeline.setLoop(0,ticksPerBar); song->timeline.setLoopEnabled(true);
    project->timeline=song->timeline;
    alien::WavExportOptions options;
    for(int c=0;c<project->channelRack.channelCount;++c) {
        const auto& info=project->channelRack.info[static_cast<std::size_t>(c)];
        if(info.isBuiltin()) options.rackClips[static_cast<std::size_t>(c)]=alien::rack::builtinClip(info.builtinId()).get();
    }
    juce::String error; std::atomic<bool> never{false}; alien::DrumSamplePointers noDrums{};
    const auto path=[](const char* name){ return juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile(name,".wav"); };

    // The whole song, although a loop is switched on: it plays through once.
    const auto whole=path("alien-rack-export");
    check(alien::exportArrangementWav(whole,*project,*song,noDrums,never,error,nullptr,options),"export a song that has a rack pattern");
    const auto all=readWav(whole);
    const int bar=96000;
    check(all.frames==4*bar,"the export is the whole song even with a loop range set");
    check(energyOf(all,0,bar)==0,"bar one is silent");
    check(energyOf(all,bar,2*bar)>0.01,"the rack pattern sounds on bar two");
    check(energyOf(all,3*bar,4*bar)==0 || energyOf(all,3*bar,4*bar)<energyOf(all,bar,2*bar)*0.001,"nothing plays after the pattern ends (bar one's tail aside)");

    // Only the pattern's bar.
    alien::WavExportOptions range=options; range.fromTick=ticksPerBar; range.toTick=2*ticksPerBar;
    const auto part=path("alien-range-export");
    check(alien::exportArrangementWav(part,*project,*song,noDrums,never,error,nullptr,range),"export one bar");
    const auto one=readWav(part);
    check(one.frames==bar,"an exported range is exactly that long");
    const double wholeBar=energyOf(all,bar,2*bar), partBar=energyOf(one,0,bar);
    check(std::abs(partBar/wholeBar-1.0)<1e-6,"the range sounds the same as that part of the whole song");

    // Starting in the middle of a pattern plays the second half only.
    alien::WavExportOptions half=options; half.fromTick=ticksPerBar+ticksPerBar/2; half.toTick=2*ticksPerBar;
    const auto halfFile=path("alien-half-export");
    check(alien::exportArrangementWav(halfFile,*project,*song,noDrums,never,error,nullptr,half),"export from the middle of the pattern");
    const auto tail=readWav(halfFile);
    check(tail.frames==bar/2,"half a bar is half a bar of audio");
    check(energyOf(tail,0,bar/2)>0.01,"the second kick of the bar plays");
    const double firstKickHalf=energyOf(all,bar,bar+bar/2), secondKickHalf=energyOf(all,bar+bar/2,2*bar);
    check(std::abs(energyOf(tail,0,bar/2)/secondKickHalf-1.0)<0.05 && firstKickHalf>0.01,"the half-bar render is the back half of the bar");

    // Bad ranges and empty songs are refused with a message.
    alien::WavExportOptions none=options; none.fromTick=2*ticksPerBar; none.toTick=2*ticksPerBar;
    check(!alien::exportArrangementWav(path("alien-empty-range"),*project,*song,noDrums,never,error,nullptr,none) && error.isNotEmpty(),"an empty range is refused");
    auto empty=std::make_unique<alien::ArrangementPlayback>(); empty->timeline.setLengthBars(4);
    check(!alien::exportArrangementWav(path("alien-empty-song"),*project,*empty,noDrums,never,error,nullptr,options) && error.isNotEmpty(),"a song with nothing on it is refused");
    whole.deleteFile(); part.deleteFile(); halfFile.deleteFile();
}

static void slicedDrumExportTests() {
    auto source = std::make_shared<alien::SessionAudioClip>();
    source->sampleRate = 8000; source->channels = 2; source->frames = 80;
    source->left.assign(80, .8f); source->right.assign(80, -.8f);
    std::fill(source->left.begin() + 20, source->left.begin() + 30, .2f);
    std::fill(source->right.begin() + 20, source->right.begin() + 30, -.2f); source->buildWaveform();
    const auto view = alien::drumSliceView(source, {20, 30});
    auto project = std::make_unique<alien::SessionProjectData>(); project->trackSettings[0].instrument = 1;
    auto song = songOfBars(1); check(song->timeline.placeBars(0, 0, 0, 1), "place sliced drum pattern"); project->timeline = song->timeline;
    alien::PianoRollPattern notes; notes.add(36, 0, 1, 1); song->clips[0][0].pattern = notes;
    alien::DrumSamplePointers drums{}; drums[0][0] = view.get();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-sliced-drum", ".wav");
    std::atomic<bool> cancel{false}; juce::String error;
    check(alien::exportArrangementWav(file, *project, *song, drums, cancel, error), "export sliced drum through Song engine");
    juce::WavAudioFormat format; std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
    std::array<float, 1024> left{}, right{}; float* channels[]{left.data(), right.data()};
    check(reader && reader->read(channels, 2, 0, 1024), "read sliced drum export");
    check(left[0] > .03f && left[0] < .06f && std::abs(left[0] + right[0]) < 1e-5, "export begins at selected stereo slice rather than full sample");
    // The existing fractional-rate player can round the final source position
    // down by one output sample (8000/48000 is not exactly representable).
    bool silent = true; for (int i = 61; i < 1024; ++i) silent = silent && std::abs(left[i]) < 1e-6 && std::abs(right[i]) < 1e-6;
    check(silent, "export stops at exclusive slice end"); reader.reset(); file.deleteFile();
}
// REQ-41: a following part renders as the notes its new chords call for, and as written without the setting.
static void chordFollowExportTests() {
    using namespace alien::timeline;
    auto project=std::make_unique<alien::SessionProjectData>();
    const auto render=[&](int pitch,bool follow) {
        auto song=std::make_unique<alien::ArrangementPlayback>();
        song->timeline.setLengthBars(1);
        check(song->timeline.placeBars(0,0,0,1) && song->timeline.addChord(0,ticksPerBar,7,alien::ChordType::major)!=0,"a region under a G chord");
        auto pattern=std::make_shared<alien::PianoRollPattern>();
        pattern->setLoopSteps(16); check(pattern->add(pitch,0.0,8.0)!=0,"one note");
        song->clips[0][0].pattern=pattern;
        if(follow) song->follow[0]=std::make_shared<const std::vector<SongChord>>(std::vector<SongChord>{{1,0,ticksPerBar,0,alien::ChordType::major,{}}});
        project->timeline=song->timeline;
        juce::String error; std::atomic<bool> never{false}; alien::DrumSamplePointers noDrums{};
        const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-follow-export",".wav");
        check(alien::exportArrangementWav(file,*project,*song,noDrums,never,error,nullptr,{}),"export the part");
        auto wav=readWav(file); file.deleteFile(); return wav;
    };
    const auto differs=[](const Wav& a,const Wav& b) {
        if(a.frames!=b.frames) return true;
        for(int i=0;i<a.frames;++i) if(std::abs(a.samples.getSample(0,i)-b.samples.getSample(0,i))>1.0e-4f) return true;
        return false;
    };
    const auto followed=render(60,true);   // C written over C, heard over G
    check(energyOf(followed,0,followed.frames)>0.01,"the followed note sounds");
    check(!differs(followed,render(55,false)),"it sounds as the G below");
    check(differs(followed,render(60,false)),"and not as written");
}

static void truePeakTests() {
    alien::TruePeak48k meter;
    check(meter.peak() == 0, "silent true peak is zero");
    for (int i = 0; i < 511; ++i) meter.push(0);
    meter.push(-.9);
    check(meter.peak() == .9, "true peak includes the original sample magnitude");
    meter.push(-.9);
    // Adjacent samples straddle a render-block boundary and end the file.
    const double expected = .9 * (3810 + 6388) / 8192.0;
    check(expected > 1 && std::abs(meter.peak() - expected) < 1e-12,
          "interpolation finds the over after draining the filter history");
}

static void integratedLoudnessTests() {
    alien::IntegratedLoudness48k stereo, mono, quiet, incomplete;
    for (int i = 0; i < 144000; ++i) {
        const double tone = std::sin(2 * alien::dsp::pi * (i % 48) / 48);
        stereo.push(.070794578 * tone, -.070794578 * tone);
        mono.push(.070794578 * tone, 0);
        quiet.push(.0001 * tone, .0001 * tone);
        if (i < 19199) incomplete.push(tone, tone);
    }
    check(!incomplete.lufs() && !quiet.lufs(), "partial blocks and audio below the absolute gate have no reading");
    const auto reference = stereo.lufs(), single = mono.lufs();
    check(reference && single && std::abs(*reference + 23) < .05 &&
          std::abs(*reference - *single - 3.0103) < .001,
          "1 kHz reference checks K-weighting and independent stereo power");
    for (int i = 0; i < 144000; ++i) {
        const double tone = .001 * std::sin(2 * alien::dsp::pi * (i % 48) / 48);
        stereo.push(tone, tone);
    }
    const auto gated = stereo.lufs();
    check(gated && std::abs(*gated - *reference) < .5,
          "quiet material above the absolute gate is rejected by the relative gate");
}

int main() {
    truePeakTests();
    integratedLoudnessTests();
    slicedDrumExportTests();
    mailboxTests();
    // Clips point at shared notes, so a song snapshot stays small (it was 16 MiB of copied notes).
    // The clip table grows with tracks x scenes (the 64 KiB limit is for the default 32 x 64 profile).
    static_assert(sizeof(alien::ArrangementPlayback) < std::size_t{64 * 1024} * (alien::maxSessionTracks * alien::maxSessionScenes) / (32 * 64) + 1,
                  "a song snapshot holds pointers, not notes");
    {
        alien::SharedPianoRoll none;
        check(none.shared() == nullptr && none->notes.size() == 0 && none->valid() && &none.get() == &alien::emptyPianoRoll(),
              "an empty shared clip reads as the one empty pattern");
        alien::PianoRollPattern p; p.add(60, 0, 1);
        alien::SharedPianoRoll one; one = p;
        const alien::SharedPianoRoll copy = one;
        check(one->notes.size() == 1 && copy.shared() == one.shared(), "assigning a pattern stores it once; copies share it");
    }
    alien::timeline::Timeline a; a.setLengthBars(3);
    check(a.placeBars(0,0,0,1),"add region");
    check(a.placeBars(0,1,2,1),"gap accepted");
    check(a.regions.size()==2,"two regions");
    auto project=std::make_unique<alien::SessionProjectData>(); project->timeline=a;
    auto restored=std::make_unique<alien::SessionProjectData>(); juce::String error;
    check(alien::parseSessionProject(alien::serializeSessionProject(*project),*restored,error)
        && restored->timeline.regions.size()==2 && restored->timeline.regions[1].start==2*alien::timeline::ticksPerBar,"timeline roundtrip");
    auto song=std::make_unique<alien::ArrangementPlayback>(); song->timeline=a;
    { alien::PianoRollPattern a69, c60; a69.add(69,0,16,0.8f); c60.add(60,0,16,0.8f); song->clips[0][0].pattern = a69; song->clips[1][0].pattern = c60; }
    auto engine=std::make_unique<ToneEngine>(); engine->prepare(48000);engine->patternMode.store(2);
    engine->arrangementMailbox.publish(*song);engine->playing.store(true);
    std::array<float,257> left{},right{}; std::array<double,3> energy{}; double lateGap=0;
    int frame=0;
    while(frame<288257) {
        const int count=std::min(257,288257-frame);float* output[]{left.data(),right.data()};
        engine->audioDeviceIOCallbackWithContext(nullptr,0,output,2,count,{});
        for(int i=0;i<count;++i) { check(std::isfinite(left[i]),"finite output");
            if(frame+i<288000) {
                energy[static_cast<std::size_t>((frame+i)/96000)]+=left[i]*left[i];
                if(frame+i>=96000+48000 && frame+i<192000) lateGap+=left[i]*left[i];
            } else check(left[i]==0,"exact song end silence"); }
        frame+=count;
    }
    // A note that ends with its region rings out its release (only), then the gap is silent.
    check(energy[0]>1 && energy[1]<energy[0]*0.1 && lateGap==0 && energy[2]>1,"regions render around a gap");
    check(!engine->playing.load(),"song stops automatically");
    auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-export-test",".wav");
    std::atomic<bool> cancel{false}; alien::DrumSamplePointers drums{};
    std::optional<alien::MasterExportLevels> levels;
    check(alien::exportArrangementWav(file,*project,*song,drums,cancel,error,nullptr,{},&levels),"export succeeds");
    juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(),true));
    check(reader && reader->lengthInSamples==288000 && reader->sampleRate==48000 && reader->bitsPerSample==24 && reader->numChannels==2,"WAV format and exact duration");
    juce::AudioBuffer<float> decoded(2, 288000);
    check(reader->read(&decoded, 0, decoded.getNumSamples(), 0, true, true), "read measured WAV");
    double peak = 0, squares = 0, truePeak = 0;
    for (int channel = 0; channel < 2; ++channel) {
        alien::TruePeak48k meter;
        const auto* samples = decoded.getReadPointer(channel);
        for (int i = 0; i < decoded.getNumSamples(); ++i) {
            const double value = samples[i];
            peak = std::max(peak, std::abs(value));
            squares += value * value;
            meter.push(value);
        }
        truePeak = std::max(truePeak, meter.peak());
    }
    check(levels && peak > 0 && std::abs(levels->peak - peak) < 2e-7 &&
          std::abs(levels->rms - std::sqrt(squares / (2 * decoded.getNumSamples()))) < 2e-7 &&
          std::abs(levels->truePeak - truePeak) < 2e-7,
          "reported stereo levels match the published WAV within quantization");
    alien::IntegratedLoudness48k loudness;
    for (int i = 0; i < decoded.getNumSamples(); ++i)
        loudness.push(decoded.getSample(0, i), decoded.getSample(1, i));
    const auto decodedLufs = loudness.lufs();
    check(levels && levels->integratedLufs && decodedLufs &&
          std::abs(*levels->integratedLufs - *decodedLufs) < .0001,
          "reported integrated loudness matches the published WAV");
    alien::SpectralBalance48k balance;
    for (int i = 0; i < decoded.getNumSamples(); ++i)
        balance.push(decoded.getSample(0, i), decoded.getSample(1, i));
    const auto decodedBalance = balance.levels();
    check(levels && levels->balance && decodedBalance && std::abs((*levels->balance)[0] - (*decodedBalance)[0]) < .01
          && std::abs((*levels->balance)[3] - (*decodedBalance)[3]) < .01, "reported spectral balance matches the published WAV");
    reader.reset();
    juce::MemoryBlock before,after;file.loadFileAsData(before);cancel.store(true);
    check(!alien::exportArrangementWav(file,*project,*song,drums,cancel,error,nullptr,{},&levels) && !levels,
          "cancel rejects export and clears the previous measurement");file.loadFileAsData(after);
    check(before==after,"cancel preserves every destination byte");
    // Master volume is part of the mix, so the export must follow it.
    auto rms=[&](float masterGain) {
        auto loud=std::make_unique<alien::SessionProjectData>(*project); loud->masterGain=masterGain;
        const auto out=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-master-test",".wav");
        std::atomic<bool> never{false}; alien::DrumSamplePointers noDrums{};
        check(alien::exportArrangementWav(out,*loud,*song,noDrums,never,error,nullptr,{},&levels),"export with master volume");
        if (masterGain == 0) check(levels && levels->peak == 0 && levels->rms == 0 && levels->truePeak == 0 && !levels->integratedLufs && !levels->balance,
                                  "silent master reports zero amplitude");
        std::unique_ptr<juce::AudioFormatReader> r(format.createReaderFor(out.createInputStream().release(),true));
        check(r!=nullptr,"read exported file");
        juce::AudioBuffer<float> samples(2,static_cast<int>(r->lengthInSamples));
        r->read(&samples,0,static_cast<int>(r->lengthInSamples),0,true,true);
        double sum=0; const float* data=samples.getReadPointer(0);
        for(int i=0;i<samples.getNumSamples();++i) sum+=static_cast<double>(data[i])*data[i];
        r.reset(); out.deleteFile();
        return std::sqrt(sum/samples.getNumSamples());
    };
    const double unity=rms(1.0f), half=rms(0.5f), silent=rms(0.0f);
    check(unity>0.001 && std::abs(half/unity-0.5)<0.01,"export follows the master volume");
    check(silent==0.0,"zero master volume exports silence");
    // The metronome is a monitoring aid: an engine left with it switched on must not put clicks in the file.
    {
        auto prepared=std::make_unique<ToneEngine>();
        alien::RecordSettings clicking; clicking.metronome=true; prepared->recording.apply(clicking);
        const auto out=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-click-test",".wav");
        std::atomic<bool> never{false}; alien::DrumSamplePointers noDrums{};
        check(alien::exportArrangementWav(out,*project,*song,noDrums,never,error,prepared.get()),"export on a prepared engine");
        juce::MemoryBlock plain,withMetronome; file.loadFileAsData(plain); out.loadFileAsData(withMetronome);
        check(plain.getSize()>1000 && plain==withMetronome,"the metronome is not part of an exported file");
        out.deleteFile();
    }
    file.deleteFile();
    rackAndRangeExportTests();
    chordFollowExportTests();
    std::cout<<"Arrangement playback, persistence and WAV export passed\n";
}
