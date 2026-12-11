// Base comune per le finestre "di vetro" di FluidWin fuori dal dock (indicatore del volume, banner delle notifiche,
// panoramica, ricerca, impostazioni): vetro acrilico di Windows 11 con gli angoli di DWM, disegno Direct2D sopra e
// dissolvenza con l'alfa della finestra. E' lo stesso schema dei menu (menu.h).
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include "raggio.h"
#include "ritmo.h"   // (battito al ritmo dello schermo di ogni finestra)
#include "fabbriche.h"
#include "testi.h"   // lingua dell'interfaccia (per tutte le finestre di vetro)

namespace vetro {

inline bool temaScuro() {
    DWORD v = 1, n = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n);
    return v == 0;
}

// Inter se c'e' (il font di sistema scelto per FluidWin), altrimenti quello di Windows 11
inline const wchar_t* famiglia(IDWriteFactory* f) {
    IDWriteFontCollection* c = nullptr; f->GetSystemFontCollection(&c, FALSE);
    const wchar_t* scelta = L"Segoe UI Variable Text";
    for (const wchar_t* n : {L"Inter Variable", L"Inter Variable Text", L"Inter"}) {
        UINT32 i = 0; BOOL e = FALSE; if (c) c->FindFamilyName(n, &i, &e);
        if (e) { scelta = n; break; }
    }
    if (c) c->Release();
    return scelta;
}

inline float dpiMonitor(HMONITOR mon) {
    UINT dx = 96, dy = 96;
    if (HMODULE sh = GetModuleHandleW(L"shcore.dll") ? GetModuleHandleW(L"shcore.dll") : LoadLibraryW(L"shcore.dll")) {
        typedef HRESULT (WINAPI *Fn)(HMONITOR, int, UINT*, UINT*);
        if (auto f = (Fn)GetProcAddress(sh, "GetDpiForMonitor")) if (SUCCEEDED(f(mon, 0, &dx, &dy))) return dx / 96.0f;
    }
    return 1.0f;
}

// Lo schermo dove sta il dock (si sposta col mouse sul bordo in basso di un altro schermo, come su macOS): vuoto
// finche' il dock non c'e'. Lo usa solo il thread principale
inline RECT& schermoDock() { static RECT r{}; return r; }

// Lo schermo "di lavoro" di FluidWin: quello del dock (volume, ricerca, banner, impostazioni, panoramica compaiono
// li'), altrimenti il principale
inline RECT areaPrincipale(bool lavoro = false) {
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    const RECT& d = schermoDock();
    const HMONITOR m = IsRectEmpty(&d) ? MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY) : MonitorFromRect(&d, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(m, &mi);
    return lavoro ? mi.rcWork : mi.rcMonitor;
}

// Sempre lo schermo principale (l'angolo della panoramica sta li' e non si sposta col dock)
inline RECT areaPrimaria() {
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    return mi.rcMonitor;
}

// messaggio "ridisegna dopo il render target rifatto" (vedi Finestra::finisci): registrato, per non scontrarsi con i
// WM_APP+n che ogni modulo usa per conto suo
inline UINT wmRidisegna() { static const UINT m = RegisterWindowMessageW(L"FluidWin.Vetro.Ridisegna"); return m; }
// prove (solo dal messaggio WM_APP+82 con --log): il prossimo EndDraw vale come render target perso; disegni finiti
inline bool& provaPerdita() { static bool b = false; return b; }
inline unsigned& disegniFiniti() { static unsigned n = 0; return n; }

class Finestra {
public:
    HWND fin = nullptr;
    ID2D1Factory* f2d = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    ID2D1SolidColorBrush* pen = nullptr;
    IDWriteFactory* fdw = nullptr;
    const wchar_t* fam = L"Segoe UI Variable Text";
    int W = 0, H = 0;
    float dpi = 1;
    bool scuro = false;

    // angoli: preferenza di DWM (1 = squadrati, 2 = arrotondati, 3 = piccoli); attivabile: prende la tastiera
    // inCima: sempre sopra le altre finestre (indicatori, pannelli); senza, e' una finestra normale (impostazioni)
    bool crea(const wchar_t* classe, WNDPROC proc, void* io, bool attivabile, int angoli = 2, bool acrilico = true, bool inCima = true) {
        WNDCLASSW wc{};
        if (!GetClassInfoW(GetModuleHandleW(nullptr), classe, &wc)) {
            wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = classe;
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassW(&wc);
        }
        DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | (inCima ? WS_EX_TOPMOST : 0);
        if (!attivabile) ex |= WS_EX_NOACTIVATE;
        fin = CreateWindowExW(ex, classe, L"FluidWin", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), io);
        if (!fin) return false;
        SetLayeredWindowAttributes(fin, 0, 0, LWA_ALPHA);
        scuro = temaScuro();
        MARGINS mg{-1, -1, -1, -1}; DwmExtendFrameIntoClientArea(fin, &mg);
        BOOL sc = scuro; DwmSetWindowAttribute(fin, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &sc, sizeof(sc));
        int tipo = acrilico ? 3 : 1; DwmSetWindowAttribute(fin, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &tipo, sizeof(tipo));
        if (angoli == 2) raggio::registra(fin);   // angoli normali: quelli dell'impostazione "Angoli" (anche cambiandola dopo)
        else DwmSetWindowAttribute(fin, DWMWA_WINDOW_CORNER_PREFERENCE, &angoli, sizeof(angoli));
        BOOL niente = TRUE; DwmSetWindowAttribute(fin, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
        // fabbriche condivise da tutte le finestre di vetro (e dai menu): con una fabbrica Direct2D a testa ognuna si
        // creava il suo motore grafico, ~20 thread del driver video in piu' per finestra aperta almeno una volta
        f2d = fabbriche::d2d(); fdw = fabbriche::testo();
        // (ogni errore da qui in poi distrugge la finestra e azzera fin: prima restava un HWND che chi chiama
        // considerava pronto, con le fabbriche nulle, e la seconda apertura arrivava a usarle, R20261121-003154-S2)
        if (!f2d || !fdw) { DestroyWindow(fin); fin = nullptr; f2d = nullptr; fdw = nullptr; return false; }
        fam = famiglia(fdw);
        // superficie subito (1x1): una finestra creata e mai mostrata, senza superficie, teneva il thread
        // occupato al 100% e bloccava i timer di FluidWin finche' non compariva la prima volta
        W = H = 1; creaRt();
        if (!rt) { DestroyWindow(fin); fin = nullptr; return false; }
        return true;
    }

    // tema chiaro/scuro riletto a ogni apertura (si puo' cambiare dal centro di controllo)
    void aggiornaTema() {
        scuro = temaScuro();
        BOOL sc = scuro; DwmSetWindowAttribute(fin, 20, &sc, sizeof(sc));
    }

    void posiziona(int x, int y, int w, int h, HWND dopo = HWND_TOPMOST, UINT extra = 0) {
        SetWindowPos(fin, dopo, x, y, w, h, SWP_NOACTIVATE | extra);
        const HMONITOR mon = MonitorFromWindow(fin, MONITOR_DEFAULTTONEAREST);
        dpi = dpiMonitor(mon);
        if (w != W || h != H || !rt) {
            W = w; H = h;
            if (rt) static_cast<ID2D1HwndRenderTarget*>(rt)->Resize(D2D1::SizeU(W, H));
            else creaRt();
        }
    }

    // Finestra nascosta: superficie e finestra si riducono a 1x1 (le riporta alla misura posiziona, alla prossima
    // apertura). Una finestra grande nascosta teneva la sua superficie intera (revisione di Gemini 2.3). Misurato con i
    // contatori della memoria GPU per processo: le impostazioni a volte restituiscono i loro ~11 MB, la panoramica no (i
    // suoi ~30 MB li tiene DWM: miniature dal vivo e acrilico a tutto schermo). Il render target resta lo stesso: icone e
    // anteprime gia' create valgono ancora (giroRt non cambia)
    void sgonfia() {
        if (!rt || (W <= 1 && H <= 1)) return;
        W = H = 1;
        static_cast<ID2D1HwndRenderTarget*>(rt)->Resize(D2D1::SizeU(1, 1));
        // anche la finestra: e' layered, e DWM le tiene una superficie della sua misura anche nascosta
        SetWindowPos(fin, nullptr, 0, 0, 1, 1, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }

    void alfa(double k) { SetLayeredWindowAttributes(fin, 0, (BYTE)std::lround(std::clamp(k, 0.0, 1.0) * 255), LWA_ALPHA); }

    IDWriteTextFormat* formato(float pt, DWRITE_FONT_WEIGHT peso = DWRITE_FONT_WEIGHT_NORMAL,
                               DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING, bool aCapo = false) {
        IDWriteTextFormat* f = nullptr;
        fdw->CreateTextFormat(fam, nullptr, peso, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pt, L"it-it", &f);
        if (!f) return nullptr;
        testi::allinea(f, al);   // (in arabo da destra a sinistra, vedi testi.h)
        f->SetParagraphAlignment(aCapo ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(aCapo ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!aCapo) {
            IDWriteInlineObject* puntini = nullptr; fdw->CreateEllipsisTrimmingSign(f, &puntini);
            DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&tr, puntini);
            if (puntini) puntini->Release();
        }
        return f;
    }

    float larghezza(const std::wstring& s, IDWriteTextFormat* f) {
        IDWriteTextLayout* l = nullptr; float w = 0;
        if (SUCCEEDED(fdw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, 4000, 200, &l))) {
            DWRITE_TEXT_METRICS tm{}; l->GetMetrics(&tm); w = tm.widthIncludingTrailingWhitespace; l->Release();
        }
        return w;
    }

    void testo(const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r, D2D1_COLOR_F c) {
        if (!f || s.empty()) return;
        pen->SetColor(c);
        // In arabo il testo latino (titoli delle finestre, nomi di file, ricerche) si isola, se no DirectWrite porta
        // la punteggiatura finale in testa ("Prova (1)..." -> "...Prova (1)"); vedi testi::latino
        const std::wstring v = testi::latino(s);
        rt->DrawText(v.c_str(), (UINT32)v.size(), f, r, pen, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    D2D1_COLOR_F inchiostro(float a = 1) const {
        return scuro ? D2D1::ColorF(1, 1, 1, 0.92f * a) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.9f * a);
    }

    // inizio del disegno: trasparente, con il velo chiaro o scuro sopra il vetro (come pannelli e menu)
    bool inizia(float velo = 1) {
        if (!rt) return false;
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        if (velo > 0) {
            pen->SetColor(scuro ? D2D1::ColorF(0.12f, 0.12f, 0.14f, 0.45f * velo) : D2D1::ColorF(1, 1, 1, 0.55f * velo));
            rt->FillRectangle({0, 0, (float)W, (float)H}, pen);
        }
        return true;
    }

    // Render target perso (driver aggiornato, cambio di schermo o HDR): quello nuovo e' vuoto, quindi si chiede subito
    // un altro WM_PAINT. Prima si validava la finestra e una finestra ferma (impostazioni, avviso, pila) restava vetro
    // senza testi finche' non ci passava sopra il mouse (revisione profonda G-02). Un solo nuovo tentativo di fila: se
    // anche quello fallisce si valida lo stesso, niente WM_PAINT a ripetizione mentre la GPU non c'e'.
    // L'invalidazione arriva con un messaggio postato (vedi procedura): fatta qui, durante WM_PAINT, la consumava il
    // BeginPaint/EndPaint che la procedura fa dopo il disegno (Codex R20261210-123432-S1)
    void finisci() {
        HRESULT fine = rt->EndDraw();
        disegniFiniti()++;
        if (provaPerdita()) { provaPerdita() = false; fine = (HRESULT)D2DERR_RECREATE_TARGET; }
        if (fine == (HRESULT)D2DERR_RECREATE_TARGET) {
            pen->Release(); pen = nullptr; rt->Release(); rt = nullptr; creaRt(); giroRt++;
            if (rt && pen && !riprovaRt) { riprovaRt = true; ValidateRect(fin, nullptr); PostMessageW(fin, wmRidisegna(), 0, 0); return; }
        } else riprovaRt = false;
        ValidateRect(fin, nullptr);
    }
    bool riprovaRt = false;

    // Cambia ogni volta che il render target viene ricreato: le bitmap create col vecchio (icone, anteprime) non valgono
    // sul nuovo. Chi ne tiene lo confronta prima di disegnare e le rifa' (audit FW-AUDIT-012)
    unsigned giroRt = 0;

    // raggio degli angoli del vetro in px (quello di DWM, che la mod di Windhawk puo' cambiare)
    float raggio() const { return raggio::vetro() * dpi; }

    void chiudi() {
        if (pen) pen->Release();
        if (rt) rt->Release();

        // (le fabbriche sono condivise: restano)
        pen = nullptr; rt = nullptr; fdw = nullptr; f2d = nullptr;
        if (fin) DestroyWindow(fin);
        fin = nullptr;
    }

private:
    // Senza attesa dello schermo (D2D1_PRESENT_OPTIONS_IMMEDIATELY): il ritmo lo da' gia' il Battito, al vblank dello
    // schermo giusto. Con le opzioni di serie EndDraw aspettava il vblank a ogni disegno, sul thread principale: misurato
    // fino a 5,5 ms a 180 Hz, 16,6 ms sul 60/75 Hz di un amico dell'utente (messaggi lenti FluidWin.Battito e
    // Vetro.Ridisegna aprendo la ricerca), e con due finestre di vetro nello stesso fotogramma le attese si sommavano.
    // DWM compone comunque la finestra: niente strappi
    void creaRt() {
        ID2D1HwndRenderTarget* finestra = nullptr;
        f2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
                                    D2D1::HwndRenderTargetProperties(fin, D2D1::SizeU(std::max(1, W), std::max(1, H)), D2D1_PRESENT_OPTIONS_IMMEDIATELY), &finestra);
        rt = finestra;
        if (rt) {
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // sul vetro il ClearType farebbe aloni colorati
            // superficie e pennello vanno in coppia: senza pennello niente superficie (prima inizia() la dava per buona
            // e il disegno usava un pennello nullo, R20261121-003154-S3)
            if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &pen)) || !pen) { pen = nullptr; rt->Release(); rt = nullptr; }
        }
    }
};

// ---- battito: animazioni al ritmo dello schermo ----
// I timer di Windows (SetTimer da 15 ms) arrivano ~64 volte al secondo e irregolari: accanto al dock e al genio, che
// vanno alla frequenza del monitor, le finestre di vetro sembravano a scatti. Qui un solo thread con un timer ad alta
// risoluzione, alla frequenza dello schermo, manda alle finestre iscritte un messaggio per fotogramma; la procedura
// comune lo gira all'oggetto come un WM_TIMER con lo stesso id. Mai piu' di un messaggio in attesa per finestra.
class Battito {
public:
    static Battito& io() { static Battito* b = new Battito; return *b; }
    const UINT msg = RegisterWindowMessageW(L"FluidWin.Battito");

    void iscrivi(HWND h, UINT id) {
        EnterCriticalSection(&cs);
        bool c = false; for (auto& x : el) if (x.h == h && x.id == id) c = true;
        if (!c) el.push_back({h, id, 0, 0});
        LeaveCriticalSection(&cs);
        SetEvent(sveglia);
    }
    void togli(HWND h, UINT id) {
        EnterCriticalSection(&cs);
        for (size_t i = 0; i < el.size(); i++) if (el[i].h == h && el[i].id == id) { el.erase(el.begin() + i); break; }
        LeaveCriticalSection(&cs);
    }
    void ricevuto(HWND h, UINT id) {
        EnterCriticalSection(&cs);
        for (auto& x : el) if (x.h == h && x.id == id) x.inViaggio = 0;
        LeaveCriticalSection(&cs);
    }

private:
    struct Iscritto { HWND h; UINT id; LONG inViaggio; double quando = 0; };   // quando: prossimo fotogramma (secondi QPC)
    std::vector<Iscritto> el;
    CRITICAL_SECTION cs{};
    HANDLE sveglia = nullptr, timer = nullptr;

    Battito() {
        InitializeCriticalSection(&cs);
        sveglia = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);   // Windows vecchio: timer normale
        CloseHandle(CreateThread(nullptr, 0, giro, this, 0, nullptr));
    }
    static DWORD WINAPI giro(LPVOID p) {
        Battito* b = (Battito*)p;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
        const auto adesso = [&] { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)fq.QuadPart; };
        for (;;) {
            // Ogni finestra al ritmo del suo schermo (frequenza letta ogni volta: puo' cambiare, e la finestra puo'
            // passare a un altro schermo). Prima tutte al ritmo dello schermo principale: col notch o un pannello su
            // un secondo schermo a 75 Hz e il principale a 165 Hz, 165 fotogrammi al secondo di cui piu' di meta'
            // persi (audit sul doppio schermo, P5)
            const double pDwm = ritmo::periodoDwm();
            const double t = adesso();
            double prossimo = t + 0.1;
            EnterCriticalSection(&b->cs);
            const bool vuoto = b->el.empty();
            for (size_t i = 0; i < b->el.size();) {
                Iscritto& x = b->el[i];
                if (!IsWindow(x.h)) { b->el.erase(b->el.begin() + i); continue; }
                double per = ritmo::periodo(MonitorFromWindow(x.h, MONITOR_DEFAULTTONEAREST));
                if (per <= 0) per = pDwm > 0 ? pDwm : 1.0 / 60;
                per = std::clamp(per, 1.0 / 500, 1.0 / 24);
                if (t >= x.quando - 0.0005) {
                    if (!x.inViaggio && PostMessageW(x.h, b->msg, x.id, 0)) x.inViaggio = 1;
                    // passo regolare; se si e' rimasti indietro (thread fermo, schermo cambiato) si riparte da adesso
                    x.quando = (t - x.quando < per) ? x.quando + per : t + per;
                }
                prossimo = std::min(prossimo, x.quando);
                i++;
            }
            LeaveCriticalSection(&b->cs);
            if (vuoto) { WaitForSingleObject(b->sveglia, INFINITE); continue; }
            const double attesa = std::clamp(prossimo - adesso(), 0.0005, 1.0 / 24);
            LARGE_INTEGER dt; dt.QuadPart = -(LONGLONG)(attesa * 1e7);   // unita' da 100 ns, negativo = relativo
            if (b->timer && SetWaitableTimer(b->timer, &dt, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(b->timer, 100);
            else Sleep(8);
        }
    }
};
// millisecondi precisi per le animazioni (GetTickCount64 va a scatti di ~15,6 ms: a 180-240 Hz il movimento saltellava)
inline ULONGLONG ms() {
    static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return (double)q.QuadPart / 1000.0; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return (ULONGLONG)(c.QuadPart / f);
}
// secondi con i decimali, per le molle: con i millisecondi interi a 60 Hz il passo alternava 16 e 17 ms (un piccolo
// tremolio nelle animazioni del notch)
inline double secondi() {
    static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return (double)q.QuadPart; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / f;
}
// al posto di SetTimer(fin, id, 15) e KillTimer(fin, id) per le animazioni
inline void battito(HWND h, UINT id) { if (h) Battito::io().iscrivi(h, id); }
inline void fermaBattito(HWND h, UINT id) { if (h) Battito::io().togli(h, id); }

// procedura comune: WM_NCCALCSIZE (niente bordi), WM_ERASEBKGND; il resto lo gestisce l'oggetto
template <class T> LRESULT CALLBACK procedura(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    T* io = (T*)GetWindowLongPtrW(h, GWLP_USERDATA);
    // battito (vedi Battito): per l'oggetto e' un WM_TIMER con lo stesso id
    if (m == Battito::io().msg && m) {
        Battito::io().ricevuto(h, (UINT)w);
        LRESULT r = 0; if (io) io->messaggio(h, WM_TIMER, w, 0, r);
        return 0;
    }
    switch (m) {
        case WM_NCCALCSIZE: if (w) return 0; break;
        case WM_ERASEBKGND: return 1;
        // Alt+F4 (o un programma che chiede di chiudere): la finestra si chiude come col suo Esc, ma non si distrugge
        // mai (FluidWin la riusa: distrutta, non si sarebbe piu' riaperta fino al riavvio)
        case WM_CLOSE: { LRESULT r = 0; if (!(io && io->messaggio(h, m, w, l, r))) ShowWindow(h, SW_HIDE); return 0; }
        case WM_PAINT: {
            // la zona da ridisegnare si svuota sempre, anche se l'oggetto non ha ancora disegnato (finestra mai
            // mostrata, senza superficie): altrimenti WM_PAINT tornerebbe all'infinito e, avendo la precedenza,
            // bloccherebbe i WM_TIMER di tutto il thread (le animazioni di FluidWin)
            // da nascosta non si disegna: il disegno stesso (Direct2D su una finestra nascosta) la rinvalidava
            LRESULT r = 0;
            if (io && IsWindowVisible(h)) io->messaggio(h, m, w, l, r);
            PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps);   // (ValidateRect da solo non bastava)
            return 0;
        }
    }
    if (m == wmRidisegna()) { InvalidateRect(h, nullptr, FALSE); return 0; }   // render target rifatto: vedi finisci
    if (io) { LRESULT r = 0; if (io->messaggio(h, m, w, l, r)) return r; }
    return DefWindowProcW(h, m, w, l);
}

// curve per le animazioni
inline double uscita(double x) { x = std::clamp(x, 0.0, 1.0); return 1 - std::pow(1 - x, 3); }
inline double molla(double x) {   // arriva con un piccolo rimbalzo
    x = std::clamp(x, 0.0, 1.0);
    return 1 - std::exp(-6.5 * x) * std::cos(7.5 * x);
}

}  // namespace vetro
