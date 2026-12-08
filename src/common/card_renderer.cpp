#include "common/card_renderer.hpp"
#include <array>
#include <cmath>
#include <cstring>

namespace w7::render {

using namespace Gdiplus;

bool Sprite::create(int width, int height) {
    release();
    if (width <= 0 || height <= 0) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    hdc = CreateCompatibleDC(screen);
    hbmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);

    if (!hdc || !hbmp) {
        release();
        return false;
    }
    if (bits) {
        std::memset(bits, 0, static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    }
    oldBmp = static_cast<HBITMAP>(SelectObject(hdc, hbmp));
    w = width;
    h = height;
    return true;
}

void Sprite::release() {
    if (hdc) {
        if (oldBmp) SelectObject(hdc, oldBmp);
        if (hbmp) DeleteObject(hbmp);
        DeleteDC(hdc);
    }
    hdc = nullptr;
    hbmp = nullptr;
    oldBmp = nullptr;
    w = h = 0;
}

void Sprite::blit(HDC dst, int x, int y, BYTE alpha) const {
    if (!valid() || !dst) return;
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(dst, x, y, w, h, hdc, 0, 0, w, h, bf);
}

void Sprite::blitOpaque(HDC dst, int x, int y) const {
    if (!valid() || !dst) return;
    BitBlt(dst, x, y, w, h, hdc, 0, 0, SRCCOPY);
}

namespace {

// Cached Green Felt Background
struct FeltCache {
    Sprite sprite;
    int w = 0;
    int h = 0;

    void ensure(int width, int height) {
        if (w == width && h == height && sprite.valid()) return;
        w = width;
        h = height;
        if (!sprite.create(width, height)) return;

        Graphics g(sprite.hdc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);

        float fw = static_cast<float>(width);
        float fh = static_cast<float>(height);
        LinearGradientBrush baseBg(
            PointF(0, 0), PointF(0, fh),
            Color(255, 19, 102, 52),
            Color(255, 10, 62, 31));
        g.FillRectangle(&baseBg, 0.0f, 0.0f, fw, fh);

        GraphicsPath oval;
        oval.AddEllipse(-fw * 0.15f, -fh * 0.25f, fw * 1.3f, fh * 1.25f);
        PathGradientBrush radial(&oval);
        radial.SetCenterPoint(PointF(fw * 0.5f, fh * 0.32f));
        radial.SetCenterColor(Color(110, 52, 165, 92));
        Color surround[1] = { Color(0, 8, 45, 22) };
        int count = 1;
        radial.SetSurroundColors(surround, &count);
        g.FillRectangle(&radial, 0.0f, 0.0f, fw, fh);

        float sheenH = std::min(fh * 0.18f, 90.0f);
        LinearGradientBrush sheen(
            PointF(0, 0), PointF(0, sheenH),
            Color(32, 255, 255, 255),
            Color(0, 255, 255, 255));
        g.FillRectangle(&sheen, 0.0f, 0.0f, fw, sheenH);
    }
};

// Per-size sprite atlas cache for all 52 face-up cards + card back + selection glow overlay + drag shadow
struct CardSpriteAtlas {
    static constexpr int PAD = 8; // Margin around card for drop shadow & golden selection glow
    int cardW = 0;
    int cardH = 0;

    Sprite backSprite;
    std::array<Sprite, 52> faceSprites;
    std::array<bool, 52> faceReady{};
    Sprite selectGlowSprite;
    Sprite dragShadowSprite;

    void ensureSize(int w, int h) {
        if (w == cardW && h == cardH && backSprite.valid()) return;
        cardW = w;
        cardH = h;
        backSprite.release();
        for (auto& s : faceSprites) s.release();
        faceReady.fill(false);
        selectGlowSprite.release();
        dragShadowSprite.release();

        // Pre-render card back
        if (backSprite.create(w + PAD * 2, h + PAD * 2)) {
            Graphics g(backSprite.hdc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            Card backCard{ Suit::Spades, 1, false };
            drawCard(g, backCard, { static_cast<float>(PAD), static_cast<float>(PAD), static_cast<float>(w), static_cast<float>(h) });
        }

        // Pre-render golden selection glow overlay
        if (selectGlowSprite.create(w + PAD * 2, h + PAD * 2)) {
            Graphics g(selectGlowSprite.hdc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            float r = std::max(5.0f, w * 0.085f);
            GraphicsPath p;
            addRoundedRectPath(p, static_cast<float>(PAD), static_cast<float>(PAD), static_cast<float>(w), static_cast<float>(h), r);
            Pen glow(Color(165, 255, 215, 0), 5.0f);
            g.DrawPath(&glow, &p);
            Pen inner(Color(255, 255, 245, 130), 2.2f);
            g.DrawPath(&inner, &p);
        }

        // Pre-render extra drag shadow
        if (dragShadowSprite.create(w + PAD * 2, h + PAD * 2)) {
            Graphics g(dragShadowSprite.hdc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            float r = std::max(5.0f, w * 0.085f);
            GraphicsPath p;
            addRoundedRectPath(p, static_cast<float>(PAD + 5), static_cast<float>(PAD + 6), static_cast<float>(w), static_cast<float>(h), r);
            SolidBrush sh(Color(85, 0, 0, 0));
            g.FillPath(&sh, &p);
        }
    }

    const Sprite& getFace(const Card& c) {
        int idx = static_cast<int>(c.suit) * 13 + std::clamp(static_cast<int>(c.rank) - 1, 0, 12);
        if (!faceReady[idx]) {
            if (faceSprites[idx].create(cardW + PAD * 2, cardH + PAD * 2)) {
                Graphics g(faceSprites[idx].hdc);
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                // Note: AntiAliasGridFit preserves proper alpha channel in 32-bit premultiplied DIBs (ClearType leaves alpha=0!)
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                Card up = c;
                up.faceUp = true;
                drawCard(g, up, { static_cast<float>(PAD), static_cast<float>(PAD), static_cast<float>(cardW), static_cast<float>(cardH) });
                faceReady[idx] = true;
            }
        }
        return faceSprites[idx];
    }
};

FeltCache& feltCache() {
    static FeltCache fc;
    return fc;
}

CardSpriteAtlas& mainAtlas() {
    static CardSpriteAtlas a;
    return a;
}

CardSpriteAtlas& celebrationAtlas() {
    static CardSpriteAtlas a;
    return a;
}

} // namespace

void addRoundedRectPath(GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min(r * 2.0f, std::min(w, h));
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void drawGreenFeltBackground(HDC dstHdc, float w, float h) {
    int iw = std::max(1, static_cast<int>(std::ceil(w)));
    int ih = std::max(1, static_cast<int>(std::ceil(h)));
    auto& fc = feltCache();
    fc.ensure(iw, ih);
    fc.sprite.blitOpaque(dstHdc, 0, 0);
}

void drawCardCached(HDC dstHdc, const Card& card, const RectF& rc,
                    bool selected, bool dragging, BYTE alpha) {
    int iw = std::max(24, static_cast<int>(std::round(rc.w)));
    int ih = std::max(32, static_cast<int>(std::round(rc.h)));
    auto& atlas = mainAtlas();
    atlas.ensureSize(iw, ih);

    int x = static_cast<int>(std::round(rc.x)) - CardSpriteAtlas::PAD;
    int y = static_cast<int>(std::round(rc.y)) - CardSpriteAtlas::PAD;

    if (dragging) {
        atlas.dragShadowSprite.blit(dstHdc, x, y, alpha);
    }
    if (!card.faceUp) {
        atlas.backSprite.blit(dstHdc, x, y, alpha);
    } else {
        atlas.getFace(card).blit(dstHdc, x, y, alpha);
    }
    if (selected && card.faceUp) {
        atlas.selectGlowSprite.blit(dstHdc, x, y, alpha);
    }
}

void drawSuitGlyph(Graphics& g, Suit suit, float cx, float cy, float size, const Color& color) {
    SolidBrush brush(color);
    float s = size * 0.5f;

    switch (suit) {
        case Suit::Diamonds: {
            PointF pts[4] = {
                PointF(cx, cy - s),
                PointF(cx + s * 0.78f, cy),
                PointF(cx, cy + s),
                PointF(cx - s * 0.78f, cy)
            };
            g.FillPolygon(&brush, pts, 4);
            break;
        }
        case Suit::Hearts: {
            GraphicsPath p;
            p.AddBezier(cx, cy + s * 0.95f,
                        cx - s * 1.15f, cy + s * 0.15f,
                        cx - s * 1.10f, cy - s * 0.95f,
                        cx, cy - s * 0.28f);
            p.AddBezier(cx, cy - s * 0.28f,
                        cx + s * 1.10f, cy - s * 0.95f,
                        cx + s * 1.15f, cy + s * 0.15f,
                        cx, cy + s * 0.95f);
            p.CloseFigure();
            g.FillPath(&brush, &p);
            break;
        }
        case Suit::Spades: {
            GraphicsPath p;
            p.AddBezier(cx, cy - s * 0.98f,
                        cx + s * 1.15f, cy - s * 0.05f,
                        cx + s * 1.05f, cy + s * 0.78f,
                        cx, cy + s * 0.28f);
            p.AddBezier(cx, cy + s * 0.28f,
                        cx - s * 1.05f, cy + s * 0.78f,
                        cx - s * 1.15f, cy - s * 0.05f,
                        cx, cy - s * 0.98f);
            p.CloseFigure();
            g.FillPath(&brush, &p);
            PointF stem[3] = {
                PointF(cx, cy + s * 0.18f),
                PointF(cx + s * 0.36f, cy + s * 0.96f),
                PointF(cx - s * 0.36f, cy + s * 0.96f)
            };
            g.FillPolygon(&brush, stem, 3);
            break;
        }
        case Suit::Clubs: {
            float r = s * 0.44f;
            g.FillEllipse(&brush, cx - r, cy - s * 0.88f, r * 2.0f, r * 2.0f);
            g.FillEllipse(&brush, cx - s * 0.92f, cy - r * 0.42f, r * 2.0f, r * 2.0f);
            g.FillEllipse(&brush, cx + s * 0.92f - r * 2.0f, cy - r * 0.42f, r * 2.0f, r * 2.0f);
            g.FillEllipse(&brush, cx - r * 0.55f, cy - r * 0.45f, r * 1.1f, r * 1.1f);
            PointF stem[3] = {
                PointF(cx, cy + s * 0.12f),
                PointF(cx + s * 0.38f, cy + s * 0.96f),
                PointF(cx - s * 0.38f, cy + s * 0.96f)
            };
            g.FillPolygon(&brush, stem, 3);
            break;
        }
    }
}

void drawEmptySlot(Graphics& g, const RectF& rc, const std::wstring& watermark, bool highlighted, bool recycleIcon) {
    float radius = std::max(5.0f, rc.w * 0.09f);
    GraphicsPath path;
    addRoundedRectPath(path, rc.x, rc.y, rc.w, rc.h, radius);

    SolidBrush fill(highlighted ? Color(70, 120, 235, 165) : Color(55, 5, 36, 18));
    g.FillPath(&fill, &path);

    Pen border(highlighted ? Color(220, 255, 225, 90) : Color(120, 175, 225, 190), highlighted ? 2.2f : 1.4f);
    g.DrawPath(&border, &path);

    if (recycleIcon) {
        float r = std::min(rc.w, rc.h) * 0.24f;
        Pen rp(Color(160, 220, 250, 230), std::max(2.5f, rc.w * 0.045f));
        rp.SetStartCap(LineCapRound);
        rp.SetEndCap(LineCapRound);
        g.DrawArc(&rp, rc.centerX() - r, rc.centerY() - r, r * 2.0f, r * 2.0f, 35.0f, 290.0f);
    } else if (!watermark.empty()) {
        FontFamily ff(L"Segoe UI");
        Font font(&ff, std::max(11.0f, rc.w * 0.28f), FontStyleBold, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        SolidBrush tb(Color(95, 210, 245, 220));
        Gdiplus::RectF tr(rc.x, rc.y, rc.w, rc.h);
        g.DrawString(watermark.c_str(), -1, &font, tr, &sf, &tb);
    }
}

void drawCard(Graphics& g, const Card& card, const RectF& rc,
              bool selected, bool dragging, bool dimmed) {
    float radius = std::max(5.0f, rc.w * 0.085f);

    // Subtle crisp drop shadow
    {
        float shOff = dragging ? 5.0f : 2.2f;
        GraphicsPath sp;
        addRoundedRectPath(sp, rc.x + shOff, rc.y + shOff, rc.w, rc.h, radius);
        SolidBrush sb(dragging ? Color(100, 0, 0, 0) : Color(62, 0, 0, 0));
        g.FillPath(&sb, &sp);
    }

    GraphicsPath cardPath;
    addRoundedRectPath(cardPath, rc.x, rc.y, rc.w, rc.h, radius);

    if (!card.faceUp) {
        SolidBrush whiteBg(Color(255, 248, 250, 253));
        g.FillPath(&whiteBg, &cardPath);

        float pad = std::max(3.5f, rc.w * 0.06f);
        GraphicsPath innerPath;
        addRoundedRectPath(innerPath, rc.x + pad, rc.y + pad, rc.w - pad * 2.0f, rc.h - pad * 2.0f, radius * 0.65f);

        LinearGradientBrush blueGrad(
            PointF(rc.x, rc.y), PointF(rc.x + rc.w, rc.y + rc.h),
            Color(255, 34, 96, 194),
            Color(255, 18, 55, 130));
        g.FillPath(&blueGrad, &innerPath);

        Region oldClip;
        g.GetClip(&oldClip);
        g.SetClip(&innerPath, CombineModeIntersect);
        Pen latticePen(Color(48, 180, 220, 255), 1.0f);
        float step = std::max(7.0f, rc.w * 0.13f);
        for (float d = -rc.h; d < rc.w + rc.h; d += step) {
            g.DrawLine(&latticePen, rc.x + d, rc.y, rc.x + d - rc.h, rc.y + rc.h);
            g.DrawLine(&latticePen, rc.x + d, rc.y, rc.x + d + rc.h, rc.y + rc.h);
        }
        g.SetClip(&oldClip);

        Pen innerFrame(Color(150, 175, 215, 255), 1.2f);
        g.DrawPath(&innerFrame, &innerPath);

        float mw = rc.w * 0.34f;
        float mh = rc.h * 0.24f;
        SolidBrush medFill(Color(55, 255, 255, 255));
        Pen medPen(Color(180, 210, 235, 255), 1.2f);
        PointF diamond[4] = {
            PointF(rc.centerX(), rc.centerY() - mh * 0.5f),
            PointF(rc.centerX() + mw * 0.5f, rc.centerY()),
            PointF(rc.centerX(), rc.centerY() + mh * 0.5f),
            PointF(rc.centerX() - mw * 0.5f, rc.centerY())
        };
        g.FillPolygon(&medFill, diamond, 4);
        g.DrawPolygon(&medPen, diamond, 4);

        Pen outerBorder(Color(255, 65, 85, 115), 1.1f);
        g.DrawPath(&outerBorder, &cardPath);
        return;
    }

    LinearGradientBrush faceGrad(
        PointF(rc.x, rc.y), PointF(rc.x, rc.y + rc.h),
        Color(255, 255, 255, 255),
        Color(255, 241, 245, 249));
    g.FillPath(&faceGrad, &cardPath);

    Color ink = card.isRed() ? Color(255, 204, 24, 34) : Color(255, 24, 30, 42);
    if (dimmed) ink = Color(130, ink.GetR(), ink.GetG(), ink.GetB());

    float rankFontSize = std::max(14.0f, rc.w * 0.255f);
    FontFamily ff(L"Segoe UI");
    Font rankFont(&ff, rankFontSize, FontStyleBold, UnitPixel);
    SolidBrush inkBrush(ink);
    StringFormat leftFmt;
    leftFmt.SetAlignment(StringAlignmentNear);
    leftFmt.SetLineAlignment(StringAlignmentNear);

    std::wstring rankW = card.rankWStr();
    float padX = rc.w * 0.075f;
    float padY = rc.h * 0.025f;
    g.DrawString(rankW.c_str(), -1, &rankFont, PointF(rc.x + padX, rc.y + padY), &leftFmt, &inkBrush);

    float miniSuit = std::max(11.0f, rc.w * 0.195f);
    drawSuitGlyph(g, card.suit, rc.x + rc.w - padX - miniSuit * 0.55f, rc.y + padY + rankFontSize * 0.56f, miniSuit, ink);
    drawSuitGlyph(g, card.suit, rc.x + padX + (card.rank == 10 ? rankFontSize * 0.54f : rankFontSize * 0.36f),
                  rc.y + padY + rankFontSize * 1.44f, miniSuit * 0.82f, ink);

    float cx = rc.centerX();
    float cy = rc.centerY() + rc.h * 0.055f;

    if (card.rank == 1) {
        drawSuitGlyph(g, card.suit, cx, cy, rc.w * 0.48f, ink);
    } else if (card.rank >= 11) {
        float bx = rc.x + rc.w * 0.19f;
        float by = rc.y + rc.h * 0.22f;
        float bw = rc.w * 0.62f;
        float bh = rc.h * 0.58f;
        GraphicsPath courtBox;
        addRoundedRectPath(courtBox, bx, by, bw, bh, 4.0f);

        Color tint = card.isRed() ? Color(30, 215, 45, 55) : Color(26, 36, 70, 140);
        SolidBrush courtFill(tint);
        g.FillPath(&courtFill, &courtBox);
        Pen goldPen(Color(210, 198, 152, 48), 1.4f);
        g.DrawPath(&goldPen, &courtBox);

        Font royalFont(&ff, std::max(16.0f, rc.w * 0.34f), FontStyleBold, UnitPixel);
        StringFormat cf;
        cf.SetAlignment(StringAlignmentCenter);
        cf.SetLineAlignment(StringAlignmentCenter);
        Gdiplus::RectF rRect(bx, by + bh * 0.04f, bw, bh * 0.55f);
        g.DrawString(rankW.c_str(), -1, &royalFont, rRect, &cf, &inkBrush);

        drawSuitGlyph(g, card.suit, cx, by + bh * 0.72f, rc.w * 0.24f, ink);
    } else {
        float pxL = rc.x + rc.w * 0.31f;
        float pxC = rc.x + rc.w * 0.50f;
        float pxR = rc.x + rc.w * 0.69f;
        float pyT = rc.y + rc.h * 0.30f;
        float pyM1 = rc.y + rc.h * 0.44f;
        float pyC = rc.y + rc.h * 0.54f;
        float pyM2 = rc.y + rc.h * 0.64f;
        float pyB = rc.y + rc.h * 0.78f;
        float pipSz = rc.w * 0.175f;
        auto pip = [&](float x, float y) { drawSuitGlyph(g, card.suit, x, y, pipSz, ink); };

        switch (card.rank) {
            case 2: pip(pxC, pyT); pip(pxC, pyB); break;
            case 3: pip(pxC, pyT); pip(pxC, pyC); pip(pxC, pyB); break;
            case 4: pip(pxL, pyT); pip(pxR, pyT); pip(pxL, pyB); pip(pxR, pyB); break;
            case 5: pip(pxL, pyT); pip(pxR, pyT); pip(pxC, pyC); pip(pxL, pyB); pip(pxR, pyB); break;
            case 6: pip(pxL, pyT); pip(pxR, pyT); pip(pxL, pyC); pip(pxR, pyC); pip(pxL, pyB); pip(pxR, pyB); break;
            case 7: pip(pxL, pyT); pip(pxR, pyT); pip(pxC, pyM1); pip(pxL, pyC); pip(pxR, pyC); pip(pxL, pyB); pip(pxR, pyB); break;
            case 8: pip(pxL, pyT); pip(pxR, pyT); pip(pxC, pyM1); pip(pxL, pyC); pip(pxR, pyC); pip(pxC, pyM2); pip(pxL, pyB); pip(pxR, pyB); break;
            case 9:
                pip(pxL, pyT); pip(pxR, pyT);
                pip(pxL, pyM1 + (pyC - pyM1) * 0.25f); pip(pxR, pyM1 + (pyC - pyM1) * 0.25f);
                pip(pxC, pyC);
                pip(pxL, pyM2 - (pyM2 - pyC) * 0.25f + (pyB - pyM2) * 0.2f); pip(pxR, pyM2 - (pyM2 - pyC) * 0.25f + (pyB - pyM2) * 0.2f);
                pip(pxL, pyB); pip(pxR, pyB);
                break;
            case 10:
                pip(pxL, pyT); pip(pxR, pyT);
                pip(pxC, (pyT + pyM1) * 0.52f);
                pip(pxL, pyM1 + 2.0f); pip(pxR, pyM1 + 2.0f);
                pip(pxL, pyM2 - 2.0f); pip(pxR, pyM2 - 2.0f);
                pip(pxC, (pyM2 + pyB) * 0.50f);
                pip(pxL, pyB); pip(pxR, pyB);
                break;
        }
    }

    StringFormat rightFmt;
    rightFmt.SetAlignment(StringAlignmentFar);
    rightFmt.SetLineAlignment(StringAlignmentFar);
    Gdiplus::RectF brRect(rc.x, rc.y, rc.w - padX, rc.h - padY);
    g.DrawString(rankW.c_str(), -1, &rankFont, brRect, &rightFmt, &inkBrush);

    if (selected) {
        Pen glow(Color(160, 255, 215, 0), 4.5f);
        g.DrawPath(&glow, &cardPath);
        Pen inner(Color(255, 255, 240, 120), 2.0f);
        g.DrawPath(&inner, &cardPath);
    } else {
        Pen border(Color(255, 130, 145, 160), 1.15f);
        g.DrawPath(&border, &cardPath);
    }
}

void drawHintOverlay(Graphics& g, const BoardHintVisual& hint, float animTime) {
    if (!hint.active) return;

    float pulse = 0.55f + 0.45f * std::sin(animTime * 6.0f);
    BYTE alpha = static_cast<BYTE>(140 + 115 * pulse);
    Color cMain = hint.isDanger ? Color(alpha, 255, 75, 75) : Color(alpha, 255, 215, 0);
    Color cFill = hint.isDanger ? Color(45, 255, 65, 65) : Color(42, 255, 225, 45);

    auto drawBox = [&](const RectF& rc, Color stroke, Color fill) {
        GraphicsPath p;
        addRoundedRectPath(p, rc.x - 3.0f, rc.y - 3.0f, rc.w + 6.0f, rc.h + 6.0f, 8.0f);
        SolidBrush fb(fill);
        g.FillPath(&fb, &p);
        Pen pen(stroke, 3.2f);
        g.DrawPath(&pen, &p);
    };

    drawBox(hint.fromRect, cMain, cFill);

    if (hint.hasTarget) {
        Color cTarget(alpha, 65, 235, 255);
        drawBox(hint.toRect, cTarget, Color(38, 65, 235, 255));

        PointF p0(hint.fromRect.centerX(), hint.fromRect.centerY());
        PointF p1(hint.toRect.centerX(), hint.toRect.centerY());
        float dist = std::hypot(p1.X - p0.X, p1.Y - p0.Y);
        if (dist > 10.0f) {
            Pen arrowShadow(Color(140, 0, 0, 0), 6.0f);
            arrowShadow.SetEndCap(LineCapArrowAnchor);
            g.DrawLine(&arrowShadow, p0.X + 2, p0.Y + 2, p1.X + 2, p1.Y + 2);

            Pen arrowPen(Color(240, 255, 230, 75), 3.6f);
            arrowPen.SetEndCap(LineCapArrowAnchor);
            g.DrawLine(&arrowPen, p0, p1);
        }
    }

    if (!hint.label.empty()) {
        FontFamily ff(L"Microsoft YaHei UI");
        Font font(&ff, 13.0f, FontStyleBold, UnitPixel);
        RectF badgeRect;
        badgeRect.w = std::max(120.0f, static_cast<float>(hint.label.size()) * 11.5f + 22.0f);
        badgeRect.h = 26.0f;
        badgeRect.x = std::max(8.0f, hint.fromRect.centerX() - badgeRect.w * 0.5f);
        badgeRect.y = std::max(8.0f, hint.fromRect.y - 34.0f);

        GraphicsPath bp;
        addRoundedRectPath(bp, badgeRect.x, badgeRect.y, badgeRect.w, badgeRect.h, 6.0f);
        SolidBrush bg(Color(225, 18, 28, 42));
        g.FillPath(&bg, &bp);
        Pen pen(cMain, 1.5f);
        g.DrawPath(&pen, &bp);

        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        SolidBrush tb(Color(255, 255, 245, 200));
        g.DrawString(hint.label.c_str(), -1, &font, Gdiplus::RectF(badgeRect.x, badgeRect.y, badgeRect.w, badgeRect.h), &sf, &tb);
    }
}

void drawWinBanner(HDC dstHdc, float w, float h,
                   const std::wstring& title,
                   const std::wstring& subtitle,
                   const std::vector<CelebrationParticle>& particles) {
    // Fast cached bouncing celebration cards
    auto& cAtlas = celebrationAtlas();
    cAtlas.ensureSize(64, 90);
    for (const auto& pt : particles) {
        if (pt.isCard) {
            int x = static_cast<int>(std::round(pt.x - 32.0f)) - CardSpriteAtlas::PAD;
            int y = static_cast<int>(std::round(pt.y - 45.0f)) - CardSpriteAtlas::PAD;
            cAtlas.getFace(pt.card).blit(dstHdc, x, y);
        }
    }

    Graphics g(dstHdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    for (const auto& pt : particles) {
        if (!pt.isCard) {
            SolidBrush b(Color(pt.color));
            g.FillEllipse(&b, pt.x - 5.0f, pt.y - 5.0f, 10.0f, 10.0f);
        }
    }

    float bw = std::min(460.0f, w - 40.0f);
    float bh = 150.0f;
    float bx = (w - bw) * 0.5f;
    float by = (h - bh) * 0.5f;

    GraphicsPath p;
    addRoundedRectPath(p, bx, by, bw, bh, 14.0f);
    SolidBrush shadow(Color(110, 0, 0, 0));
    GraphicsPath sp;
    addRoundedRectPath(sp, bx + 5, by + 6, bw, bh, 14.0f);
    g.FillPath(&shadow, &sp);

    LinearGradientBrush glass(
        PointF(bx, by), PointF(bx, by + bh),
        Color(235, 22, 58, 96),
        Color(235, 12, 34, 62));
    g.FillPath(&glass, &p);

    Pen border(Color(220, 255, 220, 105), 2.2f);
    g.DrawPath(&border, &p);

    FontFamily ff(L"Microsoft YaHei UI");
    Font titleFont(&ff, 28.0f, FontStyleBold, UnitPixel);
    Font subFont(&ff, 15.0f, FontStyleRegular, UnitPixel);
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);

    SolidBrush goldBrush(Color(255, 255, 230, 120));
    SolidBrush whiteBrush(Color(240, 235, 245, 255));
    g.DrawString(title.c_str(), -1, &titleFont, Gdiplus::RectF(bx, by + 20.0f, bw, 52.0f), &sf, &goldBrush);
    g.DrawString(subtitle.c_str(), -1, &subFont, Gdiplus::RectF(bx + 16.0f, by + 76.0f, bw - 32.0f, 56.0f), &sf, &whiteBrush);
}

} // namespace w7::render
