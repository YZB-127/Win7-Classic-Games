#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include "common/types.hpp"

namespace w7::render {

// Fast premultiplied 32-bit ARGB sprite backed by a Win32 DIB + HDC for ultra-fast AlphaBlend
struct Sprite {
    HDC hdc = nullptr;
    HBITMAP hbmp = nullptr;
    HBITMAP oldBmp = nullptr;
    int w = 0;
    int h = 0;

    Sprite() = default;
    ~Sprite() { release(); }
    Sprite(const Sprite&) = delete;
    Sprite& operator=(const Sprite&) = delete;
    Sprite(Sprite&& o) noexcept { *this = std::move(o); }
    Sprite& operator=(Sprite&& o) noexcept {
        if (this != &o) {
            release();
            hdc = o.hdc; hbmp = o.hbmp; oldBmp = o.oldBmp; w = o.w; h = o.h;
            o.hdc = nullptr; o.hbmp = nullptr; o.oldBmp = nullptr; o.w = o.h = 0;
        }
        return *this;
    }

    bool create(int width, int height);
    void release();
    bool valid() const noexcept { return hdc != nullptr && hbmp != nullptr && w > 0 && h > 0; }

    // Blit onto target HDC using hardware-accelerated AlphaBlend (premultiplied alpha)
    void blit(HDC dst, int x, int y, BYTE alpha = 255) const;
    // Opaque fast BitBlt (for full-screen cached backgrounds)
    void blitOpaque(HDC dst, int x, int y) const;
};

void addRoundedRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r);

// Cached Win7 green felt baize background (re-rendered only when size changes!)
void drawGreenFeltBackground(HDC dstHdc, float w, float h);

// Empty card slot (stock, foundation, freecell, empty tableau)
void drawEmptySlot(Gdiplus::Graphics& g, const RectF& rc,
                   const std::wstring& watermark = L"",
                   bool highlighted = false,
                   bool recycleIcon = false);

// Ultra-fast cached playing card renderer (pre-renders crisp GDI+ vector card once per card size, then blits via AlphaBlend!)
void drawCardCached(HDC dstHdc, const Card& card, const RectF& rc,
                    bool selected = false,
                    bool dragging = false,
                    BYTE alpha = 255);

// Direct vector card draw (used for custom sizes such as lobby mini-cards or celebration cards)
void drawCard(Gdiplus::Graphics& g, const Card& card, const RectF& rc,
              bool selected = false,
              bool dragging = false,
              bool dimmed = false);

// Draw crisp vector suit glyph centered at (cx, cy) with size s
void drawSuitGlyph(Gdiplus::Graphics& g, Suit suit, float cx, float cy, float size, const Gdiplus::Color& color);

// Animated AI / local hint highlight and directional arrow
void drawHintOverlay(Gdiplus::Graphics& g, const BoardHintVisual& hint, float animTime);

// Translucent Aero glass victory banner + fast cached celebration cards
void drawWinBanner(HDC dstHdc, float w, float h,
                   const std::wstring& title,
                   const std::wstring& subtitle,
                   const std::vector<CelebrationParticle>& particles);

// Smooth flying card animation helper shared by card games
struct FlyingCardAnim {
    Card card{};
    RectF from{};
    RectF to{};
    float elapsed = 0.0f;
    float duration = 0.16f;

    bool finished() const noexcept { return elapsed >= duration; }

    RectF currentRect() const noexcept {
        float t = std::clamp(elapsed / std::max(0.001f, duration), 0.0f, 1.0f);
        // Smooth cubic ease-out: fast lift-off, soft landing
        float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        return {
            from.x + (to.x - from.x) * ease,
            from.y + (to.y - from.y) * ease,
            from.w + (to.w - from.w) * ease,
            from.h + (to.h - from.h) * ease
        };
    }
};

} // namespace w7::render
