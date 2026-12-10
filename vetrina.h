// Anteprime delle finestre negli stili di vetro liquido (impostazione "Stile delle anteprime"): 1 piedistallo, 2
// ventaglio, 3 elenco. Lo stile 0 (le schede di vetro con la miniatura dal vivo di DWM) resta in anteprime.h, che
// passa qui solo se lo stile e' un altro.
// Una sola finestra a pixel trasparenti (liquido.h) per tutte le carte: il ventaglio le ruota, e le miniature di DWM
// non si ruotano ne' si tagliano agli angoli. Al posto della miniatura dal vivo c'e' quindi una foto della finestra
// (PrintWindow con limite di tempo, stampa.h) fatta in un thread del pool quando le anteprime si aprono; finche' non
// arriva, al suo posto un riquadro tenue. Le finestre ridotte a icona non hanno foto: la scritta, come nello stile 0.
//  - piedistallo: un unico vetro sopra l'icona (la goccia che saliva prima del vetro e' stata tolta: troppo
//    piccola); le miniature si ingrandiscono con la lente come le icone del dock, il titolo sotto, la x passando sopra
//  - ventaglio: carte di vetro impilate e aperte a ventaglio; col mouse sopra si distendono in fila con una molla
//    (dal centro verso i lati, con un piccolo arco), uscendo si richiudono (dai lati verso il centro) e, quando si
//    chiudono, scendono come sono salite
//  - elenco: una miniatura grande e sotto i titoli, con la pillola che scorre come nei menu
// Il dock decide quando aprirle e chiuderle (dock.h, controllaAnteprime; il ventaglio aspetta di piu', attesa()).
#pragma once
#include "liquido.h"
#include "vetro.h"
#include "stampa.h"
#include "pool.h"
#include "fabbriche.h"
#include "testi.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <vector>
#include <string>
#include <functional>
#include <algorithm>
#include <cmath>

namespace anteprime {

// Foto di una finestra per la vetrina, fatta in un thread del pool: PrintWindow con limite (stampa.h), senza i bordi
// invisibili attorno alla finestra (DWMWA_EXTENDED_FRAME_BOUNDS) e rimpicciolita a 'lato' px al massimo. La libera
// chi finisce per ultimo fra il thread e la vetrina (rif)
struct Foto {
    HWND h = nullptr; int lato = 0;
    std::vector<UINT> px; int w = 0, hh = 0;
    volatile LONG fatto = 0; LONG rif = 2;
};
inline void lasciaFoto(Foto* f) { if (f && InterlockedDecrement(&f->rif) == 0) delete f; }
inline DWORD WINAPI faiFoto(LPVOID p) {
    Foto* f = (Foto*)p;
    RECT wr{};
    if (IsWindow(f->h) && !IsIconic(f->h) && GetWindowRect(f->h, &wr)) {
        const int W = wr.right - wr.left, H = wr.bottom - wr.top;
        std::vector<UINT> tutto;
        if (W > 0 && H > 0 && stampa::finestra(f->h, W, H, tutto, 500) && tutto.size() == (size_t)W * H) {
            RECT c{0, 0, W, H}, fr{};
            if (SUCCEEDED(DwmGetWindowAttribute(f->h, DWMWA_EXTENDED_FRAME_BOUNDS, &fr, sizeof(fr))))
                c = {std::clamp(fr.left - wr.left, 0L, (LONG)W), std::clamp(fr.top - wr.top, 0L, (LONG)H),
                     std::clamp(fr.right - wr.left, 0L, (LONG)W), std::clamp(fr.bottom - wr.top, 0L, (LONG)H)};
            const int cw = c.right - c.left, ch = c.bottom - c.top;
            if (cw > 0 && ch > 0) {
                const double s = std::min(1.0, (double)f->lato / std::max(cw, ch));
                const int ow = std::max(1, (int)(cw * s)), oh = std::max(1, (int)(ch * s));
                bool spazio = true;
                try { f->px.resize((size_t)ow * oh); } catch (const std::bad_alloc&) { spazio = false; }
                if (spazio) {
                    // ogni pixel della foto e' la media di quelli che ci cadono dentro (ow <= cw, oh <= ch)
                    for (int y = 0; y < oh; y++) {
                        const int y0 = (int)c.top + (int)((long long)y * ch / oh), y1 = std::max(y0 + 1, (int)c.top + (int)((long long)(y + 1) * ch / oh));
                        for (int x = 0; x < ow; x++) {
                            const int x0 = (int)c.left + (int)((long long)x * cw / ow), x1 = std::max(x0 + 1, (int)c.left + (int)((long long)(x + 1) * cw / ow));
                            unsigned long long r = 0, g = 0, b = 0, n = 0;
                            for (int yy = y0; yy < y1; yy++)
                                for (int xx = x0; xx < x1; xx++) {
                                    const UINT v = tutto[(size_t)yy * W + xx];
                                    b += v & 255; g += (v >> 8) & 255; r += (v >> 16) & 255; n++;
                                }
                            f->px[(size_t)y * ow + x] = 0xFF000000u | (UINT)((r / n) << 16) | (UINT)((g / n) << 8) | (UINT)(b / n);
                        }
                    }
                    f->w = ow; f->hh = oh;
                }
            }
        }
    }
    InterlockedExchange(&f->fatto, 1);
    lasciaFoto(f);
    return 0;
}

class Vetrina {
public:
    std::function<void(HWND)> scegli;           // clic su una carta: porta davanti quella finestra
    std::function<void(HWND)> chiudiFinestra;   // clic sulla "x": la chiude
    void (*registro)(const char*) = nullptr;

    bool aperta() const { return mostrata && !chiudendo; }
    bool visibile() const { return mostrata; }   // (anche durante la chiusura animata)
    bool mouseSopra() const { return mostrata && !chiudendo && dentro && inPresa(mouse); }   // (sull'ombra attorno no: li' WM_MOUSELEAVE non arriva)
    int icona() const { return iconaDi; }
    // quanto il dock aspetta col mouse fuori prima di chiuderle: il ventaglio si vede richiudere prima di sparire
    double attesa() const { return st == 2 ? 1.0 : 0.3; }

    ~Vetrina() {
        togliCarte();
        lv.libera();
        for (IUnknown* o : std::initializer_list<IUnknown*>{strato, pen, fTitolo, fCentro, fRiga}) if (o) o->Release();
        tela.libera();
        if (fin) DestroyWindow(fin);
    }

    // Stessi argomenti di Anteprime::apri, piu' lo stile (1..3). Riaperte per un'altra icona: le vecchie spariscono
    // subito e le nuove si aprono (come nel disegno)
    void apri(const std::vector<HWND>& finestre, RECT ic, LONG cima, RECT area, int indice, int latoDock, int stileNuovo) {
        const bool eraVisibile = fin && IsWindowVisible(fin);
        nascondiSubito();
        st = std::clamp(stileNuovo, 1, 3);
        lato = std::clamp(latoDock, 0, 3);
        const POINT ancora = lato >= 2 ? POINT{cima, (ic.top + ic.bottom) / 2} : POINT{(ic.left + ic.right) / 2, cima};
        dpi = vetro::dpiMonitor(MonitorFromPoint(ancora, MONITOR_DEFAULTTONEAREST));
        scuro = vetro::temaScuro();
        if (!finestra() || !formati()) return;
        const float d = dpi, cw = CW * d;
        // quante carte entrano (in fila, o nell'elenco in altezza)
        const int largo = (int)(area.right - area.left), alto = (int)(area.bottom - area.top);
        const int massimo = st == 3 ? std::clamp((int)((alto - 260 * d) / (36 * d)), 1, 12)
                                    : std::clamp((int)((largo - 24 * d) / (cw + 12 * d)), 1, 8);
        for (HWND h : finestre) {
            if ((int)carte.size() >= massimo) break;
            if (!IsWindow(h)) continue;
            Carta c; c.h = h;
            wchar_t t[256] = L""; GetWindowTextW(h, t, 256);   // (testo interno: per le finestre di un altro processo nessun messaggio)
            c.titolo = testi::latino(t[0] ? t : L"—");   // (in arabo un titolo latino resta da sinistra a destra)
            c.ridotta = IsIconic(h) != FALSE;
            RECT r{};
            if (c.ridotta) { WINDOWPLACEMENT wp{sizeof(wp)}; if (GetWindowPlacement(h, &wp)) r = wp.rcNormalPosition; }
            else GetWindowRect(h, &r);
            c.aspetto = std::clamp((float)std::max(1L, r.right - r.left) / (float)std::max(1L, r.bottom - r.top), 0.3f, 4.0f);
            carte.push_back(c);
        }
        if (carte.empty()) return;
        disponi();
        // la zona accanto all'icona, sul lato interno del dock, dentro l'area di lavoro
        const float stacco = 18 * d;
        float zx, zy;
        switch (lato) {
            case 1: zx = ancora.x - zw / 2; zy = cima + stacco; break;
            case 2: zx = cima + stacco; zy = ancora.y - zh / 2; break;
            case 3: zx = cima - stacco - zw; zy = ancora.y - zh / 2; break;
            default: zx = ancora.x - zw / 2; zy = cima - stacco - zh;
        }
        zx = std::clamp(zx, (float)area.left + 4, std::max((float)area.left + 4, (float)area.right - 4 - zw));
        zy = std::clamp(zy, (float)area.top + 4, std::max((float)area.top + 4, (float)area.bottom - 4 - zh));
        // finestra: la zona con un margine attorno (ombra, molla, archi del ventaglio)
        const int m = (int)std::ceil(56 * d);
        wx = (int)std::floor(zx) - m; wy = (int)std::floor(zy) - m;
        const int ww = (int)std::ceil(zw) + 2 * m + 2, wh = (int)std::ceil(zh) + 2 * m + 2;
        ox = zx - (float)wx; oy = zy - (float)wy;
        // da dove si apre (coordinate della zona): il punto della zona piu' vicino all'icona
        origine = {std::clamp((float)ancora.x - zx, 0.0f, zw), std::clamp((float)ancora.y - zy, 0.0f, zh)};
        // lo sfondo sotto, senza le anteprime di prima (nascoste qui sopra: si aspetta che DWM le tolga dallo schermo)
        if (eraVisibile) DwmFlush();
        // (solo la parte sullo schermo: fuori BitBlt lascia pixel neri, che la sfocatura portava dentro il bordo del
        // vetro e che scurivano la luminosita' media; il pennello allunga i bordi della parte catturata)
        liquido::Sfondo sf;
        RECT cat{wx, wy, wx + ww, wy + wh};
        MONITORINFO mon{}; mon.cbSize = sizeof(mon);
        if (GetMonitorInfoW(MonitorFromPoint(ancora, MONITOR_DEFAULTTONEAREST), &mon)) IntersectRect(&cat, &cat, &mon.rcMonitor);
        if (!IsRectEmpty(&cat)) liquido::cattura(cat, sf);
        if (!tela.misura(fabbriche::d2d(), ww, wh)) { carte.clear(); return; }
        if (!strato) tela.rt->CreateLayer(nullptr, &strato);
        if (!pen) tela.rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &pen);
        if (!strato || !pen || !lv.crea(tela.rt, pen, scuro, d)) { carte.clear(); return; }
        lv.finestra = {wx, wy};
        lv.mettiSfondo(tela.rt, &sf);
        // foto delle finestre (non ridotte), in sottofondo
        for (Carta& c : carte) {
            if (c.ridotta) continue;
            Foto* f = new Foto; f->h = c.h; f->lato = (int)std::ceil(std::max(cw, 290 * d) * 1.1f);
            if (pool::lancia(faiFoto, f, THREAD_PRIORITY_BELOW_NORMAL, true)) c.lavoro = f;
            else { delete f; c.fallita = true; }
        }
        iconaDi = indice; mostrata = true; chiudendo = false; dentro = false;
        tAperto = liquido::tempo(); tUltimo = tAperto; tChiudi = 0;
        mouse = {-100000, -100000}; sopra = -1; sopraX = false; aperto = false; tFuori = -1;
        grande = 0; grandePrima = -1; pVista = false; pAlfa = 0; pienoVis = pieno();
        ventaglio(false, true);
        disegna();
        if (!mostrata) return;   // (superficie persa nel primo disegno: chiuse, la finestra resta nascosta)
        SetWindowPos(fin, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        avvia();
        if (registro) { char b[96]; snprintf(b, 96, "anteprime: %zu carte, stile %d, finestra %dx%d", carte.size(), st, ww, wh); registro(b); }
    }

    // chiusura animata: il vetro si stringe un poco e svanisce; il ventaglio rifa' l'entrata al contrario (le carte
    // scendono una dopo l'altra), tranne dopo un clic su una carta (rapida: la finestra scelta viene avanti subito)
    void chiudi(bool rapida = false) {
        if (!mostrata || chiudendo) return;
        chiudendo = true; tChiudi = liquido::tempo(); scendendo = st == 2 && !rapida;
        avvia();
    }

    // come Anteprime::riconcilia: via le carte delle finestre che non ci sono piu' (nessuna rimasta: si chiudono);
    // ridotta o ripristinata con le anteprime aperte: scritta al posto della foto (o una foto nuova)
    void riconcilia() {
        if (!mostrata || chiudendo) return;
        bool cambiate = false;
        for (int i = (int)carte.size() - 1; i >= 0; i--) {
            Carta& c = carte[i];
            if (!IsWindow(c.h) || !IsWindowVisible(c.h)) { liberaCarta(c); carte.erase(carte.begin() + i); cambiate = true; continue; }
            if ((IsIconic(c.h) != FALSE) != c.ridotta) {
                c.ridotta = !c.ridotta;
                // ridotta: via la foto di prima (e quella in arrivo), al suo posto la scritta come nelle schede
                if (c.ridotta) { liberaCarta(c); c.fallita = false; }
                if (!c.ridotta && !c.foto && !c.lavoro) {
                    Foto* f = new Foto; f->h = c.h; f->lato = (int)std::ceil(std::max(CW, 290.0f) * dpi * 1.1f);
                    if (pool::lancia(faiFoto, f, THREAD_PRIORITY_BELOW_NORMAL, true)) { c.lavoro = f; c.fallita = false; } else delete f;
                }
                cambiate = true;
            }
        }
        if (carte.empty()) { chiudi(); return; }
        if (cambiate) {
            // (le misure della zona restano quelle dell'apertura: la finestra non si sposta; nel ventaglio e nel
            // piedistallo le carte rimaste si ridispongono al centro)
            sopra = -1; sopraX = false;
            grande = std::min(grande, (int)carte.size() - 1); grandePrima = -1;
            // pillola sull'ultima riga, appena chiusa: con altre righe resta e sfuma da se' (sopra = -1); senza righe
            // si spegne del tutto, alfa compreso. Prima spariva di colpo e l'alfa restava pieno, e la volta dopo la
            // pillola compariva gia' opaca (revisione profonda G-06)
            if (pVista && pRiga >= (int)carte.size()) {
                pRiga = (int)carte.size() - 1;
                if (pRiga < 0) { pVista = false; pAlfa = 0; }
            }
            ventaglio(aperto, true);
            avvia();
        }
    }

    // la procedura della finestra (vetro::Battito manda il suo messaggio per ogni fotogramma)
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
        Vetrina* me = (Vetrina*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (me && m == vetro::Battito::io().msg && m) { vetro::Battito::io().ricevuto(h, (UINT)w); me->passo(); return 0; }
        switch (m) {
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;   // (il clic non toglie il fuoco all'app in uso)
            case WM_NCHITTEST: return HTCLIENT;
            case WM_MOUSEMOVE:
                if (me) {
                    if (!me->dentro) { TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, h, 0}; TrackMouseEvent(&tm); me->dentro = true; }
                    me->mouse = {(float)GET_X_LPARAM(l) - me->ox, (float)GET_Y_LPARAM(l) - me->oy};
                    me->avvia();
                }
                return 0;
            case WM_MOUSELEAVE: if (me) { me->dentro = false; me->mouse = {-100000, -100000}; me->avvia(); } return 0;
            case WM_LBUTTONUP:
                if (me) me->clic({(float)GET_X_LPARAM(l) - me->ox, (float)GET_Y_LPARAM(l) - me->oy});
                return 0;
            case WM_CLOSE: if (me) me->chiudi(); return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }

private:
    static constexpr float CW = 170;   // larghezza di una carta (punti)
    struct Carta {
        HWND h = nullptr; std::wstring titolo;
        bool ridotta = false, fallita = false;
        float aspetto = 1.6f;                       // larghezza / altezza della finestra
        Foto* lavoro = nullptr;
        ID2D1Bitmap* foto = nullptr; ID2D1BitmapBrush* pFoto = nullptr;
        double tFoto = 0;                           // quando e' arrivata la foto (compare in dissolvenza)
        // ventaglio: posizione lungo la fila e rotazione (molle), arco del viaggio
        double xDa = 0, xA = 0, xT0 = 0, xDur = 0.56, rDa = 0, rA = 0, rT0 = 0, rDur = 0.64, arcoT0 = -10, arcoDur = 0.6, arcoAlto = 0;
        float lente = 1, su = 0, xVis = 0;          // lente (piedistallo), sollevata (ventaglio), x che compare
    };
    std::vector<Carta> carte;
    HWND fin = nullptr;
    liquido::Tela tela;
    liquido::Vetro lv;
    ID2D1Layer* strato = nullptr;
    ID2D1SolidColorBrush* pen = nullptr;
    IDWriteTextFormat *fTitolo = nullptr, *fCentro = nullptr, *fRiga = nullptr;
    float fDpi = 0, dpi = 1;
    bool scuro = false;
    int st = 1, lato = 0, iconaDi = -1;
    bool mostrata = false, chiudendo = false, dentro = false, battendo = false, scendendo = false;
    int wx = 0, wy = 0;                       // finestra sullo schermo
    float ox = 0, oy = 0, zw = 0, zh = 0;     // zona delle carte nella finestra (origine e misura)
    D2D1_POINT_2F origine{};                  // da dove si apre (coordinate della zona)
    D2D1_POINT_2F mouse{-100000, -100000};    // mouse (coordinate della zona)
    double tAperto = 0, tUltimo = 0, tChiudi = 0, tFuori = -1;
    // ventaglio: durata dell'entrata di una carta e scarto fra una carta e la successiva (anche all'uscita)
    static constexpr double ENTRATA = 0.52, ENTRATA_PASSO = 0.055;
    double durataChiusura() const { return scendendo ? ENTRATA + std::max(0, (int)carte.size() - 1) * ENTRATA_PASSO : 0.17; }
    int sopra = -1; bool sopraX = false;      // carta sotto il mouse e se e' sulla sua x
    bool aperto = false;                      // ventaglio disteso
    int grande = 0, grandePrima = -1; double tGrande = 0;   // elenco: finestra della miniatura grande (e quella che sfuma)
    float pTop = 0, pBot = 0, vTop = 0, vBot = 0, pAlfa = 0; int pRiga = -1; bool pVista = false;   // elenco: pillola

    bool finestra() {
        if (fin) return true;
        static bool registrata = false;
        if (!registrata) {
            WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"FluidWin.Vetrina";
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassW(&wc); registrata = true;
        }
        fin = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, L"FluidWin.Vetrina", L"", WS_POPUP,
                              0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), this);
        if (!fin) return false;
        BOOL niente = TRUE; DwmSetWindowAttribute(fin, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
        int angoli = 1; DwmSetWindowAttribute(fin, DWMWA_WINDOW_CORNER_PREFERENCE, &angoli, sizeof(angoli));
        return true;
    }

    bool formati() {
        if (fTitolo && fDpi == dpi) return true;
        for (IDWriteTextFormat** f : {&fTitolo, &fCentro, &fRiga}) if (*f) { (*f)->Release(); *f = nullptr; }
        IDWriteFactory* fdw = fabbriche::testo();
        if (!fdw) return false;
        static const wchar_t* fam = vetro::famiglia(fdw);
        auto formato = [&](float pt, DWRITE_FONT_WEIGHT peso, DWRITE_TEXT_ALIGNMENT al) {
            IDWriteTextFormat* f = nullptr;
            fdw->CreateTextFormat(fam, nullptr, peso, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pt, L"it-it", &f);
            if (!f) return f;
            testi::allinea(f, al);   // (in arabo da destra a sinistra, vedi testi.h)
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            IDWriteInlineObject* puntini = nullptr; fdw->CreateEllipsisTrimmingSign(f, &puntini);
            DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&tr, puntini);
            if (puntini) puntini->Release();
            return f;
        };
        fTitolo = formato(11.5f * dpi, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_LEADING);
        fCentro = formato(12.0f * dpi, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_CENTER);
        fRiga = formato(13.0f * dpi, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
        fDpi = dpi;
        return fTitolo && fCentro && fRiga;
    }

    // misure della zona per lo stile (coordinate della zona, px)
    float altoMini() const { return CW * dpi * 10 / 16; }
    float altoCarta() const { return (7 + 5 + 16 + 7) * dpi + altoMini(); }   // ventaglio
    void disponi() {
        const float d = dpi, cw = CW * d, n = (float)carte.size();
        if (st == 1) { zw = 24 * d + n * cw + (n - 1) * 12 * d; zh = 12 * d + altoMini() + 7 * d + 16 * d + 10 * d; }
        else if (st == 2) { zw = std::max(cw, n * (cw + 12 * d)); zh = std::max(cw * 0.78f + 40 * d, altoCarta() + 6 * d); }
        else { zw = 310 * d; zh = 10 * d + 290 * d * 10 / 16 + 8 * d + n * 36 * d + 10 * d; }
    }
    // Misura del vetro per le carte di adesso: larghezza del piedistallo, altezza dell'elenco. La zona resta quella
    // dell'apertura (la finestra non si sposta), ma chiusa una finestra il vetro si stringe attorno alle carte
    // rimaste: prima restava largo, con lo spazio vuoto ai lati (prova con sei finestre, due chiuse)
    float pieno() const {
        const float d = dpi, n = (float)carte.size();
        if (st == 1) return std::min(zw, 24 * d + n * CW * d + std::max(0.0f, n - 1) * 12 * d);
        if (st == 3) return std::min(zh, 10 * d + 290 * d * 10 / 16 + 8 * d + n * 36 * d + 10 * d);
        return 0;
    }
    float pienoVis = 0;   // misura del vetro disegnata (segue pieno() con una piccola molla)
    // piedistallo: cornice della miniatura della carta i (le carte rimaste dopo una chiusura restano centrate)
    D2D1_RECT_F cornice(int i) const {
        const float d = dpi, cw = CW * d, n = (float)carte.size();
        const float tot = n * cw + (n - 1) * 12 * d, x = (zw - tot) / 2 + (float)i * (cw + 12 * d);
        return {x, 12 * d, x + cw, 12 * d + altoMini()};
    }
    // elenco: miniatura grande e righe
    D2D1_RECT_F rettGrande() const { const float d = dpi; return {10 * d, 10 * d, zw - 10 * d, 10 * d + 290 * d * 10 / 16}; }
    D2D1_RECT_F riga(int i) const { const float d = dpi, y = rettGrande().bottom + 8 * d + (float)i * 36 * d; return {10 * d, y, zw - 10 * d, y + 36 * d}; }

    // ventaglio chiuso: mezza larghezza del mazzo (carte ruotate attorno a un punto sotto di loro) e dove sta il suo
    // centro rispetto a quello della zona: verso l'icona. La zona e' larga quanto la fila distesa; col dock ai lati o
    // un'icona vicina al bordo il mazzo al centro della zona nasceva lontano dall'icona (segnalazione 4 di Gemini)
    float mezzoMazzo() const {
        const float mezzo = ((float)carte.size() - 1) / 2;
        return CW * dpi / 2 + mezzo * 16 * dpi + 1.2f * altoCarta() * std::sin(mezzo * 7 * 3.14159265f / 180) + 8 * dpi;
    }
    float baseMazzo() const {
        const float lim = std::max(0.0f, zw / 2 - mezzoMazzo());
        return std::clamp(origine.x - zw / 2, -lim, lim);
    }
    // la parte della zona che prende il mouse (e che conta come "sopra" per il dock): tutta, tranne il ventaglio
    // chiuso, dove e' solo il mazzo. Prima era sempre tutta la zona: col dock ai lati un'area invisibile larga quanto
    // la fila distesa fermava i clic e apriva il ventaglio lontano dalle carte
    D2D1_RECT_F presa() const {
        if (st == 1) return {(zw - pienoVis) / 2, 0, (zw + pienoVis) / 2, zh};   // (il vetro, anche ristretto)
        if (st == 3) return {0, 0, zw, pienoVis};
        if (aperto) return {0, 0, zw, zh};
        const float c = zw / 2 + baseMazzo(), m = mezzoMazzo();
        return {std::max(0.0f, c - m), 0, std::min(zw, c + m), zh};
    }
    bool inPresa(D2D1_POINT_2F p) const { const D2D1_RECT_F r = presa(); return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom; }

    // ---- ventaglio: posizione e rotazione di ogni carta ----
    static double valore(double da, double a, double t0, double dur, double t) { return da + (a - da) * liquido::mollaIn(t - t0, dur); }
    // aperto: distese in fila (dal centro verso i lati); chiuso: impilate a ventaglio (dai lati verso il centro).
    // subito: senza animazione (apertura, carte cambiate)
    void ventaglio(bool ap, bool subito) {
        const double t = liquido::tempo();
        const int n = (int)carte.size();
        const double mezzo = (n - 1) / 2.0, cw = CW * dpi;
        for (int i = 0; i < n; i++) {
            Carta& c = carte[i];
            const double dd = i - mezzo, ad = std::fabs(dd);
            const double xNuovo = ap ? dd * (cw + 12 * dpi) : baseMazzo() + dd * 16 * dpi, rNuovo = ap ? 0 : dd * 7;
            if (subito) { c.xDa = c.xA = xNuovo; c.rDa = c.rA = rNuovo; c.xT0 = c.rT0 = t - 10; c.arcoT0 = -10; continue; }
            const double rit = (ap ? ad : mezzo - ad) * 0.045;
            c.xDa = valore(c.xDa, c.xA, c.xT0, c.xDur, t); c.rDa = valore(c.rDa, c.rA, c.rT0, c.rDur, t);
            c.xA = xNuovo; c.rA = rNuovo; c.xT0 = c.rT0 = t + rit;
            c.xDur = ap ? 0.66 : 0.56; c.rDur = ap ? 0.78 : 0.64;
            c.arcoT0 = t + rit; c.arcoDur = ap ? 0.6 : 0.52; c.arcoAlto = ap ? 1 : -1;   // (aprendo sale di piu' e si gonfia)
        }
        aperto = ap;
    }
    // trasformazione della carta i del ventaglio: dal suo spazio (centro in basso nell'origine) alla zona
    D2D1::Matrix3x2F matriceCarta(int i, double t, float* alfa) const {
        const Carta& c = carte[i];
        const float d = dpi, h = altoCarta();
        const double x = valore(c.xDa, c.xA, c.xT0, c.xDur, t), r = valore(c.rDa, c.rA, c.rT0, c.rDur, t);
        // arco del viaggio: picco a meta' circa (45%), sale e si gonfia aprendo, sale meno e si stringe chiudendo
        float su = 0, sc = 1;
        const double u = (t - c.arcoT0) / c.arcoDur;
        if (u > 0 && u < 1) {
            const double v = u < 0.45 ? 0.5 * u / 0.45 : 0.5 + 0.5 * (u - 0.45) / 0.55, b = std::sin(3.14159265 * v);
            su = (float)(b * (c.arcoAlto > 0 ? 16 : 9)) * d; sc = (float)(1 + b * (c.arcoAlto > 0 ? 0.04 : -0.03));
        }
        // entrata: ogni carta sale dal basso (18 punti) e cresce da 0,9, una dopo l'altra. Uscita: la stessa al
        // contrario (il tempo dell'entrata torna indietro, prima l'ultima carta entrata); il minimo tiene il moto
        // continuo anche se si chiudono prima di aver finito di entrare
        double te = t - tAperto - i * ENTRATA_PASSO;
        if (chiudendo && scendendo) te = std::min(te, ENTRATA - (t - tChiudi - ((int)carte.size() - 1 - i) * ENTRATA_PASSO));
        const float ke = (float)liquido::mollaIn(te, ENTRATA);
        if (alfa) *alfa = (float)std::clamp(te / 0.2, 0.0, 1.0);
        su += -18 * d * (1 - ke) + 8 * d * c.su; sc *= (0.9f + 0.1f * ke) * (1 + 0.05f * c.su);
        const D2D1::Matrix3x2F m = D2D1::Matrix3x2F::Scale(sc, sc, {0, 0}) * D2D1::Matrix3x2F::Rotation((float)r, {0, 0.2f * h})
                                   * D2D1::Matrix3x2F::Translation(zw / 2 + (float)x, zh - su);
        if (lato != 1) return m;
        // dock in alto: tutto specchiato in verticale (le carte nascono dal dock e scendono, la sollevata va verso
        // il basso, il ventaglio si apre come una mano dall'alto); il primo specchio, nella carta, tiene dritto il
        // contenuto. Prima col dock in alto le carte salivano dal basso e la sollevata andava verso il dock
        return D2D1::Matrix3x2F::Scale(1, -1, {0, -h / 2}) * m * D2D1::Matrix3x2F::Scale(1, -1, {0, zh / 2});
    }

    // carta sotto il punto p (coordinate della zona) e se e' sulla sua x
    int cartaIn(D2D1_POINT_2F p, bool* suX) const {
        const float d = dpi;
        if (suX) *suX = false;
        const double t = liquido::tempo();
        if (st == 1) {
            for (int i = 0; i < (int)carte.size(); i++) {
                const D2D1_RECT_F c = cornice(i);
                if (p.x >= c.left - 6 * d && p.x < c.right + 6 * d && p.y >= c.top - 6 * d && p.y < zh) {
                    if (suX) { const float cx = c.right - 18 * d, cy = c.top + 18 * d; *suX = std::hypot(p.x - cx, p.y - cy) <= 13 * d; }
                    return i;
                }
            }
        } else if (st == 2) {
            const float h = altoCarta(), cw = CW * d;
            for (int i = (int)carte.size() - 1; i >= 0; i--) {   // (dall'alto: l'ultima disegnata e' sopra)
                D2D1::Matrix3x2F m = matriceCarta(i, t, nullptr);
                if (!m.Invert()) continue;
                const D2D1_POINT_2F q = m.TransformPoint(p);
                if (q.x >= -cw / 2 && q.x < cw / 2 && q.y >= -h && q.y < 0) {
                    if (suX) { const float cx = cw / 2 - 17 * d, cy = -h + 17 * d; *suX = aperto && std::hypot(q.x - cx, q.y - cy) <= 13 * d; }
                    return i;
                }
            }
        } else {
            const D2D1_RECT_F g = rettGrande();
            if (p.x >= g.left && p.x < g.right && p.y >= g.top && p.y < g.bottom) return grande;
            for (int i = 0; i < (int)carte.size(); i++) {
                const D2D1_RECT_F r = riga(i);
                if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom) {
                    if (suX) *suX = p.x >= r.right - 34 * d;
                    return i;
                }
            }
        }
        return -1;
    }

    void clic(D2D1_POINT_2F p) {
        if (!mostrata || chiudendo) return;
        bool x = false;
        const int i = cartaIn(p, &x);
        if (i < 0 || i >= (int)carte.size()) return;
        const HWND h = carte[i].h;
        if (x) { if (chiudiFinestra) chiudiFinestra(h); return; }   // (la carta la toglie riconcilia, se si chiude davvero)
        chiudi(true);
        if (scegli) scegli(h);
    }

    void avvia() { if (fin && !battendo) { vetro::battito(fin, 1); battendo = true; } }
    void ferma() { if (fin && battendo) { vetro::fermaBattito(fin, 1); battendo = false; } }

    void liberaCarta(Carta& c) {
        if (c.pFoto) c.pFoto->Release();
        if (c.foto) c.foto->Release();
        lasciaFoto(c.lavoro);
        c.pFoto = nullptr; c.foto = nullptr; c.lavoro = nullptr;
    }
    void togliCarte() { for (Carta& c : carte) liberaCarta(c); carte.clear(); }
public:
    // via subito, senza animazione (stile cambiato, superficie persa, riaperte per un'altra icona)
    void nascondiSubito() {
        ferma();
        if (fin) ShowWindow(fin, SW_HIDE);
        togliCarte();
        mostrata = false; chiudendo = false; dentro = false; iconaDi = -1;
    }
private:

    // un fotogramma: foto arrivate, stato del mouse, molle; si ferma quando niente si muove
    void passo() {
        if (!mostrata) { ferma(); return; }
        const double t = liquido::tempo();
        const float dt = (float)std::clamp(t - tUltimo, 0.0, 0.05);
        tUltimo = t;
        bool muove = t - tAperto < 0.9 || chiudendo;
        // foto arrivate dai thread
        for (Carta& c : carte) {
            if (!c.lavoro) continue;
            muove = true;
            if (!InterlockedCompareExchange(&c.lavoro->fatto, 0, 0)) continue;
            Foto* f = c.lavoro;
            if (f->w > 0 && f->hh > 0 && f->px.size() == (size_t)f->w * f->hh && tela.rt) {
                tela.rt->CreateBitmap(D2D1::SizeU((UINT32)f->w, (UINT32)f->hh), f->px.data(), (UINT32)f->w * 4,
                                      D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), &c.foto);
                if (c.foto) tela.rt->CreateBitmapBrush(c.foto, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                                                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), &c.pFoto);
                if (c.foto) c.aspetto = std::clamp((float)f->w / (float)f->hh, 0.3f, 4.0f);
                c.tFoto = t;
            }
            c.fallita = !c.pFoto;
            lasciaFoto(f); c.lavoro = nullptr;
        }
        for (const Carta& c : carte) if (c.pFoto && t - c.tFoto < 0.25) muove = true;
        // mouse: carta sotto, x, ventaglio disteso col mouse nella zona (richiuso un attimo dopo che esce)
        bool x = false;
        const int s = (dentro && !chiudendo) ? cartaIn(mouse, &x) : -1;
        if (s != sopra || x != sopraX) { sopra = s; sopraX = x; }
        if (st == 2 && !chiudendo) {
            const bool nella = dentro && inPresa(mouse);
            if (nella) { tFuori = -1; if (!aperto) ventaglio(true, false); }
            else if (aperto) { if (tFuori < 0) tFuori = t; else if (t - tFuori > 0.12) { ventaglio(false, false); tFuori = -1; } }
            for (const Carta& c : carte) if (t - c.xT0 < c.xDur * 1.45 || t - c.rT0 < c.rDur * 1.45 || t - c.arcoT0 < c.arcoDur) muove = true;
            if (tFuori >= 0) muove = true;
        }
        if (st == 3 && sopra >= 0 && !(mouse.y < rettGrande().bottom) && sopra != grande) {   // elenco: la grande segue la riga
            grandePrima = grande; grande = sopra; tGrande = t;
        }
        if (st == 3 && grandePrima >= 0 && t - tGrande < 0.25) muove = true;
        // molle piccole: lente, sollevata, x
        for (int i = 0; i < (int)carte.size(); i++) {
            Carta& c = carte[i];
            float lObj = 1;
            if (st == 1 && dentro && !chiudendo) {
                const D2D1_RECT_F r = cornice(i);
                const float dd = std::fabs(mouse.x - (r.left + r.right) / 2);
                lObj = 1 + 0.07f * std::max(0.0f, 1 - dd / (CW * dpi * 1.1f));
            }
            const float suObj = (st == 2 && aperto && i == sopra) ? 1.0f : 0.0f, xObj = (i == sopra && !chiudendo && (st != 3 || mouse.y >= rettGrande().bottom)) ? 1.0f : 0.0f;
            const float k1 = 1 - std::exp(-dt / 0.06f), k2 = 1 - std::exp(-dt / 0.08f);
            c.lente += (lObj - c.lente) * k1; c.su += (suObj - c.su) * k2; c.xVis += (xObj - c.xVis) * k2;
            if (std::fabs(lObj - c.lente) < 0.0005f) c.lente = lObj; else muove = true;
            if (std::fabs(suObj - c.su) < 0.004f) c.su = suObj; else muove = true;
            if (std::fabs(xObj - c.xVis) < 0.004f) c.xVis = xObj; else muove = true;
        }
        if (st == 3 && aggiornaPillola(dt)) muove = true;
        if (st != 2) {   // vetro che si stringe attorno alle carte rimaste
            const float o = pieno();
            pienoVis += (o - pienoVis) * (1 - std::exp(-dt / 0.07f));
            if (std::fabs(o - pienoVis) < 0.5f) pienoVis = o; else muove = true;
        }
        // (il riflesso che segue il mouse non tiene acceso il battito: ogni WM_MOUSEMOVE lo riavvia)
        disegna();
        if (chiudendo && t - tChiudi >= durataChiusura()) {
            ferma();
            if (fin) ShowWindow(fin, SW_HIDE);
            togliCarte();
            mostrata = false; chiudendo = false; iconaDi = -1; dentro = false;
            return;
        }
        if (!muove) ferma();
    }

    // elenco: pillola sulla riga sotto il mouse, con le due molle dei bordi come nei menu
    bool aggiornaPillola(float dt) {
        const int g = (sopra >= 0 && mouse.y >= rettGrande().bottom) ? sopra : -1;   // (fuori dalle righe svanisce)
        if (g < 0 || g >= (int)carte.size()) { pAlfa = std::max(0.0f, pAlfa - dt * 9); if (pAlfa <= 0) pVista = false; return pAlfa > 0; }
        const D2D1_RECT_F r = riga(g);
        if (!pVista) { pTop = r.top; pBot = r.bottom; vTop = vBot = 0; pVista = true; }
        pRiga = g;
        pAlfa = std::min(1.0f, pAlfa + dt * 12);
        const bool giu = r.top + r.bottom > pTop + pBot;
        const float wT = giu ? 18.0f : 28.0f, wB = giu ? 28.0f : 18.0f;
        const int passi = std::max(1, (int)std::ceil(dt / 0.004f));
        for (int n = 0; n < passi; n++) {
            const float h = dt / (float)passi;
            vTop += (wT * wT * (r.top - pTop) - 2 * 0.75f * wT * vTop) * h; pTop += vTop * h;
            vBot += (wB * wB * (r.bottom - pBot) - 2 * 0.75f * wB * vBot) * h; pBot += vBot * h;
        }
        const bool fermaP = std::fabs(r.top - pTop) < 0.3f && std::fabs(r.bottom - pBot) < 0.3f && std::fabs(vTop) < 4 && std::fabs(vBot) < 4;
        if (fermaP) { pTop = r.top; pBot = r.bottom; vTop = vBot = 0; }
        return !fermaP || pAlfa < 1;
    }

    // ---- disegno ----
    // la finestra nella cornice con le sue proporzioni (foto, o riquadro tenue con la scritta)
    void disegnaFoto(const Carta& c, const D2D1_RECT_F& cor, float rr, float a, double t) {
        const float d = dpi, fw = cor.right - cor.left, fh = cor.bottom - cor.top;
        float w = fw, h = fw / c.aspetto;
        if (h > fh) { h = fh; w = fh * c.aspetto; }
        const float cx = (cor.left + cor.right) / 2, cy = (cor.top + cor.bottom) / 2;
        const D2D1_RECT_F r = {cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
        const float rg = std::min(rr, std::min(w, h) / 2);
        const float kf = c.pFoto ? (float)std::clamp((t - c.tFoto) / 0.22, 0.0, 1.0) : 0.0f;
        if (kf < 1) {   // riquadro tenue (anche sotto la foto che arriva in dissolvenza)
            pen->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.08f * a) : D2D1::ColorF(0, 0, 0, 0.06f * a));
            tela.rt->FillRoundedRectangle({r, rg, rg}, pen);
            if (!c.pFoto && (c.ridotta || c.fallita)) {
                pen->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.6f * a) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.6f * a));
                const wchar_t* s = c.ridotta ? testi::t(L"Ridotta a icona", L"Minimized") : testi::t(L"Anteprima non disponibile", L"No preview");
                tela.rt->DrawText(s, (UINT32)wcslen(s), fCentro, {r.left + 8 * d, r.top, r.right - 8 * d, r.bottom}, pen, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        if (c.pFoto && c.foto) {
            const D2D1_SIZE_F s = c.foto->GetSize();
            if (s.width > 0 && s.height > 0) {
                c.pFoto->SetTransform(D2D1::Matrix3x2F::Scale(w / s.width, h / s.height) * D2D1::Matrix3x2F::Translation(r.left, r.top));
                c.pFoto->SetOpacity(a * kf);
                tela.rt->FillRoundedRectangle({r, rg, rg}, c.pFoto);
            }
        }
        pen->SetColor(D2D1::ColorF(0, 0, 0, 0.25f * a));   // filo scuro attorno (come la miniatura del disegno)
        tela.rt->DrawRoundedRectangle({{r.left + 0.25f, r.top + 0.25f, r.right - 0.25f, r.bottom - 0.25f}, rg, rg}, pen, 0.5f * d);
    }
    // "x" tonda di vetro (a: quanto e' comparsa, rossa col mouse sopra)
    void disegnaX(D2D1_POINT_2F c, float raggioX, float a, bool rossa) {
        if (a <= 0.01f) return;
        const float d = dpi, s = 0.6f + 0.4f * a, rr = raggioX * s;
        if (rossa) pen->SetColor(D2D1::ColorF(0.95f, 0.30f, 0.25f, 0.95f * a));
        else pen->SetColor(scuro ? D2D1::ColorF(0.2f, 0.21f, 0.26f, 0.85f * a) : D2D1::ColorF(1, 1, 1, 0.85f * a));
        tela.rt->FillEllipse({c, rr, rr}, pen);
        pen->SetColor(rossa ? D2D1::ColorF(1, 1, 1, a) : (scuro ? D2D1::ColorF(1, 1, 1, 0.9f * a) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.85f * a)));
        const float l = 3.6f * d * s;
        tela.rt->DrawLine({c.x - l, c.y - l}, {c.x + l, c.y + l}, pen, 1.5f * d);
        tela.rt->DrawLine({c.x + l, c.y - l}, {c.x - l, c.y + l}, pen, 1.5f * d);
    }

    void disegna() {
        ID2D1RenderTarget* rt = tela.rt;
        if (!rt || !fin || !mostrata) return;
        const double t = liquido::tempo(), ta = t - tAperto;
        const double kc = chiudendo && !scendendo ? std::min(1.0, (t - tChiudi) / 0.17) : 0.0;   // (il ventaglio scende: matriceCarta)
        const float ec = (float)liquido::esce(kc), d = dpi;
        const D2D1_COLOR_F ink = scuro ? D2D1::ColorF(1, 1, 1, 0.92f) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.9f);
        // dalla zona alla finestra, con il rimpicciolirsi della chiusura attorno al centro della zona
        const D2D1::Matrix3x2F Z = D2D1::Matrix3x2F::Translation(ox, oy)
                                   * D2D1::Matrix3x2F::Scale(1 - 0.07f * ec, 1 - 0.07f * ec, {ox + zw / 2, oy + zh / 2});
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        // la zona prende il mouse anche fra le carte (alfa 1/255, invisibile): uscendo davvero arriva WM_MOUSELEAVE
        rt->SetTransform(Z);
        pen->SetColor(D2D1::ColorF(0, 0, 0, 1.0f / 255));
        rt->FillRectangle(presa(), pen);
        const bool luce = dentro;
        if (st == 1) disegnaPiedistallo(Z, ta, t, ink, luce);
        else if (st == 2) disegnaVentaglio(Z, t, ink, luce);
        else disegnaElenco(Z, ta, t, ink, luce);
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        const HRESULT hr = rt->EndDraw();
        if (hr == (HRESULT)D2DERR_RECREATE_TARGET) {   // superficie persa: si chiudono; la prossima apertura rifa' tutto
            if (registro) registro("anteprime: superficie persa, chiuse");
            nascondiSubito(); lv.libera();
            for (IUnknown* o : std::initializer_list<IUnknown*>{strato, pen}) if (o) o->Release();
            strato = nullptr; pen = nullptr; tela.libera();
            return;
        }
        if (FAILED(hr)) return;
        tela.mostra(fin, wx, wy, (BYTE)std::lround(255 * (1 - kc)));
        (void)d;
    }

    void disegnaPiedistallo(const D2D1::Matrix3x2F& Z, double ta, double t, const D2D1_COLOR_F& ink, bool luce) {
        ID2D1RenderTarget* rt = tela.rt;
        const float d = dpi;
        // il vetro: a molla dal punto piu' vicino all'icona (620 ms), dissolvenza (220 ms)
        const float s = (float)liquido::mollaIn(ta, 0.62), a = (float)std::clamp(ta / 0.22, 0.0, 1.0);
        const D2D1::Matrix3x2F M = D2D1::Matrix3x2F::Scale(0.5f + 0.5f * s, 0.3f + 0.7f * s, origine) * Z;
        if (a < 1) rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), strato);
        rt->SetTransform(M);
        const float rg = std::min(26 * d, zh / 2);
        lv.pezzo(rt, M, {{(zw - pienoVis) / 2, 0, (zw + pienoVis) / 2, zh}, rg, rg}, luce, mouse);
        for (int i = 0; i < (int)carte.size(); i++) {
            const Carta& c = carte[i];
            // ogni carta sale da 18 punti piu' in basso e cresce da 0,9 (520 ms, dopo 90 + 45 ms a carta)
            const double te = ta - 0.09 - i * 0.045;
            if (te <= 0) continue;
            const float k = (float)liquido::mollaIn(te, 0.52), ka = (float)std::clamp(te / 0.2, 0.0, 1.0);
            const D2D1_RECT_F cor = cornice(i);
            const D2D1_POINT_2F base = {(cor.left + cor.right) / 2, zh - 10 * d};
            const float sc = (0.9f + 0.1f * k) * c.lente;
            rt->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, base) * D2D1::Matrix3x2F::Translation(0, (lato == 1 ? -18.0f : 18.0f) * d * (1 - k)) * M);   // (dock in alto: dal dock)
            const bool su = i == sopra;
            if (su) {   // anello blu attorno alla miniatura sotto il mouse
                pen->SetColor(D2D1::ColorF(0.30f, 0.62f, 1.0f, 0.95f * ka));
                rt->DrawRoundedRectangle({{cor.left - 1.5f * d, cor.top - 1.5f * d, cor.right + 1.5f * d, cor.bottom + 1.5f * d}, 10.5f * d, 10.5f * d}, pen, 2 * d);
            }
            disegnaFoto(c, cor, 9 * d, ka, t);
            pen->SetColor({ink.r, ink.g, ink.b, ink.a * ka});
            rt->DrawText(c.titolo.c_str(), (UINT32)c.titolo.size(), fCentro, {cor.left + 2 * d, cor.bottom + 7 * d - 2 * d, cor.right - 2 * d, cor.bottom + 7 * d + 18 * d}, pen, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            disegnaX({cor.right - 18 * d, cor.top + 18 * d}, 12 * d, c.xVis * ka, su && sopraX);
        }
        rt->SetTransform(M);
        if (a < 1) rt->PopLayer();
    }

    void disegnaVentaglio(const D2D1::Matrix3x2F& Z, double t, const D2D1_COLOR_F& ink, bool luce) {
        ID2D1RenderTarget* rt = tela.rt;
        const float d = dpi, cw = CW * d, h = altoCarta();
        for (int i = 0; i < (int)carte.size(); i++) {
            const Carta& c = carte[i];
            float a = 1;
            const D2D1::Matrix3x2F C = matriceCarta(i, t, &a);
            if (a <= 0.01f) continue;
            const D2D1::Matrix3x2F M = C * Z;
            if (a < 1) rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), strato);
            rt->SetTransform(M);
            const D2D1_RECT_F r = {-cw / 2, -h, cw / 2, 0};
            // (il riflesso: il mouse nello spazio della carta)
            D2D1_POINT_2F lm{};
            bool lu = false;
            D2D1::Matrix3x2F inv = C;
            if (luce && inv.Invert()) { lm = inv.TransformPoint(mouse); lu = true; }
            lv.pezzo(rt, M, {r, 16 * d, 16 * d}, lu, lm, 0.8f);
            const D2D1_RECT_F cor = {r.left + 7 * d, r.top + 7 * d, r.right - 7 * d, r.top + 7 * d + altoMini()};
            disegnaFoto(c, cor, 10 * d, 1, t);
            pen->SetColor(ink);
            rt->DrawText(c.titolo.c_str(), (UINT32)c.titolo.size(), fTitolo, {cor.left + 2 * d, cor.bottom + 3 * d, cor.right - 2 * d, cor.bottom + 3 * d + 18 * d}, pen, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            disegnaX({r.right - 17 * d, r.top + 17 * d}, 12 * d, aperto ? c.xVis : 0, i == sopra && sopraX);
            if (a < 1) rt->PopLayer();
        }
    }

    void disegnaElenco(const D2D1::Matrix3x2F& Z, double ta, double t, const D2D1_COLOR_F& ink, bool luce) {
        ID2D1RenderTarget* rt = tela.rt;
        const float d = dpi;
        const float s = (float)liquido::mollaIn(ta, 0.6), a = (float)std::clamp(ta / 0.2, 0.0, 1.0);
        const D2D1::Matrix3x2F M = D2D1::Matrix3x2F::Scale(0.5f + 0.5f * s, 0.3f + 0.7f * s, origine) * Z;
        if (a < 1) rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), strato);
        rt->SetTransform(M);
        lv.pezzo(rt, M, {{0, 0, zw, pienoVis}, 22 * d, 22 * d}, luce, mouse);
        // miniatura grande, in dissolvenza incrociata quando cambia (220 ms)
        const D2D1_RECT_F g = rettGrande();
        const float kg = grandePrima >= 0 ? (float)std::clamp((t - tGrande) / 0.22, 0.0, 1.0) : 1.0f;
        if (grandePrima >= 0 && grandePrima < (int)carte.size() && kg < 1) disegnaFoto(carte[grandePrima], g, 12 * d, 1 - kg, t);
        if (grande >= 0 && grande < (int)carte.size()) disegnaFoto(carte[grande], g, 12 * d, kg, t);
        if (kg >= 1) grandePrima = -1;
        // pillola e righe
        if (pVista && pAlfa > 0.01f && pBot - pTop > 2) {
            const float rr = std::min(11 * d, (pBot - pTop) / 2);
            lv.pillola(rt, {{g.left, pTop, g.right, pBot}, rr, rr}, pAlfa);
        }
        for (int i = 0; i < (int)carte.size(); i++) {
            const Carta& c = carte[i];
            const D2D1_RECT_F r = riga(i);
            const bool ev = pVista && pRiga == i && pAlfa > 0.5f;
            // pallino colorato al posto dell'icona dell'app
            pen->SetColor(D2D1::ColorF(0.35f + 0.1f * (float)(i % 3), 0.55f, 1.0f, ev ? 1.0f : 0.85f));
            const float cy = (r.top + r.bottom) / 2;
            rt->FillRoundedRectangle({{r.left + 10 * d, cy - 8 * d, r.left + 26 * d, cy + 8 * d}, 5 * d, 5 * d}, pen);
            pen->SetColor(ev ? D2D1::ColorF(1, 1, 1, 1) : ink);
            rt->DrawText(c.titolo.c_str(), (UINT32)c.titolo.size(), fRiga, {r.left + 35 * d, r.top, r.right - 38 * d, r.bottom}, pen, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            disegnaX({r.right - 21 * d, cy}, 11 * d, c.xVis, i == sopra && sopraX);
        }
        if (a < 1) rt->PopLayer();
    }
};

}  // namespace anteprime
