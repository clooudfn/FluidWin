// Vetro liquido disegnato da FluidWin (stili nuovi dei menu, menu.h, e delle anteprime, vetrina.h): lo sfondo sotto
// la finestra copiato e sfocato, un velo chiaro o scuro, l'ombra morbida, il bordo di luce, il riflesso che segue il
// mouse e la pillola blu. Le finestre che lo usano sono a pixel trasparenti (UpdateLayeredWindow con una DIB): il
// vetro di DWM non fa angoli piu' larghi di ~8 px ne' pezzi staccati, e non si anima a molla.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <vector>
#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <cstdint>

namespace liquido {

inline double ora() {
    LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
    return (double)q.QuadPart / (double)f.QuadPart;
}
// orologio delle animazioni di menu e anteprime: scorre un po' piu' in fretta di quello vero, cosi' aperture,
// chiusure, cascate e molle accelerano tutte insieme e restano in proporzione (l'utente le voleva un poco piu' rapide)
inline constexpr double VELOCITA = 1.15;
inline double tempo() { return ora() * VELOCITA; }

// molla smorzata da 0 a 1: supera l'arrivo del 7% circa e si ferma in ~0,55 s (l'apertura a molla del disegno)
inline double molla(double t) {
    if (t <= 0) return 0;
    if (t >= 0.8) return 1;   // (a 0,8 s manca un millesimo: si ferma qui, chi aspetta la fine sa quando)
    constexpr double z = 0.65, w = 13.0;
    const double wd = w * std::sqrt(1 - z * z);
    return 1 - std::exp(-z * w * t) * (std::cos(wd * t) + z * w / wd * std::sin(wd * t));
}
// la stessa molla stirata su una durata (s): arriva intorno a meta' e si ferma verso la fine
inline double mollaIn(double t, double durata) { return durata > 0 ? molla(t * 0.56 / durata) : 1.0; }
inline double esce(double k) { k = std::clamp(k, 0.0, 1.0); return 1 - (1 - k) * (1 - k) * (1 - k); }

// Sfondo copiato dallo schermo (r) prima che la finestra compaia, rimpicciolito di 4, sfocato (tre passate di media
// mobile: quasi una gaussiana di ~18 px) e piu' saturo, come il backdrop-filter del disegno. lum: quanto e' chiaro
struct Sfondo { std::vector<uint32_t> px; int w = 0, h = 0; float lum = 0.5f; RECT r{}; };
inline bool cattura(const RECT& r, Sfondo& s) {
    s.px.clear(); s.w = s.h = 0; s.r = r;
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;
    HDC sc = GetDC(nullptr);
    if (!sc) return false;
    HDC m = CreateCompatibleDC(sc);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* px = nullptr;
    HBITMAP b = CreateDIBSection(sc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    bool ok = false;
    if (m && b && px) {
        HGDIOBJ prima = SelectObject(m, b);
        ok = BitBlt(m, 0, 0, w, h, sc, r.left, r.top, SRCCOPY | CAPTUREBLT) != FALSE;
        GdiFlush();
        SelectObject(m, prima);
    }
    ReleaseDC(nullptr, sc);
    if (ok) {
        constexpr int F = 4, R = 4;
        const int sw = (w + F - 1) / F, sh = (h + F - 1) / F;
        std::vector<float> c((size_t)sw * sh * 3), t2(c.size());
        const uint8_t* src = (const uint8_t*)px;
        for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) {
            float a0 = 0, a1 = 0, a2 = 0; int n = 0;
            for (int yy = y * F; yy < std::min(h, y * F + F); yy++)
                for (int xx = x * F; xx < std::min(w, x * F + F); xx++) {
                    const uint8_t* q = src + ((size_t)yy * w + xx) * 4;
                    a0 += q[0]; a1 += q[1]; a2 += q[2]; n++;
                }
            float* o = &c[((size_t)y * sw + x) * 3];
            o[0] = a0 / (float)n; o[1] = a1 / (float)n; o[2] = a2 / (float)n;   // (n >= 1: x < sw, y < sh)
        }
        // media mobile su 2R+1 pixel, in orizzontale o in verticale; ai bordi si ripete l'ultimo pixel
        auto passata = [&](const std::vector<float>& a, std::vector<float>& o, bool orizz) {
            const int L = orizz ? sw : sh, N = orizz ? sh : sw;
            for (int j = 0; j < N; j++) {
                auto at = [&](int i) { const int ic = std::clamp(i, 0, L - 1); return (orizz ? (size_t)j * sw + ic : (size_t)ic * sw + j) * 3; };
                float s0 = 0, s1 = 0, s2 = 0;
                for (int i = -R; i <= R; i++) { const size_t q = at(i); s0 += a[q]; s1 += a[q + 1]; s2 += a[q + 2]; }
                for (int i = 0; i < L; i++) {
                    const size_t q = at(i);
                    o[q] = s0 / (2 * R + 1); o[q + 1] = s1 / (2 * R + 1); o[q + 2] = s2 / (2 * R + 1);
                    const size_t piu = at(i + R + 1), meno = at(i - R);
                    s0 += a[piu] - a[meno]; s1 += a[piu + 1] - a[meno + 1]; s2 += a[piu + 2] - a[meno + 2];
                }
            }
        };
        for (int k = 0; k < 3; k++) { passata(c, t2, true); passata(t2, c, false); }
        s.px.resize((size_t)sw * sh);
        double lum = 0;
        for (size_t i = 0; i < s.px.size(); i++) {
            const float bb = c[i * 3], g = c[i * 3 + 1], rr = c[i * 3 + 2];
            const float l = 0.0722f * bb + 0.7152f * g + 0.2126f * rr;
            lum += l;
            auto sat = [l](float v) { return (uint32_t)std::clamp(l + (v - l) * 1.6f, 0.0f, 255.0f); };
            s.px[i] = 0xFF000000u | (sat(rr) << 16) | (sat(g) << 8) | sat(bb);
        }
        s.lum = (float)(lum / ((double)s.px.size() * 255.0));
        s.w = sw; s.h = sh;
    }
    if (b) DeleteObject(b);
    if (m) DeleteDC(m);
    return ok;
}

// Pennelli del vetro di una finestra (fatti col suo render target) e il disegno di un pezzo di vetro
struct Vetro {
    ID2D1SolidColorBrush* pen = nullptr;          // (di chi usa Vetro: non lo libera)
    ID2D1Bitmap* sfondo = nullptr; ID2D1BitmapBrush* pVetro = nullptr;
    ID2D1LinearGradientBrush *pBordo = nullptr, *pPill = nullptr; ID2D1RadialGradientBrush* pLuce = nullptr;
    RECT rSfondo{}; int sfW = 0, sfH = 0;
    POINT finestra{};       // angolo della finestra sullo schermo (lo sfondo sfocato resta fermo sullo schermo)
    float velo = 0.3f, dpi = 1;
    bool scuro = false;

    void libera() {
        for (IUnknown* o : std::initializer_list<IUnknown*>{pVetro, sfondo, pBordo, pPill, pLuce}) if (o) o->Release();
        pVetro = nullptr; sfondo = nullptr; pBordo = nullptr; pPill = nullptr; pLuce = nullptr;
    }
    // sfondo nuovo (o nessuno: velo quasi pieno, un vetro opaco ma leggibile). Il velo dipende da quanto e' chiaro lo
    // sfondo: sopra uno sfondo scuro un velo chiaro leggero lascerebbe il testo nero illeggibile, e viceversa
    void mettiSfondo(ID2D1RenderTarget* rt, const Sfondo* s) {
        if (pVetro) { pVetro->Release(); pVetro = nullptr; }
        if (sfondo) { sfondo->Release(); sfondo = nullptr; }
        if (s && !s->px.empty() && s->w > 0 && s->h > 0) {
            rt->CreateBitmap(D2D1::SizeU((UINT32)s->w, (UINT32)s->h), s->px.data(), (UINT32)s->w * 4,
                             D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &sfondo);
            if (sfondo) rt->CreateBitmapBrush(sfondo, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                                                  D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), &pVetro);
            rSfondo = s->r; sfW = s->w; sfH = s->h;
        }
        if (!pVetro) velo = 0.92f;
        else velo = scuro ? std::clamp(0.34f + (s->lum - 0.35f) * 0.8f, 0.34f, 0.75f)
                          : std::clamp(0.24f + (0.75f - s->lum) * 0.8f, 0.24f, 0.72f);
    }
    bool crea(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* p, bool sc, float d) {
        libera();
        pen = p; scuro = sc; dpi = d;
        auto sfumatura = [&](std::initializer_list<D2D1_GRADIENT_STOP> s) {
            ID2D1GradientStopCollection* g = nullptr;
            rt->CreateGradientStopCollection(s.begin(), (UINT32)s.size(), &g);
            return g;
        };
        if (ID2D1GradientStopCollection* g = sfumatura({{0, D2D1::ColorF(1, 1, 1, scuro ? 0.45f : 0.85f)}, {0.32f, D2D1::ColorF(1, 1, 1, scuro ? 0.06f : 0.08f)},
                                                        {0.62f, D2D1::ColorF(1, 1, 1, 0)}, {1, D2D1::ColorF(1, 1, 1, scuro ? 0.22f : 0.4f)}})) {
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), g, &pBordo); g->Release();
        }
        if (ID2D1GradientStopCollection* g = sfumatura({{0, D2D1::ColorF(0.27f, 0.62f, 1.0f, 1)}, {1, D2D1::ColorF(0.04f, 0.47f, 0.96f, 1)}})) {
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), g, &pPill); g->Release();
        }
        if (ID2D1GradientStopCollection* g = sfumatura({{0, D2D1::ColorF(1, 1, 1, scuro ? 0.12f : 0.22f)}, {1, D2D1::ColorF(1, 1, 1, 0)}})) {
            rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, 180 * d, 180 * d), g, &pLuce); g->Release();
        }
        return pen && pBordo && pPill && pLuce;
    }

    // Ombra morbida sotto la forma (box-shadow 0 16 28 -12 circa): strati concentrici, dal piu' largo, con l'alfa di
    // ognuno scelta perche' la somma segua il profilo di una gaussiana (con strati uguali si vedevano i gradini)
    void ombra(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, float rg, float forza = 1) const {
        constexpr int N = 20;
        const float d = dpi, sigma = 13 * d, giu = std::min(16 * d, (r.bottom - r.top) * 0.35f), spread = -12 * d;
        const float picco = (scuro ? 0.5f : 0.34f) * forza;
        const float e0 = -2.2f * sigma, passo = 4.7f * sigma / N;
        auto profilo = [&](float s) { return picco * 0.5f * std::erfc(s / (sigma * 1.41421356f)); };   // alfa a distanza s dal bordo
        // un punto nella fascia j e' coperto dagli strati j..N-1 (quelli piu' larghi): 1 - a_j = P_j / P_(j+1)
        float dopo = 1, a[N];
        for (int j = N - 1; j >= 0; j--) {
            const float pj = 1 - profilo(e0 + passo * ((float)j - 0.5f));
            a[j] = std::clamp(1 - pj / dopo, 0.0f, 1.0f);
            dopo = pj;
        }
        for (int j = N - 1; j >= 0; j--) {   // (prima il piu' largo)
            const float e = spread + e0 + passo * (float)j;
            const D2D1_RECT_F o = {r.left - e, r.top - e + giu, r.right + e, r.bottom + e + giu};
            if (o.right - o.left < 2 || o.bottom - o.top < 2 || a[j] <= 0.002f) continue;
            const float ro = std::max(0.0f, std::min(rg + e, std::min(o.right - o.left, o.bottom - o.top) / 2));
            pen->SetColor(D2D1::ColorF(0, 0, 0, a[j]));
            rt->FillRoundedRectangle({o, ro, ro}, pen);
        }
    }

    // Un pezzo di vetro (forma, nelle coordinate di adesso del render target, che ha gia' la trasformazione M):
    // ombra, sfondo sfocato fermo sullo schermo, velo, riflesso attorno a luce (se luceSi) e bordo di luce
    void pezzo(ID2D1RenderTarget* rt, const D2D1::Matrix3x2F& M, const D2D1_ROUNDED_RECT& f, bool luceSi, D2D1_POINT_2F luce, float forzaOmbra = 1) const {
        const D2D1_RECT_F& r = f.rect;
        const float rg = f.radiusX, d = dpi;
        if (forzaOmbra > 0) ombra(rt, r, rg, forzaOmbra);
        // lo sfondo resta fermo sullo schermo mentre il pezzo cresce: il pennello si riporta indietro di M
        if (pVetro && sfW > 0 && sfH > 0) {
            D2D1::Matrix3x2F inv = M;
            if (inv.Invert()) {
                const float fx = (float)(rSfondo.right - rSfondo.left) / (float)sfW, fy = (float)(rSfondo.bottom - rSfondo.top) / (float)sfH;
                pVetro->SetTransform(D2D1::Matrix3x2F::Scale(fx, fy)
                                     * D2D1::Matrix3x2F::Translation((float)(rSfondo.left - finestra.x), (float)(rSfondo.top - finestra.y)) * inv);
                rt->FillRoundedRectangle(f, pVetro);
            }
        }
        pen->SetColor(scuro ? D2D1::ColorF(0.08f, 0.086f, 0.125f, velo) : D2D1::ColorF(1, 1, 1, velo));
        rt->FillRoundedRectangle(f, pen);
        if (luceSi) { pLuce->SetCenter(luce); rt->FillRoundedRectangle(f, pLuce); }
        // bordo di luce, sfumato a 155 gradi come nel disegno
        const float w = r.right - r.left, h = r.bottom - r.top, sx = 0.4226f, sy = 0.9063f;
        const float mezzo = (std::fabs(w * sx) + std::fabs(h * sy)) / 2, cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        pBordo->SetStartPoint({cx - sx * mezzo, cy - sy * mezzo}); pBordo->SetEndPoint({cx + sx * mezzo, cy + sy * mezzo});
        const float m = 0.6f * d;
        rt->DrawRoundedRectangle({{r.left + m, r.top + m, r.right - m, r.bottom - m}, std::max(0.0f, rg - m), std::max(0.0f, rg - m)}, pBordo, 1.2f * d);
    }

    // pillola blu di vetro: alone, sfumatura dall'alto e filo di luce (a: opacita')
    void pillola(ID2D1RenderTarget* rt, const D2D1_ROUNDED_RECT& f, float a) const {
        const float d = dpi;
        const D2D1_RECT_F& r = f.rect;
        pen->SetColor(D2D1::ColorF(0.04f, 0.52f, 1.0f, 0.16f * a));
        rt->FillRoundedRectangle({{r.left - 3 * d, r.top - 1 * d, r.right + 3 * d, r.bottom + 5 * d}, f.radiusX + 3 * d, f.radiusY + 3 * d}, pen);
        pPill->SetStartPoint({0, r.top}); pPill->SetEndPoint({0, r.bottom}); pPill->SetOpacity(a);
        rt->FillRoundedRectangle(f, pPill);
        pen->SetColor(D2D1::ColorF(1, 1, 1, 0.30f * a));
        rt->DrawRoundedRectangle({{r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f},
                                  std::max(0.0f, f.radiusX - 0.5f), std::max(0.0f, f.radiusY - 0.5f)}, pen, 1.0f);
    }
};

// Finestra a pixel trasparenti: una DIB a 32 bit su cui disegna un render target di Direct2D legato al suo DC, poi
// UpdateLayeredWindow. I pixel con alfa 0 non prendono il mouse (passa a cio' che sta sotto)
struct Tela {
    HDC dc = nullptr; HBITMAP dib = nullptr; HGDIOBJ prima = nullptr;
    ID2D1DCRenderTarget* rt = nullptr;
    int w = 0, h = 0;
    void libera() {
        if (rt) { rt->Release(); rt = nullptr; }
        if (dc) { if (prima) SelectObject(dc, prima); DeleteDC(dc); dc = nullptr; prima = nullptr; }
        if (dib) { DeleteObject(dib); dib = nullptr; }
        w = h = 0;
    }
    // (rifatta solo se cambia la misura; il render target resta, si rilega alla DIB nuova)
    bool misura(ID2D1Factory* f, int nw, int nh) {
        if (nw <= 0 || nh <= 0 || nw > 16384 || nh > 16384) return false;
        if (dc && dib && rt && nw == w && nh == h) return true;
        if (!rt && f) {
            const D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            f->CreateDCRenderTarget(&p, &rt);
            if (rt) rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // (pixel trasparenti: niente ClearType)
        }
        if (!rt) return false;
        if (!dc) dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = nw; bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP nuova = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!nuova || !bits) { if (nuova) DeleteObject(nuova); return false; }
        HGDIOBJ vecchia = SelectObject(dc, nuova);
        if (!prima) prima = vecchia;
        if (dib) DeleteObject(dib);
        dib = nuova;
        const RECT tutto{0, 0, nw, nh};
        // (la misura si ricorda solo se il legame riesce: altrimenti la prossima volta, con la stessa misura, non si
        // riproverebbe)
        if (FAILED(rt->BindDC(dc, &tutto))) { w = h = 0; return false; }
        w = nw; h = nh;
        return true;
    }
    // sullo schermo in (x, y) con opacita' alfa (0..255)
    void mostra(HWND fin, int x, int y, BYTE alfa) const {
        BLENDFUNCTION bf{AC_SRC_OVER, 0, alfa, AC_SRC_ALPHA};
        POINT dove{x, y}, zero{0, 0};
        SIZE sz{w, h};
        UpdateLayeredWindow(fin, nullptr, &dove, &sz, dc, &zero, 0, &bf, ULW_ALPHA);
    }
};

}  // namespace liquido
