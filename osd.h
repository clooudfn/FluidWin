// Indicatore del volume al posto di quello di Windows: una pillola di vetro che scende in alto al centro mentre
// si premono i tasti del volume, poi sparisce. I tasti li intercetta il gancio di tastiera di FluidWin (che cambia
// il volume da se'): quello di Windows non compare piu'. Se FluidWin si chiude il gancio sparisce e torna quello
// di Windows.
#pragma once
#include "vetro.h"
#include <uiautomationclient.h>
#include <wrl/client.h>

namespace osd {

inline bool indicatoreWindows(HWND h) {
    wchar_t classe[48];
    if (!IsWindowVisible(h) || !GetClassNameW(h, classe, ARRAYSIZE(classe)) ||
        (wcscmp(classe, L"XamlExplorerHostIslandWindow") && wcscmp(classe, L"XamlExplorerHostIslandWindow_WASDK"))) return false;
    DWORD processo = 0, shell = 0;
    GetWindowThreadProcessId(h, &processo);
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    if (!processo || processo != shell) return false;
    using LeggiBanda = BOOL (WINAPI*)(HWND, DWORD*);
    static const auto leggiBanda = reinterpret_cast<LeggiBanda>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetWindowBand"));
    DWORD banda = 0;
    return leggiBanda && leggiBanda(h, &banda) && banda == 18;   // ZBID_ABOVELOCK_UX
}

// A 0 o 100 il tasto puo' aprire il flyout senza cambiare il livello. La finestra e' condivisa
// con altri indicatori, percio' in quel caso si cerca il cursore della luminosita' visibile.
inline bool indicatoreDellaLuminosita(HWND h) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomation2> ui;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ui)))) return false;
    ui->put_ConnectionTimeout(100);
    ui->put_TransactionTimeout(100);
    ComPtr<IUIAutomationElement> radice, cursore;
    if (FAILED(ui->ElementFromHandle(h, &radice)) || !radice) return false;
    VARIANT id{};
    id.vt = VT_BSTR; id.bstrVal = SysAllocString(L"brightnessSlider");
    if (!id.bstrVal) return false;
    ComPtr<IUIAutomationCondition> condizione;
    const HRESULT hr = ui->CreatePropertyConditionEx(UIA_AutomationIdPropertyId, id, PropertyConditionFlags_IgnoreCase, &condizione);
    VariantClear(&id);
    if (FAILED(hr) || FAILED(radice->FindFirst(TreeScope_Descendants, condizione.Get(), &cursore)) || !cursore) return false;
    BOOL fuori = TRUE;
    return SUCCEEDED(cursore->get_CurrentIsOffscreen(&fuori)) && !fuori;
}

class Indicatore {
public:
    bool inizializza() {
        return v.crea(L"FluidWin.Volume", vetro::procedura<Indicatore>, this, false);
    }

    // livello 0..1; muto. Ricomincia il conto alla rovescia se e' gia' a schermo
    void mostra(float livello, bool muto) {
        if (!v.fin) return;
        KillTimer(v.fin, 2);
        livelloObj = livello; this->muto = muto;
        const ULONGLONG ora = vetro::ms();
        if (stato == 0) {   // da nascosto: entra
            v.aggiornaTema();
            const RECT a = vetro::areaPrincipale();
            v.dpi = vetro::dpiMonitor(MonitorFromPoint({a.left, a.top}, MONITOR_DEFAULTTOPRIMARY));
            const int w = (int)std::lround(300 * v.dpi), h = (int)std::lround(52 * v.dpi);
            x = (a.left + a.right - w) / 2; y = a.top + (int)std::lround(14 * v.dpi);
            v.posiziona(x, y - (int)std::lround(12 * v.dpi), w, h, HWND_TOPMOST, SWP_SHOWWINDOW);
            // (rifatto se la scala e' cambiata, per esempio il principale ora al 150%: R20261121-120306 su S18)
            if (fmt && fDpi != v.dpi) { fmt->Release(); fmt = nullptr; }
            if (!fmt) { fmt = v.formato(13.5f * v.dpi, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING); fDpi = v.dpi; }
            livelloVis = livello;
            t0 = ora; stato = 1;
            vetro::battito(v.fin, 1);
        } else if (stato == 3) {
            stato = 1; t0 = ora - (ULONGLONG)(k * 180);
            vetro::battito(v.fin, 1);
        } else if (stato == 2 && std::fabs(livelloObj - livelloVis) < 0.002f) {
            livelloVis = livelloObj;
            tFine = ora + 1400;
            disegna();
            SetTimer(v.fin, 2, 1400, nullptr);
            return;
        } else {
            vetro::battito(v.fin, 1);
        }
        tFine = ora + 1400;
        disegna();
    }

    void chiudi() {
        if (v.fin) { KillTimer(v.fin, 2); vetro::fermaBattito(v.fin, 1); }
        rilasciaGeometrie();
        if (fmt) fmt->Release();
        fmt = nullptr;
        v.chiudi();
    }

    bool messaggio(HWND, UINT m, WPARAM w, LPARAM, LRESULT& r) {
        if (m == WM_TIMER && w == 1) { passo(); r = 0; return true; }
        if (m == WM_TIMER && w == 2) {
            KillTimer(v.fin, 2);
            if (stato == 2) { stato = 3; t0 = vetro::ms(); vetro::battito(v.fin, 1); }
            r = 0; return true;
        }
        if (m == WM_PAINT) { disegna(); r = 0; return true; }
        if (m == WM_MOUSEACTIVATE) { r = MA_NOACTIVATE; return true; }
        return false;
    }

private:
    vetro::Finestra v;
    IDWriteTextFormat* fmt = nullptr;
    ID2D1PathGeometry* gCono = nullptr;
    ID2D1PathGeometry* gOnda[2]{};
    float fDpi = 0, gDpi = 0;   // scala a cui sono fatti fmt e le geometrie fisse
    int gH = 0;
    int stato = 0;   // 0 nascosto, 1 entra, 2 fermo, 3 esce
    ULONGLONG t0 = 0, tFine = 0;
    double k = 0;
    float livelloObj = 0, livelloVis = 0;
    bool muto = false;
    int x = 0, y = 0;

    void passo() {
        const ULONGLONG ora = vetro::ms();
        if (stato == 1) { k = std::min(1.0, (ora - t0) / 180.0); if (k >= 1) stato = 2; }
        else if (stato == 2 && ora >= tFine) { stato = 3; t0 = ora; }
        else if (stato == 3) {
            k = 1 - std::min(1.0, (ora - t0) / 220.0);
            if (k <= 0) { stato = 0; vetro::fermaBattito(v.fin, 1); ShowWindow(v.fin, SW_HIDE); return; }
        }
        if (std::fabs(livelloObj - livelloVis) < 0.002f) livelloVis = livelloObj;
        else livelloVis += (livelloObj - livelloVis) * 0.35f;   // la barra scorre fino al valore nuovo
        const double e = vetro::uscita(k);
        SetWindowPos(v.fin, HWND_TOPMOST, x, y - (int)std::lround((1 - e) * 12 * v.dpi), 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
        v.alfa(e);
        disegna();
        // fermo con il livello gia' arrivato: si spegne il battito continuo e si aspetta solo la scadenza
        if (stato == 2 && livelloVis == livelloObj && ora < tFine) {
            vetro::fermaBattito(v.fin, 1);
            SetTimer(v.fin, 2, (UINT)std::max<ULONGLONG>(1, tFine - ora), nullptr);
        }
    }

    void rilasciaGeometrie() {
        if (gCono) { gCono->Release(); gCono = nullptr; }
        for (auto*& a : gOnda) if (a) { a->Release(); a = nullptr; }
        gDpi = 0; gH = 0;
    }

    void preparaGeometrie() {
        if (gCono && gDpi == v.dpi && gH == v.H) return;
        rilasciaGeometrie();
        if (!v.f2d) return;
        const float d = v.dpi, sx = 22 * d, cy = v.H / 2.0f;
        ID2D1GeometrySink* sg = nullptr;
        if (SUCCEEDED(v.f2d->CreatePathGeometry(&gCono)) && SUCCEEDED(gCono->Open(&sg))) {
            sg->BeginFigure({sx - 6 * d, cy - 3.5f * d}, D2D1_FIGURE_BEGIN_FILLED);
            const D2D1_POINT_2F p[] = {{sx - 2 * d, cy - 3.5f * d}, {sx + 3 * d, cy - 8 * d}, {sx + 3 * d, cy + 8 * d}, {sx - 2 * d, cy + 3.5f * d}, {sx - 6 * d, cy + 3.5f * d}};
            sg->AddLines(p, 5); sg->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sg->Close())) { gCono->Release(); gCono = nullptr; }
            sg->Release();
        } else if (gCono) { gCono->Release(); gCono = nullptr; }
        for (int i = 0; i < 2; i++) {
            const float r = (i == 0 ? 6.5f : 11.0f) * d;
            ID2D1GeometrySink* s = nullptr;
            if (SUCCEEDED(v.f2d->CreatePathGeometry(&gOnda[i])) && SUCCEEDED(gOnda[i]->Open(&s))) {
                s->BeginFigure({sx + 3 * d + r * 0.6f, cy - r * 0.8f}, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1::ArcSegment({sx + 3 * d + r * 0.6f, cy + r * 0.8f}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                if (FAILED(s->Close())) { gOnda[i]->Release(); gOnda[i] = nullptr; }
                s->Release();
            } else if (gOnda[i]) { gOnda[i]->Release(); gOnda[i] = nullptr; }
        }
        gDpi = v.dpi; gH = v.H;
    }

    void disegna() {
        if (!v.inizia()) return;
        preparaGeometrie();
        const float d = v.dpi, W = (float)v.W, H = (float)v.H, cy = H / 2;
        const D2D1_COLOR_F ink = v.inchiostro();
        // altoparlante
        const float sx = 22 * d;
        v.pen->SetColor(ink);
        if (gCono) v.rt->FillGeometry(gCono, v.pen);
        const float liv = muto ? 0.0f : livelloVis;
        if (muto) {
            v.rt->DrawLine({sx + 7 * d, cy - 4 * d}, {sx + 15 * d, cy + 4 * d}, v.pen, 1.8f * d);
            v.rt->DrawLine({sx + 15 * d, cy - 4 * d}, {sx + 7 * d, cy + 4 * d}, v.pen, 1.8f * d);
        } else {
            for (int i = 0; i < 2; i++) {
                if (liv < (i == 0 ? 0.01f : 0.5f)) break;
                if (gOnda[i]) v.rt->DrawGeometry(gOnda[i], v.pen, 1.8f * d);
            }
        }
        // barra
        const D2D1_RECT_F b = {56 * d, cy - 4 * d, W - 64 * d, cy + 4 * d};
        v.pen->SetColor(v.scuro ? D2D1::ColorF(1, 1, 1, 0.18f) : D2D1::ColorF(0, 0, 0, 0.12f));
        v.rt->FillRoundedRectangle({b, 4 * d, 4 * d}, v.pen);
        if (liv > 0.005f) {
            v.pen->SetColor(v.scuro ? D2D1::ColorF(1, 1, 1, 0.95f) : D2D1::ColorF(0.1f, 0.1f, 0.12f, 0.85f));
            v.rt->FillRoundedRectangle({{b.left, b.top, b.left + std::max(8 * d, (b.right - b.left) * liv), b.bottom}, 4 * d, 4 * d}, v.pen);
        }
        wchar_t t[16]; swprintf(t, 16, muto ? testi::t(L"Muto", L"Muted") : L"%d", (int)std::lround(livelloObj * 100));
        v.testo(t, fmt, {W - 60 * d, 0, W - 18 * d, H}, ink);
        v.finisci();
    }
};

}  // namespace osd
