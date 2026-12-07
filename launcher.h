// Launcher di FluidWin: tutte le app con la ricerca (tasto Win o icona "App" del dock). Metodi di dock::Motore,
// dichiarati in dock.h (che include questo file).
#pragma once
#include "ricerca.h"   // pagine delle impostazioni e calcolatrice, condivise con il Win+Tab

namespace dock {

// ---- launcher: tutte le app, con la ricerca (tasto Win o icona "App" del dock) ----

inline DWORD WINAPI Motore::threadIcone(LPVOID p) {
    Motore* m = (Motore*)p;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    while (!m->fineIcone) {
        WaitForSingleObject(m->eventoIcone, INFINITE);
        while (!m->fineIcone) {
            std::pair<std::wstring, int> r;
            EnterCriticalSection(&m->csIcone);
            const bool c = !m->iconeDaFare.empty();
            if (c) { r = m->iconeDaFare.front(); m->iconeDaFare.pop_front(); }
            LeaveCriticalSection(&m->csIcone);
            if (!c) break;
            IconaPronta ip; ip.percorso = r.first; ip.lato = r.second;
            ip.ok = pixelIcona(r.first, r.second, ip.w, ip.h, ip.px);
            EnterCriticalSection(&m->csIcone); m->iconePronte.push_back(std::move(ip)); LeaveCriticalSection(&m->csIcone);
            PostMessageW(m->icone, WM_ICONA_PRONTA, 0, 0);
        }
    }
    CoUninitialize();
    return 0;
}

inline auto Motore::chiaveIcona(const std::wstring& percorso, int lato) -> std::wstring { return std::to_wstring(lato) + L"|" + percorso; }

// ---- fissate e recenti: due elenchi di avvio in HKCU\Software\FluidWin\Launcher ----
// (una riga per voce: gli avvio non contengono mai un a capo; 8 KB bastano per decine di app)
inline auto Motore::scriviLista(const wchar_t* nome, const std::vector<std::wstring>& v) -> void {
    std::wstring s;
    for (const auto& x : v) { s += x; s.push_back(L'\n'); }
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\FluidWin\\Launcher", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    RegSetValueExW(k, nome, 0, REG_SZ, (const BYTE*)s.c_str(), (DWORD)((s.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

inline auto Motore::leggiLista(const wchar_t* nome) -> std::vector<std::wstring> {
    wchar_t b[8192] = L"";
    DWORD n = sizeof(b);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin\\Launcher", nome, RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return {};
    std::vector<std::wstring> v;
    for (wchar_t* p = b; *p;) {
        wchar_t* q = wcschr(p, L'\n');
        if (q) *q = 0;
        if (*p) v.emplace_back(p);
        if (!q) break;
        p = q + 1;
    }
    return v;
}

inline auto Motore::caricaLauncher() -> void {
    if (lConfigLetta) return;
    lConfigLetta = true;
    fisse = leggiLista(L"Fisse");
    recenti = leggiLista(L"Recenti");
    // (una voce sparita dall'elenco app resta qui: se l'app torna, torna anche la sua tessera)
}

inline auto Motore::trovaApp(const std::wstring& avvio) const -> int {
    for (int i = 0; i < (int)tutteApp.size(); i++) if (tutteApp[i].avvio == avvio) return i;
    return -1;
}

inline auto Motore::eFissa(const std::wstring& avvio) const -> bool {
    return std::find(fisse.begin(), fisse.end(), avvio) != fisse.end();
}

inline auto Motore::alternaFissa(const std::wstring& avvio) -> void {
    if (avvio.empty()) return;
    auto it = std::find(fisse.begin(), fisse.end(), avvio);
    if (it == fisse.end()) fisse.push_back(avvio); else fisse.erase(it);
    salvaFisse();
    filtra(true);
    lDirty = true;
}

inline auto Motore::segnaRecente(const std::wstring& avvio) -> void {
    if (avvio.empty() || avvio[0] == L'*') return;
    recenti.erase(std::remove(recenti.begin(), recenti.end(), avvio), recenti.end());
    recenti.insert(recenti.begin(), avvio);
    if (recenti.size() > 12) recenti.resize(12);
    salvaRecenti();
}

// il riordino lavora sulle sole voci visibili, poi rimette in coda quelle sparite: l'ordine scelto resta anche se
// un'app viene disinstallata e reinstallata
inline auto Motore::spostaFissa(int da, int a) -> void {
    if (da < 0 || a < 0 || da >= nFisse || a >= nFisse || da == a) return;
    std::vector<std::wstring> vis;
    for (int i = 0; i < nFisse; i++) vis.push_back(appDi(i).avvio);
    const std::wstring x = vis[da];
    vis.erase(vis.begin() + da);
    vis.insert(vis.begin() + a, x);
    std::vector<std::wstring> nuovo = vis;
    for (const auto& p : fisse) if (std::find(vis.begin(), vis.end(), p) == vis.end()) nuovo.push_back(p);
    fisse = std::move(nuovo);
    filtra(true);
    lPresaFissa = a;
    lSopra = a;
    lDirty = true;
}

// Altezza e posizione delle righe: le intestazioni delle sezioni occupano 26 punti e alzano solo le righe dopo.
inline auto Motore::disponiRighe() -> void {
    lRigheY.clear(); lEtichette.clear();
    const int rF = (nFisse + 5) / 6, rR = (nRecenti + 5) / 6;
    const int resto = std::max(0, (int)filtrate.size() - nFisse - nRecenti);
    const int tot = rF + rR + (resto + 5) / 6;   // (ogni sezione riparte da una riga nuova)
    const bool sezioni = query.empty() && (nFisse > 0 || nRecenti > 0);
    float y = lGrigliaTop();
    auto etichetta = [&](const wchar_t* it, const wchar_t* en) {
        EtichettaL e; e.y = y; e.testo = testi::t(it, en);
        lEtichette.push_back(std::move(e));
        y += 26 * dpi;
    };
    int r = 0;
    if (nFisse > 0) {
        if (sezioni) etichetta(L"Fissate", L"Pinned");
        for (int k = 0; k < rF && r < tot; k++, r++) { lRigheY.push_back(y); y += lCellaH(); }
    }
    if (nRecenti > 0) {
        if (sezioni) etichetta(L"Recenti", L"Recent");
        for (int k = 0; k < rR && r < tot; k++, r++) { lRigheY.push_back(y); y += lCellaH(); }
    }
    if (r < tot) {
        if (sezioni) etichetta(L"Tutte le app", L"All apps");
        for (; r < tot; r++) { lRigheY.push_back(y); y += lCellaH(); }
    }
}

inline auto Motore::nascondiSuggerito() -> void {
    if (launcher) KillTimer(launcher, TIMER_SUGG_L);
    if (sugg.aperto) sugg.nascondi();
    lSuggerito = -1;
}

inline auto Motore::mostraSuggerito() -> void {
    if (!launcher || lSopra < 0 || lSopra >= (int)filtrate.size() || lTrascinoFissa) return;
    const AppL& a = appDi(lSopra);
    // nomi uguali (due versioni della stessa app): la coda del percorso li distingue
    int simili = 0;
    for (const auto& x : tutteApp) if (x.minuscolo == a.minuscolo) simili++;
    std::wstring t = a.nome;
    if (simili > 1) {
        std::wstring coda = a.avvio;
        const size_t b = coda.find_last_of(L"\\/");
        if (b != std::wstring::npos) coda = coda.substr(b + 1);
        const size_t punto = coda.find(L'!');
        if (punto != std::wstring::npos) coda.resize(punto);
        const size_t sotto = coda.find(L'_');
        if (sotto != std::wstring::npos) coda.resize(sotto);
        if (!coda.empty()) t += L"  ·  " + coda;
    }
    // solo se l'etichetta e' tagliata: il nome intero serve allora davvero (le due "Application Verifier (...)")
    if (simili < 2 && larghezzaTesto(a.nome, fmtNome) <= lCellaW() - 14 * dpi) { nascondiSuggerito(); return; }
    const D2D1_RECT_F r = lCella(lSopra);
    POINT p{(LONG)((r.left + r.right) / 2), (LONG)(r.bottom + 6 * dpi)};
    ClientToScreen(launcher, &p);
    sugg.mostra(t, p.x, p.y, dpi);
    lSuggerito = lSopra;
}

inline DWORD WINAPI Motore::threadSottofondo(LPVOID p) {
    Sottofondo* l = (Sottofondo*)p;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    l->fai();
    CoUninitialize();
    // Consegna non riuscita con la finestra ancora viva (memoria finita per un momento, coda piena): si riprova per
    // qualche secondo, perche' il completamento azzera lo stato "in corso" del launcher e perso bloccava le ricerche
    // successive (R20261121-122837-S3, R20261121-123050-S1). Finestra sparita: FluidWin si sta chiudendo.
    // Senza limite finche' la finestra vive: dopo 5 s si buttava il completamento, e la ricerca restava "in corso"
    // fino al riavvio (R20261121-140048-S5); dopo il primo secondo un tentativo ogni mezzo secondo
    for (int i = 0; !consegna::posta(l->dest, WM_LAVORO_FATTO, 0, l); i++) {
        if (!IsWindow(l->dest)) { delete l; break; }
        Sleep(i < 10 ? 100 : 500);
    }
    return 0;
}

inline auto Motore::inSottofondo(std::function<void()> fai, std::function<void()> applica) -> void {
    Sottofondo* l = new Sottofondo{std::move(fai), std::move(applica), icone};
    // nel pool di thread (vedi pool.h); se non parte, subito qui, come prima
    if (!pool::lancia(threadSottofondo, l, THREAD_PRIORITY_BELOW_NORMAL, true)) { l->fai(); l->applica(); delete l; }
}

inline auto Motore::chiediIcona(const std::wstring& percorso, int lato) -> void {
    if (percorso.empty() || !iconeChieste.insert(chiaveIcona(percorso, lato)).second) return;
    if (!csIconeOk) {
        InitializeCriticalSection(&csIcone); csIconeOk = true;
        eventoIcone = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        threadIconeH = CreateThread(nullptr, 0, threadIcone, this, 0, nullptr);
        if (threadIconeH) SetThreadPriority(threadIconeH, THREAD_PRIORITY_BELOW_NORMAL);
    }
    EnterCriticalSection(&csIcone); iconeDaFare.push_back({percorso, lato}); LeaveCriticalSection(&csIcone);
    iconeAttese++;
    SetEvent(eventoIcone);
}

// all'uscita il thread si ferma (dopo l'icona che sta preparando) prima che il Motore sparisca
inline auto Motore::fermaIcone() -> void {
    if (!threadIconeH) return;
    fineIcone = 1; SetEvent(eventoIcone);
    WaitForSingleObject(threadIconeH, 2000);
    CloseHandle(threadIconeH); threadIconeH = nullptr;
}

inline auto Motore::sorgenteIcona(const Voce& v) -> std::wstring {
    if (v.avvio == AVVIO_PILA) return cartellaDownload();   // l'icona della cartella Download
    if (!v.pacchetto.empty()) return v.pacchetto;             // app di pacchetto fissata (vedi Voce::pacchetto)
    if (!v.ripiego.empty()) return v.ripiego;                 // Squirrel, versione cancellata (vedi Voce::ripiego)
    if (v.iconaRotta && !v.exe.empty() && GetFileAttributesW(v.exe.c_str()) != INVALID_FILE_ATTRIBUTES) return v.exe;   // (vedi Voce::iconaRotta)
    const std::wstring s = v.fissata ? v.avvio : (v.avvio.rfind(L"shell:AppsFolder\\", 0) == 0 ? v.avvio : v.exe);
    // app di pacchetto (Foto, WhatsApp...): l'icona vera sta nel manifesto del pacchetto, l'exe ne da' una generica
    if (s.find(L"\\windowsapps\\") != std::wstring::npos) {
        if (const std::wstring p = avvioPacchetto(s); !p.empty()) return p;
    }
    return s;
}

// le icone arrivate dal thread diventano bitmap (veloce) e vanno a chi le aspetta: true se ne e' arrivata qualcuna
inline auto Motore::raccogliIcone() -> bool {
    if (!csIconeOk) return false;
    std::vector<IconaPronta> arrivate;
    EnterCriticalSection(&csIcone); arrivate.swap(iconePronte); LeaveCriticalSection(&csIcone);
    for (auto& ip : arrivate) {
        iconeAttese--;
        ID2D1Bitmap1* b = ip.ok ? bitmapDaPixel(ip.w, ip.h, ip.px) : nullptr;
        bool presa = false;
        if (ip.lato == 256) {          // dock
            for (auto& v : voci) if (!v.icona && v.avvio != AVVIO_LAUNCHER && v.avvio != AVVIO_CONTROLLO && sorgenteIcona(v) == ip.percorso) { v.icona = b; presa = true; dirty = true; break; }
            // (si potra' richiedere: l'app puo' chiudersi e riaprirsi; se e' fallita si riprova al prossimo aggiornamento)
            iconeChieste.erase(chiaveIcona(ip.percorso, ip.lato));
        } else if (ip.lato == 128) {   // app in background (se non c'e', la piccola foto salvata da Windows)
            // l'app di pacchetto si chiede con "shell:AppsFolder\..." (icona vera): si riporta all'exe della riga
            std::wstring exe = ip.percorso;
            for (const auto& a : appSfondo) if (a.exe == ip.percorso || avvioPacchetto(a.exe) == ip.percorso) { exe = a.exe; break; }
            if (!b) b = (ID2D1Bitmap1*)fotoIconaSfondo(exe);
            cacheIcone[exe] = b; presa = b != nullptr;
            for (auto& a : appSfondo) if (a.exe == exe || avvioPacchetto(a.exe) == ip.percorso) a.icona = b;
            pDirty = true; altra.pDirty = true;
        } else if (ip.lato == 96) {    // launcher
            for (auto& a : tutteApp) if (a.avvio == ip.percorso && !a.icona) { a.icona = b; presa = true; lDirty = true; break; }
        } else if (ip.lato == 48) {    // file e cartelle del launcher (anche "nessuna": non si richiede a ogni ricerca)
            auto& v = iconeFile[ip.percorso];
            if (!v) { v = b; presa = b != nullptr; }
            iconeChieste.erase(chiaveIcona(ip.percorso, ip.lato));
            lDirty = true;
        } else if (ip.lato == 64) {    // notifiche
            const std::wstring pre = L"shell:AppsFolder\\";
            if (ip.percorso.rfind(pre, 0) == 0) { iconeN[ip.percorso.substr(pre.size())] = b; presa = true; }
            else if (auto it = iconeNDaExe.find(ip.percorso); it != iconeNDaExe.end()) { iconeN[it->second] = b; presa = true; }
            pDirty = true; altra.pDirty = true;
        }
        if (b && !presa) b->Release();
    }
    return !arrivate.empty();
}

inline auto Motore::launcherDaDisegnare() const -> bool { return lAperto && (lDirty || lAnim); }

inline auto Motore::creaLauncher(HINSTANCE inst) -> bool {
    LW = std::ceil(760 * dpi); LH = LHMAX = std::ceil(580 * dpi); LEXTRA = std::ceil(160 * dpi);
    WNDCLASSW wl{}; wl.lpfnWndProc = procLauncher; wl.hInstance = inst; wl.lpszClassName = L"FluidWin.Launcher";
    wl.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wl);
    launcher = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wl.lpszClassName, L"App",
                               WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
    dropLauncher.d = this;
    dropLauncherOk = launcher && SUCCEEDED(RegisterDragDrop(launcher, &dropLauncher));   // file su una tessera
    vetroLauncher = creaVetro(inst);
    BOOL niente = TRUE; DwmSetWindowAttribute(launcher, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
    // ogni passo puo' fallire: false (niente launcher), mai un puntatore nullo usato dopo (audit FW-AUDIT-004)
    IDXGIDevice* dd = nullptr; IDXGIAdapter* ad = nullptr; IDXGIFactory2* fab = nullptr;
    HRESULT hr = dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd);
    if (SUCCEEDED(hr)) hr = dd->GetAdapter(&ad);
    if (SUCCEEDED(hr)) hr = ad->GetParent(__uuidof(IDXGIFactory2), (void**)&fab);
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = (UINT)LW; sd.Height = (UINT)(LH + LEXTRA); sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = fab->CreateSwapChainForComposition(dev, &sd, nullptr, &scL);
    }
    if (fab) fab->Release();
    if (ad) ad->Release();
    if (dd) dd->Release();
    if (FAILED(hr)) return false;
    if (FAILED(dcomp->CreateTargetForHwnd(launcher, TRUE, &targetL)) || FAILED(dcomp->CreateVisual(&visualL)) ||
        FAILED(dcomp->CreateEffectGroup(&effettoL))) return false;
    visualL->SetContent(scL); visualL->SetEffect(effettoL);
    targetL->SetRoot(visualL); dcomp->Commit();
    IDXGISurface* sup = nullptr;
    if (FAILED(scL->GetBuffer(0, __uuidof(IDXGISurface), (void**)&sup)) || !sup) return false;
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    dc->CreateBitmapFromDxgiSurface(sup, &bp, &bersaglioL); sup->Release();
    return bersaglioL != nullptr;
}

// solo le app vere: niente disinstallazioni, documenti, pagine web e guide
inline auto Motore::appUtile(const std::wstring& nome, const std::wstring& par) -> bool {
    const std::wstring n = minuscolo(nome), p = minuscolo(par);
    if (n.find(L"uninstall") != std::wstring::npos || n.find(L"disinstall") != std::wstring::npos) return false;
    if (p.rfind(L"http", 0) == 0) return false;
    const size_t barra = p.find_last_of(L"\\/"), punto = p.rfind(L'.');
    if (barra == std::wstring::npos) return true;   // AppUserModelID (app dello Store e molte app desktop)
    if (punto == std::wstring::npos || punto < barra) return true;
    const std::wstring est = p.substr(punto + 1);
    return est == L"exe" || est == L"msc" || est == L"lnk" || est == L"cpl";
}

inline auto Motore::leggiTutteApp(bool subito) -> void {
    lLetto = adesso();
    if (subito) { Cronometro cr(this, "leggiTutteApp"); applicaTutteApp(elencaTutteApp()); return; }
    if (lavoroTutte) return;
    lavoroTutte = true;
    auto ris = std::make_shared<std::vector<AppL>>();
    inSottofondo([ris] { *ris = elencaTutteApp(); }, [this, ris] { lavoroTutte = false; applicaTutteApp(std::move(*ris)); });
}

inline auto Motore::applicaTutteApp(std::vector<AppL> nuove) -> void {
    // le icone gia' caricate si conservano
    for (auto& a : nuove) for (auto& v : tutteApp) if (v.avvio == a.avvio) { a.icona = v.icona; a.provata = v.provata; v.icona = nullptr; break; }
    for (auto& v : tutteApp) if (v.icona) v.icona->Release();
    tutteApp = std::move(nuove);
    // launcher aperto (l'elenco nuovo arriva mentre si guarda): la scelta e lo scorrimento restano dove sono
    const int sel = lSel; const double scr = lScrollObj;
    filtra();
    if (lAperto) { lSel = std::clamp(sel, 0, std::max(0, (int)filtrate.size() - 1)); lScrollObj = std::clamp(scr, 0.0, lScrollMax()); }
    for (auto& a : tutteApp) if (!a.icona && !a.provata) { a.provata = true; chiediIcona(a.avvio, 96); }
    if (registro) { char b[64]; snprintf(b, 64, "launcher: %d app", (int)tutteApp.size()); scrivi(b); }
}

inline auto Motore::elencaTutteApp() -> std::vector<AppL> {
    std::vector<AppL> nuove;
    IShellItem* cart = nullptr;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&cart)))) return nuove;
    IEnumShellItems* en = nullptr;
    if (SUCCEEDED(cart->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&en)))) {
        IShellItem* it = nullptr;
        while (en->Next(1, &it, nullptr) == S_OK) {
            LPWSTR n = nullptr, par = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &n)) && SUCCEEDED(it->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &par)) &&
                n && par && n[0] && appUtile(n, par)) {
                AppL a; a.nome = n; a.avvio = std::wstring(L"shell:AppsFolder\\") + par; a.minuscolo = minuscolo(n);
                nuove.push_back(std::move(a));
            }
            CoTaskMemFree(n); CoTaskMemFree(par); it->Release();
        }
        en->Release();
    }
    cart->Release();
    std::sort(nuove.begin(), nuove.end(), [](const AppL& a, const AppL& b) { return lstrcmpiW(a.nome.c_str(), b.nome.c_str()) < 0; });
    nuove.erase(std::unique(nuove.begin(), nuove.end(), [](const AppL& a, const AppL& b) { return a.minuscolo == b.minuscolo; }), nuove.end());
    return nuove;
}

// con la ricerca: prima i nomi che iniziano con il testo, poi quelli che lo contengono
// Ricerca: prima i nomi che iniziano col testo (o una parola che inizia col testo), poi le iniziali delle parole
// ("vsc" -> Visual Studio Code), poi i nomi che lo contengono, infine quelli che ne contengono le lettere in
// ordine ("clcl" -> Calcolatrice)
inline auto Motore::iniziali(const std::wstring& nome, const std::wstring& q) -> bool {
    size_t k = 0;
    for (size_t i = 0; i < nome.size() && k < q.size(); i++)
        if ((i == 0 || nome[i - 1] == L' ' || nome[i - 1] == L'-') && nome[i] == q[k]) k++;
    return k == q.size();
}

inline auto Motore::sottosequenza(const std::wstring& nome, const std::wstring& q) -> bool {
    size_t k = 0;
    for (size_t i = 0; i < nome.size() && k < q.size(); i++) if (nome[i] == q[k]) k++;
    return k == q.size();
}

// pagina delle impostazioni: nome e parole chiave, lo stesso ordine del Win+Tab (prefisso, parola, contiene, chiavi)
inline int punteggioPagina(const std::wstring& nome, const std::wstring& chiavi, const std::wstring& q) {
    const std::wstring n = [&] { std::wstring s = nome; for (auto& c : s) c = (wchar_t)towlower(c); return s; }();
    const size_t p = n.find(q);
    if (p == 0) return 4;
    if (p != std::wstring::npos && n[p - 1] == L' ') return 3;
    if (p != std::wstring::npos) return 2;
    const std::wstring k = [&] { std::wstring s = chiavi; for (auto& c : s) c = (wchar_t)towlower(c); return s; }();
    return k.find(q) != std::wstring::npos ? 1 : 0;
}

inline std::wstring urlRicercaLauncher(const std::wstring& q) {
    std::wstring u = L"https://www.google.com/search?q=";
    const int n8 = WideCharToMultiByte(CP_UTF8, 0, q.c_str(), (int)q.size(), nullptr, 0, nullptr, nullptr);
    std::string b8(n8 > 0 ? n8 : 0, '\0');
    if (n8 > 0) WideCharToMultiByte(CP_UTF8, 0, q.c_str(), (int)q.size(), b8.data(), n8, nullptr, nullptr);
    for (unsigned char c : b8) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) u += (wchar_t)c;
        else if (c == ' ') u += L'+';
        else { wchar_t h[4]; swprintf(h, 4, L"%%%02X", c); u += h; }
    }
    return u;
}

inline auto Motore::filtra(bool mantieni) -> void {
    nascondiSuggerito();
    const int sel = lSel;
    filtrate.clear();
    extra.clear();
    nFisse = nRecenti = 0;
    const std::wstring q = minuscolo(query);
    auto aggiungi = [&](int i) { filtrate.push_back({i, false}); };
    if (q.empty()) {
        // Fissate, poi Recenti, poi tutte le altre: una sola griglia, con le intestazioni sopra le sezioni.
        std::unordered_set<std::wstring> gia;
        for (const auto& p : fisse) {
            const int i = trovaApp(p);
            if (i >= 0 && gia.insert(p).second) { aggiungi(i); nFisse++; }
        }
        for (const auto& p : recenti) {
            const int i = trovaApp(p);
            if (i >= 0 && !gia.count(p) && gia.insert(p).second) { aggiungi(i); nRecenti++; }
        }
        for (int i = 0; i < (int)tutteApp.size(); i++) if (!gia.count(tutteApp[i].avvio)) aggiungi(i);
    } else {
        std::vector<int> livelli[3];   // iniziali, contiene, lettere in ordine
        for (int i = 0; i < (int)tutteApp.size(); i++) {
            const std::wstring& n = tutteApp[i].minuscolo;
            const size_t p = n.find(q);
            if (p == 0 || (p != std::wstring::npos && n[p - 1] == L' ')) aggiungi(i);
            else if (q.size() >= 2 && iniziali(n, q)) livelli[0].push_back(i);
            else if (p != std::wstring::npos) livelli[1].push_back(i);
            else if (q.size() >= 3 && sottosequenza(n, q)) livelli[2].push_back(i);
        }
        for (auto& l : livelli) for (int i : l) aggiungi(i);

        // risultati che non sono app: calcolo, pagine delle impostazioni, ricerca sul web. Stanno in coda alle app,
        // come le righe "Cerca sul web" del Win+Tab; le frecce ci arrivano da sole.
        double val = 0;
        if (ricerca::Calcolo::valuta(query, val)) {
            wchar_t b[64]; swprintf(b, 64, L"%.10g", val);
            std::wstring s = b; const wchar_t vg = testi::virgola(); for (auto& c : s) if (c == L'.') c = vg;
            AppL a; a.nome = L"= " + s; a.avvio = s; a.extra = TE_CALCOLO;
            a.aiuto = testi::t(L"Invio per copiare il risultato", L"Enter to copy the result");
            extra.push_back(std::move(a));
        }
        {
            struct Trovata { int punti = 0, i = 0; };
            const auto& pp = ricerca::Ricerca::impostazioni();
            std::vector<Trovata> trovate;
            for (int i = 0; i < (int)pp.size(); i++) {
                if (pp[i].azione == L"*fluidwin") continue;   // le impostazioni di FluidWin si aprono dal dock
                const int s = punteggioPagina(pp[i].titolo, pp[i].sotto, q);
                if (s > 0) trovate.push_back({s, i});
            }
            std::stable_sort(trovate.begin(), trovate.end(), [](const Trovata& a, const Trovata& b) { return a.punti > b.punti; });
            for (int k = 0; k < (int)trovate.size() && k < 4; k++) {
                const auto& r = pp[trovate[k].i];
                AppL a; a.nome = r.titolo; a.avvio = r.azione; a.extra = TE_IMPOSTAZIONE;
                extra.push_back(std::move(a));
            }
        }
        if (query.size() >= 2) {
            AppL a; a.nome = testi::t(L"Cerca “", L"Search “") + testi::isola(query) + testi::t(L"” sul web", L"” on the web");
            a.avvio = urlRicercaLauncher(query); a.extra = TE_WEB;
            extra.push_back(std::move(a));
        }
        for (int j = 0; j < (int)extra.size(); j++) filtrate.push_back({j, true});
    }
    disponiRighe();
    if (!mantieni) { lSel = 0; lScrollObj = 0; lSelTastiera = false; }
    else lSel = std::clamp(sel, 0, std::max(0, (int)filtrate.size() - 1));
    lScrollObj = std::clamp(lScrollObj, 0.0, lScrollMax());
    lDirty = true;
    // file e cartelle: testo nuovo -> ricerca 0,2 s dopo l'ultimo tasto (una per parola, non per lettera); testo vuoto
    // -> via i risultati e scartata una ricerca in corso. (filtra si chiama anche quando arriva l'elenco nuovo delle
    // app: col testo uguale non si ricerca)
    lSelFile = -1; lSopraFile = -1;
    if (query.empty()) { lFile.clear(); lFileTesto.clear(); lFileGen++; if (launcher) KillTimer(launcher, TIMER_FILE_L); }
    else if (query != lFileTesto && launcher) SetTimer(launcher, TIMER_FILE_L, 200, nullptr);
}

// ---- file e cartelle sotto la griglia (issue #14) ----

// Righe di file che entrano (fino a LF_MAX), lasciando alla griglia almeno una riga di app; -1 senza testo (niente
// sezione). L'indice LF_ESPLORA della riga "Cerca in Esplora file" e' questo stesso numero
inline auto Motore::lFileRighe() const -> int {
    if (query.empty()) return -1;
    const float spazio = LH - 14 * dpi - lGrigliaTop() - lCellaH() - (LF_TESTA + LF_ESPLORA) * dpi;
    const int entrano = std::max(0, (int)std::floor(spazio / (LF_RIGA * dpi)));
    return std::min({(int)lFile.size(), LF_MAX, entrano});
}

// altezza a cui va la sezione (lFileH la insegue in renderLauncher)
inline auto Motore::lFileAlto() const -> float {
    const int r = lFileRighe();
    return r < 0 ? 0.0f : (LF_TESTA + r * LF_RIGA + LF_ESPLORA) * dpi;
}

// riga della sezione sotto il punto: 0..righe-1 i file, righe = "Cerca in Esplora file", -1 fuori
inline auto Motore::lFileIn(float x, float y) const -> int {
    const int r = lFileRighe();
    if (r < 0 || x < 16 * dpi || x > LW - 16 * dpi) return -1;
    const float top = LH - 14 * dpi - (float)lFileH, fondo = LH - 14 * dpi;
    if (y < top || y >= fondo) return -1;
    const float y0 = top + LF_TESTA * dpi;
    if (y < y0) return -1;
    const int k = (int)((y - y0) / (LF_RIGA * dpi));
    if (k < r) return lFileTesto == query ? k : -1;   // (righe di un testo vecchio: si vedono sbiadite, non si toccano)
    const float ye = y0 + r * LF_RIGA * dpi;
    return y >= ye && y < ye + LF_ESPLORA * dpi ? r : -1;
}

// la ricerca nel thread; il risultato si usa solo se e' ancora del testo scritto (generazione e testo uguali)
// Una ricerca alla volta: con Windows Search lento le ricerche vecchie si accumulavano nel pool. Arrivata la risposta,
// se il testo e' cambiato intanto ne parte una sola col testo di adesso (R20261121-002818-S10)
inline auto Motore::cercaFileLauncher() -> void {
    if (query.empty() || !lAperto) return;
    if (lFileInCorso) { lFileAttesa = true; return; }
    const std::wstring q = query;
    const unsigned g = ++lFileGen;
    auto ris = std::make_shared<std::vector<indice::File>>();
    lFileInCorso = true; lFileAttesa = false;
    inSottofondo([q, ris] { *ris = indice::cerca(q, LF_MAX, true); },
                 [this, q, g, ris] {
                     lFileInCorso = false;
                     // (anche a testo uguale se la generazione e' cambiata: svuotato e riscritto lo stesso testo, la
                     // risposta vecchia si scarta e senza nuova ricerca l'elenco restava vuoto, R20261121-115814-S1)
                     if (lFileAttesa) { lFileAttesa = false; if (lAperto && !lChiusura && !query.empty() && (q != query || g != lFileGen)) { cercaFileLauncher(); return; } }
                     if (g != lFileGen || !lAperto || lChiusura || q != query) return;
                     // "Cerca in Esplora file" scelto con le frecce resta lui anche se arrivano file (stava all'indice
                     // delle righe, e il primo file prendeva il suo posto: Invio apriva il file, R20261121-002818-S8)
                     const bool esplora = lSelFile >= 0 && lSelFile == lFileRighe();
                     lFile = std::move(*ris); lFileTesto = q;
                     if (esplora) lSelFile = lFileRighe();
                     // (le icone di file gia' viste restano; oltre 200 la cache si svuota)
                     if (iconeFile.size() > 200) { for (auto& [p, b] : iconeFile) if (b) b->Release(); iconeFile.clear(); }
                     for (const auto& f : lFile) if (!iconeFile.count(f.percorso)) chiediIcona(f.percorso, 48);
                     lSopraFile = -1; lSelFile = std::min(lSelFile, lFileRighe());
                     lDirty = true;
                 });
}

// apre il file (o la cartella) k, oppure la ricerca completa in Esplora file (k = righe)
inline auto Motore::apriFile(int k) -> void {
    const int r = lFileRighe();
    if (r < 0 || k < 0 || k > r) return;
    if (k == r) {
        const std::wstring cerca = indice::cercaInEsplora(query);
        chiudiLauncher();
        ShellExecuteW(nullptr, L"open", cerca.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        scrivi("launcher: ricerca in Esplora file");
        return;
    }
    // (solo risultati del testo scritto: R20261119-195000-S2, prima "fattura" -> "contratto", Giu' e Invio prima dei
    // risultati nuovi apriva la fattura)
    if (k >= (int)lFile.size() || lFileTesto != query) return;
    const std::wstring p = lFile[k].percorso;
    chiudiLauncher();
    ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    scrivi("launcher: file aperto");   // (il percorso no: e' dell'utente)
}

inline auto Motore::menuFile(int k, POINT pt) -> void {
    if (k < 0 || k >= (int)lFile.size() || k >= lFileRighe() || lFileTesto != query) return;
    const indice::File f = lFile[k];   // (copia: il menu ha un suo ciclo dei messaggi, l'elenco puo' cambiare)
    const int s = (int)menu::mostra({menu::titolo(f.nome), menu::voce(testi::t(L"Apri", L"Open"), 1),
                                     menu::voce(testi::t(L"Apri percorso file", L"Open file location"), 2)}, pt, launcher);
    if (s == 1) { chiudiLauncher(); ShellExecuteW(nullptr, L"open", f.percorso.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
    else if (s == 2) { chiudiLauncher(); ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + f.percorso + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }
}

// true se un'animazione della sezione e' in corso (il launcher deve ridisegnarsi)
inline auto Motore::disegnaFileLauncher(bool scuro, D2D1_COLOR_F ink) -> bool {
    bool muove = false;
    const int r = lFileRighe();
    if (lFileH < 1) return false;
    const float top = LH - 14 * dpi - (float)lFileH, fondo = LH - 14 * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);
    dc->PushAxisAlignedClip({0, top, LW, fondo}, D2D1_ANTIALIAS_MODE_ALIASED);
    // linea sopra, titolo
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({24 * dpi, top + 0.5f}, {LW - 24 * dpi, top + 0.5f}, pennello, 1.0f);
    pennello->SetColor(tenue);
    scrivi(testi::t(L"File e cartelle", L"Files and folders"), fmtSotto, {28 * dpi, top + 6 * dpi, LW - 28 * dpi, top + LF_TESTA * dpi});
    auto evidenziaRiga = [&](const D2D1_RECT_F& rr, int k) {
        const bool sopra = k == lSopraFile, scelta = k == lSelFile;
        if (!sopra && !scelta) return;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, sopra ? 0.12f : 0.08f) : D2D1::ColorF(1, 1, 1, sopra ? 0.55f : 0.4f));
        dc->FillRoundedRectangle({rr, 8 * dpi, 8 * dpi}, pennello);
        if (scelta) { pennello->SetColor(D2D1::ColorF(0.2f, 0.5f, 1.0f, 0.7f)); dc->DrawRoundedRectangle({rr, 8 * dpi, 8 * dpi}, pennello, 1.5f * dpi); }
    };
    float y = top + LF_TESTA * dpi;
    // Righe di un testo vecchio (si sta scrivendo, i risultati nuovi non sono arrivati): restano al loro posto, cosi'
    // la sezione non salta a ogni lettera, ma sbiadiscono e non si possono scegliere (R20261119-195000-S2). L'opacita'
    // va verso il suo valore con dolcezza (lFileOp)
    {
        const double obj = lFileTesto == query ? 1.0 : 0.45;
        lFileOp += (obj - lFileOp) * (1 - std::exp(-dtFotogramma / 0.06));
        if (std::abs(lFileOp - obj) < 0.004) lFileOp = obj; else muove = true;
    }
    if (lFileOp < 0.999) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), (float)lFileOp), nullptr);
    for (int k = 0; k < r && k < (int)lFile.size(); k++) {
        const indice::File& f = lFile[k];
        const D2D1_RECT_F rr = {20 * dpi, y + 2 * dpi, LW - 20 * dpi, y + (LF_RIGA - 2) * dpi};
        evidenziaRiga(rr, k);
        const float cy = y + LF_RIGA * dpi / 2, ix = 30 * dpi;
        const D2D1_RECT_F ri = {ix, cy - 14 * dpi, ix + 28 * dpi, cy + 14 * dpi};
        auto it = iconeFile.find(f.percorso);
        if (it != iconeFile.end() && it->second) dc->DrawBitmap(it->second, ri, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else { pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.35f)); dc->FillRoundedRectangle({ri, 5 * dpi, 5 * dpi}, pennello); }   // (icona in arrivo)
        pennello->SetColor(ink);
        scrivi(f.nome, fmtVoce, {ix + 38 * dpi, y + 4 * dpi, LW - 32 * dpi, y + 24 * dpi});
        pennello->SetColor(tenue);
        scrivi(f.cartella, fmtSotto, {ix + 38 * dpi, y + 23 * dpi, LW - 32 * dpi, y + 40 * dpi});
        y += LF_RIGA * dpi;
    }
    if (lFileOp < 0.999) dc->PopLayer();
    // "Cerca «testo» in Esplora file": la ricerca completa di Windows
    {
        const D2D1_RECT_F rr = {20 * dpi, y + 2 * dpi, LW - 20 * dpi, y + (LF_ESPLORA - 2) * dpi};
        evidenziaRiga(rr, r);
        const float cy = y + LF_ESPLORA * dpi / 2, lx = 44 * dpi;
        pennello->SetColor(blu);
        dc->DrawEllipse({{lx - 2 * dpi, cy - 2 * dpi}, 6 * dpi, 6 * dpi}, pennello, 1.8f * dpi);
        linea(2.5f, 2.5f, 7, 7, lx, cy);
        const std::wstring t = testi::t(L"Cerca “", L"Search “") + testi::isola(query) + testi::t(L"” in Esplora file", L"” in File Explorer");
        scrivi(t, fmtVoce, {lx + 24 * dpi, y, LW - 32 * dpi, y + LF_ESPLORA * dpi});
    }
    dc->PopAxisAlignedClip();
    return muove;
}

// misure della griglia (coordinate del launcher)
inline auto Motore::lColonne() const -> float { return 6; }

inline auto Motore::lCellaW() const -> float { return (LW - 48 * dpi) / lColonne(); }

inline auto Motore::lCellaH() const -> float { return 104 * dpi; }

// zona della barra di scorrimento che si puo' prendere col mouse (larga 16 punti: la barra disegnata e' sottile) e
// il suo cursore adesso
inline auto Motore::lRettBarra() const -> D2D1_RECT_F { return {LW - 18 * dpi, lGrigliaTop(), LW, lGrigliaBottom()}; }

inline auto Motore::lCursoreBarra() const -> D2D1_RECT_F {
    const double mx = lScrollMax();
    const float alt = lGrigliaBottom() - lGrigliaTop(), tot = alt + (float)mx;
    const float h = std::max(30 * dpi, alt * alt / tot), y = lGrigliaTop() + (mx > 0 ? (alt - h) * (float)(lScroll / mx) : 0);
    return {LW - 18 * dpi, y, LW, y + h};
}

inline auto Motore::lGrigliaTop() const -> float { return 84 * dpi; }

// (la sezione dei file, quando c'e', sta sotto e la griglia si accorcia della sua altezza animata)
inline auto Motore::lGrigliaBottom() const -> float { return LH - 14 * dpi - (float)lFileH; }

inline auto Motore::lScrollMax() const -> double {
    if (lRigheY.empty()) return 0;
    return std::max(0.0, (double)(lRigheY.back() + lCellaH() - lGrigliaBottom()));
}

// Riga della griglia di una tessera: le sezioni non si mescolano, ognuna riparte da una riga nuova (una riga di
// fissate con due app resta una riga di due, e le altre app cominciano sotto l'intestazione "Tutte le app").
inline auto Motore::rigaDi(int i) const -> int {
    const int rF = (nFisse + 5) / 6, rR = (nRecenti + 5) / 6;
    if (i < nFisse) return i / 6;
    if (i < nFisse + nRecenti) return rF + (i - nFisse) / 6;
    return rF + rR + (i - nFisse - nRecenti) / 6;
}

inline auto Motore::colonnaDi(int i) const -> int {
    const int dentro = i < nFisse ? i : (i < nFisse + nRecenti ? i - nFisse : i - nFisse - nRecenti);
    return dentro % 6;
}

inline auto Motore::indiceCella(int riga, int colonna) const -> int {
    for (int i = 0; i < (int)filtrate.size(); i++)
        if (rigaDi(i) == riga && colonnaDi(i) == colonna) return i;
    return -1;
}

inline auto Motore::lCella(int i) const -> D2D1_RECT_F {
    const int riga = rigaDi(i);
    const float y = (riga >= 0 && riga < (int)lRigheY.size()) ? lRigheY[riga] : lGrigliaTop() + riga * lCellaH();
    const float x = 24 * dpi + colonnaDi(i) * lCellaW();
    return {x, y - (float)lScroll, x + lCellaW(), y - (float)lScroll + lCellaH()};
}

inline auto Motore::lCellaIn(float x, float y) const -> int {
    if (y < lGrigliaTop() || y > lGrigliaBottom()) return -1;
    for (int i = 0; i < (int)filtrate.size(); i++) {
        const auto r = lCella(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

// prende il primo piano anche quando lo apre il tasto Win (nessun clic arrivato al nostro processo)
inline auto Motore::prendiFuoco(HWND w) -> void {
    SetForegroundWindow(w);
    if (GetForegroundWindow() == w) return;
    HWND fg = GetForegroundWindow();
    const DWORD a = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, b = GetCurrentThreadId();
    // (mai agganciati a un'app che non risponde: il suo input bloccato bloccherebbe anche quello di FluidWin)
    if (a && a != b && !IsHungAppWindow(fg) && AttachThreadInput(b, a, TRUE)) { SetForegroundWindow(w); SetFocus(w); AttachThreadInput(b, a, FALSE); }
}

// Apre il launcher (o lo chiude, se e' gia' aperto): cresce dall'icona "App" del dock con un piccolo rimbalzo
inline auto Motore::apriLauncher() -> void {
    if (!attivo) return;
    // anche sopra un gioco o un video a tutto schermo (tasto Win): il dock torna a disegnarsi mentre il launcher e' aperto
    if (nascostoSchermoIntero) schermoIntero(false);
    if (lAperto && !lChiusura) { chiudiLauncher(); return; }
    // si sta chiudendo: torna indietro da dove e' arrivato (stessa molla, stessa velocita'), senza ripartire da capo.
    // Prima c'era anche un blocco di 250 ms dopo la chiusura in cui i clic si ignoravano: non serve piu', il clic
    // sull'icona App non chiude piu' il launcher perdendo il fuoco (vedi WM_ACTIVATE)
    if (lAperto && lChiusura) {
        lChiusura = false; lDirty = true; lRipreso = true;
        // nato dal dock: il vetro torna ad allargarsi dal punto in cui e' (stessa curva dell'apertura)
        if (launcherDalDock) lT0 = adesso() - (1 - std::pow(1 - std::clamp(lK, 0.0, 1.0), 0.25)) * L_APRE;
        // una ricerca dei file arrivata durante la chiusura e' stata scartata: si rifa' (R20261119-195000-S3)
        if (!query.empty() && lFileTesto != query) SetTimer(launcher, TIMER_FILE_L, 200, nullptr);
        prendiFuoco(launcher);
        scrivi("launcher: riaperto mentre si chiudeva");
        return;
    }
    // elenco non ancora pronto (aperto subito dopo l'avvio): si legge in sottofondo e le app compaiono appena arrivano
    // (applicaTutteApp, anche a launcher aperto). Prima si leggeva qui, nel thread principale: 1 s fermo sul portatile
    // dell'utente (165 app, "leggiTutteApp 1046.9 ms" nel suo registro)
    if (tutteApp.empty() || adesso() - lLetto > 600) leggiTutteApp();
    caricaLauncher();   // fissate e recenti (una volta sola)
    // centro di controllo aperto: prima si chiude lui, poi (TIMER_DOPO) si apre il launcher; mai uno sopra l'altro
    if (!nessunaScheda()) { if (dopo != 1) { chiudiTutte(); apriDopo(1, 0); } return; }
    primaDelLauncher = GetForegroundWindow();
    query.clear(); filtra(); lSopra = -1; lScroll = 0; lFileH = 0; lDropSopra = -1;   // (la sezione dei file riparte chiusa)
    nascondiSuggerito();
    lAperto = true; lChiusura = false; lScala = 0.12; lVel = 0; lAlfa = 0; lT0 = adesso(); lRegione = false; lRipreso = false;
    // sopra il dock, al centro; la finestra scende fino all'icona "App". Col dock in alto: sotto, al centro; ai lati:
    // accanto al dock, a meta' altezza. Li' la finestra non arriva all'icona: cresce dal suo bordo piu' vicino all'icona
    float ax = W / 2.0f;
    const auto pos = posizioniRiposo();
    for (size_t i = 0; i < voci.size(); i++) if (voci[i].avvio == AVVIO_LAUNCHER) ax = pos[i] + S / 2;
    const RECT ic = aSchermo({ax - S / 2, yBaseRiposo() - S, ax + S / 2, yBaseRiposo()});   // l'icona App a riposo
    const POINT o = origine();
    const D2D1_POINT_2F bi = fis(0, yBaseRiposo() - S - PAD);   // bordo interno del dock (nella finestra del dock)
    const int stacco = (int)std::round(18 * dpi);
    int x0 = schermo.left + (int)std::round((schermo.right - schermo.left - LW) / 2), y0 = 0;
    if (lato == 0) {
        const int y1 = o.y + (int)std::round(bi.y) - stacco;
        // schermi bassi (1366x768 al 125%: ~520 punti sopra il dock): il launcher si accorcia invece di uscire in alto
        LH = std::clamp((float)(y1 - schermo.top) - 12 * dpi, 300 * dpi, LHMAX);
        y0 = y1 - (int)LH;
    } else if (lato == 1) {
        y0 = o.y + (int)std::round(bi.y) + stacco;
        LH = std::clamp((float)(schermo.bottom - y0) - 12 * dpi, 300 * dpi, LHMAX);
    } else {
        LH = std::clamp((float)(schermo.bottom - schermo.top) - 24 * dpi, 300 * dpi, LHMAX);
        y0 = schermo.top + (int)std::round((schermo.bottom - schermo.top - LH) / 2);
        x0 = lato == 2 ? o.x + (int)std::round(bi.x) + stacco : o.x + (int)std::round(bi.x) - stacco - (int)LW;
        // (schermo stretto: dentro lo schermo anche a costo di coprire un poco il dock, R20261120-190507-S2)
        x0 = std::clamp(x0, (int)schermo.left + 8, std::max((int)schermo.left + 8, (int)schermo.right - 8 - (int)LW));
    }
    rettLauncher = {x0, y0, x0 + (int)LW, y0 + (int)LH};
    const float icx = (ic.left + ic.right) / 2.0f - x0, icy = (ic.top + ic.bottom) / 2.0f - y0;
    switch (lato) {
        case 1: ancora = {(LONG)std::clamp(icx, 40 * dpi, LW - 40 * dpi), 0}; break;
        case 2: ancora = {0, (LONG)std::clamp(icy, 40 * dpi, LH - 40 * dpi)}; break;
        case 3: ancora = {(LONG)LW, (LONG)std::clamp(icy, 40 * dpi, LH - 40 * dpi)}; break;
        default: ancora = {(LONG)std::clamp(icx, 40 * dpi, LW - 40 * dpi), (LONG)std::min(LH + LEXTRA - 4, icy)};
    }
    // Come il centro di controllo: se il dock ha il suo vetro, e' lui ad allargarsi fino a diventare il launcher (niente
    // vetro a parte che cresce dall'icona). Senza (vetro non disponibile) resta la crescita dall'icona App
    launcherDalDock = vetro && !IsRectEmpty(&baseVetroCentro);
    if (launcherDalDock) {
        lScala = 1; lVel = 0; lAlfa = 1; lK = 0;
        metaVetroCentro = rettLauncher;
        scrivi("launcher: nasce dal vetro del dock");
    }
    SetWindowRgn(launcher, nullptr, FALSE);
    SetWindowPos(launcher, HWND_TOPMOST, x0, rettLauncher.top, (int)LW, (int)(LH + LEXTRA), SWP_NOACTIVATE);
    posizionaLauncher();
    if (!launcherDalDock) ShowWindow(vetroLauncher, SW_SHOWNOACTIVATE);
    ShowWindow(launcher, SW_SHOW);
    prendiFuoco(launcher);
    lDirty = true; dirty = true;
    scrivi(GetForegroundWindow() == launcher ? "launcher aperto" : "launcher aperto senza fuoco");
}

inline auto Motore::chiudiLauncher() -> void {
    if (!lAperto || lChiusura) return;
    nascondiSuggerito();
    lDropSopra = -1;
    lPresaFissa = -1; lTrascinoFissa = false;
    lChiusura = true; lDirty = true;
    lK0 = lK; lTC = adesso();   // (nato dal dock: il vetro rientra da dove e' arrivato)
    if (lRegione) { SetWindowRgn(launcher, nullptr, FALSE); lRegione = false; }   // per rientrare nell'icona serve tutta la finestra
}

inline auto Motore::nascondiLauncher() -> void {
    // chiuso senza aprire un'app (Esc, Win, clic sul dock): il primo piano torna alla finestra di prima
    if (lAperto && GetForegroundWindow() == launcher && primaDelLauncher && IsWindow(primaDelLauncher) && IsWindowVisible(primaDelLauncher))
        SetForegroundWindow(primaDelLauncher);
    primaDelLauncher = nullptr;
    nascondiSuggerito();
    if (launcher) ShowWindow(launcher, SW_HIDE);
    if (vetroLauncher) ShowWindow(vetroLauncher, SW_HIDE);
    if (lAperto) lChiusoT = adesso();
    lAperto = false; lChiusura = false; lAnim = false; lDirty = false;
    if (launcherDalDock) {   // il vetro del dock torna solo suo
        launcherDalDock = false; lK = 0; aperturaVetroCentro = 0;
        if (visualL) visualL->SetClip(static_cast<IDCompositionClip*>(nullptr));
        applicaVetroCentro();
    }
    dirty = true;   // il dock puo' tornare a nascondersi
}

// il contenuto (DirectComposition) e il vetro crescono attorno all'icona "App"
inline auto Motore::posizionaLauncher() -> void {
    if (launcherDalDock) {
        // il vetro del dock si allarga verso il launcher; il contenuto resta a grandezza naturale, ritagliato al vetro
        // che lo sta raggiungendo, e compare nell'ultimo tratto (come il centro di controllo, posizionaPannello)
        aperturaVetroCentro = lK;
        metaVetroCentro = rettLauncher;
        applicaVetroCentro();
        const float u = float(std::clamp((lK - 0.64) / 0.36, 0.0, 1.0));
        visualL->SetTransform(D2D1::Matrix3x2F::Identity());
        effettoL->SetOpacity(u * u * (3 - 2 * u));
        const RECT& r = rettLauncher;
        if (vetroComposto && sfondoDock.modalitaLiquidaAttiva()) {
            // Liquid Glass: rettVetro e' tutto l'ingombro dell'animazione fin dal primo fotogramma e non ritaglia piu'
            // niente; si ritaglia sulla bolla che sta salendo, come il centro di controllo (posizionaPannello). Senza,
            // nell'ultimo tratto la griglia compariva fuori dal vetro (revisione di Gemini 1.3, 29/11)
            const D2D1_RECT_F bolla = vetroliquido::rettangoloBolla(ultimeCostantiLiquide);
            const float ox = float(origineScenaLiquida.x - r.left), oy = float(origineScenaLiquida.y - r.top);
            visualL->SetClip(D2D1::RectF(std::max(0.0f, bolla.left + ox), std::max(0.0f, bolla.top + oy),
                                         std::max(0.0f, bolla.right + ox), std::max(0.0f, bolla.bottom + oy)));
        } else {
            visualL->SetClip(D2D1::RectF(float(std::max(0L, rettVetro.left - r.left)), float(std::max(0L, rettVetro.top - r.top)),
                                         float(std::max(0L, rettVetro.right - r.left)), float(std::max(0L, rettVetro.bottom - r.top))));
        }
        dcomp->Commit();
        return;
    }
    const double s = lScala;
    const float ax = (float)ancora.x, ay = (float)ancora.y;
    visualL->SetTransform(D2D1::Matrix3x2F::Scale((float)s, (float)s, {ax, ay}));
    effettoL->SetOpacity((float)std::clamp(lAlfa, 0.0, 1.0));
    const RECT& r = rettLauncher;
    const double gx = r.left + ax, gy = r.top + ay;
    const int L = (int)std::lround(gx + (r.left - gx) * s), T = (int)std::lround(gy + (r.top - gy) * s);
    const int R = (int)std::lround(gx + (r.right - gx) * s), B = (int)std::lround(gy + (r.bottom - gy) * s);
    SetWindowPos(vetroLauncher, launcher, L, T, std::max(1, R - L), std::max(1, B - T), SWP_NOACTIVATE);
    SetLayeredWindowAttributes(vetroLauncher, 0, (BYTE)std::lround(std::clamp(lAlfa, 0.0, 1.0) * 255), LWA_ALPHA);
    dcomp->Commit();
}

inline auto Motore::avviaApp(int i) -> void {
    if (i < 0 || i >= (int)filtrate.size()) return;
    const AppL& a = appDi(i);
    if (a.extra) { apriExtra(i); return; }
    segnaRecente(a.avvio);
    primaDelLauncher = nullptr;   // il primo piano va all'app che si apre
    chiudiLauncher();
    const HINSTANCE r = ShellExecuteW(nullptr, L"open", a.avvio.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32 && registro) { char b[200]; snprintf(b, 200, "launcher: app non avviata (ShellExecute %ld)", (long)(INT_PTR)r); scrivi(b); }
}

// Incolla il risultato del calcolo: come il Win+Tab, Invio copia e chiude.
inline void copiaAppuntiLauncher(const std::wstring& t) {
    const size_t n = (t.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n)) {
        bool ceduto = false;
        if (void* p = GlobalLock(g)) {
            memcpy(p, t.c_str(), n);
            GlobalUnlock(g);
            if (OpenClipboard(nullptr)) {
                EmptyClipboard();
                ceduto = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
                CloseClipboard();
            }
        }
        if (!ceduto) GlobalFree(g);   // (Windows diventa proprietario solo se SetClipboardData riesce)
    }
}

inline auto Motore::apriExtra(int i) -> void {
    if (i < 0 || i >= (int)filtrate.size()) return;
    const AppL& a = appDi(i);
    if (a.extra == TE_CALCOLO) {
        copiaAppuntiLauncher(a.avvio);
        scrivi("launcher: risultato del calcolo copiato");
        chiudiLauncher();
        return;
    }
    primaDelLauncher = nullptr;
    chiudiLauncher();
    ShellExecuteW(nullptr, L"open", a.avvio.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// minuscole per confrontare i nomi delle app (le maiuscole cambiano da una versione di Windows all'altra)
inline auto minuscole(std::wstring s) -> std::wstring { for (auto& c : s) c = (wchar_t)std::towlower(c); return s; }

// il gestore della shell per l'estensione e' questa app? Il percorso dell'exe per le app desktop (o l'exe dentro la
// cartella WindowsApps per quelle di pacchetto, che contiene il nome della famiglia) e, in mancanza, il nome mostrato.
inline auto gestoreDi(const std::wstring& nome, const std::wstring& famiglia, const std::wstring& exe,
                      const std::wstring& percorso, const std::wstring& ui) -> bool {
    if (!exe.empty() && _wcsicmp(percorso.c_str(), exe.c_str()) == 0) return true;
    if (!famiglia.empty() && minuscole(percorso).find(minuscole(famiglia)) != std::wstring::npos) return true;
    return !nome.empty() && !ui.empty() && _wcsicmp(ui.c_str(), nome.c_str()) == 0;
}

// "Apri con" per le app di pacchetto (Notepad, Paint...): ActivateForFile non le riguarda (0x80270254 = contratto non
// supportato) e la loro voce in shell:AppsFolder non ha ne' un exe ne' un collegamento da lanciare, ma il gestore
// registrato per l'estensione c'e' ed e' quello che Windows userebbe: gli si passa lo stesso oggetto del trascinamento.
inline auto apriConGestore(const std::wstring& estensione, const std::wstring& nome, const std::wstring& famiglia,
                           const std::wstring& exe, IDataObject* dobj, HRESULT& esito) -> bool {
    esito = E_FAIL;
    if (estensione.empty() || !dobj) return false;
    IEnumAssocHandlers* e = nullptr;
    esito = SHAssocEnumHandlers(estensione.c_str(), ASSOC_FILTER_NONE, &e);
    if (FAILED(esito) || !e) return false;
    IAssocHandler* scelto = nullptr;
    std::wstring sceltoNome;
    IAssocHandler* h = nullptr;
    ULONG n = 0;
    while (e->Next(1, &h, &n) == S_OK && n == 1 && h) {
        LPWSTR hn = nullptr, hu = nullptr;
        h->GetName(&hn); h->GetUIName(&hu);
        const std::wstring percorso = hn ? hn : L"", ui = hu ? hu : L"";
        CoTaskMemFree(hn); CoTaskMemFree(hu);
        if (gestoreDi(nome, famiglia, exe, percorso, ui)) { scelto = h; sceltoNome = percorso; break; }
        h->Release();
    }
    e->Release();
    if (!scelto) return false;
    esito = scelto->Invoke(dobj);
    scelto->Release();
    return SUCCEEDED(esito);
}

// file lasciati su una tessera: si aprono con quell'app. Le voci della cartella App sono AppUserModelID (app di
// pacchetto o app desktop): ActivateForFile per le prime, il collegamento/exe per le altre, e in ultima istanza il
// gestore dell'estensione registrato dall'app stessa. Come nel dock (#55), il primo piano va a chi apre, altrimenti
// Windows lo lascerebbe alla sorgente del trascinamento.
inline auto Motore::apriFileConApp(int i, const std::vector<std::wstring>& f) -> void {
    if (i < 0 || i >= (int)filtrate.size()) return;
    const AppL& a = appDi(i);
    if (a.extra || f.empty()) return;
    segnaRecente(a.avvio);
    const std::wstring cosa = a.avvio, nome = a.nome;
    if (registro) { char b[300]; snprintf(b, 300, "launcher: file su %ls [%ls]", nome.c_str(), cosa.c_str()); scrivi(b); }
    INPUT in[2]{};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
    chiudiLauncher();
    // dal thread del lavoro al registro (la funzione e' un puntatore semplice: si puo' copiare)
    struct Lavoro {
        std::wstring cosa, nome;
        std::vector<std::wstring> f;
        void (*reg)(const char*);
        void di(const char* pre, HRESULT hr) const { if (reg) { char b[220]; snprintf(b, 220, "%s 0x%08lx", pre, (unsigned long)hr); reg(b); } }
        void di(const char* testo) const { if (reg) reg(testo); }
    };
    auto* l = new Lavoro{cosa, nome, f, registro};
    const HANDLE th = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
        std::unique_ptr<Lavoro> l((Lavoro*)p);
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 0;
        const bool pacchetto = l->cosa.rfind(L"shell:AppsFolder\\", 0) == 0;
        // famiglia del pacchetto: "Microsoft.WindowsNotepad_8wekyb3d8bbwe" da "...8wekyb3d8bbwe!App"
        std::wstring famiglia;
        if (pacchetto) {
            const std::wstring id = l->cosa.substr(17);
            const size_t punto = id.find(L'!');
            if (punto != std::wstring::npos) famiglia = id.substr(0, punto);
        }
        std::vector<PIDLIST_ABSOLUTE> id;
        for (const auto& x : l->f) {
            PIDLIST_ABSOLUTE q = nullptr;
            if (SUCCEEDED(SHParseDisplayName(x.c_str(), nullptr, &q, 0, nullptr)) && q) id.push_back(q);
        }
        IShellItemArray* arr = nullptr;
        if (!id.empty()) SHCreateShellItemArrayFromIDLists((UINT)id.size(), (PCIDLIST_ABSOLUTE_ARRAY)id.data(), &arr);
        if (!arr) { l->di("launcher: file non leggibile dalla shell"); for (auto q : id) CoTaskMemFree(q); CoUninitialize(); return 0; }
        bool fatto = false;
        if (pacchetto) {
            IApplicationActivationManager* m = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&m)))) {
                DWORD pid = 0;
                const HRESULT hr = m->ActivateForFile(l->cosa.substr(17).c_str(), arr, L"open", &pid);
                fatto = SUCCEEDED(hr);
                if (!fatto) l->di("launcher: ActivateForFile no", hr);
                m->Release();
            }
        }
        // app desktop senza ActivateForFile: il suo exe (o collegamento) coi file come argomenti, come "Apri con"
        std::wstring exe;
        if (!fatto) {
            IShellItem* it = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(l->cosa.c_str(), nullptr, IID_PPV_ARGS(&it)))) {
                IShellItem2* it2 = nullptr;
                if (SUCCEEDED(it->QueryInterface(IID_PPV_ARGS(&it2)))) {
                    LPWSTR s = nullptr;
                    if (SUCCEEDED(it2->GetString(PKEY_Link_TargetParsingPath, &s)) && s) { exe = s; CoTaskMemFree(s); }
                    it2->Release();
                }
                it->Release();
            }
            if (!exe.empty()) {
                std::wstring arg;
                for (const auto& x : l->f) {
                    if (!arg.empty()) arg += L' ';
                    arg += L'"'; arg += x; if (!x.empty() && x.back() == L'\\') arg += L'\\'; arg += L'"';
                }
                SHELLEXECUTEINFOW se{}; se.cbSize = sizeof(se);
                se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
                se.lpVerb = L"open"; se.lpFile = exe.c_str(); se.lpParameters = arg.c_str(); se.nShow = SW_SHOWNORMAL;
                if (ShellExecuteExW(&se)) {
                    fatto = true;
                    if (se.hProcess) { AllowSetForegroundWindow(GetProcessId(se.hProcess)); CloseHandle(se.hProcess); }
                }
            }
        }
        // app di pacchetto (o exe non lancioabile): il gestore registrato per l'estensione, lo stesso di "Apri con"
        if (!fatto) {
            const wchar_t* punto = wcsrchr(l->f.front().c_str(), L'.');
            if (punto && punto[1]) {
                IDataObject* dobj = nullptr;
                if (SUCCEEDED(arr->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&dobj))) && dobj) {
                    HRESULT esito = E_FAIL;
                    fatto = apriConGestore(punto, l->nome, famiglia, exe, dobj, esito);
                    dobj->Release();
                    if (!fatto) l->di("launcher: nessun gestore per l'estensione", esito);
                }
            }
        }
        l->di(fatto ? "launcher: file aperto" : "launcher: file non aperto");
        arr->Release();
        for (auto q : id) CoTaskMemFree(q);
        CoUninitialize();
        return 0;
    }, l, 0, nullptr);
    if (th) CloseHandle(th); else delete l;
}

inline auto Motore::rettEnergia() const -> D2D1_RECT_F { return {LW - 64 * dpi, 22 * dpi, LW - 24 * dpi, 62 * dpi}; }

// Menu di Windows per l'app (lo stesso dello Start), con in cima "Aggiungi al dock"
inline auto Motore::menuApp(int i, POINT pt) -> void {
    if (i < 0 || i >= (int)filtrate.size()) return;
    const AppL a = appDi(i);
    if (a.extra) return;   // impostazioni, web e calcoli non hanno un menu della shell
    IShellItem* it = nullptr;
    if (FAILED(SHCreateItemFromParsingName(a.avvio.c_str(), nullptr, IID_PPV_ARGS(&it)))) return;
    IContextMenu* cm = nullptr;
    it->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&cm));
    // eseguibile e AppUserModelID dell'app, per il collegamento nel dock
    std::wstring exe, id;
    IShellItem2* it2 = nullptr;
    if (SUCCEEDED(it->QueryInterface(IID_PPV_ARGS(&it2)))) {
        LPWSTR s = nullptr;
        if (SUCCEEDED(it2->GetString(PKEY_Link_TargetParsingPath, &s)) && s) { exe = s; CoTaskMemFree(s); }
        s = nullptr;
        if (SUCCEEDED(it2->GetString(PKEY_AppUserModel_ID, &s)) && s) { id = s; CoTaskMemFree(s); }
        it2->Release();
    }
    it->Release();
    if (!cm) return;
    const UINT ID_DOCK = 0x7F00, ID_PIN = 0x7F01;
    HMENU m = CreatePopupMenu();
    if (SUCCEEDED(cm->QueryContextMenu(m, 0, 1, ID_DOCK - 1, CMF_NORMAL))) {
        cm->QueryInterface(IID_PPV_ARGS(&menuShell2)); cm->QueryInterface(IID_PPV_ARGS(&menuShell3));
        // le voci di Windows, disegnate da noi; in cima il nome dell'app, "Aggiungi al dock" e il pin
        std::vector<menu::Voce> voci = {menu::titolo(a.nome), menu::voce(testi::t(L"Aggiungi al dock", L"Add to dock"), ID_DOCK),
                                        menu::voce(eFissa(a.avvio) ? testi::t(L"Rimuovi da Start", L"Unpin from Start")
                                                                    : testi::t(L"Aggiungi a Start", L"Pin to Start"), ID_PIN)};
        // "Disinstalla" in cima; "Pin to Start"/"Pin to taskbar" della shell si tolgono: qui il pin e' un altro e le
        // voci di Windows cambierebbero lo Start e la barra vera, non il launcher
        UINT idDisinstalla = 0;
        std::vector<UINT> salta;
        for (int k = 0; k < GetMenuItemCount(m); k++) {
            const UINT id = GetMenuItemID(m, k);
            if (id == (UINT)-1 || id == 0) continue;
            wchar_t v[64] = L"";
            if (FAILED(cm->GetCommandString(id - 1, GCS_VERBW, nullptr, (LPSTR)v, 64))) continue;
            if (!_wcsicmp(v, L"Uninstall")) idDisinstalla = id;
            else if (!_wcsicmp(v, L"PinToStartScreen") || !_wcsicmp(v, L"PinToStartMenu") || !_wcsicmp(v, L"PinToTaskbar") ||
                     !_wcsicmp(v, L"UnpinFromStartScreen") || !_wcsicmp(v, L"UnpinFromTaskbar")) salta.push_back(id);
        }
        if (idDisinstalla) voci.push_back(menu::voce(testi::t(L"Disinstalla…", L"Uninstall…"), idDisinstalla));
        voci.push_back(menu::separatore());
        for (auto& v : menu::daHmenu(m)) {
            if (v.separatore) { voci.push_back(v); continue; }
            if (v.id == idDisinstalla) continue;
            if (std::find(salta.begin(), salta.end(), v.id) != salta.end()) continue;
            voci.push_back(v);
        }
        while (!voci.empty() && voci.back().separatore) voci.pop_back();
        // i sottomenu ("Invia a", "Apri con"...) la shell li riempie solo quando stanno per aprirsi
        auto prepara = [this](HMENU s) {
            if (menuShell3) { LRESULT r = 0; menuShell3->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)s, 0, &r); }
            else if (menuShell2) menuShell2->HandleMenuMsg(WM_INITMENUPOPUP, (WPARAM)s, 0);
        };
        const UINT cmd = menu::mostra(voci, pt, launcher, false, prepara);
        if (menuShell3) { menuShell3->Release(); menuShell3 = nullptr; }
        if (menuShell2) { menuShell2->Release(); menuShell2 = nullptr; }
        if (cmd == ID_DOCK) {
            aggiungiAlDock(a.nome, exe, id, a.avvio);
        } else if (cmd == ID_PIN) {
            alternaFissa(a.avvio);
            lDirty = true;
        } else if (cmd > 0) {
            CMINVOKECOMMANDINFOEX ci{}; ci.cbSize = sizeof(ci); ci.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
            ci.hwnd = launcher; ci.lpVerb = MAKEINTRESOURCEA(cmd - 1); ci.lpVerbW = MAKEINTRESOURCEW(cmd - 1);
            ci.nShow = SW_SHOWNORMAL; ci.ptInvoke = pt;
            cm->InvokeCommand((CMINVOKECOMMANDINFO*)&ci);
            primaDelLauncher = nullptr;   // ha aperto qualcosa: il primo piano va a quello
            chiudiLauncher();
            appDaAggiornare = true;       // "Aggiungi alla barra" e simili cambiano le icone fisse del dock
        }
    }
    DestroyMenu(m);
    cm->Release();
}

// Collegamento nella cartella delle app fisse della barra (quella che legge il dock)
inline auto Motore::aggiungiAlDock(const std::wstring& nome, const std::wstring& exe, const std::wstring& id, const std::wstring& avvio) -> void {
    wchar_t cart[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, cart))) return;
    std::wstring n = nome;
    for (auto& c : n) if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    const std::wstring file = std::wstring(cart) + L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\" + n + L".lnk";
    if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES) return;   // gia' nel dock
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return;
    bool ok = false;
    if (avvio.rfind(L"shell:", 0) != 0 && !exe.empty() && GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) {
        // come quando si fissa un exe alla barra di Windows: con la sua cartella di lavoro (senza, l'app partiva in
        // quella di chi apriva il collegamento, #39)
        const std::wstring vero = percorsoVero(exe);
        ok = SUCCEEDED(sl->SetPath(vero.c_str()));
        if (ok) sl->SetWorkingDirectory(cartellaDi(vero).c_str());
    } else {   // app dello Store: il collegamento punta alla voce della cartella App
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHParseDisplayName(avvio.c_str(), nullptr, &pidl, 0, nullptr))) { ok = SUCCEEDED(sl->SetIDList(pidl)); CoTaskMemFree(pidl); }
    }
    if (ok && !id.empty()) {   // cosi' il dock riconosce le finestre dell'app
        IPropertyStore* ps = nullptr;
        if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&ps)))) {
            PROPVARIANT pv; if (SUCCEEDED(InitPropVariantFromString(id.c_str(), &pv))) { ps->SetValue(PKEY_AppUserModel_ID, pv); ps->Commit(); PropVariantClear(&pv); }
            ps->Release();
        }
    }
    IPersistFile* pf = nullptr;
    if (ok && SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { pf->Save(file.c_str(), TRUE); pf->Release(); }
    sl->Release();
    appDaAggiornare = true;
    if (registro) { char b[200]; snprintf(b, 200, "aggiunta al dock: %ls", n.c_str()); scrivi(b); }
}

// Accensione: come il pulsante dello Start
inline auto Motore::menuEnergia(POINT pt) -> void {
    const int s = (int)menu::mostra({menu::voce(testi::t(L"Sospendi", L"Sleep"), 1), menu::voce(testi::t(L"Riavvia", L"Restart"), 2),
                                     menu::voce(testi::t(L"Arresta il sistema", L"Shut down"), 3), menu::separatore(),
                                     menu::voce(testi::t(L"Blocca", L"Lock"), 4), menu::voce(testi::t(L"Disconnetti", L"Sign out"), 5)}, pt, launcher);
    lSopraEnergia = false; lDirty = true;
    if (s <= 0) return;
    chiudiLauncher();
    energia(s);
}

inline auto Motore::energia(int s) -> void {
    if (s == 4) { LockWorkStation(); return; }
    // privilegio di arresto: ce l'ha ogni utente, va solo attivato per questo processo
    HANDLE tok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        TOKEN_PRIVILEGES tp{}; tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid);
        AdjustTokenPrivileges(tok, FALSE, &tp, 0, nullptr, nullptr);
        CloseHandle(tok);
    }
    const DWORD motivo = SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED;
    // le app con lavoro non salvato possono fermare riavvio e arresto (nessun EWX_FORCE), come dallo Start
    if (s == 1) SetSuspendState(FALSE, FALSE, FALSE);
    else if (s == 2) ExitWindowsEx(EWX_REBOOT, motivo);
    else if (s == 3) ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | 0x00400000 /* EWX_HYBRID_SHUTDOWN: avvio rapido */, motivo);
    else if (s == 5) ExitWindowsEx(EWX_LOGOFF, 0);
}

inline auto Motore::selezionaVisibile() -> void {
    const auto r = lCella(lSel);
    const float top = lGrigliaTop(), bot = lGrigliaBottom();
    if (r.top < top) lScrollObj -= top - r.top;
    else if (r.bottom > bot) lScrollObj += r.bottom - bot;
    lScrollObj = std::clamp(lScrollObj, 0.0, lScrollMax());
}

// icona "App" nel dock: il logo di Windows 11 (quattro riquadri azzurri sfumati) su vetro chiaro
inline auto Motore::disegnaIconaApp(const D2D1_RECT_F& r, float alfa, bool scuro) -> void {
    const float d = r.right - r.left;
    pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f * alfa) : D2D1::ColorF(1, 1, 1, 0.82f * alfa));
    dc->FillRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello);
    pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.3f : 0.08f) * alfa));
    dc->DrawRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello, 1.0f);
    const float lato = d * 0.50f, fessura = d * 0.028f, q = (lato - fessura) / 2;
    const float x0 = (r.left + r.right - lato) / 2, y0 = (r.top + r.bottom - lato) / 2;
    // una sola sfumatura su tutto il logo, dall'azzurro chiaro in alto a sinistra al blu in basso a destra
    const D2D1_GRADIENT_STOP fermate[2] = {{0, D2D1::ColorF(0.33f, 0.80f, 1.00f, alfa)}, {1, D2D1::ColorF(0.00f, 0.42f, 0.86f, alfa)}};
    ID2D1GradientStopCollection* fc = nullptr; ID2D1LinearGradientBrush* sf = nullptr;
    if (SUCCEEDED(dc->CreateGradientStopCollection(fermate, 2, &fc)))
        dc->CreateLinearGradientBrush({{x0, y0}, {x0 + lato, y0 + lato}}, fc, &sf);
    if (!sf) pennello->SetColor(D2D1::ColorF(0.10f, 0.58f, 0.95f, alfa));
    for (int k = 0; k < 4; k++) {
        const float x = x0 + (k % 2) * (q + fessura), y = y0 + (k / 2) * (q + fessura);
        const D2D1_RECT_F p{x, y, x + q, y + q};
        const float ra = d * 0.012f;
        if (sf) dc->FillRoundedRectangle({p, ra, ra}, sf); else dc->FillRoundedRectangle({p, ra, ra}, pennello);
    }
    if (sf) sf->Release();
    if (fc) fc->Release();
}

inline auto Motore::disegnaEtichette(D2D1_COLOR_F ink) -> void {
    for (const auto& e : lEtichette) {
        if (e.y + 22 * dpi < lGrigliaTop() - 4 * dpi || e.y > lGrigliaBottom()) continue;
        pennello->SetColor({ink.r, ink.g, ink.b, 0.55f});
        scrivi(e.testo, fmtSotto, {28 * dpi, e.y + 2 * dpi, LW - 28 * dpi, e.y + 22 * dpi});
    }
}

// simboli dei risultati non-app: ingranaggio (impostazioni), globo (web), riquadro col risultato (calcolo)
inline auto Motore::disegnaSimboloExtra(int tipo, const D2D1_RECT_F& r, D2D1_COLOR_F ink) -> void {
    const float s = (r.right - r.left) / 56.0f;
    const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    pennello->SetColor({ink.r, ink.g, ink.b, 0.82f});
    if (tipo == TE_IMPOSTAZIONE) {
        dc->DrawEllipse({{cx, cy}, 12 * s, 12 * s}, pennello, 2.2f * s);
        for (int i = 0; i < 8; i++) {
            const float a = i * 3.14159265f / 4 + 0.39f, co = std::cos(a), si = std::sin(a);
            dc->DrawLine({cx + co * 15 * s, cy + si * 15 * s}, {cx + co * 20 * s, cy + si * 20 * s}, pennello, 3.0f * s);
        }
        dc->DrawEllipse({{cx, cy}, 4.5f * s, 4.5f * s}, pennello, 1.8f * s);
    } else if (tipo == TE_WEB) {
        dc->DrawEllipse({{cx, cy}, 16 * s, 16 * s}, pennello, 1.8f * s);
        dc->DrawEllipse({{cx, cy}, 7.5f * s, 16 * s}, pennello, 1.4f * s);
        dc->DrawLine({cx - 16 * s, cy}, {cx + 16 * s, cy}, pennello, 1.4f * s);
        dc->DrawLine({cx - 13 * s, cy - 8 * s}, {cx + 13 * s, cy - 8 * s}, pennello, 1.2f * s);
        dc->DrawLine({cx - 13 * s, cy + 8 * s}, {cx + 13 * s, cy + 8 * s}, pennello, 1.2f * s);
    } else {
        dc->DrawRoundedRectangle({{cx - 15 * s, cy - 19 * s, cx + 15 * s, cy + 19 * s}, 4 * s, 4 * s}, pennello, 1.8f * s);
        dc->DrawLine({cx - 8 * s, cy - 5 * s}, {cx + 8 * s, cy - 5 * s}, pennello, 1.8f * s);
        dc->DrawLine({cx - 8 * s, cy + 5 * s}, {cx + 8 * s, cy + 5 * s}, pennello, 1.8f * s);
    }
}

// restituisce false se il launcher si e' appena chiuso
inline auto Motore::renderLauncher() -> bool {
    // scala con una molla: apre con un piccolo rimbalzo (gelatina), rientra nell'icona rapida e senza
    // in chiusura lo stesso movimento all'indietro: rientra nell'icona con la molla e sfuma solo nell'ultimo tratto
    bool anim;
    if (launcherDalDock) {
        // nato dal dock: il vetro si allarga con la curva del centro di controllo (senza rimbalzo oltre 1, il contenuto
        // uscirebbe dal vetro) e in chiusura rientra nel dock; il contenuto e' gia' sparito a meta' strada
        if (lChiusura) {
            const double x = std::clamp((adesso() - lTC) / L_CHIUDE, 0.0, 1.0);
            lK = lK0 * (1 - x * x);
            if (x >= 1) { nascondiLauncher(); return false; }
        } else {
            const double x = std::clamp((adesso() - lT0) / L_APRE, 0.0, 1.0);
            lK = 1 - std::pow(1 - x, 4);
        }
        anim = lChiusura || lK < 1;
    } else {
        anim = molla(lScala, lVel, lChiusura ? 0.0 : 1.0, 240, lChiusura ? 0.8 : 0.55, 0.0005);
        if (lChiusura) {
            lAlfa = std::clamp((lScala - 0.10) / 0.30, 0.0, 1.0);
            if (lAlfa <= 0.02 || !anim) { nascondiLauncher(); return false; }
        } else {
            lAlfa = verso(lAlfa, 1.0, 0.045);
            if (lAlfa != 1.0) anim = true;
        }
    }
    posizionaLauncher();
    if (!lChiusura && !anim && !lRegione) {
        // aperto: fuori dal launcher (sopra il dock) i clic devono passare
        SetWindowRgn(launcher, CreateRectRgn(0, 0, (int)LW, (int)LH), FALSE); lRegione = true;
    }
    // sezione dei file: l'altezza insegue quella giusta (compare e sparisce scorrendo, la griglia si accorcia con lei)
    {
        const double fh = verso(lFileH, lFileAlto(), 0.07);
        if (fh != lFileH) {
            lFileH = fh; anim = true;
            // La griglia si accorcia: l'app scelta con le frecce resta in vista (R20261119-195000-S4; prima solo il
            // limite dello scorrimento, e poteva finire sotto la sezione). Posizione assoluta, calcolata sull'obiettivo
            // dello scorrimento e non sulla posizione animata: chiamata a ogni fotogramma, selezionaVisibile sommava
            // ogni volta il ritardo dell'animazione, e lo scorrimento andava oltre e rimbalzava (R20261119-195720-S2).
            // Solo per una scelta fatta con la tastiera: rotella e barra hanno la precedenza (R20261119-195720-S1)
            if (lSelTastiera && !query.empty() && lSelFile < 0 && lSel >= 0 && lSel < (int)filtrate.size()) {
                const int numeroRiga = rigaDi(lSel);   // (riga della griglia, con le sezioni)
                const double alto = lGrigliaBottom() - lGrigliaTop();
                const double riga = numeroRiga < (int)lRigheY.size() ? lRigheY[numeroRiga] - lGrigliaTop()
                                                                     : numeroRiga * (double)lCellaH();
                lScrollObj = std::max(riga + lCellaH() - alto, std::min(lScrollObj, riga));   // (non clamp: con una griglia piu' bassa di una riga il minimo supererebbe il massimo)
            }
            lScrollObj = std::clamp(lScrollObj, 0.0, lScrollMax());
        }
    }
    const double sc = verso(lScroll, lScrollObj, 0.06);
    if (sc != lScroll) { lScroll = sc; anim = true; }
    raccogliIcone();   // (quelle che arrivano dal thread rimettono lDirty)

    // (nato dal dock: chiaro o scuro come il vetro del dock, vedi vetroScuro; altrimenti come il tema e il suo vetro)
    const bool scuro = launcherDalDock ? kScuroVetro() > 0.5 : temaScuro();
    if (launcherDalDock && vetroInTransizione()) anim = true;
    const D2D1_COLOR_F ink = scuro ? D2D1::ColorF(1, 1, 1, 0.92f) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.88f);
    dc->SetTarget(bersaglioL);
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    if (!launcherDalDock) disegnaFondo({0.5f, 0.5f, LW - 0.5f, LH - 0.5f}, scuro);   // (nato dal dock il fondo e' il vetro del dock)

    // pulsante di accensione (sospendi, riavvia, arresta, blocca, disconnetti) a destra della ricerca
    {
        const D2D1_RECT_F re = rettEnergia();
        const float cx = (re.left + re.right) / 2, cy = (re.top + re.bottom) / 2, rr = (re.bottom - re.top) / 2;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, lSopraEnergia ? 0.18f : 0.10f) : D2D1::ColorF(1, 1, 1, lSopraEnergia ? 0.85f : 0.6f));
        dc->FillEllipse({{cx, cy}, rr, rr}, pennello);
        pennello->SetColor(ink);
        simboloEnergia(cx, cy);
    }
    // campo di ricerca
    const D2D1_RECT_F rc = {24 * dpi, 22 * dpi, rettEnergia().left - 10 * dpi, 62 * dpi};
    pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(1, 1, 1, 0.6f));
    dc->FillRoundedRectangle({rc, 10 * dpi, 10 * dpi}, pennello);
    pennello->SetColor({ink.r, ink.g, ink.b, 0.55f});
    const float lx = rc.left + 22 * dpi, ly = (rc.top + rc.bottom) / 2;
    dc->DrawEllipse({{lx - 2 * dpi, ly - 2 * dpi}, 6 * dpi, 6 * dpi}, pennello, 1.8f * dpi);
    linea(2.5f, 2.5f, 7, 7, lx, ly);
    const D2D1_RECT_F rt = {lx + 18 * dpi, rc.top, rc.right - 14 * dpi, rc.bottom};
    if (query.empty()) scrivi(testi::t(L"Cerca un'app", L"Search for an app"), fmtTitolo, rt);
    else {
        pennello->SetColor(ink);
        scrivi(query, fmtTitolo, rt);
        // cursore dopo il testo
        const float lt = larghezzaTesto(query, fmtTitolo);
        pennello->SetColor(D2D1::ColorF(0.2f, 0.5f, 1.0f, 0.9f));
        dc->DrawLine({rt.left + lt + 2 * dpi, ly - 9 * dpi}, {rt.left + lt + 2 * dpi, ly + 9 * dpi}, pennello, 1.6f * dpi);
    }

    // griglia delle app, con le intestazioni di Fissate, Recenti e Tutte le app
    dc->PushAxisAlignedClip({0, lGrigliaTop() - 4 * dpi, LW, lGrigliaBottom()}, D2D1_ANTIALIAS_MODE_ALIASED);
    disegnaEtichette(ink);
    const float lato = 56 * dpi;
    for (int i = 0; i < (int)filtrate.size(); i++) {
        const auto r = lCella(i);
        if (r.bottom < lGrigliaTop() - lCellaH() || r.top > lGrigliaBottom() + lCellaH()) continue;
        const AppL& a = appDi(i);
        const bool presa = i == lPresaFissa && lTrascinoFissa;
        const bool sopra = i == lSopra && !presa, scelta = i == lSel && !query.empty() && lSelFile < 0;   // (con una riga dei file scelta, solo quella)
        const D2D1_RECT_F h = {r.left + 4 * dpi, r.top + 2 * dpi, r.right - 4 * dpi, r.bottom - 2 * dpi};
        if (sopra || scelta || presa) {
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, presa ? 0.20f : sopra ? 0.12f : 0.08f) : D2D1::ColorF(1, 1, 1, presa ? 0.75f : sopra ? 0.55f : 0.4f));
            dc->FillRoundedRectangle({h, 8 * dpi, 8 * dpi}, pennello);
            if (scelta || presa) { pennello->SetColor(D2D1::ColorF(0.2f, 0.5f, 1.0f, 0.85f)); dc->DrawRoundedRectangle({h, 8 * dpi, 8 * dpi}, pennello, presa ? 2.2f * dpi : 1.5f * dpi); }
        }
        if (i == lDropSopra) {
            // file sopra la tessera: riquadro pieno e bordo netto, si vede subito dove finira' il file
            pennello->SetColor(D2D1::ColorF(0.2f, 0.5f, 1.0f, 0.45f));
            dc->FillRoundedRectangle({h, 8 * dpi, 8 * dpi}, pennello);
            pennello->SetColor(D2D1::ColorF(0.2f, 0.5f, 1.0f, 1.0f));
            dc->DrawRoundedRectangle({h, 8 * dpi, 8 * dpi}, pennello, 3.0f * dpi);
        }
        const float cx = (r.left + r.right) / 2;
        const D2D1_RECT_F ri = {cx - lato / 2, r.top + 12 * dpi, cx + lato / 2, r.top + 12 * dpi + lato};
        if (a.extra) disegnaSimboloExtra(a.extra, ri, ink);
        else if (a.icona) dc->DrawBitmap(a.icona, ri, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else { pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.5f)); dc->FillRoundedRectangle({ri, lato * 0.22f, lato * 0.22f}, pennello); }
        pennello->SetColor(ink);
        scrivi(a.nome, fmtNome, {r.left + 6 * dpi, ri.bottom + 6 * dpi, r.right - 6 * dpi, ri.bottom + 24 * dpi});
    }
    if (filtrate.empty() && !tutteApp.empty()) { pennello->SetColor({ink.r, ink.g, ink.b, 0.5f}); scrivi(testi::t(L"Nessuna app trovata", L"No apps found"), fmtNome, {0, lGrigliaTop() + 40 * dpi, LW, lGrigliaTop() + 70 * dpi}); }
    dc->PopAxisAlignedClip();
    if (disegnaFileLauncher(scuro, ink)) anim = true;
    // barra di scorrimento sottile, solo se serve; col mouse sopra (o trascinandola) si allarga, come su macOS
    if (lScrollMax() > 0) {
        const D2D1_RECT_F b = lCursoreBarra();
        const bool larga = lSopraBarra || lTrascinoBarra;
        const float w = (larga ? 7.0f : 3.0f) * dpi, x1 = LW - 6 * dpi;
        pennello->SetColor({ink.r, ink.g, ink.b, larga ? 0.42f : 0.25f});
        dc->FillRoundedRectangle({{x1 - w, b.top, x1, b.bottom}, w / 2, w / 2}, pennello);
    }
    controllaGpu(dc->EndDraw());
    dc->SetTarget(bersaglio);
    lAnim = anim; lDirty = false;
    return true;
}

inline LRESULT CALLBACK Motore::procLauncher(HWND h, UINT m, WPARAM w, LPARAM l) {
    Motore* d = gIstanza();
    if (!d) return DefWindowProcW(h, m, w, l);
    const float x = (float)GET_X_LPARAM(l), y = (float)GET_Y_LPARAM(l);
    switch (m) {
        case WM_LBUTTONDOWN: {
            // barra di scorrimento: preso il cursore lo si trascina; un clic sul binario salta di una pagina
            const D2D1_RECT_F b = d->lRettBarra();
            if (d->lScrollMax() > 0 && x >= b.left && x < b.right && y >= b.top && y < b.bottom) {
                const D2D1_RECT_F c = d->lCursoreBarra();
                if (y < c.top || y >= c.bottom) {
                    const double pagina = (b.bottom - b.top) * 0.9;
                    d->lScrollObj = std::clamp(d->lScrollObj + (y < c.top ? -pagina : pagina), 0.0, d->lScrollMax()); d->lSelTastiera = false;
                } else {
                    d->lTrascinoBarra = true; d->lPresaY = y; d->lPresaScroll = d->lScroll; d->lSelTastiera = false;
                    d->nascondiSuggerito();
                    SetCapture(h);
                }
                d->lDirty = true;
                return 0;
            }
            // tessera fissata: si puo' trascinare per riordinare; se il mouse non si muove, al rilascio si apre
            const int i = d->lCellaIn(x, y);
            if (d->query.empty() && i >= 0 && i < d->nFisse) {
                d->lPresaFissa = i; d->lTrascinoFissa = false; d->lPresaFx = x; d->lPresaFy = y;
                d->nascondiSuggerito();
                SetCapture(h);
                d->lDirty = true;
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!d->lMouseDentro) { TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, h, 0}; TrackMouseEvent(&tm); d->lMouseDentro = true; }
            // tessera fissata presa: superata la soglia diventa un trascinamento. Si riordina sotto il mouse (la tessera
            // lasciata si sposta subito, come nello Start di Windows) e si salva al rilascio.
            if (d->lPresaFissa >= 0) {
                if (!d->lTrascinoFissa && (std::abs(x - d->lPresaFx) > 6 * d->dpi || std::abs(y - d->lPresaFy) > 6 * d->dpi))
                    d->lTrascinoFissa = true;
                if (d->lTrascinoFissa) {
                    const int s = d->lCellaIn(x, y);
                    if (s >= 0 && s < d->nFisse && s != d->lPresaFissa) d->spostaFissa(d->lPresaFissa, s);
                    d->lDirty = true;
                    return 0;
                }
            }
            if (d->lTrascinoBarra) {
                // la barra segue il mouse 1:1 (niente inseguimento: lScroll = lScrollObj)
                const double alt = d->lGrigliaBottom() - d->lGrigliaTop(), c = d->lCursoreBarra().bottom - d->lCursoreBarra().top;
                const double corsa = std::max(1.0, alt - c);
                d->lScrollObj = d->lScroll = std::clamp(d->lPresaScroll + (y - d->lPresaY) * d->lScrollMax() / corsa, 0.0, d->lScrollMax());
                d->lDirty = true;
                return 0;
            }
            {
                const D2D1_RECT_F b = d->lRettBarra();
                const bool sb = d->lScrollMax() > 0 && x >= b.left && x < b.right && y >= b.top && y < b.bottom;
                if (sb != d->lSopraBarra) { d->lSopraBarra = sb; d->lDirty = true; }
            }
            const int s = d->lCellaIn(x, y);
            if (s != d->lSopra) {
                d->lSopra = s; d->lDirty = true;
                // suggerimento col nome intero: solo dopo una sosta sulla stessa tessera (le etichette sono corte)
                d->nascondiSuggerito();
                if (s >= 0) SetTimer(h, TIMER_SUGG_L, 550, nullptr);
            }
            const int sf = d->lFileIn(x, y);
            if (sf != d->lSopraFile) { d->lSopraFile = sf; d->lDirty = true; }
            const D2D1_RECT_F re = d->rettEnergia();
            const bool e = x >= re.left && x < re.right && y >= re.top && y < re.bottom;
            if (e != d->lSopraEnergia) { d->lSopraEnergia = e; d->lDirty = true; }
            return 0;
        }
        case WM_MOUSELEAVE: d->lMouseDentro = false; d->lSopra = -1; d->lSopraFile = -1; d->lSopraEnergia = false; d->lSopraBarra = false; d->nascondiSuggerito(); d->lDirty = true; return 0;
        case WM_TIMER:
            if (w == TIMER_FILE_L) { KillTimer(h, TIMER_FILE_L); d->cercaFileLauncher(); return 0; }
            if (w == TIMER_SUGG_L) { KillTimer(h, TIMER_SUGG_L); d->mostraSuggerito(); return 0; }
            break;
        case WM_LBUTTONUP: {
            if (d->lTrascinoBarra) { d->lTrascinoBarra = false; ReleaseCapture(); d->lDirty = true; return 0; }
            // tessera fissata: un clic senza spostamento apre l'app; un trascinamento ha gia' riordinato e si salva qui
            if (d->lPresaFissa >= 0) {
                const int i = d->lPresaFissa;
                const bool trascinato = d->lTrascinoFissa;
                d->lPresaFissa = -1; d->lTrascinoFissa = false;
                ReleaseCapture();
                if (trascinato) d->salvaFisse();
                d->lSopra = i;
                d->lDirty = true;
                if (!trascinato) d->avviaApp(i);
                return 0;
            }
            { const D2D1_RECT_F b = d->lRettBarra(); if (d->lScrollMax() > 0 && x >= b.left && x < b.right && y >= b.top && y < b.bottom) return 0; }
            if (y > d->LH) { d->chiudiLauncher(); return 0; }   // clic sotto (durante l'animazione): chiude
            if (d->lSopraEnergia) { POINT p{(LONG)x, (LONG)y}; ClientToScreen(h, &p); d->menuEnergia(p); return 0; }
            const int i = d->lCellaIn(x, y);
            if (i >= 0) d->avviaApp(i);
            else { const int k = d->lFileIn(x, y); if (k >= 0) d->apriFile(k); }
            return 0;
        }
        case WM_RBUTTONUP: {   // il menu di Windows dell'app (amministratore, percorso, disinstalla...)
            const int i = d->lCellaIn(x, y);
            if (i >= 0) { POINT p{(LONG)x, (LONG)y}; ClientToScreen(h, &p); d->menuApp(i, p); }
            else { const int k = d->lFileIn(x, y); if (k >= 0) { POINT p{(LONG)x, (LONG)y}; ClientToScreen(h, &p); d->menuFile(k, p); } }
            return 0;
        }
        // sottomenu del menu di Windows ("Invia a", "Apri con"...): li disegna lui
        case WM_INITMENUPOPUP: case WM_DRAWITEM: case WM_MEASUREITEM: case WM_MENUCHAR:
            if (d->menuShell3) { LRESULT r = 0; if (SUCCEEDED(d->menuShell3->HandleMenuMsg2(m, w, l, &r))) return r; }
            else if (d->menuShell2) { if (SUCCEEDED(d->menuShell2->HandleMenuMsg(m, w, l))) return m == WM_INITMENUPOPUP ? 0 : TRUE; }
            break;
        case WM_MOUSEWHEEL:
            d->lSelTastiera = false;   // (la rotella ha la precedenza sulla scelta da tastiera)
            d->nascondiSuggerito();
            d->lScrollObj = std::clamp(d->lScrollObj - GET_WHEEL_DELTA_WPARAM(w) / (double)WHEEL_DELTA * d->lCellaH() * 0.9, 0.0, d->lScrollMax());
            d->lDirty = true; return 0;
        case WM_CHAR:
            if (w == 27) d->chiudiLauncher();
            // Invio: con una ricerca la prima trovata (o quella scelta con le frecce); senza, quella scelta. Una riga dei
            // file scelta con le frecce: quella. Nessuna app trovata: il primo file, se i risultati sono del testo
            // scritto (altrimenti la ricerca completa in Esplora file, non un file di un testo vecchio)
            else if (w == 13) {
                if (d->lSelFile >= 0) d->apriFile(d->lSelFile);
                else if (d->filtrate.empty() && !d->query.empty()) {
                    const int r = d->lFileRighe();
                    d->apriFile(r > 0 && d->lFileTesto == d->query ? 0 : r);
                }
                else d->avviaApp(!d->query.empty() || d->lSopra == d->lSel ? d->lSel : -1);
            }
            else if (w == 8) { if (!d->query.empty()) { d->query.pop_back(); d->filtra(); } }
            else if (w == 127 || (w == 8 && (GetKeyState(VK_CONTROL) & 0x8000))) {   // Ctrl+Backspace: via l'ultima parola
                while (!d->query.empty() && d->query.back() == L' ') d->query.pop_back();
                while (!d->query.empty() && d->query.back() != L' ') d->query.pop_back();
                d->filtra();
            }
            else if (w == 22) {   // Ctrl+V: incolla (solo la prima riga)
                if (OpenClipboard(h)) {
                    if (HANDLE g = GetClipboardData(CF_UNICODETEXT)) {
                        if (const wchar_t* t = (const wchar_t*)GlobalLock(g)) {
                            for (const wchar_t* c = t; *c && *c != L'\r' && *c != L'\n' && d->query.size() < 100; c++) if (*c >= 32) d->query += *c;
                            GlobalUnlock(g);
                        }
                    }
                    CloseClipboard();
                    d->filtra();
                }
            }
            else if (w >= 32) { d->query += (wchar_t)w; d->filtra(); }
            return 0;
        case WM_KEYDOWN: {
            // Frecce su e giu' fra griglia e file: dall'ultima riga di app (o senza app) la freccia giu' entra nei file;
            // nei file su e giu' scorrono le righe, fino a "Cerca in Esplora file"; su dalla prima torna alla griglia.
            // Gli altri tasti di spostamento riportano nella griglia
            {
                const int r = d->lFileRighe();
                if (r >= 0 && (w == VK_UP || w == VK_DOWN)) {
                    // (con righe di un testo vecchio si sceglie solo "Cerca in Esplora file": R20261119-195000-S2)
                    const bool validi = d->lFileTesto == d->query;
                    if (d->lSelFile >= 0) {
                        if (w == VK_DOWN) d->lSelFile = validi ? std::min(d->lSelFile + 1, r) : r;
                        else if (d->lSelFile > 0 && validi) d->lSelFile--;
                        else if (!d->filtrate.empty()) d->lSelFile = -1;
                        d->lDirty = true;
                        return 0;
                    }
                    if (w == VK_DOWN && (d->filtrate.empty() || d->lSel + 6 >= (int)d->filtrate.size())) { d->lSelFile = validi ? 0 : r; d->lDirty = true; return 0; }
                }
                if (d->lSelFile >= 0 && (w == VK_LEFT || w == VK_RIGHT || w == VK_PRIOR || w == VK_NEXT || w == VK_HOME || w == VK_END)) {
                    d->lSelFile = -1;
                    if (d->filtrate.empty()) return 0;
                }
            }
            int s = d->lSel;
            // pagine: tante righe quante se ne vedono
            const int righePagina = std::max(1, (int)((d->lGrigliaBottom() - d->lGrigliaTop()) / d->lCellaH()));
            if (w == VK_LEFT) s--; else if (w == VK_RIGHT) s++;
            else if (w == VK_UP || w == VK_DOWN) {
                // su e giu' per righe vere (le sezioni non sono lunghe sempre sei): stessa colonna, altrimenti la piu' vicina
                const int r0 = d->rigaDi(d->lSel), c0 = d->colonnaDi(d->lSel);
                const int nr = r0 + (w == VK_UP ? -1 : 1);
                int cand = -1;
                if (nr >= 0 && nr < (int)d->lRigheY.size()) {
                    cand = d->indiceCella(nr, c0);
                    for (int dc = 1; cand < 0 && dc < 6; dc++) {
                        cand = d->indiceCella(nr, c0 - dc);
                        if (cand < 0) cand = d->indiceCella(nr, c0 + dc);
                    }
                }
                if (cand >= 0) s = cand;
            }
            else if (w == VK_PRIOR) s -= 6 * righePagina; else if (w == VK_NEXT) s += 6 * righePagina;
            else if (w == VK_HOME) s = 0; else if (w == VK_END) s = (int)d->filtrate.size() - 1;
            else break;
            // senza ricerca la prima freccia mostra solo la scelta attuale; la scelta si vede come il passaggio del mouse
            if (d->query.empty() && d->lSopra != d->lSel) s = d->lSel;
            d->lSel = std::clamp(s, 0, std::max(0, (int)d->filtrate.size() - 1));
            if (d->query.empty() && !d->filtrate.empty()) d->lSopra = d->lSel;
            d->lSelTastiera = true; d->selezionaVisibile(); d->lDirty = true;
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) {
                // Appena aperto, il primo piano preso agganciandosi all'app di prima a volte torna a lei subito dopo
                // lo sgancio (come per la ricerca): non e' un clic altrove, si riprende una volta invece di chiudersi
                if (d->lAperto && !d->lChiusura && !d->lRipreso && adesso() - d->lT0 < 0.3 &&
                    d->primaDelLauncher && GetForegroundWindow() == d->primaDelLauncher) {
                    d->lRipreso = true;
                    d->scrivi("launcher: primo piano tornato all'app di prima, lo riprende");
                    PostMessageW(h, WM_APP + 3, 0, 0);
                    return 0;
                }
                // il fuoco va al dock perche' si e' cliccata l'icona App: la chiusura la fa quel clic (apriLauncher
                // fa da interruttore). Chiudendo qui, il clic subito dopo lo riaprirebbe
                if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) && d->mouseSuIconaApp()) return 0;
                d->chiudiLauncher();
            }
            return 0;
        case WM_APP + 3: if (d->lAperto && !d->lChiusura) prendiFuoco(h); return 0;
        case WM_CLOSE: d->chiudiLauncher(); return 0;   // Alt+F4: come Esc (la finestra non si distrugge, si riusa)
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace dock
