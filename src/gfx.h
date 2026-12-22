// Рисование: Direct2D без видеокарты (программный режим), чтобы не держать видеопамять и не будить GPU.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <string>
#include <map>
#include <vector>
using Microsoft::WRL::ComPtr;
typedef D2D1_COLOR_F Col;
inline Col C(unsigned rgb, float a = 1) { return D2D1::ColorF(rgb, a); }
struct Rc { float x, y, w, h; };

class Gfx {
    ComPtr<ID2D1Factory> f; ComPtr<IDWriteFactory> dw; ComPtr<ID2D1DCRenderTarget> rt; ComPtr<ID2D1SolidColorBrush> br;
    std::map<int, ComPtr<IDWriteTextFormat>> fm; std::wstring fam = L"Segoe UI";
    HBITMAP bmp = nullptr, old = nullptr; int W = 0, H = 0;
    ID2D1Brush* b(Col c) { br->SetColor(c); return br.Get(); }
    IDWriteTextFormat* fmt(float size, bool bold)
    {
        auto& p = fm[(int)(size * 10) * 2 + bold];
        if (!p) { dw->CreateTextFormat(fam.c_str(), nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &p); }
        return p.Get();
    }
public:
    HDC dc = nullptr; bool measure = false;
    enum { L = 0, R = 1, M = 2 };
    bool init()
    {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, f.GetAddressOf()))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)dw.GetAddressOf()))) return false;
        ComPtr<IDWriteFontCollection> c; UINT32 i; BOOL e = FALSE;
        if (SUCCEEDED(dw->GetSystemFontCollection(&c)) && SUCCEEDED(c->FindFamilyName(L"Segoe UI Variable Text", &i, &e)) && e) fam = L"Segoe UI Variable Text";
        dc = CreateCompatibleDC(nullptr); return dc != nullptr;
    }
    ~Gfx() { if (dc) { if (bmp) { SelectObject(dc, old); DeleteObject(bmp); } DeleteDC(dc); } }
    bool begin(int w, int h, float scale, Col bg)
    {
        if (measure) return true;
        if (w != W || h != H || !bmp) {
            if (bmp) { SelectObject(dc, old); DeleteObject(bmp); }
            BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB }; void* p;
            bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &p, nullptr, 0); if (!bmp) return false;
            old = (HBITMAP)SelectObject(dc, bmp); W = w; H = h;
        }
        if (!rt) {
            auto pr = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(f->CreateDCRenderTarget(&pr, &rt))) return false;
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            rt->CreateSolidColorBrush(C(0), &br);
        }
        RECT r{ 0, 0, w, h }; if (FAILED(rt->BindDC(dc, &r))) return false;
        rt->BeginDraw(); rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale)); rt->Clear(bg); return true;
    }
    void end() { if (measure) return; if (rt->EndDraw() == D2DERR_RECREATE_TARGET) { br.Reset(); rt.Reset(); } GdiFlush(); }
    void fill(Rc r, Col c, float rad = 0)
    {
        if (measure) return; D2D1_RECT_F q{ r.x, r.y, r.x + r.w, r.y + r.h };
        if (rad > 0) rt->FillRoundedRectangle({ q, rad, rad }, b(c)); else rt->FillRectangle(q, b(c));
    }
    void frame(Rc r, Col c, float rad, float t = 1)
    {
        if (measure) return; float o = t / 2; rt->DrawRoundedRectangle({ { r.x + o, r.y + o, r.x + r.w - o, r.y + r.h - o }, rad, rad }, b(c), t);
    }
    void dot(float x, float y, float r, Col c) { if (!measure) rt->FillEllipse({ { x, y }, r, r }, b(c)); }
    void ring(float cx, float cy, float r, float t, Col track, Col c, int pct)
    {
        if (measure) return; rt->DrawEllipse({ { cx, cy }, r, r }, b(track), t);
        if (pct <= 0) return;
        if (pct >= 100) { rt->DrawEllipse({ { cx, cy }, r, r }, b(c), t); return; }
        ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s; f->CreatePathGeometry(&g); g->Open(&s);
        float a = pct / 100.f * 6.2831853f;
        s->BeginFigure({ cx, cy - r }, D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddArc({ { cx + r * sinf(a), cy - r * cosf(a) }, { r, r }, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, pct > 50 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL });
        s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close(); rt->DrawGeometry(g.Get(), b(c), t);
    }
    void graph(Rc r, const unsigned char* v, int n, int cap, Col c)
    {
        if (measure || n < 2) return;
        for (int pass = 0; pass < 2; pass++) {
            ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s; f->CreatePathGeometry(&g); g->Open(&s);
            float st = r.w / (cap - 1), x = r.x + r.w - st * (n - 1), k = (r.h - 4) / 100.f;
            auto y = [&](int i) { return r.y + r.h - 1.5f - v[cap - n + i] * k; };
            if (pass == 0) { s->BeginFigure({ x, r.y + r.h }, D2D1_FIGURE_BEGIN_FILLED); s->AddLine({ x, y(0) }); }
            else s->BeginFigure({ x, y(0) }, D2D1_FIGURE_BEGIN_HOLLOW);
            for (int i = 1; i < n; i++) s->AddLine({ x + st * i, y(i) });
            if (pass == 0) s->AddLine({ r.x + r.w, r.y + r.h });
            s->EndFigure(pass ? D2D1_FIGURE_END_OPEN : D2D1_FIGURE_END_CLOSED); s->Close();
            Col k2 = c; k2.a = pass ? 1.f : 0.28f;
            if (pass) rt->DrawGeometry(g.Get(), b(k2), 1.5f); else rt->FillGeometry(g.Get(), b(k2));
        }
    }
    void text(const std::wstring& s, Rc r, float size, bool bold, int al, Col c)
    {
        if (measure) return; auto t = fmt(size, bold);
        t->SetTextAlignment((DWRITE_TEXT_ALIGNMENT)al); t->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); t->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        rt->DrawText(s.c_str(), (UINT32)s.size(), t, { r.x, r.y, r.x + r.w, r.y + r.h }, b(c), D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    float width(const std::wstring& s, float size, bool bold)
    {
        ComPtr<IDWriteTextLayout> l; auto t = fmt(size, bold); t->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TEXT_METRICS m{}; if (SUCCEEDED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), t, 2000, 100, &l))) l->GetMetrics(&m); return m.widthIncludingTrailingWhitespace;
    }
    float para(const std::wstring& s, float x, float y, float w, float size, Col c)     // абзац с переносами, возвращает высоту
    {
        ComPtr<IDWriteTextLayout> l; auto t = fmt(size, false); t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING); t->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR); t->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        DWRITE_TEXT_METRICS m{}; if (FAILED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), t, w, 1000, &l))) return 0;
        l->GetMetrics(&m); if (!measure) rt->DrawTextLayout({ x, y }, l.Get(), b(c)); return m.height;
    }
};
