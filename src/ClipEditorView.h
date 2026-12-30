#pragma once
// PARITY-39: the audio clip editor, one window for one Session audio clip: its waveform, a selection dragged over it,
// and cut, fade, gain, reverse and normalise (ClipEdit.h) on that selection, or on the whole clip when nothing is
// selected. The edits run on a copy, on a worker thread; the clip itself is not touched. Save hands the result to the
// owner, which makes a new clip of it. The mouse wheel zooms at the pointer; a sideways wheel (or Shift) scrolls.
// Spectrogram swaps the waveform for a spectrogram (20 Hz up, log scale), worked out on the same worker: a drag
// there makes a time and frequency box, which can be lowered by 12 dB or removed.
#include "ClipEdit.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>

namespace alien {

class ClipEditorView : public juce::Component {
public:
    explicit ClipEditorView(std::shared_ptr<const SessionAudioClip> input) : source(std::move(input)), shown(source) {
        for (auto* b : buttons()) addAndMakeVisible(*b);
        cut.setTooltip("Remove the selection and join what is left");
        fadeIn.setTooltip("Fade the selection in from silence");
        fadeOut.setTooltip("Fade the selection out to silence");
        gain.setTooltip("Apply the gain set on the slider to the selection");
        normalise.setTooltip("Raise or lower the selection so its highest sample is at -1 dBFS");
        cut.onClick = [this] { if (hasSelection()) add(clip_edit::Kind::cut); else say("Drag over the waveform to choose what to cut."); };
        fadeIn.onClick = [this] { add(clip_edit::Kind::fadeIn); };
        fadeOut.onClick = [this] { add(clip_edit::Kind::fadeOut); };
        gain.onClick = [this] { add(clip_edit::Kind::gain, gainDb.getValue()); };
        reverse.onClick = [this] { add(clip_edit::Kind::reverse); };
        normalise.onClick = [this] { add(clip_edit::Kind::normalise, normaliseDb); };
        undo.onClick = [this] {
            if (working_ || edits.empty()) return;
            auto next = edits; next.pop_back();
            render(std::move(next));
        };
        save.onClick = [this] { saveClip(); };
        spectrogram.setClickingTogglesState(true);
        spectrogram.setTooltip("Show the spectrogram, to choose a time and frequency box");
        spectrogram.onClick = [this] { showSpectrogram(spectrogram.getToggleState()); };
        lowerBox.setTooltip("Take 12 dB off what is inside the box");
        removeBox.setTooltip("Take out what is inside the box");
        lowerBox.onClick = [this] { editBox(lowerDb); };
        removeBox.onClick = [this] { editBox(clip_edit::silentDb); };
        addAndMakeVisible(spectrogram);
        addChildComponent(lowerBox);
        addChildComponent(removeBox);
        gainDb.setSliderStyle(juce::Slider::LinearHorizontal);
        gainDb.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 22);
        gainDb.setRange(-clip_edit::maxGainDb, clip_edit::maxGainDb, 0.1);
        gainDb.setValue(0.0, juce::dontSendNotification);
        gainDb.setDoubleClickReturnValue(true, 0.0);
        gainDb.setTextValueSuffix(" dB");
        gainDb.setName("Gain");
        addAndMakeVisible(gainDb);
        addAndMakeVisible(status);
        setSize(920, 420);
        viewLength = frames();
        highHz = nyquist();
        showSelection();
        enable();
    }
    ~ClipEditorView() override { pool.removeAllJobs(true, 30000); }

    // Places the edited audio; returns why it could not, or nothing when it did (the window then closes).
    std::function<juce::String(std::shared_ptr<SessionAudioClip>)> onSave;

    const std::shared_ptr<const SessionAudioClip>& working() const noexcept { return shown; }
    bool busy() const noexcept { return working_; }
    std::size_t selectionStart() const noexcept { return selectedFrom; }
    std::size_t selectionEnd() const noexcept { return selectedTo; }
    void select(std::size_t from, std::size_t to) { selectBox(from, to, 0.0, nyquist()); }
    // A time and frequency box; the frequencies matter only to the box edits.
    void selectBox(std::size_t from, std::size_t to, double hz1, double hz2) {
        selectedFrom = std::min(std::min(from, to), frames());
        selectedTo = std::min(std::max(from, to), frames());
        lowHz = std::clamp(std::min(hz1, hz2), 0.0, nyquist());
        highHz = std::clamp(std::max(hz1, hz2), 0.0, nyquist());
        showSelection();
        repaint();
    }
    double boxLowHz() const noexcept { return lowHz; }
    double boxHighHz() const noexcept { return highHz; }
    bool pictureReady() const noexcept { return spectral_ && pictureShown == latest->load(); }
    juce::Rectangle<int> waveArea() const { return getLocalBounds().reduced(8).withTrimmedTop(34).withTrimmedBottom(34); }

    juce::TextButton cut{"Cut"}, fadeIn{"Fade in"}, fadeOut{"Fade out"}, gain{"Apply gain"}, reverse{"Reverse"}, normalise{"Normalise"},
                     undo{"Undo edit"}, save{"Save as new clip"};
    juce::Slider gainDb;
    juce::TextButton spectrogram{"Spectrogram"}, lowerBox{"Lower box 12 dB"}, removeBox{"Remove box"};

    void resized() override {
        auto area = getLocalBounds().reduced(8);
        auto row = area.removeFromTop(28);
        const auto place = [&row](juce::Component& c, int width) { c.setBounds(row.removeFromLeft(width)); row.removeFromLeft(4); };
        place(cut, 56); place(fadeIn, 70); place(fadeOut, 76); place(reverse, 72); place(normalise, 86); place(spectrogram, 100);
        save.setBounds(row.removeFromRight(130)); row.removeFromRight(4); undo.setBounds(row.removeFromRight(84));
        auto bottom = area.removeFromBottom(28);
        gain.setBounds(bottom.removeFromRight(100)); bottom.removeFromRight(4);
        gainDb.setBounds(bottom.removeFromRight(260));
        if (spectral_) {
            bottom.removeFromRight(8); removeBox.setBounds(bottom.removeFromRight(90));
            bottom.removeFromRight(4); lowerBox.setBounds(bottom.removeFromRight(120));
        }
        status.setBounds(bottom);
        if (spectral_) requestPicture();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
        const auto area = waveArea();
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(area);
        if (spectral_) {
            g.setOpacity(1.0f);   // drawImage takes the current colour's alpha
            if (picture.isValid()) g.drawImage(picture, area.toFloat());
            if (hasSelection()) {
                const auto box = juce::Rectangle<int>::leftTopRightBottom(xAt(selectedFrom), yAt(highHz), std::max(xAt(selectedTo), xAt(selectedFrom) + 1),
                                                                         std::max(yAt(lowHz), yAt(highHz) + 1)).getIntersection(area);
                g.setColour(juce::Colours::white.withAlpha(0.15f));
                g.fillRect(box);
                g.setColour(juce::Colours::white);
                g.drawRect(box);
            }
            return;
        }
        if (hasSelection()) {
            const int left = xAt(selectedFrom), right = xAt(selectedTo);
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.fillRect(juce::Rectangle<int>::leftTopRightBottom(left, area.getY(), std::max(right, left + 1), area.getBottom()).getIntersection(area));
        }
        const int lanes = shown->channels, height = area.getHeight() / lanes;
        g.setColour(juce::Colours::lightgreen);
        for (int c = 0; c < lanes; ++c) {
            const float middle = static_cast<float>(area.getY() + c * height) + 0.5f * static_cast<float>(height), half = 0.48f * static_cast<float>(height);
            for (int x = 0; x < area.getWidth(); ++x) {
                const auto from = frameAt(area.getX() + x), to = std::min(frames(), std::max(from + 1, frameAt(area.getX() + x + 1)));
                if (from >= to) continue;
                float low = 1.0f, high = -1.0f;
                for (auto i = from; i < to; ++i) { const float s = shown->sampleAt(c, i); low = std::min(low, s); high = std::max(high, s); }
                g.drawVerticalLine(area.getX() + x, middle - half * std::clamp(high, -1.0f, 1.0f), middle - half * std::clamp(low, -1.0f, 1.0f) + 1.0f);
            }
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!waveArea().contains(e.getPosition())) return;
        anchor = frameAt(e.x);
        anchorHz = hzAt(e.y);
        dragging = true;
        drag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) drag(e); }
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!waveArea().contains(e.getPosition())) return;
        const bool sideways = e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
        const auto at = frameAt(e.x);
        const double where = static_cast<double>(e.x - waveArea().getX()) / std::max(1, waveArea().getWidth());
        if (sideways) {
            const double delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
            scrollTo(static_cast<double>(viewFrom) - delta * static_cast<double>(viewLength));
        } else {
            const double length = static_cast<double>(viewLength) * std::pow(0.5, static_cast<double>(wheel.deltaY) * 2.0);
            viewLength = static_cast<std::size_t>(std::clamp(length, static_cast<double>(std::min<std::size_t>(64, frames())), static_cast<double>(frames())));
            scrollTo(static_cast<double>(at) - where * static_cast<double>(viewLength));
        }
        if (spectral_) requestPicture();
        repaint();
    }

private:
    static constexpr double normaliseDb = -1.0, lowerDb = -12.0, bottomHz = 20.0;

    double nyquist() const noexcept { return 0.5 * shown->sampleRate; }
    // Log scale, bottomHz at the bottom edge; a box dragged to an edge takes all there is beyond it.
    double hzAt(int y) const noexcept {
        const auto area = waveArea();
        if (y >= area.getBottom() - 1) return 0.0;
        if (y <= area.getY()) return nyquist();
        return bottomHz * std::pow(nyquist() / bottomHz, static_cast<double>(area.getBottom() - y) / std::max(1, area.getHeight()));
    }
    int yAt(double hz) const noexcept {
        const auto area = waveArea();
        const double up = hz <= bottomHz ? 0.0 : std::log(hz / bottomHz) / std::log(nyquist() / bottomHz);
        return area.getBottom() - juce::roundToInt(up * area.getHeight());
    }
    void drag(const juce::MouseEvent& e) {
        if (spectral_) selectBox(anchor, frameAt(e.x), anchorHz, hzAt(e.y));
        else select(anchor, frameAt(e.x));
    }
    void showSpectrogram(bool on) {
        spectral_ = on;
        lowerBox.setVisible(on); removeBox.setVisible(on);
        if (on) latest->fetch_add(1);
        resized();
        showSelection();
        repaint();
    }
    void editBox(double db) {
        if (hasSelection()) add(clip_edit::Kind::spectral, db);
        else say("Drag a box on the spectrogram first.");
    }
    // The spectrogram of what is in view, drawn on the worker. Only the latest request's picture is kept.
    void requestPicture() {
        const auto area = waveArea();
        if (area.isEmpty()) return;
        const int request = latest->fetch_add(1) + 1;
        juce::Component::SafePointer<ClipEditorView> safe(this);
        pool.addJob([safe, request, latest = latest, clip = shown, from = viewFrom, to = viewFrom + viewLength, width = area.getWidth(), height = area.getHeight()] {
            if (latest->load() != request) return;
            auto image = drawSpectrogram(*clip, from, to, width, height);
            juce::MessageManager::callAsync([safe, request, image] {
                if (safe == nullptr || safe->latest->load() != request) return;
                safe->picture = image;
                safe->pictureShown = request;
                safe->repaint();
            });
        });
    }
    static juce::Image drawSpectrogram(const SessionAudioClip& clip, std::size_t from, std::size_t to, int width, int height) {
        std::vector<float> left, right;
        if (clip.sliceSource) for (std::size_t i = 0; i < clip.frames; ++i) { left.push_back(clip.sampleAt(0, i)); if (clip.channels == 2) right.push_back(clip.sampleAt(1, i)); }
        const auto data = spectral::analyse(clip.sliceSource ? left : clip.left, clip.sliceSource ? right : clip.right, from, to, width);
        juce::Image image(juce::Image::RGB, width, height, true, juce::SoftwareImageType());
        if (data.columns != width) return image;
        const double top = 0.5 * clip.sampleRate;
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
        // A row covers many bins high up the log scale: it shows the loudest of them, so no tone falls between rows.
        const auto binAt = [&](double up) {
            const double hz = bottomHz * std::pow(top / bottomHz, up / height);
            return static_cast<std::size_t>(std::clamp<long>(std::lround(hz * spectral::size / clip.sampleRate), 0, spectral::bins - 1));
        };
        for (int y = 0; y < height; ++y) {
            const auto low = binAt(height - y - 1), high = std::max(low, binAt(height - y));
            for (int x = 0; x < width; ++x) {
                const auto column = static_cast<std::size_t>(x) * spectral::bins;
                float db = data.db[column + low];
                for (auto bin = low + 1; bin <= high; ++bin) db = std::max(db, data.db[column + bin]);
                const float loud = std::clamp((db + 90.0f) / 90.0f, 0.0f, 1.0f);   // -90 to 0 dB
                pixels.setPixelColour(x, y, juce::Colour::fromHSV(0.75f - 0.6f * loud, 0.85f, loud, 1.0f));
            }
        }
        return image;
    }

    std::array<juce::TextButton*, 8> buttons() noexcept { return {&cut, &fadeIn, &fadeOut, &gain, &reverse, &normalise, &undo, &save}; }
    std::size_t frames() const noexcept { return shown->frames; }
    bool hasSelection() const noexcept { return selectedTo > selectedFrom; }
    std::size_t frameAt(int x) const noexcept {
        const auto area = waveArea();
        const double where = std::clamp(static_cast<double>(x - area.getX()) / std::max(1, area.getWidth()), 0.0, 1.0);
        return std::min(frames(), viewFrom + static_cast<std::size_t>(std::llround(where * static_cast<double>(viewLength))));
    }
    int xAt(std::size_t frame) const noexcept {
        const auto area = waveArea();
        return area.getX() + juce::roundToInt((static_cast<double>(frame) - static_cast<double>(viewFrom)) / static_cast<double>(std::max<std::size_t>(1, viewLength)) * area.getWidth());
    }
    void scrollTo(double from) noexcept {
        viewFrom = static_cast<std::size_t>(std::clamp(from, 0.0, static_cast<double>(frames() - viewLength)));
    }
    void say(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    void showSelection() {
        const double rate = shown->sampleRate;
        const auto seconds = [rate](std::size_t f) { return juce::String(static_cast<double>(f) / rate, 3) + " s"; };
        if (spectral_ && hasSelection())
            say("Box " + seconds(selectedFrom) + " to " + seconds(selectedTo) + ", " + juce::String(juce::roundToInt(lowHz)) + " to " + juce::String(juce::roundToInt(highHz)) + " Hz");
        else say(hasSelection() ? "Selected " + seconds(selectedFrom) + " to " + seconds(selectedTo) + " of " + seconds(frames())
                                : "Nothing selected: edits change the whole clip (" + seconds(frames()) + ").");
    }
    void enable() {
        for (auto* b : buttons()) b->setEnabled(!working_);
        lowerBox.setEnabled(!working_); removeBox.setEnabled(!working_);
        undo.setEnabled(!working_ && !edits.empty());
        save.setEnabled(!working_ && !edits.empty());
    }
    void add(clip_edit::Kind kind, double db = 0.0) {
        if (working_) return;
        auto next = edits;
        next.push_back({kind, hasSelection() ? selectedFrom : 0, hasSelection() ? selectedTo : frames(), db, lowHz, highHz});
        render(std::move(next));
    }
    void render(std::vector<clip_edit::Edit> next) {
        if (next.empty()) { rendered = {}; finish(source, std::move(next)); return; }
        working_ = true;
        enable();
        say("Rendering...");
        juce::Component::SafePointer<ClipEditorView> safe(this);
        pool.addJob([safe, input = source, next = std::move(next)]() mutable {
            auto result = clip_edit::apply(*input, next);
            juce::MessageManager::callAsync([safe, result = std::move(result), next = std::move(next)]() mutable {
                if (safe == nullptr) return;
                safe->working_ = false;
                if (!result) {
                    safe->enable();
                    safe->say("That edit cannot be made: silence cannot be normalised, and the whole clip cannot be cut away.");
                    return;
                }
                safe->rendered = result;
                safe->finish(std::move(result), std::move(next));
            });
        });
    }
    void finish(std::shared_ptr<const SessionAudioClip> audio, std::vector<clip_edit::Edit> next) {
        const bool lengthChanged = audio->frames != shown->frames;
        shown = std::move(audio);
        edits = std::move(next);
        if (lengthChanged) { selectedFrom = selectedTo = 0; viewFrom = 0; viewLength = frames(); }
        enable();
        showSelection();
        if (spectral_) requestPicture();
        repaint();
    }
    void saveClip() {
        if (working_ || !rendered || !onSave) return;
        const auto error = onSave(rendered);
        if (error.isNotEmpty()) { say(error); return; }
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }

    std::shared_ptr<const SessionAudioClip> source, shown;
    std::shared_ptr<SessionAudioClip> rendered;   // `shown` when there are edits
    std::vector<clip_edit::Edit> edits;
    std::size_t selectedFrom{}, selectedTo{}, anchor{}, viewFrom{}, viewLength{};
    bool working_{}, dragging{}, spectral_{};
    double lowHz{}, highHz{}, anchorHz{};
    juce::Image picture;
    std::shared_ptr<std::atomic<int>> latest{std::make_shared<std::atomic<int>>(0)};
    int pictureShown{-1};
    juce::Label status;
    juce::ThreadPool pool{1};   // last: its job ends before the members it posts back to go
};

} // namespace alien
