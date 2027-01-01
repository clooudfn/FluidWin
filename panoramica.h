// Panoramica delle finestre (come Mission Control): Alt+Tab o il mouse nell'angolo in alto a sinistra, e tutte le
// finestre aperte si dispongono a griglia sopra lo sfondo sfocato. Clic su una finestra per portarla in primo piano,
// Esc o clic fuori per tornare com'era. Le finestre sono miniature dal vivo di DWM (DwmRegisterThumbnail): nessuna
// finestra vera viene spostata o toccata.
#pragma once
#include "vetro.h"
#include "menu.h"
#include "altrui.h"
#include "pool.h"
#include <windowsx.h>
#include <vector>
#include <functional>
#include <unordered_map>
#include <algorithm>
#include <memory>

namespace panoramica {

class Panoramica {
public:
    std::function<bool(HWND)> idonea;   // finestra d'app normale
    // Finestre ridotte a icona (#53, interruttore nelle impostazioni): la miniatura di DWM di una ridotta e' vuota, quindi
    // diventano tessere con l'icona dell'app (pixel BGRA premoltiplicati, letti in un thread) e il titolo; sceglierne una la
    // ripristina, come il selettore di Windows
    std::function<bool()> conRidotte;
    // da dove prendere l'icona di una finestra (thread principale, veloce: dal dock) e lettura dei pixel (in un thread di
    // lavoro: la shell puo' metterci molto, per esempio con un'icona su un disco di rete; R20261206-121700-S2)
    std::function<std::wstring(HWND)> sorgenteIcona;
    std::function<bool(const std::wstring&, std::vector<UINT>&, int&, int&)> leggiIcona;
    bool aperta() const { return inCorso; }
    // va sulla finestra scelta (Alt lasciato dopo Alt+Tab)
    // (sempre chiusa lasciando Alt: col mouse sullo spazio vuoto fra le miniature restava aperta, S8. Niente sotto: nessuna
    // scelta, come Esc)
    void scegliSelezionata() { diag += L"; alt lasciato"; if (inCorso && !chiudendo) { chiudendo = true; scelta = sopra >= 0 && sopra < (int)el.size() ? el[sopra].h : nullptr; } }
    // aperta e non ancora in chiusura (un Tab con Alt premuto si puo' mandare alla finestra)
    bool attiva() const { return inCorso && !chiudendo; }
    std::wstring diag;   // per il registro: com'e' andata l'ultima apertura con Alt+Tab

    // Alt+Tab veloce (Alt lasciato prima che la panoramica compaia): come il selettore di Windows, si va subito alla
    // finestra, senza mostrare niente. passi = quante volte e' stato premuto Tab (1: quella usata prima). Qui contano
    // tutte le finestre, anche ridotte e sugli altri schermi, nell'ordine di sovrapposizione (le ultime usate in cima)
    // Windows lascia cambiare la finestra in primo piano solo a chi ha mandato l'ultimo input: FluidWin vede i tasti
    // col gancio, ma per Windows non li ha mandati lui. Un tasto senza effetti (0xE8, lo stesso della "maschera" di
    // Alt e Win) mandato da qui gli da' il permesso; senza, la finestra scelta a volte restava dietro
    static void portaDavanti(HWND h) {
        INPUT in[2]{};
        in[0].type = in[1].type = INPUT_KEYBOARD;
        in[0].ki.wVk = in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        invio::mandaEAspetta(in, 2);
        if (!SetForegroundWindow(h) || GetForegroundWindow() != h) SwitchToThisWindow(h, TRUE);
    }

    HWND vaiDiretta(int passi) {
        std::vector<HWND> f;
        const HWND fg = GetAncestor(GetForegroundWindow(), GA_ROOT);
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (h == fg || !IsWindowVisible(h) || (idonea && !idonea(h))) continue;
            if (IsIconic(h) && conRidotte && !conRidotte()) continue;   // (come la griglia: interruttore spento, R20261206-121700-S3)
            DWORD cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl));
            if (!cl) f.push_back(h);
        }
        // un Tab avanti e uno indietro (passi 0): si resta sulla finestra di partenza, come Alt+Tab di Windows. Prima si
        // andava alla prima dell'elenco (R20261121-121040 su S9)
        if (passi == 0) return fg;
        if (f.empty()) return nullptr;
        // avanti: la prima e' quella usata prima; indietro (Maiusc): la prima e' l'ultima dell'elenco. Prima anche i passi
        // all'indietro toglievano uno, e il primo Alt+Maiusc+Tab sceglieva la penultima (R20261121-003154-S9)
        const int n = (int)f.size();
        const HWND h = f[passi > 0 ? (passi - 1) % n : ((passi % n) + n) % n];
        if (IsIconic(h)) ripristinaAltrui(h);   // (un'app bloccata non ferma FluidWin; portaDavanti ripiega da sola)
        portaDavanti(h);
        return h;
    }

    // Apre la panoramica e ne gestisce i messaggi finche' non si chiude (come un menu). Se e' gia' aperta la chiude.
    // daAltTab: aperta con Alt+Tab, parte con la finestra di prima gia' scelta (come il selettore di Windows: Tab va
    // avanti, lasciando Alt si va su quella scelta; il gancio della tastiera manda Tab e Invio)
    void apri(bool daAltTab = false, int passi = 1) {
        if (inCorso) { chiudendo = true; scelta = nullptr; return; }
        if (!v.fin && !v.crea(L"FluidWin.Panoramica", vetro::procedura<Panoramica>, this, true, 1)) return;
        diag.clear();
        raccogli(daAltTab);
        if (el.empty()) return;
        v.aggiornaTema();
        schermo = vetro::areaPrincipale();
        v.posiziona(schermo.left, schermo.top, schermo.right - schermo.left, schermo.bottom - schermo.top, HWND_TOPMOST, SWP_SHOWWINDOW);
        // (rifatto se lo schermo ha un'altra scala: prima restava quello della prima apertura, S15)
        if (fTitolo && fDpi != v.dpi) { fTitolo->Release(); fTitolo = nullptr; }
        if (!fTitolo) { fTitolo = v.formato(12.5f * v.dpi, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER); fDpi = v.dpi; }
        prima = GetForegroundWindow();
        componi(daAltTab, prima);
        inCorso = true; chiudendo = subito = false; giaDavanti = false; disattivata = false; scelta = nullptr; sopra = -1; k = 0; rifaiT = 0; vuota = false;
        altTab = daAltTab; ordZ.clear(); mouseInizio = {-99999, -99999}; if (altTab) GetCursorPos(&mouseInizio);
        if (daAltTab) {
            ordinaTab(prima);
            const int n = (int)ordZ.size();
            sopra = ordZ[(((passi - 1) % n) + n) % n];
            diag += L" ordine:"; for (int i : ordZ) { wchar_t c[48] = L""; GetClassNameW(el[i].h, c, 48); diag += L" "; diag += c; }
            diag += L" partenza " + std::to_wstring(sopra) + L" di " + std::to_wstring(el.size());
        }
        v.alfa(1);
        // dall'angolo l'ha aperta solo il mouse: Windows non dava il primo piano, e Esc e le frecce non arrivavano.
        // portaDavanti manda prima il tasto senza effetti che da' il permesso (con Alt+Tab bastava gia'). PR #71 di
        // CJKaufman
        if (daAltTab) SetForegroundWindow(v.fin); else portaDavanti(v.fin);
        if (GetForegroundWindow() != v.fin) diag += L" (senza primo piano)";
        ciclo();
        togliMiniature();
        svuota();
        ShowWindow(v.fin, SW_HIDE);
        v.sgonfia();   // (tutto lo schermo: la superficie si riduce finche' resta nascosta)
        inCorso = false;
        if (scelta && !giaDavanti && altroDesktop(scelta)) { diag += L"; scelta rimasta su un altro desktop"; scelta = nullptr; }
        if (scelta && IsWindow(scelta)) {
            if (!giaDavanti) {
                if (IsIconic(scelta)) ripristinaAltrui(scelta);   // (vedi vaiDiretta)
                portaDavanti(scelta);
            }
            wchar_t c[48] = L""; GetClassNameW(scelta, c, 48);
            diag += L"; scelta " + std::wstring(c) + (GetForegroundWindow() == scelta ? L" (davanti)" : L" (NON davanti)");
        } else {
            diag += L"; nessuna scelta";
            // (chiusa perche' l'utente ha attivato un'altra app: il primo piano resta a lei, S7)
            if (const HWND r = disattivata ? nullptr : rientro()) SetForegroundWindow(r);
        }
    }

    // Windows ha nascosto o rimesso in vista una finestra ("cloaked"): con la panoramica aperta succede cambiando desktop
    // virtuale (gesto del touchpad, Ctrl+Win+frecce). L'elenco si faceva solo all'apertura e restava quello del desktop di
    // prima: sceglierne una riportava la' (issue #83). Si rifa' poco dopo, quando Windows le ha cambiate tutte
    void velata(HWND h, bool nascosta) {
        if (!inCorso || chiudendo) return;
        const bool ceLa = std::any_of(el.begin(), el.end(), [&](const Elemento& e) { return e.h == h; });
        // (dopo un elenco vuoto l'attesa di rifai non si accorcia: una finestra che poi si scarta, per esempio su un altro
        // schermo, faceva chiudere prima che arrivassero le altre)
        if (nascosta ? ceLa : (!ceLa && idonea && idonea(h))) rifaiT = std::max(vuota ? rifaiT : 0ull, GetTickCount64() + 80);
    }

    bool messaggio(HWND hw, UINT m, WPARAM w, LPARAM l, LRESULT& r) {
        r = 0;
        switch (m) {
            case WM_PAINT: disegna(); return true;
            case WM_ICONA_LETTA: {   // pixel dell'icona di una ridotta, dal thread di lettura
                // (solo un puntatore consegnato davvero dal thread di lettura: un WM_APP+31 mandato da un altro processo
                // faceva liberare un indirizzo a caso, revisione profonda B-02)
                if (!consegna::riprendi(hw, m, (const void*)l)) return true;
                std::unique_ptr<IconaLetta> ris((IconaLetta*)l);
                const auto it = iconePx.find(ris->h);
                // (solo se la voce aspetta ancora quella lettura: finestra sparita o HWND riusato da un altro processo, no)
                if (it != iconePx.end() && it->second.pid == ris->pid && it->second.px.empty()) {
                    it->second = std::move(ris->p);
                    if (inCorso) disegna();
                }
                return true;
            }
            case WM_MOUSEMOVE: {
                // aperta con Alt+Tab: il mouse sceglie solo quando si muove davvero (comparendo sotto il cursore fermo
                // la finestra riceve comunque un movimento, e la scelta saltava sulla miniatura li' sotto)
                { POINT c; GetCursorPos(&c); if (c.x == mouseInizio.x && c.y == mouseInizio.y) return true; mouseInizio = {-99999, -99999}; }
                const int s = elementoIn(GET_X_LPARAM(l), GET_Y_LPARAM(l));
                if (s != sopra) { sopra = s; disegna(); }
                return true;
            }
            case WM_LBUTTONUP: {
                if (chiudendo || k < 0.6) return true;
                const int s = elementoIn(GET_X_LPARAM(l), GET_Y_LPARAM(l));
                scelta = s >= 0 ? el[s].h : nullptr;
                chiudendo = true;
                return true;
            }
            case WM_RBUTTONUP: chiudendo = true; scelta = nullptr; return true;
            case WM_KEYDOWN:
                // (da qui la scelta e' della tastiera: Windows manda un movimento anche a mouse fermo, e la spostava)
                if (w == VK_TAB || (w >= VK_LEFT && w <= VK_DOWN)) GetCursorPos(&mouseInizio);
                if (w == VK_ESCAPE) { chiudendo = true; scelta = nullptr; }
                else if (w == VK_RETURN && sopra >= 0 && sopra < (int)el.size()) { chiudendo = true; scelta = el[sopra].h; }
                else if (w == VK_TAB && altTab && !ordZ.empty()) {   // Alt+Tab (l = 1: con Maiusc, indietro)
                    const int n = (int)ordZ.size();
                    const int pos = (int)(std::find(ordZ.begin(), ordZ.end(), sopra) - ordZ.begin());
                    sopra = ordZ[pos >= n ? 0 : (pos + (l ? n - 1 : 1)) % n];
                    diag += (l ? L" indietro" : L" avanti") + std::to_wstring(sopra);
                    disegna();
                }
                else if (!el.empty() && (w == VK_RIGHT || w == VK_TAB || w == VK_DOWN)) { sopra = (sopra + 1) % (int)el.size(); disegna(); }
                else if (!el.empty() && (w == VK_LEFT || w == VK_UP)) { sopra = sopra < 0 ? (int)el.size() - 1 : (sopra - 1 + (int)el.size()) % (int)el.size(); disegna(); }   // (senza scelta: l'ultima, non la penultima, B-07)
                return true;
            // un'altra finestra in primo piano: si chiude senza scegliere. Non se si sta gia' chiudendo con una scelta
            // (Alt lasciato): la scelta si perdeva e si tornava alla finestra di prima
            // (il fuoco va chiesto: aperta dall'angolo, davanti ma senza fuoco, Esc e le frecce non arrivavano)
            case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE) SetFocus(hw); if (LOWORD(w) == WA_INACTIVE && inCorso && !chiudendo) { diag += L"; disattivata"; chiudendo = true; scelta = nullptr; disattivata = true; } return true;
            // schermi cambiati a panoramica aperta (monitor scollegato, risoluzione): posti e misure non valgono piu', e la
            // finestra poteva restare fuori dallo schermo con il ciclo principale fermo qui dentro. Via subito, senza volo
            case WM_DISPLAYCHANGE: if (inCorso) { diag += L"; schermi cambiati"; chiudendo = subito = true; scelta = nullptr; } return true;
            case WM_CLOSE: if (inCorso) { chiudendo = true; scelta = nullptr; } return true;
        }
        return false;
    }

private:
    struct Elemento {
        HWND h = nullptr;
        HTHUMBNAIL th = nullptr;
        bool ridotta = false;            // ridotta a icona: tessera con l'icona dell'app (#53)
        ID2D1Bitmap* icona = nullptr;    // la sua icona, fatta col render target di adesso (giroIcona)
        unsigned giroIcona = 0;
        RECT da{};          // dov'e' la finestra (parte visibile, coordinate della panoramica)
        RECT fin{};         // rettangolo intero della finestra (la miniatura lo comprende tutto)
        D2D1_RECT_F a{};    // dove va nella griglia (parte visibile)
        std::wstring titolo;
        int z = 0;          // 0 = in cima
        float q = 1;        // scala dello schermo della panoramica diviso quella dello schermo della finestra
    };
    vetro::Finestra v;
    IDWriteTextFormat* fTitolo = nullptr;
    std::vector<Elemento> el;
    bool altTab = false;        // aperta con Alt+Tab
    std::vector<int> ordZ;      // con Alt+Tab: l'ordine in cui Tab scorre le finestre
    POINT mouseInizio{};        // dov'era il mouse all'apertura con Alt+Tab o all'ultima scelta da tastiera: finche' e' li' non sceglie
    RECT schermo{};
    HWND prima = nullptr, scelta = nullptr;
    bool inCorso = false, chiudendo = false;
    ULONGLONG rifaiT = 0;      // quando rifare l'elenco (GetTickCount64), 0: niente da rifare (vedi velata)
    bool vuota = false;        // l'ultimo elenco rifatto era vuoto: si riguarda una volta prima di chiudere (vedi rifai)
    bool subito = false;       // si chiude senza animazione (schermi cambiati)
    bool giaDavanti = false;   // la scelta e' gia' stata portata davanti all'inizio della chiusura (vedi ciclo)
    int sopra = -1;
    double k = 0;   // 0 finestre al loro posto, 1 griglia
    double kChiusura = 1;          // k all'inizio della chiusura (la curva parte da li', vedi ciclo)
    bool disattivata = false;      // chiusa perche' un'altra app e' diventata attiva (il primo piano resta a lei)
    float fDpi = 0;                // scala con cui e' stato fatto fTitolo

    // icone delle ridotte gia' lette (pixel), per finestra: alla prossima apertura non si rileggono dalla shell
    struct Px { std::vector<UINT> px; int w = 0, h = 0; DWORD pid = 0; };   // (pid: un HWND riusato da un'altra app non ne prende l'icona)
    std::unordered_map<HWND, Px> iconePx;
    static constexpr UINT WM_ICONA_LETTA = WM_APP + 31;   // lParam: IconaLetta* (di chi la riceve)
    struct IconaLetta { HWND h; DWORD pid; Px p; };
    struct LetturaIcone {
        HWND dest;   // la finestra della panoramica (resta fino all'uscita, nascosta)
        std::function<bool(const std::wstring&, std::vector<UINT>&, int&, int&)> leggi;   // copia: il thread non tocca la panoramica
        struct Voce { HWND h; DWORD pid; std::wstring src; };
        std::vector<Voce> voci;
    };
    static DWORD WINAPI leggiIconeThread(LPVOID x) {
        std::unique_ptr<LetturaIcone> l((LetturaIcone*)x);
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (const auto& v : l->voci) {
            auto* r = new IconaLetta{v.h, v.pid, {}};
            r->p.pid = v.pid;
            if (!v.src.empty()) l->leggi(v.src, r->p.px, r->p.w, r->p.h);
            if (!consegna::posta(l->dest, WM_ICONA_LETTA, 0, r)) delete r;
        }
        if (SUCCEEDED(co)) CoUninitialize();
        return 0;
    }

    // le finestre raccolte: ordine, posto nella griglia e miniature. davanti: quella in primo piano prima della panoramica
    void componi(bool conAltTab, HWND davanti) {
        // con Alt+Tab la griglia e' nell'ordine in cui Tab le scorre, come il selettore di Windows: prima quella in primo
        // piano, poi le altre dalla piu' recente. Nell'ordine di lettura (raccogli) Tab saltava qua e la' nella griglia.
        // Dall'angolo resta l'ordine di lettura, con meno incroci mentre le finestre si dispongono
        if (conAltTab) {
            std::stable_sort(el.begin(), el.end(), [](const Elemento& a, const Elemento& b) { return a.z < b.z; });
            const HWND fg = GetAncestor(davanti, GA_ROOT);
            auto it = std::find_if(el.begin(), el.end(), [&](const Elemento& e) { return e.h == fg; });
            if (it != el.end()) std::rotate(el.begin(), it, it + 1);
        }
        disponi();
        // le ridotte non hanno un posto sullo schermo: crescono sul posto nella griglia (da 0,6 a 1) mentre compaiono
        for (auto& e : el) if (e.ridotta) {
            const float cx = (e.a.left + e.a.right) / 2, cy = (e.a.top + e.a.bottom) / 2, mw = (e.a.right - e.a.left) * 0.3f, mh = (e.a.bottom - e.a.top) * 0.3f;
            e.da = {(LONG)std::lround(cx - mw), (LONG)std::lround(cy - mh), (LONG)std::lround(cx + mw), (LONG)std::lround(cy + mh)};
            e.fin = e.da;
        }
        // (nel registro: dove sono le ridotte e se hanno l'icona, per le prove)
        for (const auto& e : el) if (e.ridotta) {
            const auto it = iconePx.find(e.h);
            wchar_t b[96]; swprintf(b, 96, L" ridotta[%d,%d,%d,%d icona %d]", (int)e.a.left, (int)e.a.top, (int)e.a.right, (int)e.a.bottom, it != iconePx.end() && !it->second.px.empty());
            diag += b;
        }
        // dal basso verso l'alto nell'ordine di sovrapposizione: le miniature registrate dopo stanno sopra
        std::vector<Elemento*> perZ; for (auto& e : el) perZ.push_back(&e);
        std::sort(perZ.begin(), perZ.end(), [](const Elemento* a, const Elemento* b) { return a->z > b->z; });
        for (Elemento* e : perZ) if (!e->ridotta && FAILED(DwmRegisterThumbnail(v.fin, e->h, &e->th))) e->th = nullptr;
    }

    // nascosta da Windows: di solito perche' sta su un altro desktop virtuale
    static bool altroDesktop(HWND h) {
        DWORD cl = 0;
        return SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl))) && cl;
    }

    // a chi va il primo piano chiudendo senza scegliere: la finestra di prima. Se e' rimasta su un altro desktop riportava
    // la': allora quella in cima a questo, su qualsiasi schermo, o il desktop se non ce ne sono
    HWND rientro() const {
        if (prima && IsWindow(prima) && !altroDesktop(prima)) return prima;
        if (!prima) return nullptr;
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
            if (IsWindowVisible(h) && !IsIconic(h) && !altroDesktop(h) && (!idonea || idonea(h))) return h;
        return GetShellWindow();
    }

    void ordinaTab(HWND davanti) {
        // Tab va avanti nell'ordine di sovrapposizione (le ultime usate prima), che e' anche quello della griglia;
        // la finestra in primo piano va in fondo. Si parte da quella usata prima (passi: i Tab gia' premuti)
        for (size_t i = 0; i < el.size(); i++) ordZ.push_back((int)i);
        std::sort(ordZ.begin(), ordZ.end(), [this](int a, int b) { return el[a].z < el[b].z; });
        const HWND fg = GetAncestor(davanti, GA_ROOT);
        auto it = std::find_if(ordZ.begin(), ordZ.end(), [&](int i) { return el[i].h == fg; });
        if (it != ordZ.end()) std::rotate(it, it + 1, ordZ.end());
    }

    void togliMiniature() { for (auto& e : el) { if (e.th) DwmUnregisterThumbnail(e.th); e.th = nullptr; } }

    // desktop cambiato a panoramica aperta (vedi velata): le finestre di quello nuovo, gia' nella griglia. Nessuna: si
    // chiude, ma solo se non ne arrivano ancora per un po' (Windows prima nasconde le vecchie, poi mostra le nuove)
    void rifai() {
        rifaiT = 0;
        const HWND era = sopra >= 0 && sopra < (int)el.size() ? el[sopra].h : nullptr;
        togliMiniature();
        raccogli(altTab);
        diag += L"; desktop cambiato: " + std::to_wstring(el.size()) + L" finestre";
        sopra = -1; ordZ.clear();
        if (el.empty()) {
            if (vuota) { chiudendo = subito = true; scelta = nullptr; return; }
            vuota = true; rifaiT = GetTickCount64() + 250;
            disegna(); return;
        }
        vuota = false;
        const HWND davanti = rientro();
        componi(altTab, davanti);
        for (int i = 0; i < (int)el.size(); i++) if (el[i].h == era) sopra = i;
        if (altTab) { ordinaTab(davanti); if (sopra < 0) sopra = ordZ.front(); }
        aggiornaMiniature(); disegna();
    }

    void svuota() {
        for (auto& e : el) if (e.icona) e.icona->Release();
        el.clear();
    }

    // tuttiGliSchermi: con Alt+Tab anche le finestre degli altri schermi, come il selettore di Windows e come l'Alt+Tab veloce
    // (vaiDiretta). Prima solo quelle dello schermo col dock: col dock sul monitor, quelle sul portatile non comparivano
    // mai (issue #69). Dall'angolo resta un solo schermo: li' le finestre si dispongono partendo da dove sono
    void raccogli(bool tuttiGliSchermi) {
        svuota();
        const RECT mon = vetro::areaPrincipale();
        const float dMon = vetro::dpiMonitor(MonitorFromRect(&mon, MONITOR_DEFAULTTOPRIMARY));
        const bool ridotte = conRidotte && conRidotte();
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (!IsWindowVisible(h) || (idonea && !idonea(h))) continue;
            const bool rid = IsIconic(h);
            if (rid && !ridotte) continue;
            // (anche le ridotte di un altro desktop virtuale sono "cloaked": restano fuori come le altre)
            DWORD cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl));
            if (cl) continue;
            Elemento e; e.h = h; e.z = (int)el.size();
            if (rid) {
                // misura della tessera: quella normale della finestra, fra 320x200 e meta' schermo (il posto lo da'
                // la griglia, vedi apri). Lo schermo non conta: una ridotta non e' su nessuno
                WINDOWPLACEMENT wp{}; wp.length = sizeof(wp);
                const RECT n = GetWindowPlacement(h, &wp) ? wp.rcNormalPosition : RECT{0, 0, 800, 600};
                // (nella scala di questo schermo: quella normale e' in pixel dello schermo da cui e' stata ridotta)
                const float q = dMon / vetro::dpiMonitor(MonitorFromRect(&n, MONITOR_DEFAULTTOPRIMARY));
                const LONG w0 = std::lround(320 * dMon), h0 = std::lround(200 * dMon);
                const LONG mw = std::max(w0, (mon.right - mon.left) / 2), mh = std::max(h0, (mon.bottom - mon.top) / 2);
                e.da = {0, 0, std::clamp((LONG)std::lround((n.right - n.left) * q), w0, mw), std::clamp((LONG)std::lround((n.bottom - n.top) * q), h0, mh)};
                e.fin = e.da; e.ridotta = true;
            } else {
                GetWindowRect(h, &e.fin);
                RECT vis{}; if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &vis, sizeof(vis)))) vis = e.fin;
                RECT x{};
                if (tuttiGliSchermi ? !MonitorFromRect(&vis, MONITOR_DEFAULTTONULL) : !IntersectRect(&x, &vis, &mon)) continue;
                if (vis.right - vis.left < 60 || vis.bottom - vis.top < 40) continue;
                e.da = {vis.left - mon.left, vis.top - mon.top, vis.right - mon.left, vis.bottom - mon.top};
                OffsetRect(&e.fin, -mon.left, -mon.top);
                e.q = dMon / vetro::dpiMonitor(MonitorFromRect(&vis, MONITOR_DEFAULTTOPRIMARY));
            }
            wchar_t t[256] = L""; GetWindowTextW(h, t, 256); e.titolo = t;
            el.push_back(e);
        }
        // icone delle ridotte: dalla memoria o dalla shell (una volta per finestra); quelle di finestre sparite si tolgono
        auto pidDi = [](HWND h) { DWORD p = 0; GetWindowThreadProcessId(h, &p); return p; };
        for (auto it = iconePx.begin(); it != iconePx.end();) it = (it->second.pid && pidDi(it->first) == it->second.pid) ? std::next(it) : iconePx.erase(it);
        // le mancanti si leggono in un thread (una lettura per finestra alla volta: la voce vuota fa da segno); i pixel
        // arrivano con WM_ICONA_LETTA e la tessera si ridisegna. Fino ad allora la tessera e' senza icona
        if (sorgenteIcona && leggiIcona && v.fin) {
            auto* lav = new LetturaIcone{v.fin, leggiIcona, {}};
            for (const auto& e : el) {
                if (!e.ridotta || iconePx.count(e.h)) continue;
                Px p; p.pid = pidDi(e.h);
                lav->voci.push_back({e.h, p.pid, sorgenteIcona(e.h)});
                iconePx[e.h] = std::move(p);
            }
            if (lav->voci.empty()) delete lav;
            else if (const HANDLE t = CreateThread(nullptr, 0, leggiIconeThread, lav, 0, nullptr)) CloseHandle(t);
            else { for (const auto& x : lav->voci) iconePx.erase(x.h); delete lav; }
        }
        // ordine di lettura (dall'alto a sinistra), come le finestre stavano sullo schermo: meno incroci. Le ridotte in
        // fondo, nell'ordine di sovrapposizione
        std::stable_sort(el.begin(), el.end(), [](const Elemento& a, const Elemento& b) {
            if (a.ridotta != b.ridotta) return !a.ridotta;
            if (a.ridotta) return false;
            const int ra = (a.da.top + a.da.bottom) / 2 / 300, rb = (b.da.top + b.da.bottom) / 2 / 300;
            return ra != rb ? ra < rb : a.da.left < b.da.left;
        });
    }

    // griglia: righe e colonne che lasciano le miniature piu' grandi possibile. Con finestre di schermi a scale diverse
    // le misure si riportano alla scala di questo (q): in pixel, quella di un 100% su un 200% era grande la meta'
    void disponi() {
        const float d = v.dpi, W = (float)v.W, H = (float)v.H;
        const float x0 = 48 * d, y0 = 56 * d, x1 = W - 48 * d, y1 = H - 120 * d;   // in basso resta il posto del dock
        const int n = (int)el.size();
        int migliorC = 1; float migliore = 0;
        for (int c = 1; c <= n; c++) {
            const int r = (n + c - 1) / c;
            const float cw = (x1 - x0) / c, ch = (y1 - y0) / r;
            float tot = 0;
            for (const auto& e : el) {
                const float w = (e.da.right - e.da.left) * e.q, h = (e.da.bottom - e.da.top) * e.q;
                const float s = std::min({1.0f, (cw - 36 * d) / w, (ch - 48 * d) / h});
                tot += std::max(0.0f, s) * std::max(0.0f, s) * w * h;
            }
            if (tot > migliore) { migliore = tot; migliorC = c; }
        }
        const int C = migliorC, R = (n + C - 1) / C;
        const float cw = (x1 - x0) / C, ch = (y1 - y0) / R;
        for (int i = 0; i < n; i++) {
            Elemento& e = el[i];
            const int r = i / C, c = i % C;
            const int inRiga = std::min(C, n - r * C);   // l'ultima riga, se incompleta, va al centro
            const float ox = (C - inRiga) * cw / 2;
            const float w = (e.da.right - e.da.left) * e.q, h = (e.da.bottom - e.da.top) * e.q;
            const float s = std::max(0.05f, std::min({1.0f, (cw - 36 * d) / w, (ch - 48 * d) / h}));
            const float cx = x0 + ox + cw * (c + 0.5f), cy = y0 + ch * (r + 0.5f) - 10 * d;
            e.a = {cx - w * s / 2, cy - h * s / 2, cx + w * s / 2, cy + h * s / 2};
        }
    }

    // rettangolo della parte visibile adesso (fra il posto vero e la griglia)
    D2D1_RECT_F attuale(const Elemento& e, double t) const {
        const float f = (float)t;
        return {e.da.left + (e.a.left - e.da.left) * f, e.da.top + (e.a.top - e.da.top) * f,
                e.da.right + (e.a.right - e.da.right) * f, e.da.bottom + (e.a.bottom - e.da.bottom) * f};
    }

    int elementoIn(int x, int y) const {
        for (int i = 0; i < (int)el.size(); i++) {
            const auto r = attuale(el[i], k);
            if (x >= r.left - 8 && x < r.right + 8 && y >= r.top - 8 && y < r.bottom + 8) return i;
        }
        return -1;
    }

    void aggiornaMiniature() {
        for (const auto& e : el) {
            if (!e.th) continue;
            const D2D1_RECT_F r = attuale(e, k);
            // la miniatura e' la finestra intera (bordi invisibili compresi): si allarga in proporzione
            const float sx = (r.right - r.left) / std::max(1L, e.da.right - e.da.left), sy = (r.bottom - r.top) / std::max(1L, e.da.bottom - e.da.top);
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
            p.rcDestination = {(LONG)std::lround(r.left - (e.da.left - e.fin.left) * sx), (LONG)std::lround(r.top - (e.da.top - e.fin.top) * sy),
                               (LONG)std::lround(r.right + (e.fin.right - e.da.right) * sx), (LONG)std::lround(r.bottom + (e.fin.bottom - e.da.bottom) * sy)};
            p.fVisible = TRUE; p.opacity = 255; p.fSourceClientAreaOnly = FALSE;
            DwmUpdateThumbnailProperties(e.th, &p);
        }
    }

    void disegna() {
        if (!v.inizia(0)) return;
        const float d = v.dpi;
        // velo scuro sopra lo sfondo sfocato, che si scurisce mentre le finestre si dispongono
        v.pen->SetColor(D2D1::ColorF(0, 0, 0, (float)(0.30 * vetro::uscita(k))));
        v.rt->FillRectangle({0, 0, (float)v.W, (float)v.H}, v.pen);
        // le ridotte (#53): tessera di vetro scuro con l'icona dell'app al centro, che compare insieme alla griglia
        for (auto& e : el) {
            if (!e.ridotta) continue;
            const auto r = attuale(e, k);
            // (raggio::vetro() e' a 96 DPI: per lo schermo della panoramica va moltiplicato, a 200% era la meta', G-08)
            const float a = (float)std::clamp(k, 0.0, 1.0), rr = std::max(8.0f, (float)raggio::vetro()) * d;
            v.pen->SetColor(D2D1::ColorF(0.11f, 0.11f, 0.13f, 0.82f * a));
            v.rt->FillRoundedRectangle({r, rr, rr}, v.pen);
            v.pen->SetColor(D2D1::ColorF(1, 1, 1, 0.14f * a));
            v.rt->DrawRoundedRectangle({r, rr, rr}, v.pen, 1 * d);
            if (e.icona && e.giroIcona != v.giroRt) { e.icona->Release(); e.icona = nullptr; }   // target rifatto
            if (!e.icona) {
                const auto it = iconePx.find(e.h);
                if (it != iconePx.end() && !it->second.px.empty() &&
                    SUCCEEDED(v.rt->CreateBitmap(D2D1::SizeU(it->second.w, it->second.h), it->second.px.data(), it->second.w * 4,
                        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &e.icona))) e.giroIcona = v.giroRt;
                else e.icona = nullptr;
            }
            const float lato = std::min({96 * d, (r.right - r.left) * 0.4f, (r.bottom - r.top) * 0.4f});
            const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
            if (e.icona) v.rt->DrawBitmap(e.icona, {cx - lato / 2, cy - lato / 2, cx + lato / 2, cy + lato / 2}, a);
        }
        if (sopra >= 0 && sopra < (int)el.size() && k > 0.5) {
            const auto r = attuale(el[sopra], k);
            const float rr = std::max(8.0f, raggio::vetro() * (float)((r.right - r.left) / std::max(1L, el[sopra].da.right - el[sopra].da.left))) + 4 * d;
            v.pen->SetColor(D2D1::ColorF(0.25f, 0.6f, 1.0f, 0.95f));
            v.rt->DrawRoundedRectangle({{r.left - 5 * d, r.top - 5 * d, r.right + 5 * d, r.bottom + 5 * d}, rr, rr}, v.pen, 3 * d);
        }
        // titoli sotto le miniature
        if (k > 0.85) {
            const float a = (float)((k - 0.85) / 0.15);
            for (int i = 0; i < (int)el.size(); i++) {
                const auto r = attuale(el[i], k);
                const std::wstring& t = el[i].titolo;
                if (t.empty()) continue;
                const float lw = std::min(v.larghezza(t, fTitolo) + 24 * d, std::max(120 * d, r.right - r.left));
                const float cx = (r.left + r.right) / 2, y = r.bottom + 12 * d;
                const D2D1_RECT_F p = {cx - lw / 2, y, cx + lw / 2, y + 26 * d};
                v.pen->SetColor(D2D1::ColorF(0, 0, 0, (i == sopra ? 0.55f : 0.35f) * a));
                v.rt->FillRoundedRectangle({p, 13 * d, 13 * d}, v.pen);
                v.testo(t, fTitolo, {p.left + 10 * d, p.top, p.right - 10 * d, p.bottom}, D2D1::ColorF(1, 1, 1, 0.95f * a));
            }
        }
        v.finisci();
    }

    void ciclo() {
        LARGE_INTEGER f, c0; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c0);
        auto ora = [&]() { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (c.QuadPart - c0.QuadPart) / (double)f.QuadPart; };
        double tC = -1;
        MSG msg;
        while (true) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); return; }
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            if (rifaiT && !chiudendo && GetTickCount64() >= rifaiT) rifai();
            if (subito) { k = 0; return; }
            const double t = ora();
            if (chiudendo && tC < 0) {
                tC = t; kChiusura = std::min(k, 1.0);
                // La finestra scelta viene davanti subito, sotto la panoramica che si chiude: prima arrivava solo a
                // chiusura finita, 280-300 ms dopo aver lasciato Alt (misurato), e Alt+Tab sembrava lento. Le ridotte a
                // icona restano a dopo: ripristinarle fa partire il genio, che a panoramica aperta non si disegna
                // (WM_ACTIVATE "inattiva" non annulla niente: chiudendo e' gia' vero)
                // (rimasta sul desktop di prima, scelta appena dopo il cambio e prima di rifai: portarla davanti
                // riportava la'. La toglie apri, alla fine)
                if (scelta && IsWindow(scelta) && !IsIconic(scelta) && !altroDesktop(scelta)) { portaDavanti(scelta); giaDavanti = true; }
            }
            // con Alt+Tab animazioni piu' corte (come il selettore di Windows, si usa di corsa)
            const double durApri = altTab ? 0.22 : 0.30, durChiudi = altTab ? 0.20 : 0.26;
            double nuovo;
            if (tC < 0) nuovo = vetro::uscita(t / durApri);                       // apertura: verso la griglia
            // chiusura: tutte tornano al loro posto. Da dov'erano all'inizio della chiusura, fisso: prima si partiva dal k
            // del fotogramma prima, e a 144 Hz si chiudeva piu' in fretta che a 60 (S13)
            else nuovo = kChiusura * (1 - vetro::uscita((t - tC) / durChiudi));
            if (tC >= 0 && t - tC >= durChiudi) { k = 0; aggiornaMiniature(); DwmFlush(); return; }
            const bool cambia = std::abs(nuovo - k) > 1e-4;
            k = nuovo;
            if (cambia) { aggiornaMiniature(); disegna(); }
            // le animazioni di FluidWin (il ciclo principale e' fermo finche' la panoramica e' aperta): il loro
            // fotogramma aspetta gia' il vblank, al posto di DwmFlush
            if (menu::animazioni()) menu::passoAnimazioni();
            else if (cambia) DwmFlush();
            else MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
        }
    }
};

}  // namespace panoramica
