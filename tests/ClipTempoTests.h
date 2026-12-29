#pragma once
#include "ClipTempo.h"
#include "StreamedCopy.h"
#include <random>
// Tempo from a clip (TEMPO-02): a Session audio clip's detected tempo, fitted to whole bars when it is a loop, sets the
// project tempo as one Undo step.

// A drum-like loop: a kick on every beat and a hat on every off-beat eighth, `bars` bars of 4/4 at `bpm`.
static std::shared_ptr<alien::SessionAudioClip> beatClip(double bpm, int bars, double rate = 44100.0, double extraSeconds = 0.0) {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = 2;
    clip->frames = static_cast<std::size_t>((bars * 240.0 / bpm + extraSeconds) * rate);
    clip->left.assign(clip->frames, 0.0f);
    std::mt19937 random(5);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double eighth = 30.0 / bpm;
    for (int step = 0; step * eighth * rate < static_cast<double>(clip->frames); ++step) {
        const auto start = static_cast<std::size_t>(step * eighth * rate);
        const bool kick = step % 2 == 0;
        const auto length = static_cast<std::size_t>((kick ? 0.15 : 0.04) * rate);
        for (std::size_t n = 0; n < length && start + n < clip->frames; ++n) {
            const double t = static_cast<double>(n) / rate;
            const double env = std::exp(-t / (kick ? 0.04 : 0.01));
            clip->left[start + n] += static_cast<float>(kick ? 0.7 * env * std::sin(2.0 * 3.141592653589793 * 60.0 * t)
                                                             : 0.2 * env * noise(random));
        }
    }
    clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}

static void clipTempoChecks() {
    namespace cmd = alien::command;
    using alien::clip_tempo::fitToBars;
    // The loop-length fit: 8 s is four bars at 120, so 119.4 becomes 120; 100 BPM is not near whole bars of 8 s.
    {
        const auto [bpm, bars] = fitToBars(119.4, 8.0);
        require(std::abs(bpm - 120.0) < 1e-9 && bars == 4, "119.4 BPM over 8 s fits four bars at 120");
        const auto [other, none] = fitToBars(100.0, 8.0);
        require(other == 100.0 && none == 0, "no whole-bar fit leaves the tempo");
        require(fitToBars(117.0, 3.0 * 240.0 / 117.0).second == 0, "three bars is not a loop length it fits to");
    }
    // The detector on a clip: a four-bar loop at 117 BPM.
    {
        const auto found = alien::clip_tempo::estimate(*beatClip(117.0, 4));
        require(found && std::abs(found->bpm - 117.0) < 0.05 && found->bars == 4, "a four-bar loop at 117 BPM");
        // 87 BPM fits its double as well; the detector reports the one nearer 125 (174), and its eight bars still fit.
        const auto slow = alien::clip_tempo::estimate(*beatClip(87.0, 4));
        require(slow && std::abs(slow->bpm - 174.0) < 0.05 && slow->bars == 8, "a slow loop may read as double tempo, fitted to twice the bars");
        const auto unlooped = alien::clip_tempo::estimate(*beatClip(96.0, 4, 48000.0, 0.9));
        require(unlooped && std::abs(unlooped->bpm - 96.0) < 1.0 && unlooped->bars == 0, "a clip that is not whole bars keeps the detected tempo");
    }
    // A clip that streams from disk reads the same, over several reads.
    {
        const auto loop = beatClip(117.0, 32);
        const auto memory = alien::clip_tempo::estimate(*loop), disk = alien::clip_tempo::estimate(*alien::test::streamedCopy(loop));
        require(memory && disk && memory->bpm == disk->bpm && memory->detected == disk->detected && memory->bars == disk->bars && disk->bars == 32,
                "a streamed clip gives the tempo the decoded one gives");
        require(!alien::clip_tempo::estimate(*alien::test::streamedCopy(loop, false)), "a file that cannot be read gives none");
    }
    // The command.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
    require(cmd::installDecodedAudio(c, folder.getChildFile("tempo-loop-test.wav"), 0, 0, beatClip(104.0, 4)).ok, "a loop at 104 BPM");
    require(cmd::installDecodedAudio(c, folder.getChildFile("tempo-short-test.wav"), 0, 1, beatClip(120.0, 1)).ok, "a two-second clip");
    require(commands.execute(cmd::CreateClip{0, 2}).changed, "a MIDI clip");
    c.markAsNewBaseline();
    const int before = c.document().bpm;
    const auto set = cmd::tempoFromClip(c, 0, 0);
    require(set.result.ok && set.result.changed && set.bpm == 104 && c.document().bpm == 104 && c.undoLabel() == "Tempo from clip", "the project tempo is set from the loop, as one Undo step");
    const auto again = cmd::tempoFromClip(c, 0, 0);
    require(again.result.ok && !again.result.changed, "the same tempo again changes nothing");
    require(c.undo() && c.document().bpm == before, "one Undo restores the tempo");
    require(!cmd::tempoFromClip(c, 0, 1).result.ok && c.document().bpm == before, "a clip under three seconds is refused");
    require(!cmd::tempoFromClip(c, 0, 2).result.ok, "a MIDI clip has no audio");
    require(cmd::installDecodedAudio(c, folder.getChildFile("tempo-streamed-test.wav"), 1, 0, alien::test::streamedCopy(beatClip(104.0, 4))).ok, "a streamed loop at 104 BPM");
    require(cmd::tempoFromClip(c, 1, 0).bpm == 104 && c.document().bpm == 104 && c.undo() && c.document().bpm == before, "a streamed loop sets the tempo too");
    // Match to the project tempo: the loop at 104 BPM is stretched to four bars at 120 (exactly 8 s), in the next empty
    // cell, as one Undo step; the 87 BPM loop (heard as 174 over eight bars) comes out as four bars at 120 too.
    {
        const auto matchFolder = folder.getChildFile("alien-tempo-match-test");
        matchFolder.deleteRecursively();
        commands.execute(cmd::SetTempo{120});
        require(c.document().bpm == 120, "the project at 120");
        require(cmd::installDecodedAudio(c, folder.getChildFile("tempo-slow-test.wav"), 1, 0, beatClip(87.0, 4)).ok, "a loop at 87 BPM in track 2");
        c.markAsNewBaseline();
        const auto made = cmd::matchClipToTempo(c, 0, 0, matchFolder);
        const auto& d = c.document();
        require(made.result.ok && made.result.changed && made.scene == 3 && made.bars == 4 && std::abs(made.heard - 104.0) < 0.05 && c.undoLabel() == "Match clip to tempo",
                "the 104 BPM loop is matched into the next empty cell, as one Undo step");
        const auto copy = d.clip(0, 3).audio;
        require(copy && copy->frames == 352800 && made.file.existsAsFile() && made.file.getParentDirectory() == matchFolder, "exactly four bars at 120, saved as a WAV");
        const auto heard = alien::clip_tempo::estimate(*copy);
        require(heard && std::abs(heard->bpm - 120.0) < 0.05, "the copy plays at 120 BPM");
        require(c.undo() && !d.cellClip(0, 3), "one Undo removes the copy");
        const auto slow = cmd::matchClipToTempo(c, 1, 0, matchFolder);
        require(slow.result.ok && std::abs(slow.heard - 87.0) < 0.05 && slow.bars == 4 && d.clip(1, slow.scene).audio->frames == 352800,
                "the double-tempo reading is halved toward the project tempo: four bars at 120");
        require(commands.execute(cmd::SetTempo{104}).changed, "the project at 104");
        require(!cmd::matchClipToTempo(c, 0, 0, matchFolder).result.ok, "a clip already at the project tempo is refused");
        require(!cmd::matchClipToTempo(c, 0, 1, matchFolder).result.ok, "a short clip is refused");
        matchFolder.deleteRecursively();
    }
    std::cout << "PASS: tempo from a clip" << std::endl;
}

// TEMPO-02 detection on import: a Session clip's tempo is heard on the worker that decodes it and kept on the clip;
// the tempo commands use that reading instead of listening again. Rack and drum samples are not analysed.
static void clipTempoOnImportChecks() {
    namespace cmd = alien::command;
    {
        auto loop = beatClip(117.0, 4);
        alien::clip_tempo::analyse(*loop);
        require(std::abs(loop->detectedBpm - 117.0) < 0.05 && loop->tempoBars == 4 && loop->heardBpm > 0.0, "analyse keeps the loop's tempo on the clip");
        const auto known = alien::clip_tempo::known(*loop);
        require(known && known->bpm == loop->detectedBpm && known->bars == 4, "and gives it back as an estimate");
        auto shortClip = beatClip(120.0, 1);
        alien::clip_tempo::analyse(*shortClip);
        require(shortClip->detectedBpm == 0.0 && !alien::clip_tempo::known(*shortClip), "a clip under three seconds is not analysed");
    }
    {   // A WAV on disk, imported as a Session clip and as a rack sample.
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-tempo-import-test.wav");
        file.deleteFile();
        const auto source = beatClip(117.0, 4);
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), source->sampleRate, 2, 24, {}, 0));
            require(writer != nullptr, "a WAV writer");
            stream.release();
            const float* channels[]{source->left.data(), source->right.data()};
            require(writer->writeFromFloatArrays(channels, 2, static_cast<int>(source->frames)), "the loop is written");
        }
        const auto imported = alien::importSessionAudioClip(file);
        require(imported.clip && std::abs(imported.clip->detectedBpm - 117.0) < 0.05 && imported.clip->tempoBars == 4,
                "a Session import hears the loop's tempo");
        const auto sample = alien::decodeSessionAudioClip(file);
        require(sample.clip && sample.clip->detectedBpm == 0.0, "a rack or drum sample is not analysed");
        file.deleteFile();
    }
    {   // The commands take the reading from import: a clip that sounds like 104 BPM but was heard as 100 sets 100.
        auto engine = std::make_unique<ToneEngine>();
        alien::ProjectController c(*engine);
        c.pushDocumentToEngine();
        auto clip = beatClip(104.0, 4);
        clip->detectedBpm = 100.0; clip->heardBpm = 100.0; clip->tempoBars = 0;
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
        require(cmd::installDecodedAudio(c, folder.getChildFile("tempo-known-test.wav"), 0, 0, clip).ok, "a clip with a reading");
        const auto set = cmd::tempoFromClip(c, 0, 0);
        require(set.result.ok && set.bpm == 100 && c.document().bpm == 100, "Set the project tempo uses the reading taken on import");
    }
    std::cout << "PASS: clip tempo heard on import" << std::endl;
}
