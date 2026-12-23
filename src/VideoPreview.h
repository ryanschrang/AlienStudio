#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Timecode.h"
#include "VideoMedia.h"
#include <cstring>

// PARITY-43: the floating picture window. The owner tells it where the video is
// (`follow`, from the message thread's timer); decoding runs on the decoder's thread.
namespace alien {

class VideoPreview final : public juce::Component {
public:
    static constexpr std::size_t cacheBytes = 96u * 1024u * 1024u;

    void open(const juce::File& file) {
        if (file == current && decoder != nullptr) return;
        current = file; decoder.reset(); shown = {}; shownTime = -1.0;
        if (video::supported() && file.existsAsFile()) {
            const auto path = std::wstring(file.getFullPathName().toWideCharPointer());
            decoder = std::make_unique<video::Decoder>([path] { return video::openFile(path); }, cacheBytes);
        }
        repaint();
    }
    void close() { decoder.reset(); current = juce::File{}; shown = {}; }

    // `seconds` is the time in the video; before its start or past its end the window is black.
    void follow(double seconds, const juce::String& timecodeText) {
        if (text != timecodeText) { text = timecodeText; repaint(); }
        if (decoder == nullptr) return;
        const auto info = decoder->info();
        const bool inside = seconds >= 0.0 && (info.duration <= 0.0 || seconds < info.duration);
        if (!inside) {
            if (shown.isValid()) { shown = {}; shownTime = -1.0; repaint(); }
            return;
        }
        decoder->request(seconds);
        if (const auto frame = decoder->frame(seconds); frame != nullptr && frame->time != shownTime) {
            shownTime = frame->time;
            shown = juce::Image(juce::Image::ARGB, frame->width, frame->height, false);
            const juce::Image::BitmapData pixels(shown, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < frame->height; ++y)
                std::memcpy(pixels.getLinePointer(y),
                    frame->bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(frame->width) * 4,
                    static_cast<std::size_t>(frame->width) * 4);
            repaint();
        }
    }

    juce::String message() const {
        if (current == juce::File{}) return "No video";
        if (!current.existsAsFile()) return "Video file is missing: " + current.getFileName();
        if (!video::supported()) return "Video playback needs Windows";
        if (decoder != nullptr && decoder->failed()) return "Windows cannot decode " + current.getFileName();
        return {};
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::black);
        if (shown.isValid()) g.drawImage(shown, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
        g.setColour(juce::Colours::white);
        if (const auto why = message(); why.isNotEmpty()) g.drawFittedText(why, getLocalBounds().reduced(12), juce::Justification::centred, 3);
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.0f, juce::Font::bold)));
        g.drawText(text, getLocalBounds().removeFromBottom(24), juce::Justification::centred, false);
    }

private:
    juce::File current;
    std::unique_ptr<video::Decoder> decoder;
    juce::Image shown;
    double shownTime{-1.0};
    juce::String text;
};

// Closing the window hides it; "Show video window" brings it back.
class VideoWindow final : public juce::DocumentWindow {
public:
    VideoWindow() : juce::DocumentWindow("Video", juce::Colours::black, juce::DocumentWindow::closeButton) {
        setUsingNativeTitleBar(true);
        setContentNonOwned(&view, false);
        setResizable(true, false);
        setResizeLimits(240, 160, 3840, 2160);
        setAlwaysOnTop(true);
        centreWithSize(480, 300);
    }
    ~VideoWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible(false); view.close(); }
    VideoPreview view;
};

} // namespace alien
