#pragma once
#include "StudioTheme.h"
#include "BrandingData.h"
#include <functional>
#include <cmath>
#include <map>

// Approved Alien Studio artwork (assets/branding/AlienStudio_Icon_Corrected.png),
// embedded as binary data and used for the in-app logo and the startup splash.
// The Windows executable icon comes from the ICO resource, not from here.
namespace alien::branding {

inline juce::Image artwork() {
    return juce::ImageCache::getFromMemory(BrandingData::AlienStudio_Icon_Corrected_png,
                                           BrandingData::AlienStudio_Icon_Corrected_pngSize);
}

// High-quality downscale, cached per pixel size, so small renderings of the
// 1536 px source stay smooth rather than aliased.
inline juce::Image artworkAtSize(int pixels) {
    static std::map<int, juce::Image> cache;
    pixels = juce::jlimit(16, 1024, pixels);
    if (auto it = cache.find(pixels); it != cache.end()) return it->second;
    auto source = artwork();
    if (source.isNull()) return {};
    auto scaled = source.rescaled(pixels, pixels, juce::Graphics::highResamplingQuality);
    cache[pixels] = scaled;
    return scaled;
}

inline void drawArtwork(juce::Graphics& g, juce::Rectangle<float> area) {
    const float scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto image = artworkAtSize(juce::roundToInt(juce::jmin(area.getWidth(), area.getHeight()) * scale));
    if (image.isValid())
        g.drawImage(image, area, juce::RectanglePlacement::centred);
}

// Top-bar logo.
class LogoMark final : public juce::Component {
public:
    LogoMark() { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics& g) override { drawArtwork(g, getLocalBounds().toFloat()); }
};

// Borderless startup splash ("First Contact Transmission"). Renders a theme-aware
// 60 Hz procedural starfield, counter-rotating orbital neon arcs around the unmodified
// mascot artwork, 24 spectrum bars, 4-stage boot telemetry, and a 16-pad step-LED
// progress strip. Clicking it requests early dismissal through onClick.
class SplashWindow final : public juce::Component, private juce::Timer {
public:
    static constexpr int stepLedCount = 16;
    static constexpr int spectrumBarCount = 24;
    static constexpr int starCount = 36;

    explicit SplashWindow(juce::String versionText) : version(std::move(versionText)) {
        setOpaque(false);
        setSize(720, 380);
#if ! JUCE_WINDOWS
        // On Windows the shadower's child windows paint an opaque black box behind the
        // rounded card, so the native layered window is used without it there.
        shadow.setOwner(this);
#endif
        startTimerHz(60);
    }
    ~SplashWindow() override { stopTimer(); }

    void showCentred() {
        // windowIsSemiTransparent makes the peer a layered window on Windows so the
        // pixels outside the rounded card stay transparent instead of painting black.
        addToDesktop(juce::ComponentPeer::windowIsTemporary
                     | juce::ComponentPeer::windowIsSemiTransparent);
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            setCentrePosition(display->userArea.getCentre());
        setAlwaysOnTop(true);
        setVisible(true);
        toFront(false);
    }

    void setStatus(const juce::String& text) { status = text; repaint(); }

    void setMilestone(int step, int total, const juce::String& text, float targetProgress) {
        milestoneStep = juce::jmax(1, step);
        milestoneTotal = juce::jmax(milestoneStep, total);
        status = text;
        setProgress(targetProgress);
        repaint();
    }

    int litStepCount() const noexcept {
        return juce::jlimit(0, stepLedCount, juce::roundToInt(progress * static_cast<float>(stepLedCount)));
    }

    juce::String telemetryText() const {
        if (milestoneTotal <= 0) return status;
        return "[" + juce::String(milestoneStep).paddedLeft('0', 2) + "/"
                   + juce::String(milestoneTotal).paddedLeft('0', 2) + "] " + status;
    }

    void stepAnimationForTest(int frames = 1) {
        const int count = juce::jmax(0, frames);
        for (int i = 0; i < count; ++i)
            advanceAnimationFrame();
    }

    // Fades the window out, hides it and then calls onDismissed (asynchronously,
    // so the owner may delete the splash from that callback).
    void dismiss() {
        if (fading) return;
        fading = true;
        fadeStart = juce::Time::getMillisecondCounter();
    }

    std::function<void()> onDismissed;

    std::function<void()> onClick;
    void mouseUp(const juce::MouseEvent&) override { if (onClick) onClick(); }

    void paint(juce::Graphics& g) override {
        using namespace ui;
        const auto card = getLocalBounds().toFloat().reduced(1.0f);
        juce::Path cardClip;
        cardClip.addRoundedRectangle(card, 14.0f);

        {
            juce::Graphics::ScopedSaveState clipState(g);
            g.reduceClipRegion(cardClip);

            juce::ColourGradient bg(colours::raised, card.getX(), card.getY(),
                                    colours::window, card.getRight(), card.getBottom(), false);
            bg.addColour(0.55, colours::surface);
            g.setGradientFill(bg);
            g.fillRect(card);

            const float artSize = 212.0f;
            const float artCx = 176.0f;
            const float artCy = card.getCentreY();
            const auto artBox = juce::Rectangle<float>(artCx - artSize * 0.5f, artCy - artSize * 0.5f, artSize, artSize);

            // Ambient dual nebula glows.
            g.setGradientFill(juce::ColourGradient(colours::accent.withAlpha(0.20f), artCx, artCy,
                                                   colours::accent.withAlpha(0.0f), artCx + 240.0f, artCy, true));
            g.fillRect(card);
            g.setGradientFill(juce::ColourGradient(colours::solo.withAlpha(0.14f), card.getRight() - 120.0f, card.getY() + 90.0f,
                                                   colours::solo.withAlpha(0.0f), card.getRight() - 340.0f, card.getY() + 90.0f, true));
            g.fillRect(card);

            // Deterministic 36-star parallax starfield.
            const bool lightTheme = colours::surface.getPerceivedBrightness() >= 0.55f;
            const juce::Colour starBase = lightTheme ? colours::accent : juce::Colours::white;
            for (int i = 0; i < starCount; ++i) {
                const float baseX = static_cast<float>((i * 173) % 720) / 720.0f;
                const float baseY = static_cast<float>((i * 97 + 31) % 380) / 380.0f;
                const float speed = 0.008f + static_cast<float>(i % 5) * 0.004f;
                const float radius = 0.75f + static_cast<float>(i % 3) * 0.5f;
                const float sx = card.getX() + std::fmod(baseX + animSeconds * speed, 1.0f) * card.getWidth();
                const float sy = card.getY() + baseY * card.getHeight();
                const float twinkle = 0.25f + 0.55f * (0.5f + 0.5f * std::sin(animSeconds * 2.4f + static_cast<float>(i) * 0.7f));
                g.setColour(starBase.withAlpha(lightTheme ? twinkle * 0.55f : twinkle));
                g.fillEllipse(sx - radius, sy - radius, radius * 2.0f, radius * 2.0f);
            }

            // 24 procedural spectrum analyzer bars along the bottom edge.
            constexpr float barWidth = 14.0f;
            constexpr float barGap = 10.0f;
            const float totalBarW = static_cast<float>(spectrumBarCount) * barWidth
                                  + static_cast<float>(spectrumBarCount - 1) * barGap;
            const float barStartX = card.getCentreX() - totalBarW * 0.5f;
            const float barBottom = card.getBottom() - 8.0f;
            for (int i = 0; i < spectrumBarCount; ++i) {
                const float fi = static_cast<float>(i);
                const float wave = 0.35f + 0.65f * std::abs(std::sin(animSeconds * 4.2f + fi * 0.45f)
                                                            * std::cos(animSeconds * 1.7f - fi * 0.22f));
                const float bh = 6.0f + wave * 32.0f * (0.4f + 0.6f * progress);
                const float bx = barStartX + fi * (barWidth + barGap);
                const float by = barBottom - bh;
                const juce::Colour barCol = (i % 3 == 0) ? colours::solo : colours::accent;
                g.setGradientFill(juce::ColourGradient(barCol.withAlpha(0.26f), bx, by,
                                                       barCol.withAlpha(0.03f), bx, barBottom, false));
                g.fillRoundedRectangle(bx, by, barWidth, bh, 3.0f);
            }

            // Pulsing radial glow + counter-rotating orbital neon arcs around the mascot.
            const float pulse = 1.0f + 0.04f * std::sin(animSeconds * 3.5f);
            juce::ColourGradient halo(colours::accent.withAlpha(0.30f), artCx, artCy,
                                      colours::accent.withAlpha(0.0f), artCx + 165.0f * pulse, artCy, true);
            halo.addColour(0.55, colours::solo.withAlpha(0.14f));
            g.setGradientFill(halo);
            g.fillEllipse(artCx - 165.0f * pulse, artCy - 165.0f * pulse, 330.0f * pulse, 330.0f * pulse);

            auto drawOrbitalArc = [&](float radius, float startAngle, float spanAngle, juce::Colour colour) {
                juce::Path arc;
                arc.addCentredArc(artCx, artCy, radius, radius, 0.0f, startAngle, startAngle + spanAngle, true);
                g.setColour(colour.withAlpha(0.22f));
                g.strokePath(arc, juce::PathStrokeType(6.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour(colour.withAlpha(0.92f));
                g.strokePath(arc, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            drawOrbitalArc(155.0f, animSeconds * 0.85f, juce::MathConstants<float>::pi * 1.15f, colours::accent);
            drawOrbitalArc(163.0f, -animSeconds * 0.65f, juce::MathConstants<float>::pi * 0.95f, colours::solo);

            drawArtwork(g, artBox);

            // Right-column typography and 16-pad step-sequencer LED progress bar.
            auto text = getLocalBounds().reduced(36, 36).withLeft(356);
            auto body = text.withTrimmedTop(40);
            g.setColour(colours::text);
            g.setFont(font(36.0f, true));
            g.drawText("Alien Studio", body.removeFromTop(44), juce::Justification::centredLeft, true);
            auto caption = font(12.0f, true);
            caption.setExtraKerningFactor(0.18f);
            g.setFont(caption);
            g.setColour(colours::accent);
            g.drawText("Digital Audio Workstation", body.removeFromTop(22), juce::Justification::centredLeft, true);
            body.removeFromTop(14);
            g.setColour(colours::textDim);
            g.setFont(font(14.0f));
            g.drawText("Free and open-source digital audio workstation", body.removeFromTop(22),
                       juce::Justification::centredLeft, true);
            g.setColour(colours::textFaint);
            g.setFont(monoFont(12.5f));
            g.drawText("Version " + version + "  |  C++20 / JUCE 8", body.removeFromTop(22),
                       juce::Justification::centredLeft, true);

            auto footer = text.removeFromBottom(36);
            auto ledRow = footer.removeFromBottom(12).toFloat();
            constexpr float ledGap = 4.0f;
            const float ledW = (ledRow.getWidth() - static_cast<float>(stepLedCount - 1) * ledGap)
                             / static_cast<float>(stepLedCount);
            const int litCount = litStepCount();
            for (int pad = 0; pad < stepLedCount; ++pad) {
                const auto padRect = juce::Rectangle<float>(ledRow.getX() + static_cast<float>(pad) * (ledW + ledGap),
                                                            ledRow.getY(), ledW, 11.0f);
                const bool lit = pad < litCount;
                const juce::Colour litCol = (pad % 4 == 0) ? colours::solo : colours::accent;
                g.setColour(lit ? litCol : colours::inset);
                g.fillRoundedRectangle(padRect, 2.5f);
                g.setColour(lit ? litCol : colours::line);
                g.drawRoundedRectangle(padRect.reduced(0.5f), 2.5f, 1.0f);
            }

            footer.removeFromBottom(4);
            if (target >= 0.99f) {
                g.setColour(colours::textFaint);
                g.setFont(monoFont(12.0f));
                g.drawText("CLICK TO ENTER", footer.removeFromRight(106), juce::Justification::centredRight, true);
            }
            g.setColour(progress >= 0.99f ? colours::accent : colours::textDim);
            g.setFont(monoFont(12.0f, true));
            g.drawText(telemetryText(), footer, juce::Justification::centredLeft, true);
        }

        g.setColour(colours::lineStrong);
        g.drawRoundedRectangle(card.reduced(0.5f), 14.0f, 1.0f);
    }

    // Target progress; the bar eases towards it.
    void setProgress(float p) { target = juce::jlimit(0.0f, 1.0f, p); }

private:
    juce::String version, status{"Starting"};
    int milestoneStep{0}, milestoneTotal{0};
    float progress{0.0f}, target{0.15f}, animSeconds{0.0f};
    bool fading{};
    juce::uint32 fadeStart{};

    void advanceAnimationFrame() {
        animSeconds = std::fmod(animSeconds + (1.0f / 60.0f), 628.3185f);
        if (std::abs(target - progress) < 0.001f) {
            progress = target;
            return;
        }
        progress += (target - progress) * 0.14f;
    }

    void timerCallback() override {
        if (fading) {
            const float t = static_cast<float>(juce::Time::getMillisecondCounter() - fadeStart) / 220.0f;
            if (t < 1.0f) { setAlpha(1.0f - t); return; }
            stopTimer();
            setVisible(false);
            juce::Component::SafePointer<SplashWindow> safe(this);
            juce::MessageManager::callAsync([safe] { if (safe != nullptr && safe->onDismissed) safe->onDismissed(); });
            return;
        }
        advanceAnimationFrame();
        if (isVisible()) repaint();
    }
    juce::DropShadower shadow{juce::DropShadow(juce::Colours::black.withAlpha(0.6f), 28, {0, 8})};
};

} // namespace alien::branding
