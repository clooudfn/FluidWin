// Centro di controllo di FluidWin: i pannelli in stile iOS (controllo, notifiche e calendario, widget, app in
// background) e le viste nella stessa finestra. Metodi di dock::Motore, dichiarati in dock.h (che include questo file).
#pragma once

namespace dock {

// ---- pannelli in stile iOS (al posto di quelli di Windows, che si agganciano alla barra e la fanno risalire) ----
// Tutte le viste del centro di controllo vivono in un'unica finestra (pannello / vetroPannello).

inline auto Motore::schedaFinestra(HWND h) const -> bool { return h && (h == pannello || h == vetroPannello); }

inline auto Motore::nessunaScheda() const -> bool { return pannelloTipo == P_NESSUNO; }

inline auto Motore::adesso() -> double {
    static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return (double)q.QuadPart; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart / f;
}

inline auto Motore::pannelloDaDisegnare() const -> bool {
    return pannelloTipo != P_NESSUNO && (pDirty || pAnimazione);
}

inline auto Motore::creaPannello(HINSTANCE inst) -> bool {
    leggiTaraturaLaboratorio();
    PWMAX = std::ceil(336 * dpi); PHMAX = std::ceil(760 * dpi);
    // La swap chain del pannello ospita solo i controlli (fino a LARGHEZZA_IMPOSTAZIONI = 780 o alla soglia del dock
    // unito + margine impostazioni): il vetro Liquid Glass usa la propria superficie separata su HWND vetro.
    const int maxLogico = (int)std::ceil(std::max({LARGHEZZA_IMPOSTAZIONI,
                                                   sogliaSplitDock + larghezzaExtraImpostazioni,
                                                   larghezzaIdealeCentro + larghezzaExtraImpostazioni}) * dpi);
    // (non limitata alla larghezza dello schermo dell'avvio: il dock puo' passare su uno schermo piu' largo con la
    // stessa scala, senza riavvio, e le impostazioni restavano strette; lo schermo corrente lo considera il
    // posizionamento, allineaPannelloAlDock. Revisione di Gemini 1.6, 29/11)
    larghezzaSuperficieCentro = (UINT)std::clamp(maxLogico, (int)PWMAX, (int)D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);
    WNDCLASSW wp{}; wp.lpfnWndProc = procPannello; wp.hInstance = inst; wp.lpszClassName = L"FluidWin.Pannello";
    wp.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wp);
    pannello = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wp.lpszClassName, L"FluidWin",
                               WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
    vetroPannello = creaVetro(inst);
    BOOL niente = TRUE; DwmSetWindowAttribute(pannello, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
    // ogni passo puo' fallire: false (niente centro), mai un puntatore nullo usato dopo (audit FW-AUDIT-004)
    IDXGIDevice* dd = nullptr; IDXGIAdapter* ad = nullptr; IDXGIFactory2* fab = nullptr;
    HRESULT hr = dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd);
    if (SUCCEEDED(hr)) hr = dd->GetAdapter(&ad);
    if (SUCCEEDED(hr)) hr = ad->GetParent(__uuidof(IDXGIFactory2), (void**)&fab);
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = larghezzaSuperficieCentro;
        sd.Height = (UINT)PHMAX; sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = fab->CreateSwapChainForComposition(dev, &sd, nullptr, &scP);
    }
    if (fab) fab->Release();
    if (ad) ad->Release();
    if (dd) dd->Release();
    if (FAILED(hr)) return false;
    if (FAILED(dcomp->CreateTargetForHwnd(pannello, TRUE, &targetP)) || FAILED(dcomp->CreateVisual(&visualP)) ||
        FAILED(dcomp->CreateEffectGroup(&effettoP))) return false;
    visualP->SetContent(scP);
    visualP->SetEffect(effettoP);   // dissolvenza in apertura e chiusura
    targetP->SetRoot(visualP); dcomp->Commit();
    IDXGISurface* sup = nullptr;
    if (FAILED(scP->GetBuffer(0, __uuidof(IDXGISurface), (void**)&sup)) || !sup) return false;
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    dc->CreateBitmapFromDxgiSurface(sup, &bp, &bersaglioP); sup->Release();
    return bersaglioP != nullptr;
}

inline auto Motore::apriPannello(int tipo) -> void {
    if (pDissolvi < 0) nascondiPannello();   // stava svanendo verso le impostazioni: si riapre da capo
    if (pannelloTipo == tipo && !pChiusura) {
        chiudiPannello(); return;
    }
    // si sta chiudendo: torna indietro dal punto in cui e' (prima ripartiva da zero, e per 0,3 s dopo la chiusura i
    // clic si ignoravano). Stessa curva dell'apertura, ripresa dalla stessa altezza
    if (pannelloTipo == tipo && pChiusura) {
        const double k = std::clamp(pK < 0 ? 0.0 : pK, 0.0, 1.0);
        const double esp = (centroDalDock && centroSeparato) ? 1.85 : 4.0;
        const double x = 1.0 - std::pow(1.0 - k, 1.0 / esp);
        pT0 = adesso() - x * durataAperturaCentro();
        pChiusura = false; pAnimazione = true; pDirty = true;
        SetForegroundWindow(pannello);
        ordinaPannello();
        return;
    }
    leggiTaraturaLaboratorio();   // (soglia della goccia e misure: valgono per ogni vista, vedi centroDalDock)
    if (tipo == P_CONTROLLO) sincronizzaControllo();
    pannelloTipo = tipo; pChiusura = false; pT0 = adesso(); pK = -1;
    aggiornaTimerBordo();
    dirty = true;   // il dock risale subito con il pannello (aperto anche dal notch o da Win+N: senza, aspettava il suo timer)
    pSopra = pPremuto = -1; evidP.clear(); trascinaVolume = false; pMouseDentro = false;
    PW = PWMAX;
    // ogni vista aperta da fuori (notifiche dalla data del dock o dal notch, Win+N, pannelli dell'isola) nasce dal vetro
    // del dock come il centro di controllo: unita col dock corto, a goccia col dock lungo. Prima solo il centro di
    // controllo; le altre avevano un vetro loro che cresceva dall'icona, e la stessa vista aveva due aspetti diversi a
    // seconda che ci si arrivasse dal centro o dalla data (richiesta dell'utente, 1.5.0)
    centroDalDock = vetro && !IsRectEmpty(&baseVetroCentro);
    centroSeparato = centroDalDock && (lunghezzaBaseDock() > sogliaSplitDock * dpi);
    // spazio vero accanto all'icona del centro di controllo (schermi bassi, scala al 150%: 1080 px sono 720 punti):
    // nessuna vista lo supera. Il pannello sta dal lato interno del dock: sopra l'icona (dock in basso), sotto (in alto),
    // alla sua destra o alla sua sinistra (ai lati, col fondo all'altezza del fondo dell'icona)
    const RECT ic = aSchermo(tipo == P_AI ? rettAI() : tipo == P_WPLUGIN ? rettWPlugin(wplugIdAperto) : rettCentro());
    const int stacco = (int)std::round(PAD + 10 * dpi);
    const int staccoSplit = (int)std::lround(staccoCentroSeparato * dpi);
    int y1 = ic.top - stacco;   // (bordo in basso del pannello; col dock in alto e' quello in alto)
    if (centroDalDock && centroSeparato && !verticale()) {
        y1 = (lato == 1) ? (int)(baseVetroCentro.bottom + staccoSplit) : (int)(baseVetroCentro.top - staccoSplit);
    } else if (lato == 1) y1 = ic.bottom + stacco;
    else if (verticale()) y1 = std::min((int)ic.bottom + (int)PAD, (int)schermo.bottom - 8);
    phDisponibile = std::max(200 * dpi, (float)(lato == 1 ? schermo.bottom - y1 : y1 - schermo.top) - 12 * dpi);
    // Dock ai lati (vedi scalaLato): nella modalita' corta unita il centro di controllo nasce dal vetro del dock e lo riempie;
    // nella modalita' lunga separata (centroSeparato) mantiene invece le sue proporzioni compatte ideali e si stacca a goccia!
    scalaLato = 1;
    if (centroDalDock && verticale()) {
        if (centroSeparato) {
            const float spazioX = float(lato == 2 ? schermo.right - (baseVetroCentro.right + staccoSplit)
                                                  : (baseVetroCentro.left - staccoSplit) - schermo.left) - 8 * dpi;
            PW = std::min(std::max(PWMAX, std::round(larghezzaIdealeCentro * dpi)),
                          std::max(PWMAX, std::min(spazioX, float(larghezzaSuperficieCentro))));
        } else {
            const float naturale = std::max(1.0f, altezzaControllo());
            const float vetroH = std::min({float(baseVetroCentro.bottom - baseVetroCentro.top), altezzaMassimaP(), PHMAX});
            const float spazioX = float(lato == 2 ? schermo.right - (ic.right + stacco) : (ic.left - stacco) - schermo.left) - 8 * dpi;
            const float largMax = std::min(spazioX, float(larghezzaSuperficieCentro));
            scalaLato = std::clamp(std::min(vetroH / naturale, largMax / PWMAX), 1.0f, SCALA_LATO_MAX);
            PW = std::round(PWMAX * scalaLato);
        }
    } else if (centroDalDock && centroSeparato) {
        PW = std::min(float(larghezzaSuperficieCentro), std::max(PWMAX, std::round(larghezzaIdealeCentro * dpi)));
    }
    preparaVista(tipo);
    PH = altezzaVista(tipo);
    phVis = PH; phVel = 0; tVista = -1; vistaPrima = P_NESSUNO; pRipreso = false; pFuocoAvuto = false;
    // in basso e in alto: allineato al bordo destro dell'icona (dentro lo schermo); ai lati: accanto al dock
    // (schermo piu' stretto del pannello: i due limiti si invertirebbero, e std::clamp con lo > hi non e' definito, S15)
    const int xMin = (int)schermo.left + (int)PW + 8, xMax = std::max(xMin, (int)schermo.right - 8);
    int x1 = std::clamp((int)ic.right + (int)std::round(PAD), xMin, xMax);
    if (centroDalDock && centroSeparato && !verticale()) {
        const LONG cx = (baseVetroCentro.left + baseVetroCentro.right + (LONG)PW) / 2;
        x1 = (int)std::clamp(cx, (LONG)xMin, (LONG)xMax);
    } else if (lato == 2) {
        x1 = (centroDalDock && centroSeparato ? (int)baseVetroCentro.right + staccoSplit : (int)ic.right + stacco) + (int)PW;
    } else if (lato == 3) {
        x1 = (centroDalDock && centroSeparato ? (int)baseVetroCentro.left - staccoSplit : (int)ic.left - stacco);
    }
    rettPannello = lato == 1 ? RECT{x1 - (int)PW, y1, x1, y1 + (int)PH} : RECT{x1 - (int)PW, y1 - (int)PH, x1, y1};
    if (centroDalDock) {
        if (verticale()) {
            LONG top = (baseVetroCentro.top + baseVetroCentro.bottom - LONG(PH))/2;
            top = std::clamp(top, schermo.top + 8, std::max(schermo.top + 8, schermo.bottom - LONG(PH) - 8));
            OffsetRect(&rettPannello, 0, top - rettPannello.top);
        } else if (!centroSeparato) {
            allineaPannelloAlDock();
        }
        if (vetroComposto) {
            // Fotografa la porzione di schermo dietro al dock, al futuro Centro e all'eventuale salita/allargamento
            // delle Impostazioni PRIMA che il pannello compaia, cosi' la legge di Snell rifrange sempre i pixel veri!
            RECT areaCattura{};
            UnionRect(&areaCattura, &baseVetroCentro, &rettPannello);
            const LONG extraW = std::lround(260.0f * dpi);
            const LONG extraH = std::lround(260.0f * dpi);
            InflateRect(&areaCattura, extraW, extraH);
            IntersectRect(&areaCattura, &areaCattura, &schermo);
            // Da escludere non solo il fondo del dock ma tutta la fascia delle sue icone: col mouse sul dock quelle
            // ingrandite dalla lente e l'etichetta sporgono oltre il fondo, e la riga "pulita" copiata al loro posto
            // passava dentro un'icona, spalmata poi su tutta la sagoma (fascia 1301-1384 contro un fondo da 1384, misurato;
            // revisione di Gemini 1.4b, 29/11). Lungo il dock: meta' fascia, quanto sporge al massimo un'icona ingrandita
            RECT escludi = baseVetroCentro, ri{};
            if (icone && GetWindowRect(icone, &ri)) {
                const LONG fascia = verticale() ? ri.right - ri.left : ri.bottom - ri.top;
                switch (lato) {
                    case 1:  escludi.bottom = std::max(escludi.bottom, ri.bottom); break;
                    case 2:  escludi.right = std::max(escludi.right, ri.right); break;
                    case 3:  escludi.left = std::min(escludi.left, ri.left); break;
                    default: escludi.top = std::min(escludi.top, ri.top);
                }
                if (verticale()) InflateRect(&escludi, 0, fascia / 2); else InflateRect(&escludi, fascia / 2, 0);
            }
            sfondoDock.catturaSfondoLente(areaCattura, escludi);
        }
    }
    posizionaPannello(0);
    ShowWindow(vetroPannello, centroDalDock ? SW_HIDE : SW_SHOWNOACTIVATE);
    ShowWindow(pannello, SW_SHOW);
    if (registro) { char b[120]; snprintf(b, 120, "pannello %d aperto: visibile %d, rett %ld,%ld-%ld,%ld", tipo, (int)IsWindowVisible(pannello), rettPannello.left, rettPannello.top, rettPannello.right, rettPannello.bottom); scrivi(b); }
    prendiFuoco(pannello);   // (come il launcher: senza il primo piano il controllo di sicurezza lo richiudeva dopo 0,6 s)
    ordinaPannello();
    pT0 = adesso();
    pDirty = true;
}

// i dati che servono a una vista, letti quando ci si entra
inline auto Motore::preparaVista(int tipo) -> void {
    if (tipo == P_SFONDO) leggiAppSfondo();   // l'elenco nuovo arriva dal thread e l'altezza si adatta
    else if (tipo == P_WIDGET) {   // (la ricerca della citta' lasciata aperta non si ritrova riaprendo)
        widD.aggiorna(); wid = widD.copia();
        wCitta = false; wK = 0; wUnitaPos = -1; wTesto.clear(); wCercato.clear(); wLuoghi.clear(); wStato = widget::R_VUOTA; wSel = 0;
    }
    else if (tipo == P_NOTIFICHE) chiediNotifiche();   // si apre subito con l'ultimo elenco, il nuovo arriva dal thread
    else if (tipo == P_CONTROLLO) sincronizzaControllo();
    else if (tipo == P_MIXER) mix.leggi();
    else if (tipo == P_APPUNTI) versioneAppunti = appunti::Cronologia::io().versione;
    else if (tipo == P_WIFI) { wlan.avvia(); wlan.cerca(); wlCercataT = adesso(); copiaWifi(); }   // (il thread parte alla prima apertura)
    else if (tipo == P_BLUETOOTH) { btLettoT = adesso(); btValido = bt::leggi(btDisp); }
    else if (tipo == P_AI) { aiStato = aiMon.copia(); aiVer = aiMon.versione.load(); aiLetto = true; aiScroll = 0; dirty = true; }
    else if (tipo == P_WPLUGIN) { wplugStato = wplugMon.copia(); wplugVer = wplugMon.versione.load(); wplugScroll = 0; dirty = true; }
}

// altezza di tutta la vista (con la testata per quelle interne), mai oltre lo spazio sopra il dock
inline auto Motore::altezzaVista(int tipo) const -> float {
    const float testa = std::round(TESTA * dpi);
    float h;
    if (tipo == P_SFONDO) h = altezzaSfondo() + testa;
    else if (tipo == P_WIDGET) h = std::round(560 * dpi) + testa;
    else if (tipo == P_NOTIFICHE) h = altezzaNotifiche() + testa;
    else if (tipo == P_MIXER) h = altezzaMixer() + testa;
    else if (tipo == P_APPUNTI) h = altezzaAppunti() + testa;
    else if (tipo == P_WIFI) h = altezzaWifi() + testa;
    else if (tipo == P_BLUETOOTH) h = altezzaBluetooth() + testa;
    else if (tipo == P_AI) h = altezzaAI();
    else if (tipo == P_WPLUGIN) h = altezzaWPlugin();
    else h = altezzaControllo();
    h = std::min(h, altezzaMassimaP());
    // dock ai lati (solo modalita' corta unita): ogni vista prende tutta l'altezza del vetro del dock (il centro di controllo,
    // ingrandito di scalaLato, la riempie; le altre si allungano). Nella modalita' separata (centroSeparato) mantiene le sue proporzioni!
    if (centroDalDock && !centroSeparato && verticale()) {
        if (tipo == P_CONTROLLO) h = std::round(altezzaControllo() * scalaLato);
        const float vetroH = std::min({float(baseVetroCentro.bottom - baseVetroCentro.top), altezzaMassimaP(), PHMAX});
        h = std::min(std::max(h, vetroH), PHMAX);
    }
    return h;
}

// Passa a un'altra vista dentro la stessa finestra. origine: il punto da cui nasce (quello toccato), in coordinate
// del pannello. Verso il centro di controllo e' un ritorno: il cerchio si richiude verso il pulsante di partenza
inline auto Motore::cambiaVista(int tipo, D2D1_POINT_2F origine) -> void {
    if (pannelloTipo == P_NESSUNO || pChiusura || tipo == pannelloTipo) return;
    vistaPrima = pannelloTipo; phPrima = PH;
    vistaAvanti = tipo != P_CONTROLLO && tipo != P_AI && tipo != P_WPLUGIN;
    if (vistaAvanti) origineVista = origineRitorno = origine;
    preparaVista(tipo);
    pannelloTipo = tipo;
    PH = altezzaVista(tipo);
    tVista = adesso();
    if (trascinaVolume || trascinaLum || trascinaMixer >= 0) { trascinaVolume = trascinaLum = false; trascinaMixer = -1; ReleaseCapture(); }
    pSopra = pPremuto = -1; evidP.clear();
    pAnimazione = true; pDirty = true;
}

inline auto Motore::tornaIndietro() -> void { if (pannelloTipo != P_CONTROLLO && pannelloTipo != P_AI && pannelloTipo != P_WPLUGIN && pannelloTipo != P_NESSUNO) cambiaVista(P_CONTROLLO, origineRitorno); }

inline auto Motore::inTransizione() const -> bool { return tVista >= 0; }

// ordine delle finestre: il contenuto del pannello davanti, subito sotto il suo vetro
inline auto Motore::ordinaPannello() -> void {
    const UINT f = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    if (pannello) SetWindowPos(pannello, HWND_TOPMOST, 0, 0, 0, 0, f);
    if (vetroPannello && pannello) SetWindowPos(vetroPannello, pannello, 0, 0, 0, 0, f);
}

inline auto Motore::chiudiTutte() -> void { chiudiPannello(); }

inline auto Motore::nascondiSchede() -> void { nascondiPannello(); }

// verso le impostazioni di FluidWin: il vetro lo prende subito la loro finestra (cresce da questo rettangolo), il
// contenuto svanisce sul posto sopra di lei. Niente rimpicciolimento verso l'icona: sembrerebbe chiudersi e basta
inline auto Motore::cediPannello() -> void {
    if (pannelloTipo == P_NESSUNO || pChiusura || pDissolvi < 0) return;
    if (trascinaVolume || trascinaLum || trascinaMixer >= 0) { trascinaVolume = trascinaLum = false; trascinaMixer = -1; ReleaseCapture(); }
    pDissolvi = -1; pDissT0 = adesso(); pAnimazione = true; pDirty = true;
    ShowWindow(vetroPannello, SW_HIDE);
    scrivi("centro di controllo: passa alle impostazioni");
}

// ritorno dalle impostazioni: il centro di controllo si riapre gia' grande dove le impostazioni sono rientrate, il
// vetro subito (prende il posto del loro) e il contenuto in dissolvenza
inline auto Motore::riapriControllo() -> void {
    if (pannelloTipo != P_NESSUNO) nascondiPannello();   // (aperto nel frattempo, o ancora in dissolvenza)
    apriPannello(P_CONTROLLO);
    if (pannelloTipo != P_CONTROLLO) return;
    pT0 = adesso() - 1; pK = 1;   // apertura gia' finita
    pDissolvi = 1; pDissT0 = adesso(); pOpContenuto = 0; pAnimazione = true; pDirty = true;
    posizionaPannello(1);
    scrivi("centro di controllo: ritorno dalle impostazioni");
}

inline auto Motore::chiudiPannello() -> void {
    if (pannelloTipo == P_NESSUNO || pChiusura || pDissolvi < 0) return;   // (verso le impostazioni: svanisce da solo)
    // chiuso mentre si apriva: la chiusura parte dall'altezza a cui e' arrivato, con la stessa velocita' simmetrica dell'apertura
    const double k = std::clamp(pK < 0 ? 0.0 : pK, 0.0, 1.0);
    double xIniz = std::sqrt(1.0 - k);
    if (centroDalDock) {
        const double esp = centroSeparato ? 1.85 : 4.0;
        xIniz = std::pow(1.0 - k, 1.0 / esp);
    }
    pChiusura = true; pT0 = adesso() - xIniz * durataChiusuraCentro(); pDirty = true;
    if (trascinaVolume || trascinaLum || trascinaMixer >= 0) { trascinaVolume = trascinaLum = false; trascinaMixer = -1; ReleaseCapture(); }
}

// alto quanto serve; se sopra l'isola non c'e' tanto spazio, la versione compatta (vedi disegnaControllo)
inline auto Motore::controlloCompatto() const -> bool {
#ifdef PROVA_COMPATTO
    return true;
#endif
    return std::round(controlloNormale.altezza(righeControllo()) * dpi) > altezzaMassimaP(); }
// luminosita' e batteria: una riga in piu' solo se il monitor si regola e se c'e' una batteria. Le conta anche
// controlloCompatto. Su uno schermo cosi' basso che nemmeno la versione compatta ci sta con tutte e due (720p al
// 125%) la luminosita' lascia il posto alla batteria: sul portatile la si regola anche coi tasti
inline auto Motore::rigaBatteria() const -> bool { return sensori::Sensori::io().batteria >= 0; }
inline auto Motore::rigaLuminosita() const -> bool {
    if (sis.luminosita < 0) return false;
    return !rigaBatteria() || std::round(controlloStretto.altezza(2) * dpi) <= altezzaMassimaP();
}
inline auto Motore::righeControllo() const -> int { return (rigaLuminosita() ? 1 : 0) + (rigaBatteria() ? 1 : 0); }
inline auto Motore::altezzaControllo() const -> float {
    const int righe = righeControllo();
    if (!controlloCompatto()) return std::round(controlloNormale.altezza(righe) * dpi);
    return std::round(controlloStretto.altezza(righe) * dpi);
}

inline auto Motore::nascondiPannello() -> void {
    extraImpostazioni = velocitaExtraImpostazioni = 0;
    salitaImpostazioni = velocitaSalitaImpostazioni = 0;
    extraImpostazioniObiettivo = salitaImpostazioniObiettivo = 0;
    if (paginaImpostazioni) {
        paginaImpostazioni = false;
        if (staccaPaginaImpostazioni) staccaPaginaImpostazioni();
    }
    if (centroDalDock) {
        centroDalDock = false; centroSeparato = false; aperturaVetroCentro = 0;
        sfondoDock.svuotaSfondoLente();
        applicaVetroCentro();
    }
    if (pannello) ShowWindow(pannello, SW_HIDE);
    if (vetroPannello) ShowWindow(vetroPannello, SW_HIDE);
    if (pannelloTipo != P_NESSUNO) { pannelloChiuso = pannelloTipo; pChiusoT = adesso(); }
    if (registro && pannelloTipo != P_NESSUNO) { char b[80]; snprintf(b, 80, "pannello %d nascosto%s", pannelloTipo, pChiusura ? " (fine chiusura)" : ""); scrivi(b); }
    pannelloTipo = P_NESSUNO; pChiusura = false; pAnimazione = false; pDirty = false;
    aggiornaTimerBordo();
    pDissolvi = 0; pOpContenuto = 1;
    dirty = true;   // pannello chiuso: il dock puo' tornare giu' (se deve)
    phVis = 0; phVel = 0; tVista = -1; vistaPrima = P_NESSUNO;
}

// k = 0..1 (apertura). Il centro di controllo nasce piccolo sopra la sua pillola e cresce (senza piegarsi), le
// notifiche entrano da destra. Da carta dietro: un po' piu' piccola e spostata a sinistra (se ne vede il bordo);
// mentre torna davanti gira larga da sinistra. Il vetro copre esattamente il contenuto trasformato.
inline auto Motore::allineaPannelloAlDock() -> void {
    if (IsRectEmpty(&baseVetroCentro)) return;
    const RECT prima = rettPannello;
    const LONG sinistra = std::max(schermo.left, baseVetroCentro.left);
    const LONG destra = std::min(schermo.right, baseVetroCentro.right);
    const LONG massimo = std::min(LONG(larghezzaSuperficieCentro), schermo.right - schermo.left - 16);
    LONG larghezza = 0;
    if (centroSeparato) {
        // Dock lungo: il Centro prende una misura compatta, e aprendo le Impostazioni si allarga e sale verso l'alto!
        const float baseIdeale = std::max((float)PWMAX, std::round(larghezzaIdealeCentro * dpi));
        larghezza = std::min(massimo, LONG(std::lround(baseIdeale + extraImpostazioni)));
        const int staccoSplit = (int)std::lround(staccoCentroSeparato * dpi + salitaImpostazioni);
        const LONG altoAtt = rettPannello.bottom - rettPannello.top;
        if (lato == 1) {
            rettPannello.top = std::min(schermo.bottom - 8 - altoAtt, baseVetroCentro.bottom + staccoSplit);
            rettPannello.bottom = rettPannello.top + altoAtt;
        } else {
            rettPannello.bottom = std::max(schermo.top + 8 + altoAtt, baseVetroCentro.top - staccoSplit);
            rettPannello.top = rettPannello.bottom - altoAtt;
        }
    } else {
        larghezza = std::min(massimo, std::max(destra - sinistra, (LONG)PWMAX) + LONG(std::lround(extraImpostazioni)));
    }
    const LONG x = std::clamp(sinistra + (destra - sinistra - larghezza) / 2,
                              schermo.left + 8, std::max(schermo.left + 8, schermo.right - larghezza - 8));
    rettPannello.left = x;
    rettPannello.right = x + larghezza;
    metaVetroCentro = rettPannello;
    PW = float(larghezza);
    if (!EqualRect(&prima, &rettPannello)) pDirty = true;
}

inline auto Motore::posizionaPannello(double k) -> void {
    if (centroDalDock) {
        if (!verticale()) allineaPannelloAlDock();
        else {
            const float baseW = centroSeparato ? std::max((float)PWMAX, std::round(larghezzaIdealeCentro * dpi))
                                               : std::round(PWMAX * scalaLato);
            LONG w = std::min(LONG(larghezzaSuperficieCentro), LONG(baseW + std::round(extraImpostazioni)));
            const int staccoSplit = (int)std::lround(staccoCentroSeparato * dpi + salitaImpostazioni);
            if (lato == 2) {
                if (centroSeparato) rettPannello.left = baseVetroCentro.right + staccoSplit;
                rettPannello.right = std::min(schermo.right - 8, rettPannello.left + w);
            } else {
                if (centroSeparato) rettPannello.right = baseVetroCentro.left - staccoSplit;
                rettPannello.left = std::max(schermo.left + 8, rettPannello.right - w);
            }
            if (centroSeparato) {
                const LONG altoAtt = rettPannello.bottom - rettPannello.top;
                LONG top = (baseVetroCentro.top + baseVetroCentro.bottom - altoAtt) / 2;
                top = std::clamp(top, schermo.top + 8, std::max(schermo.top + 8, schermo.bottom - altoAtt - 8));
                rettPannello.top = top;
                rettPannello.bottom = top + altoAtt;
            }
            PW = float(rettPannello.right - rettPannello.left);
        }
        const RECT& r = rettPannello;
        metaVetroCentro = r;
        aperturaVetroCentro = k;
        applicaVetroCentro();
        SetWindowPos(pannello, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        // Opacita' del contenuto:
        // - Modalita' separata in 6 passaggi: invisibile nei passaggi 1..3 (k <= 0.42), inizia a intravedersi nel passaggio 4
        //   (0.42..0.75, clessidra attaccata) fino al ~52%, e raggiunge il 100% nei passaggi 5..6 (goccia e separazione).
        // - Modalita' corta unita: entra quando il vetro li ha raggiunti (k >= 0.64).
        float opIngresso = 0.0f;
        if (centroSeparato) {
            if (k > 0.42 && k < 0.75) {
                const float t4 = float((k - 0.42) / (0.75 - 0.42));
                opIngresso = 0.52f * (t4 * t4 * (3.0f - 2.0f * t4));
            } else if (k >= 0.75) {
                const float t5 = float(std::clamp((k - 0.75) / 0.21, 0.0, 1.0));
                opIngresso = 0.52f + 0.48f * (t5 * t5 * (3.0f - 2.0f * t5));
            }
        } else {
            const float u = float(std::clamp((k - 0.64) / 0.36, 0.0, 1.0));
            opIngresso = u * u * (3.0f - 2.0f * u);
        }
        effettoP->SetOpacity(opIngresso * pOpContenuto);
        if (vetroComposto && sfondoDock.modalitaLiquidaAttiva()) {
            const D2D1_RECT_F bolla = vetroliquido::rettangoloBolla(ultimeCostantiLiquide);
            const float ox = float(origineScenaLiquida.x - r.left);
            const float oy = float(origineScenaLiquida.y - r.top);
            const D2D1_RECT_F bPann = {bolla.left + ox, bolla.top + oy, bolla.right + ox, bolla.bottom + oy};
            if (centroSeparato && k < 0.995) {
                // Il contenuto sale e si scala dolcemente insieme al cuore della bolla superiore (niente teste tagliate nella fase 4!)
                const float pw = std::max(1.0f, float(r.right - r.left));
                const float ph = std::max(1.0f, float(r.bottom - r.top));
                const float bw = std::max(1.0f, bPann.right - bPann.left);
                const float bh = std::max(1.0f, bPann.bottom - bPann.top);
                const float sc = std::clamp(std::min(bw / pw, bh / ph), 0.82f, 1.0f);
                const float cxB = (bPann.left + bPann.right) * 0.5f;
                const float cyB = (bPann.top + bPann.bottom) * 0.5f;
                visualP->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, {pw * 0.5f, ph * 0.5f}) *
                                      D2D1::Matrix3x2F::Translation(cxB - pw * 0.5f, cyB - ph * 0.5f));
            } else {
                visualP->SetTransform(D2D1::Matrix3x2F::Identity());
            }
            const float rientro = (k < 0.98) ? 2.0f * dpi : 0.0f;
            visualP->SetClip(D2D1::RectF(std::max(0.0f, bPann.left + rientro),
                                         std::max(0.0f, bPann.top + rientro),
                                         std::max(0.0f, bPann.right - rientro),
                                         std::max(0.0f, bPann.bottom - rientro)));
        } else {
            visualP->SetTransform(D2D1::Matrix3x2F::Identity());
            visualP->SetClip(D2D1::RectF(float(std::max(0L,rettVetro.left-r.left)), float(std::max(0L,rettVetro.top-r.top)),
                                         float(std::max(0L,rettVetro.right-r.left)), float(std::max(0L,rettVetro.bottom-r.top))));
        }
        dcomp->Commit();
        return;
    }
    const RECT& r = rettPannello;
    visualP->SetClip(static_cast<IDCompositionClip*>(nullptr));
    const float pw = (float)(r.right - r.left), ph = (float)(r.bottom - r.top);
    D2D1::Matrix3x2F m = D2D1::Matrix3x2F::Identity();
    const double alfa = std::min(1.0, k * 2.2);
    {   // nasce piccolo accanto all'icona del centro di controllo nel dock e cresce (senza piegarsi), dal bordo verso il dock
        const float s = (float)(0.10 + 0.90 * k);
        const RECT ic = aSchermo(pannelloTipo == P_AI ? rettAI() : pannelloTipo == P_WPLUGIN ? rettWPlugin(wplugIdAperto) : rettCentro());
        const float ax = std::clamp((ic.left + ic.right) / 2.0f - (float)r.left, 0.0f, pw), ay = std::clamp((ic.top + ic.bottom) / 2.0f - (float)r.top, 0.0f, ph);
        const D2D1_POINT_2F p = lato == 1 ? D2D1_POINT_2F{ax, 0} : lato == 2 ? D2D1_POINT_2F{0, ay} : lato == 3 ? D2D1_POINT_2F{pw, ay} : D2D1_POINT_2F{ax, ph};
        m = D2D1::Matrix3x2F::Scale(s, s, p);
    }
    SetWindowPos(pannello, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOZORDER);
    visualP->SetTransform(m);
    const D2D1_POINT_2F a = m.TransformPoint({0, 0}), b = m.TransformPoint({pw, ph});
    SetWindowPos(vetroPannello, nullptr, r.left + (int)std::lround(a.x), r.top + (int)std::lround(a.y),
                 std::max(1, (int)std::lround(b.x - a.x)), std::max(1, (int)std::lround(b.y - a.y)), SWP_NOACTIVATE | SWP_NOZORDER);
    SetLayeredWindowAttributes(vetroPannello, 0, (BYTE)std::lround(std::clamp(alfa, 0.0, 1.0) * 255), LWA_ALPHA);
    effettoP->SetOpacity((float)std::clamp(alfa, 0.0, 1.0) * pOpContenuto);   // (pOpContenuto: vedi cediPannello)
    dcomp->Commit();
}

// restituisce false se il pannello si e' appena chiuso (niente da presentare)
inline auto Motore::renderPannello() -> bool {
    const double ora = adesso();
    double k;
    if (pDissolvi != 0) {   // passaggio alle impostazioni o ritorno: fermo e grande, cambia solo il contenuto
        const double x = std::clamp((ora - pDissT0) / 0.15, 0.0, 1.0);
        pOpContenuto = (float)(pDissolvi > 0 ? 1 - std::pow(1 - x, 3) : 1 - x);
        k = 1; pAnimazione = x < 1;
        if (x >= 1 && pDissolvi < 0) { nascondiPannello(); return false; }
        if (x >= 1) pDissolvi = 0;
    } else if (!pChiusura) {
        // (niente rimbalzo oltre 1: il contenuto uscirebbe dalla sua finestra e verrebbe tagliato)
        const double x = std::clamp((ora - pT0) / durataAperturaCentro(), 0.0, 1.0);
        const double esp = (centroDalDock && centroSeparato) ? 1.85 : 4.0;
        k = 1.0 - std::pow(1.0 - x, esp);
        pAnimazione = x < 1;
    } else {
        const double x = std::clamp((ora - pT0) / durataChiusuraCentro(), 0.0, 1.0);
        if (centroDalDock) {
            const double esp = centroSeparato ? 1.85 : 4.0;
            k = 1.0 - std::pow(x, esp);   // esatto film all'incontrario con la stessa velocita' dell'apertura!
        } else {
            k = 1.0 - x * x;
        }
        pAnimazione = x < 1;
        if (x >= 1) { nascondiPannello(); return false; }
    }
    // altezza: va verso quella della vista con una molla appena morbida (il bordo dal lato del dock resta fermo)
    if (phVis <= 0) phVis = PH;
    if (molla(phVis, phVel, PH, 210, 0.86, 0.3)) pAnimazione = true;
    const LONG alto = (LONG)std::lround(phVis);
    if (rettPannello.bottom - rettPannello.top != alto) {   // (col dock in alto resta fermo il bordo in alto, sotto il dock)
        if (lato == 1) rettPannello.bottom = rettPannello.top + alto; else rettPannello.top = rettPannello.bottom - alto;
    }
    if (centroDalDock) {
        if (molla(extraImpostazioni, velocitaExtraImpostazioni,
                  paginaImpostazioni ? extraImpostazioniObiettivo : 0.0, 220, 0.96, 0.1)) pAnimazione = true;
        if (molla(salitaImpostazioni, velocitaSalitaImpostazioni,
                  (paginaImpostazioni && centroSeparato) ? salitaImpostazioniObiettivo : 0.0, 210, 0.96, 0.1)) pAnimazione = true;
    }
    posizionaPannello(k); pK = k;
    if (paginaImpostazioni && adattaPaginaImpostazioni) adattaPaginaImpostazioni();

    // cambio di vista in corso: 0..1
    double e = 1;
    if (tVista >= 0) {
        const double x = std::clamp((ora - tVista) / DURATA_VISTA, 0.0, 1.0);
        e = 1 - std::pow(1 - x, 3);
        if (x >= 1) { tVista = -1; vistaPrima = P_NESSUNO; } else pAnimazione = true;
    }

    // Nel vetro del dock: chiaro o scuro come il vetro (vetroScuro: anche col colore del dock scelto a mano), sfumando al
    // cambio di tema; col vetro suo (aperto da fuori): come il tema, che e' quello del suo vetro di Windows
    const double kv = centroDalDock ? kScuroVetro() : (temaScuro() ? 1.0 : 0.0);
    const bool scuro = kv > 0.5;
    auto inchiostro = [](bool s) { return s ? D2D1::ColorF(1, 1, 1, 0.92f) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.88f); };
    const D2D1_COLOR_F ink = inchiostro(scuro);
    if (kv > 0 && kv < 1) pAnimazione = true;
    dc->SetTarget(bersaglioP);
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    const float hv = (float)phVis;
    if (!centroDalDock) disegnaFondo({0.5f, 0.5f, PW - 0.5f, hv - 0.5f}, scuro);
    elementi.clear();
    dc->PushAxisAlignedClip({0, 0, PW, hv}, D2D1_ANTIALIAS_MODE_ALIASED);
    if (paginaImpostazioni && dipingiImpostazioni) {
        const float u = extraImpostazioniObiettivo > 1 ? std::clamp(float(extraImpostazioni) / extraImpostazioniObiettivo, 0.f, 1.f) : 1.f;
        const float opImp = std::clamp((u - 0.12f) / 0.88f, 0.0f, 1.0f);
        if (opImp > 0.005f) {
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                          D2D1::IdentityMatrix(), opImp * opImp * (3.0f - 2.0f * opImp)), nullptr);
            dipingiImpostazioni(dc, pennello, coloreAuto ? scuro : fondoScuro);
            dc->PopLayer();
        }
    }
    else if (tVista < 0 && kv > 0 && kv < 1) {
        // cambio di tema: la vista coi colori di prima sfuma in quella coi colori nuovi, insieme al vetro (prima un taglio
        // netto). Gli elementi cliccabili si aggiungono due volte, uguali: per 0,35 s non cambia niente
        const float s = (float)(kv * kv * (3 - 2 * kv));
        for (int i = 0; i < 2; i++) {
            const float a = i ? s : 1 - s;
            if (a < 0.01f) continue;
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), nullptr);
            disegnaVista(pannelloTipo, PH, i == 1, inchiostro(i == 1), D2D1::Matrix3x2F::Identity());
            dc->PopLayer();
        }
    }
    else if (tVista < 0) disegnaVista(pannelloTipo, PH, scuro, ink, D2D1::Matrix3x2F::Identity());
    else {
        // Cambio di vista: il pulsante toccato cresce davvero e diventa il pannello. Un solo movimento da seguire con
        // l'occhio: la vista di prima se ne va subito (solo dissolvenza), il cerchio del pulsante si allarga fino ai
        // bordi del pannello con il suo simbolo che si ingrandisce e svanisce, poi dentro compare la vista nuova.
        // Tornando indietro e' lo stesso movimento al contrario (il pannello rientra nel suo pulsante).
        const D2D1_POINT_2F o = origineVista;
        const int interna = vistaAvanti ? pannelloTipo : vistaPrima, controllo = vistaAvanti ? vistaPrima : pannelloTipo;
        const float hInterna = vistaAvanti ? PH : phPrima, hControllo = vistaAvanti ? phPrima : PH;
        const float u = (float)(vistaAvanti ? e : 1 - e);   // 0 = pulsante, 1 = vista interna aperta
        auto tratto01 = [](float x, float a, float b) { return std::clamp((x - a) / (b - a), 0.0f, 1.0f); };
        auto liscio = [](float x) { return x * x * (3 - 2 * x); };
        // 1) la vista del centro di controllo: c'e' solo all'inizio (avanti) o alla fine (indietro)
        const float aControllo = 1 - tratto01(u, 0.0f, 0.28f);
        if (aControllo > 0.01f) {
            ID2D1Layer* l = nullptr;
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), aControllo), l);
            disegnaVista(controllo, hControllo, scuro, ink, D2D1::Matrix3x2F::Identity());
            dc->PopLayer();
        }
        // 2) il pulsante che cresce: da cerchio (raggio del pulsante) al rettangolo del pannello
        const float g = liscio(tratto01(u, 0.0f, 0.62f));
        // da dove nasce: il pulsante tondo toccato, oppure (mixer) la riga "Uscita", che si allarga senza simbolo
        const bool daRiga = interna == P_MIXER;
        const float r0 = daRiga ? 6 * dpi : (controlloCompatto() ? controlloStretto : controlloNormale).raggioScorciatoia * dpi, rf = std::max(6.0f, raggio::vetro() - 6.0f) * dpi;
        const D2D1_RECT_F da = daRiga ? D2D1_RECT_F{8 * dpi, o.y - 18 * dpi, PW - 8 * dpi, o.y + 18 * dpi} : D2D1_RECT_F{o.x - r0, o.y - r0, o.x + r0, o.y + r0};
        const D2D1_RECT_F a2 = {6 * dpi, 6 * dpi, PW - 6 * dpi, hv - 6 * dpi};
        const D2D1_RECT_F rc = {da.left + (a2.left - da.left) * g, da.top + (a2.top - da.top) * g, da.right + (a2.right - da.right) * g, da.bottom + (a2.bottom - da.bottom) * g};
        const float rr = r0 + (rf - r0) * g;
        const float aForma = 1 - tratto01(u, 0.55f, 1.0f);   // la forma si scioglie mentre la vista nuova e' gia' li'
        if (aForma > 0.01f) {
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f * aForma) : D2D1::ColorF(0, 0, 0, 0.06f * aForma));
            dc->FillRoundedRectangle({rc, rr, rr}, pennello);
            // il simbolo del pulsante, al centro della forma: cresce e svanisce
            const float aSimbolo = daRiga ? 0.0f : 1 - tratto01(u, 0.0f, 0.42f);
            if (aSimbolo > 0.01f) {
                const D2D1_POINT_2F c = {(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
                const float sc = 1 + 1.6f * g;
                dc->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, c) * D2D1::Matrix3x2F::Identity());
                baseVista = D2D1::Matrix3x2F::Scale(sc, sc, c);
                pennello->SetColor({ink.r, ink.g, ink.b, ink.a * aSimbolo});
                if (interna == P_WIDGET) simboloWidget(c.x, c.y);
                else if (interna == P_SFONDO) simboloFreccia(c.x, c.y);
                else if (interna == P_NOTIFICHE) simboloCampana(c.x, c.y);
                else if (interna == P_APPUNTI) simboloAppunti(c.x, c.y);
                else if (interna == P_WIFI) simboloSegnale(c.x, c.y, 4, {ink.r, ink.g, ink.b, ink.a * aSimbolo});
                else if (interna == P_BLUETOOTH) simboloBluetooth(c.x, c.y);
                baseVista = D2D1::Matrix3x2F::Identity();
                dc->SetTransform(baseVista);
            }
        }
        // 3) la vista interna: compare dentro la forma quando e' quasi grande come il pannello
        const float aInterna = tratto01(u, 0.38f, 0.9f);
        if (aInterna > 0.01f) {
            const float sv = 0.97f + 0.03f * liscio(aInterna);
            ID2D1Layer* l = nullptr;
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), aInterna), l);
            disegnaVista(interna, hInterna, scuro, ink, D2D1::Matrix3x2F::Scale(sv, sv, {PW / 2, hv / 2}));
            dc->PopLayer();
        }
        elementi.clear();   // durante il cambio niente clic: le zone si ricalcolano a fine animazione
        pDirty = true;
    }
    dc->PopAxisAlignedClip();
    controllaGpu(dc->EndDraw());
    dc->SetTarget(bersaglio);
    if (tVista < 0) pDirty = false;
    return true;
}

// Una vista intera con la trasformazione t (scala del cambio di vista): il centro di controllo, oppure una vista
// interna con la sua testata ("<" e titolo) e sotto il contenuto. Le zone cliccabili del contenuto si spostano
// sotto la testata. h = altezza di tutta la vista
inline auto Motore::disegnaVista(int tipo, float h, bool scuro, D2D1_COLOR_F ink, const D2D1::Matrix3x2F& t) -> void {
    const float phSalvato = PH;
    PH = h; baseVista = t; dc->SetTransform(t);
    const float s = centroDalDock ? scalaLato : 1.0f;
    if (tipo == P_CONTROLLO && s > 1.001f) {
        // Dock ai lati: il centro di controllo disegnato alla sua misura naturale e ingrandito di s (testi e simboli
        // restano nitidi: Direct2D li disegna gia' scalati). Se l'altezza avanza (s al massimo) si divide sopra e sotto.
        // Le zone dei clic si portano nella stessa scala, cosi' clic, trascinamenti e cursori tornano
        const float pwVero = PW, naturale = altezzaControllo();
        const D2D1::Matrix3x2F m = D2D1::Matrix3x2F::Scale(s, s);
        PW = pwVero / s; PH = h / s;
        riempiControllo = std::max(0.0f, std::floor(PH - naturale));
        baseVista = m * t; dc->SetTransform(baseVista);
        const size_t n = elementi.size();
        disegnaControllo(scuro, ink);
        riempiControllo = 0;
        for (size_t i = n; i < elementi.size(); i++) {
            D2D1_RECT_F& r = elementi[i].r;
            r = {r.left * s, r.top * s, r.right * s, r.bottom * s};
        }
        PW = pwVero;
    }
    else if (tipo == P_CONTROLLO) disegnaControllo(scuro, ink);
    else if (tipo == P_AI) disegnaAI(scuro, ink);
    else if (tipo == P_WPLUGIN) disegnaWPlugin(scuro, ink);
    else {
        const float testa = std::round(TESTA * dpi);
        disegnaTesta(tipo, scuro, ink);
        const size_t n = elementi.size();
        PH = h - testa;
        baseVista = D2D1::Matrix3x2F::Translation(0, testa) * t; dc->SetTransform(baseVista);
        if (tipo == P_SFONDO) disegnaSfondo(scuro, ink);
        else if (tipo == P_NOTIFICHE) disegnaNotifiche(scuro, ink);
        else if (tipo == P_WIDGET) disegnaWidget(scuro, ink);
        else if (tipo == P_MIXER) disegnaMixer(scuro, ink);
        else if (tipo == P_APPUNTI) disegnaAppunti(scuro, ink);
        else if (tipo == P_WIFI) disegnaWifi(scuro, ink);
        else if (tipo == P_BLUETOOTH) disegnaBluetooth(scuro, ink);
        for (size_t i = n; i < elementi.size(); i++) { elementi[i].r.top += testa; elementi[i].r.bottom += testa; }
    }
    baseVista = D2D1::Matrix3x2F::Identity(); dc->SetTransform(baseVista);
    PH = phSalvato;
}

// testata delle viste interne: "<" con il nome del centro di controllo (si torna li') e il titolo della vista
inline auto Motore::disegnaTesta(int tipo, bool scuro, D2D1_COLOR_F ink) -> void {
    const float testa = std::round(TESTA * dpi), m = 12 * dpi;
    const D2D1_RECT_F ri = {6 * dpi, 6 * dpi, 104 * dpi, testa - 4 * dpi};
    const int e = aggiungi(ri, A_INDIETRO, 0);
    evidenzia(e, ri, scuro, 10 * dpi);
    const float s = (e == pPremuto) ? 0.94f : 1.0f;
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s, {ri.left, (ri.top + ri.bottom) / 2}) * baseVista);
    pennello->SetColor(blu);
    const float cy = (ri.top + ri.bottom) / 2, cx = m + 6 * dpi;
    dc->DrawLine({cx + 4 * dpi, cy - 7 * dpi}, {cx - 3 * dpi, cy}, pennello, 2.2f * dpi, tratto);
    dc->DrawLine({cx - 3 * dpi, cy}, {cx + 4 * dpi, cy + 7 * dpi}, pennello, 2.2f * dpi, tratto);
    scrivi(testi::t(L"Controllo", L"Control"), fmtVoce, {cx + 12 * dpi, ri.top, ri.right, ri.bottom});
    dc->SetTransform(baseVista);
    // titolo al centro vero della testata (il formato dei titoli e' allineato a sinistra: si misura)
    const std::wstring titolo = tipo == P_SFONDO ? testi::t(L"In background", L"In background") : tipo == P_WIDGET ? L"Widget"
                              : tipo == P_MIXER ? testi::t(L"Mixer", L"Mixer") : tipo == P_APPUNTI ? testi::t(L"Appunti", L"Clipboard") : tipo == P_WIFI ? L"Wi-Fi"
                              : tipo == P_BLUETOOTH ? L"Bluetooth" : testi::t(L"Notifiche", L"Notifications");
    const float lt = larghezzaTesto(titolo, fmtTitolo);
    pennello->SetColor(ink);
    scrivi(titolo, fmtTitolo, {std::max(110 * dpi, PW / 2 - lt / 2), ri.top, PW - m, ri.bottom});
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({m, testa - 0.5f}, {PW - m, testa - 0.5f}, pennello, 1.0f);
}

inline auto Motore::aggiungi(const D2D1_RECT_F& r, Azione a, int indice) -> int { elementi.push_back({r, a, indice}); return (int)elementi.size() - 1; }

// Menu sopra il pannello del centro di controllo
inline auto Motore::menuScheda(const std::vector<menu::Voce>& v, POINT pt, HWND h) -> UINT {
    return menu::mostra(v, pt, h);
}

// sfondo morbido dell'elemento sotto il mouse (e piu' scuro mentre e' premuto)
inline auto Motore::evidenzia(int e, const D2D1_RECT_F& r, bool scuro, float raggio) -> double {
    if ((int)evidP.size() <= e) evidP.resize(e + 1, 0.0);
    const double o = (e == pPremuto) ? 1.6 : (e == pSopra && pMouseDentro) ? 1.0 : 0.0;
    const double v = evidP[e] + (o - evidP[e]) * (1 - std::exp(-dtFotogramma / 0.05));
    evidP[e] = std::abs(v - o) < 0.01 ? o : v;
    if (evidP[e] != o) pAnimazione = true;
    if (evidP[e] > 0.01) {
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.08f * (float)evidP[e]) : D2D1::ColorF(0, 0, 0, 0.06f * (float)evidP[e]));
        dc->FillRoundedRectangle({r, raggio, raggio}, pennello);
    }
    return evidP[e];
}

inline auto Motore::scrivi(const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r) -> void {
    dc->DrawText(s.c_str(), (UINT32)s.size(), f, r, pennello, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

inline auto Motore::chevronDestra(float x, float cy) -> void { linea(-2, -4, 2, 0, x, cy, 1.8f); linea(2, 0, -2, 4, x, cy, 1.8f); }

// ---- cronologia degli appunti (pulsante "Appunti" del centro di controllo) ----
static constexpr float APP_RIGA = 54, APP_PIEDE = 52;

inline auto Motore::altezzaAppunti() const -> float {
    const size_t n = appunti::Cronologia::io().voci.size();
    const int entrano = std::max(1, (int)((altezzaMassimaP() / dpi - TESTA - 10 - APP_PIEDE) / APP_RIGA));
    const int righe = std::max(1, std::min((int)n, std::min(entrano, 9)));
    return std::round((10 + righe * APP_RIGA + APP_PIEDE) * dpi);
}

// cartellina con il fermaglio
inline auto Motore::simboloAppunti(float cx, float cy) -> void {
    const float d = dpi;
    dc->DrawRoundedRectangle({{cx - 6.5f * d, cy - 7 * d, cx + 6.5f * d, cy + 9 * d}, 2 * d, 2 * d}, pennello, 1.6f * d);
    dc->FillRoundedRectangle({{cx - 3.5f * d, cy - 9.5f * d, cx + 3.5f * d, cy - 5 * d}, 1.5f * d, 1.5f * d}, pennello);
    linea(-3, -1, 3, -1, cx, cy, 1.4f);
    linea(-3, 3, 2, 3, cx, cy, 1.4f);
}

inline auto Motore::disegnaAppunti(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const auto& voci = appunti::Cronologia::io().voci;
    // anteprime delle immagini: create quando servono, liberate quando la voce non c'e' piu'
    for (auto it = immaginiAppunti.begin(); it != immaginiAppunti.end();) {
        const bool c = std::any_of(voci.begin(), voci.end(), [&](const appunti::Voce& v) { return v.id == it->first; });
        if (!c) { if (it->second) it->second->Release(); it = immaginiAppunti.erase(it); } else ++it;
    }
    float y = 10 * dpi;
    const float limite = PH - APP_PIEDE * dpi;
    if (voci.empty()) {
        pennello->SetColor(tenue);
        scrivi(testi::t(L"Niente copiato finora", L"Nothing copied yet"), fmtSotto, {m, y, PW - m, y + 44 * dpi});
    }
    for (size_t i = 0; i < voci.size() && y + APP_RIGA * dpi <= limite + 1; i++) {
        const appunti::Voce& v = voci[i];
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + (APP_RIGA - 4) * dpi};
        const int e = aggiungi(r, A_APPUNTI_VOCE, (int)v.id);
        evidenzia(e, r, scuro, 10 * dpi);
        float tx = m + 2 * dpi;
        std::wstring riga, sotto = quandoN(v.quando);
        if (v.immagine) {
            ID2D1Bitmap1*& b = immaginiAppunti[v.id];
            if (!b && !v.anteprima.empty())
                dc->CreateBitmap(D2D1::SizeU(v.aw, v.ah), v.anteprima.data(), v.aw * 4,
                                 D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &b);
            const float ih = 40 * dpi, iw = std::min(72 * dpi, ih * v.aw / std::max(1, v.ah)), iy = y + 3 * dpi;
            if (b) dc->DrawBitmap(b, {tx, iy, tx + iw, iy + ih}, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            tx += iw + 10 * dpi;
            wchar_t t[64]; swprintf(t, 64, testi::t(L"Immagine · %d × %d", L"Image · %d × %d"), v.w, v.h);
            riga = t;
        } else {
            // prima parte del testo, con gli a capo e le tabulazioni come spazi
            bool spazio = false;
            for (wchar_t c : v.testo) {
                if (riga.size() >= 160) break;
                if (iswspace(c)) { if (!spazio && !riga.empty()) riga.push_back(L' '); spazio = true; }
                else { riga.push_back(c); spazio = false; }
            }
        }
        const bool sopra = pMouseDentro && (pSopra == e || pSopra == e + 1);
        pennello->SetColor(ink);
        scrivi(riga, fmtVoce, {tx, y + 6 * dpi, r.right - 34 * dpi, y + 26 * dpi});
        pennello->SetColor(tenue);
        scrivi(sotto, fmtSotto, {tx, y + 26 * dpi, r.right - 34 * dpi, y + 44 * dpi});
        // x per toglierla, solo col mouse sopra
        const D2D1_RECT_F rx = {r.right - 30 * dpi, r.top + 13 * dpi, r.right - 6 * dpi, r.top + 37 * dpi};
        const int ex = aggiungi(rx, A_APPUNTI_TOGLI, (int)v.id);
        if (sopra) {
            const double hh = evidenzia(ex, rx, scuro, 12 * dpi);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.14f + 0.1f * (float)hh) : D2D1::ColorF(0, 0, 0, 0.08f + 0.06f * (float)hh));
            const float cx = (rx.left + rx.right) / 2, cy = (rx.top + rx.bottom) / 2;
            dc->FillEllipse({{cx, cy}, 10 * dpi, 10 * dpi}, pennello);
            pennello->SetColor(ink);
            linea(-3.5f, -3.5f, 3.5f, 3.5f, cx, cy, 1.5f);
            linea(3.5f, -3.5f, -3.5f, 3.5f, cx, cy, 1.5f);
        }
        y += APP_RIGA * dpi;
    }
    // piede: cancella tutto
    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rp = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_APPUNTI_SVUOTA, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(voci.empty() ? tenue : D2D1::ColorF(1.0f, 0.27f, 0.23f, 1));
    scrivi(testi::t(L"Cancella tutto", L"Clear all"), fmtVoce, {m, rp.top, PW - m - 20 * dpi, rp.bottom});
}

// ---- mixer del volume (riga "Uscita" del centro di controllo) ----
// Per ogni uscita (la predefinita in cima, le altre solo se ci suona un'app): titolo, la riga dell'uscita e le righe
// delle app. Ogni riga: simbolo o icona (clic = muto), nome, cursore sottile con il pallino, percentuale.
static constexpr float MIX_TESTA = 30, MIX_RIGA = 46, MIX_SPAZIO = 12, MIX_PIEDE = 52;

inline auto Motore::altezzaMixer() const -> float {
    float h = 8;
    for (const auto& u : mix.uscite) h += MIX_TESTA + MIX_RIGA * (1 + u.app.size()) + MIX_SPAZIO;
    h += MIX_PIEDE;
    return std::min(altezzaMassimaP() - std::round(TESTA * dpi), std::round(h * dpi));
}

inline auto Motore::rileggiMixer() -> void {
    // chi c'e' e in che ordine, prima e dopo: se cambia, le zone cliccabili e il tasto premuto (indici di riga) non
    // valgono piu'. Prima un rilascio dopo la rilettura poteva silenziare l'app arrivata in quella riga (S7)
    auto firma = [&] { std::wstring f; for (const auto& u : mix.uscite) { f += u.id; f += L'|'; for (const auto& a : u.app) { f += a.exe; f += L'/'; f += a.nome; f += L'|'; } f += L'#'; } return f; };
    const std::wstring prima = firma();
    mix.leggi();
    const bool cambiata = firma() != prima;
    if (pannelloTipo == P_MIXER && !pChiusura) {
        const float nuova = altezzaVista(P_MIXER);
        if (nuova != PH) { PH = nuova; pAnimazione = true; }
        if (cambiata) { pSopra = pPremuto = -1; trascinaMixer = -1; elementi.clear(); }
        pDirty = true;
    }
}

inline auto Motore::mixerDaMouse(float x) -> void {
    for (auto& e : elementi) if (e.azione == A_MIXER_VOL && e.indice == trascinaMixer) {
        const float l = e.r.left + 36 * dpi, r = e.r.right - 44 * dpi;   // il binario dentro la riga
        mix.volume(e.indice / 1000, e.indice % 1000 - 1, (x - l) / std::max(1.0f, r - l));
        if (e.indice % 1000 == 0) leggiVolume();   // l'uscita: anche il volume del dock e del centro di controllo
        pDirty = true; dirty = true;
        return;
    }
}

// ---- reti Wi-Fi (freccia sulla piastrella Wi-Fi; wifi.h). Issue #24 ----
// Riga dell'interruttore, poi le reti (al massimo WIFI_MAX righe), o un messaggio; in fondo le impostazioni di Windows
static constexpr float WIFI_TESTA = 48, WIFI_RIGA = 50, WIFI_PIEDE = 52;
static constexpr int WIFI_MAX = 8;

// Reti da mostrare: quelle che ci sono (al massimo WIFI_MAX) e che entrano nello spazio sopra il dock, tolte testata,
// interruttore e piede. Lo stesso numero per l'altezza, il disegno e le zone: R20261119-145819-S3, prima su uno schermo
// basso l'ultima rete finiva sotto "Altre impostazioni Wi-Fi" (e il clic andava a quella). 0: si mostra un messaggio
inline auto Motore::righeWifi() const -> int {
    if (sis.wifi != 1 || wlStato != wifi::S_PRONTA || wlReti.empty()) return 0;   // (R20261119-145819-S4: solo S_PRONTA)
    const float spazio = (altezzaMassimaP() - std::round(TESTA * dpi)) / dpi - 8 - WIFI_TESTA - WIFI_PIEDE;
    const int entrano = std::max(1, (int)std::floor(spazio / WIFI_RIGA));
    return std::min({(int)wlReti.size(), WIFI_MAX, entrano});
}

inline auto Motore::altezzaWifi() const -> float {
    const int righe = std::max(1, righeWifi());   // (un messaggio occupa una riga)
    const float h = 8 + WIFI_TESTA + righe * WIFI_RIGA + WIFI_PIEDE;
    return std::min(altezzaMassimaP() - std::round(TESTA * dpi), std::round(h * dpi));
}

// segnale: quattro archi (livello 0..4), quelli oltre il livello sbiaditi; c = colore pieno
inline auto Motore::simboloSegnale(float cx, float cy, int livello, D2D1_COLOR_F c) -> void {
    const float pi = (float)M_PI, by = cy + 6 * dpi;
    pennello->SetColor(c);
    dc->FillEllipse({{cx, by - 0.5f * dpi}, 1.6f * dpi, 1.6f * dpi}, pennello);
    const float raggi[3] = {5.5f, 9.5f, 13.5f};
    for (int i = 0; i < 3; i++) {
        pennello->SetColor(i + 2 <= std::max(livello, 1) ? c : D2D1_COLOR_F{c.r, c.g, c.b, c.a * 0.28f});
        arco(cx, by, raggi[i], -pi * 0.75f, -pi * 0.25f, 2.0f);
    }
    pennello->SetColor(c);
}

inline auto Motore::simboloLucchetto(float cx, float cy) -> void {
    dc->FillRoundedRectangle({{cx - 4 * dpi, cy - 1 * dpi, cx + 4 * dpi, cy + 5 * dpi}, 1.5f * dpi, 1.5f * dpi}, pennello);
    arco(cx, cy - 1 * dpi, 2.6f, (float)M_PI, (float)(2 * M_PI) - 0.02f, 1.4f);   // l'archetto sopra il corpo (poco meno di mezzo giro: con 180 gradi esatti la direzione e' ambigua)
}

inline auto Motore::disegnaWifi(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);
    float y = 8 * dpi;
    // interruttore del Wi-Fi (la stessa radio della piastrella)
    {
        const bool acceso = sis.wifi == 1;
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + WIFI_TESTA * dpi};
        evidenzia(aggiungi(r, A_WIFI_RADIO, 0), r, scuro, 10 * dpi);
        pennello->SetColor(ink);
        scrivi(L"Wi-Fi", fmtVoce, {m, y, PW - 80 * dpi, y + WIFI_TESTA * dpi});
        // capsula dell'interruttore; la pallina scorre verso la posizione vera (wifiK, animata)
        const float cw = 40 * dpi, ch = 24 * dpi, cx = PW - m - cw, cy = y + (WIFI_TESTA * dpi - ch) / 2;
        const double obj = acceso ? 1.0 : 0.0;
        if (wifiK < 0) wifiK = obj;
        if (wifiK != obj) { wifiK += (obj - wifiK) * (1 - std::exp(-dtFotogramma / 0.05)); if (std::abs(wifiK - obj) < 0.004) wifiK = obj; else pAnimazione = true; }
        const float k = (float)wifiK;
        // dal grigio (spento) al blu di sistema (acceso)
        const D2D1_COLOR_F spento = scuro ? D2D1::ColorF(0.30f, 0.30f, 0.32f, 1) : D2D1::ColorF(0.78f, 0.78f, 0.80f, 1);
        const D2D1_COLOR_F accesoC = D2D1::ColorF(0.0f, 0.478f, 1.0f, 1);
        pennello->SetColor({spento.r + (accesoC.r - spento.r) * k, spento.g + (accesoC.g - spento.g) * k, spento.b + (accesoC.b - spento.b) * k, 1});
        dc->FillRoundedRectangle({{cx, cy, cx + cw, cy + ch}, ch / 2, ch / 2}, pennello);
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 1));
        const float px = cx + ch / 2 + (cw - ch) * k;
        dc->FillEllipse({{px, cy + ch / 2}, ch / 2 - 2 * dpi, ch / 2 - 2 * dpi}, pennello);
        y += WIFI_TESTA * dpi;
    }
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({m, y - 0.5f}, {PW - m, y - 0.5f}, pennello, 1.0f);
    // contenuto: un messaggio, o le reti
    auto messaggio = [&](const wchar_t* t, Azione a) {
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + WIFI_RIGA * dpi};
        if (a != A_WIFI_RETE) evidenzia(aggiungi(r, a, 0), r, scuro, 10 * dpi);
        pennello->SetColor(a != A_WIFI_RETE ? blu : tenue);
        scrivi(t, fmtSotto, {m, y, PW - m, y + WIFI_RIGA * dpi});
        y += WIFI_RIGA * dpi;
    };
    if (sis.wifi != 1) messaggio(testi::t(L"Il Wi-Fi è spento", L"Wi-Fi is off"), A_WIFI_RETE);
    else if (wlStato == wifi::S_NESSUNA) messaggio(testi::t(L"Nessuna scheda Wi-Fi disponibile", L"No Wi-Fi adapter available"), A_WIFI_RETE);
    else if (wlStato == wifi::S_PERMESSO)   // Windows 11 24H2: senza la posizione i programmi non vedono le reti
        messaggio(testi::t(L"Per vedere le reti consenti la posizione alle app desktop…", L"To see networks, allow location for desktop apps…"), A_WIFI_PRIVACY);
    else if (wlStato == wifi::S_ERRORE) messaggio(testi::t(L"Non riesco a leggere le reti: riprovo…", L"Can't read networks: retrying…"), A_WIFI_RETE);
    else if (righeWifi() == 0) messaggio(wlCerca || wlStato == wifi::S_AVVIO ? testi::t(L"Cerco le reti…", L"Looking for networks…") : testi::t(L"Nessuna rete trovata", L"No networks found"), A_WIFI_RETE);
    else {
        const int righe = righeWifi();
        for (size_t i = 0; i < wlReti.size() && (int)i < righe; i++) {
            const wifi::Rete& n = wlReti[i];
            const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + WIFI_RIGA * dpi};
            evidenzia(aggiungi(r, A_WIFI_RETE, (int)i), r, scuro, 10 * dpi);
            const float cy = y + WIFI_RIGA * dpi / 2;
            simboloSegnale(m + 12 * dpi, cy - 2 * dpi, n.segnale >= 75 ? 4 : n.segnale >= 50 ? 3 : n.segnale >= 25 ? 2 : 1, n.connessa ? blu : ink);
            const bool inCorso = wlEsito == wifi::E_IN_CORSO && wlEsitoDi == n.ssid;
            const bool fallito = wlEsito == wifi::E_FALLITO && wlEsitoDi == n.ssid;
            const std::wstring sotto = n.connessa ? testi::t(L"Collegata", L"Connected")
                                     : inCorso ? testi::t(L"Collegamento…", L"Connecting…")
                                     : fallito ? testi::t(L"Collegamento non riuscito", L"Couldn't connect")
                                     : n.profilo ? testi::t(L"Salvata", L"Saved")
                                     : n.aperta ? testi::t(L"Aperta", L"Open") : testi::t(L"Protetta", L"Secured");
            float destra = PW - m;
            if (n.connessa) {   // pulsante "Scollega"
                const std::wstring s = testi::t(L"Scollega", L"Disconnect");
                const float ls = larghezzaTesto(s, fmtSotto) + 20 * dpi;
                const D2D1_RECT_F rs = {PW - m - ls, cy - 13 * dpi, PW - m, cy + 13 * dpi};
                const int es = aggiungi(rs, A_WIFI_SCOLLEGA, (int)i);
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f));
                dc->FillRoundedRectangle({rs, 13 * dpi, 13 * dpi}, pennello);
                evidenzia(es, rs, scuro, 13 * dpi);
                pennello->SetColor(ink);
                scrivi(s, fmtNome, rs);
                destra = rs.left - 8 * dpi;
            } else if (n.protetta && !n.profilo) {
                pennello->SetColor(tenue);
                simboloLucchetto(PW - m - 8 * dpi, cy);
                destra = PW - m - 20 * dpi;
            }
            pennello->SetColor(ink);
            scrivi(n.nome, fmtVoce, {m + 32 * dpi, y + 7 * dpi, destra, y + 27 * dpi});
            pennello->SetColor(fallito ? D2D1::ColorF(0.95f, 0.30f, 0.25f, 1) : n.connessa || inCorso ? blu : tenue);
            scrivi(sotto, fmtSotto, {m + 32 * dpi, y + 26 * dpi, destra, y + 43 * dpi});
            y += WIFI_RIGA * dpi;
        }
    }
    // in fondo: le impostazioni Wi-Fi di Windows (reti nuove protette, nascoste, aziendali)
    const D2D1_RECT_F rp = {m - 6 * dpi, PH - WIFI_PIEDE * dpi + 6 * dpi, PW - m + 6 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_WIFI_IMPOSTAZIONI, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Altre impostazioni Wi-Fi", L"More Wi-Fi settings"), fmtVoce, {m, rp.top, PW - m - 16 * dpi, rp.bottom});
    chevronDestra(PW - m - 4 * dpi, (rp.top + rp.bottom) / 2);
}

// ---- dispositivi Bluetooth (freccia sulla piastrella Bluetooth; bluetooth.h) ----
// Come la vista Wi-Fi: riga dell'interruttore, i dispositivi associati (al massimo BT_MAX righe) o un messaggio;
// in fondo l'associazione di un dispositivo nuovo, che resta alle impostazioni di Windows (PIN e conferme)
static constexpr float BT_TESTA = 48, BT_RIGA = 50, BT_PIEDE = 52;
static constexpr int BT_MAX = 8;

// rilegge i dispositivi e adatta l'altezza della vista (una nuova associazione cambia il numero di righe)
inline auto Motore::aggiornaBt() -> void {
    btLettoT = adesso();
    std::vector<bt::Dispositivo> nuovo;
    const bool valido = bt::leggi(nuovo);
    if (valido == btValido && nuovo == btDisp) return;
    btValido = valido;
    btDisp = std::move(nuovo);
    const float nuova = altezzaVista(P_BLUETOOTH);
    if (nuova != PH) { PH = nuova; pAnimazione = true; }
    pSopra = pPremuto = -1; elementi.clear();
    pDirty = true;
}

inline auto Motore::righeBluetooth() const -> int {
    if (sis.bluetooth != 1 || !btValido || btDisp.empty()) return 0;
    const float spazio = (altezzaMassimaP() - std::round(TESTA * dpi)) / dpi - 8 - BT_TESTA - BT_PIEDE;
    const int entrano = std::max(1, (int)std::floor(spazio / BT_RIGA));
    return std::min({(int)btDisp.size(), BT_MAX, entrano});
}

inline auto Motore::altezzaBluetooth() const -> float {
    const int righe = std::max(1, righeBluetooth());   // (un messaggio occupa una riga)
    const float h = 8 + BT_TESTA + righe * BT_RIGA + BT_PIEDE;
    return std::min(altezzaMassimaP() - std::round(TESTA * dpi), std::round(h * dpi));
}

inline auto Motore::disegnaBluetooth(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);
    float y = 8 * dpi;
    // interruttore del Bluetooth (la stessa radio della piastrella)
    {
        const bool acceso = sis.bluetooth == 1;
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + BT_TESTA * dpi};
        evidenzia(aggiungi(r, A_BLUETOOTH_RADIO, 0), r, scuro, 10 * dpi);
        pennello->SetColor(ink);
        scrivi(L"Bluetooth", fmtVoce, {m, y, PW - 80 * dpi, y + BT_TESTA * dpi});
        const float cw = 40 * dpi, ch = 24 * dpi, cx = PW - m - cw, cy = y + (BT_TESTA * dpi - ch) / 2;
        const double obj = acceso ? 1.0 : 0.0;
        if (btK < 0) btK = obj;
        if (btK != obj) { btK += (obj - btK) * (1 - std::exp(-dtFotogramma / 0.05)); if (std::abs(btK - obj) < 0.004) btK = obj; else pAnimazione = true; }
        const float k = (float)btK;
        const D2D1_COLOR_F spento = scuro ? D2D1::ColorF(0.30f, 0.30f, 0.32f, 1) : D2D1::ColorF(0.78f, 0.78f, 0.80f, 1);
        const D2D1_COLOR_F accesoC = D2D1::ColorF(0.0f, 0.478f, 1.0f, 1);
        pennello->SetColor({spento.r + (accesoC.r - spento.r) * k, spento.g + (accesoC.g - spento.g) * k, spento.b + (accesoC.b - spento.b) * k, 1});
        dc->FillRoundedRectangle({{cx, cy, cx + cw, cy + ch}, ch / 2, ch / 2}, pennello);
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 1));
        const float px = cx + ch / 2 + (cw - ch) * k;
        dc->FillEllipse({{px, cy + ch / 2}, ch / 2 - 2 * dpi, ch / 2 - 2 * dpi}, pennello);
        y += BT_TESTA * dpi;
    }
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({m, y - 0.5f}, {PW - m, y - 0.5f}, pennello, 1.0f);
    auto messaggio = [&](const wchar_t* t, Azione a) {
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + BT_RIGA * dpi};
        if (a != A_BLUETOOTH_RADIO) evidenzia(aggiungi(r, a, 0), r, scuro, 10 * dpi);
        pennello->SetColor(a != A_BLUETOOTH_RADIO ? blu : tenue);
        scrivi(t, fmtSotto, {m, y, PW - m, y + BT_RIGA * dpi});
        y += BT_RIGA * dpi;
    };
    if (sis.bluetooth != 1) messaggio(testi::t(L"Il Bluetooth è spento", L"Bluetooth is off"), A_BLUETOOTH_RADIO);
    else if (!btValido) messaggio(testi::t(L"Nessun adattatore Bluetooth", L"No Bluetooth adapter"), A_BLUETOOTH_AGGIUNGI);
    else if (righeBluetooth() == 0) messaggio(testi::t(L"Nessun dispositivo associato", L"No paired devices"), A_BLUETOOTH_AGGIUNGI);
    else {
        const int righe = righeBluetooth();
        for (size_t i = 0; i < btDisp.size() && (int)i < righe; i++) {
            const bt::Dispositivo& d = btDisp[i];
            const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + BT_RIGA * dpi};
            evidenzia(aggiungi(r, A_BLUETOOTH_DISPOSITIVO, (int)i), r, scuro, 10 * dpi);
            const float cy = y + BT_RIGA * dpi / 2;
            {
                D2D1_MATRIX_3X2_F prima; dc->GetTransform(&prima);
                dc->SetTransform(D2D1::Matrix3x2F::Scale(1.35f, 1.35f, {m + 12 * dpi, cy}) * prima);
                pennello->SetColor(d.connesso ? blu : ink);
                simboloBluetooth(m + 12 * dpi, cy);
                dc->SetTransform(prima);
            }
            pennello->SetColor(ink);
            scrivi(d.nome, fmtVoce, {m + 32 * dpi, y + 7 * dpi, PW - m - 20 * dpi, y + 27 * dpi});
            pennello->SetColor(d.connesso ? blu : tenue);
            scrivi(d.connesso ? testi::t(L"Collegato", L"Connected") : testi::t(L"Associato", L"Paired"),
                  fmtSotto, {m + 32 * dpi, y + 26 * dpi, PW - m - 20 * dpi, y + 43 * dpi});
            pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.45f});   // un dispositivo si apre nelle impostazioni di Windows
            chevronDestra(PW - m - 4 * dpi, cy);
            y += BT_RIGA * dpi;
        }
    }
    // in fondo: associare un dispositivo nuovo (PIN e conferme restano alle impostazioni di Windows)
    const D2D1_RECT_F rp = {m - 6 * dpi, PH - BT_PIEDE * dpi + 6 * dpi, PW - m + 6 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_BLUETOOTH_AGGIUNGI, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Aggiungi un dispositivo", L"Add a device"), fmtVoce, {m, rp.top, PW - m - 16 * dpi, rp.bottom});
    chevronDestra(PW - m - 4 * dpi, (rp.top + rp.bottom) / 2);
}

// le uscite in un menu (si sceglie la predefinita) e le impostazioni audio
inline auto Motore::menuUscite(const D2D1_RECT_F& r) -> void {
    const auto lista = sistema::Sistema::uscite();
    std::vector<menu::Voce> voci = {menu::titolo(testi::t(L"Uscita audio", L"Sound output"))};
    for (size_t i = 0; i < lista.size(); i++) { auto x = menu::voce(lista[i].nome, (UINT)(i + 1)); x.spuntata = lista[i].predefinita; voci.push_back(x); }
    voci.push_back(menu::separatore());
    voci.push_back(menu::voce(testi::t(L"Mixer di Windows", L"Windows volume mixer"), 1001));
    voci.push_back(menu::voce(testi::t(L"Impostazioni audio", L"Sound settings"), 1000));
    POINT pt = {(LONG)r.left, (LONG)r.top}; ClientToScreen(pannello, &pt);
    const UINT s = menuScheda(voci, pt, pannello);
    if (s == 1000) { chiudiPannello(); apriPagina(L"ms-settings:sound"); }
    else if (s == 1001) { chiudiPannello(); apriPagina(L"ms-settings:apps-volume"); }
    else if (s >= 1 && s <= lista.size()) { sistema::Sistema::impostaUscita(lista[s - 1].id); agganciaVolumeAudio(); leggiUscita(); leggiVolume(); rileggiMixer(); }
}

inline auto Motore::disegnaMixer(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi, limite = PH - MIX_PIEDE * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);
    float y = 8 * dpi;
    auto riga = [&](size_t u, int a, const std::wstring& nome, float vol, bool muto, ID2D1Bitmap* icona, bool uscita, bool sistema) {
        const D2D1_RECT_F r = {m - 6 * dpi, y, PW - m + 6 * dpi, y + MIX_RIGA * dpi};
        const int indice = (int)u * 1000 + a + 1;
        const int ev = aggiungi(r, A_MIXER_VOL, indice);
        evidenzia(ev, r, scuro, 10 * dpi);
        // simbolo o icona: clic = muto
        const float cx = m + 12 * dpi, cy = y + MIX_RIGA * dpi / 2;
        const D2D1_RECT_F ri = {cx - 15 * dpi, cy - 15 * dpi, cx + 15 * dpi, cy + 15 * dpi};
        const int em = aggiungi(ri, A_MIXER_MUTO, indice);
        evidenzia(em, ri, scuro, 15 * dpi);
        const float op = muto ? 0.4f : 1.0f;
        if (icona) dc->DrawBitmap(icona, {cx - 11 * dpi, cy - 11 * dpi, cx + 11 * dpi, cy + 11 * dpi}, op, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else if (uscita) { pennello->SetColor({ink.r, ink.g, ink.b, ink.a * op}); simboloVolume(cx, cy); }
        else if (sistema) { pennello->SetColor({ink.r, ink.g, ink.b, ink.a * op}); simboloCampana(cx, cy); }
        else {
            pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.6f * op));
            dc->FillRoundedRectangle({{cx - 11 * dpi, cy - 11 * dpi, cx + 11 * dpi, cy + 11 * dpi}, 5 * dpi, 5 * dpi}, pennello);
            pennello->SetColor(D2D1::ColorF(1, 1, 1, op));
            scrivi(std::wstring(1, nome.empty() ? L'?' : (wchar_t)towupper(nome[0])), fmtNome, {cx - 11 * dpi, cy - 11 * dpi, cx + 11 * dpi, cy + 11 * dpi});
        }
        if (muto) { pennello->SetColor(D2D1::ColorF(1.0f, 0.27f, 0.23f, 1)); linea(-10, -10, 10, 10, cx, cy, 1.8f); }
        // nome sopra, binario sotto
        const float l = r.left + 36 * dpi, rr = r.right - 44 * dpi;
        pennello->SetColor(muto ? tenue : ink);
        scrivi(nome, uscita ? fmtVoce : fmtSotto, {l, y + 4 * dpi, rr + 40 * dpi, y + 22 * dpi});
        const float ty = y + 32 * dpi, v = muto ? 0.0f : std::clamp(vol, 0.0f, 1.0f);
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f) : D2D1::ColorF(0, 0, 0, 0.10f));
        dc->FillRoundedRectangle({{l, ty - 2 * dpi, rr, ty + 2 * dpi}, 2 * dpi, 2 * dpi}, pennello);
        pennello->SetColor(blu);
        if (v > 0) dc->FillRoundedRectangle({{l, ty - 2 * dpi, l + (rr - l) * v, ty + 2 * dpi}, 2 * dpi, 2 * dpi}, pennello);
        const float kx = l + (rr - l) * v;
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 1));
        dc->FillEllipse({{kx, ty}, 7 * dpi, 7 * dpi}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, 0.18f));
        dc->DrawEllipse({{kx, ty}, 7 * dpi, 7 * dpi}, pennello, 1.0f);
        wchar_t pc[16]; swprintf(pc, 16, L"%d", (int)std::lround(vol * 100));
        pennello->SetColor(tenue);
        scrivi(pc, fmtNome, {rr + 8 * dpi, ty - 9 * dpi, r.right, ty + 9 * dpi});
        y += MIX_RIGA * dpi;
    };
    for (size_t u = 0; u < mix.uscite.size() && y < limite; u++) {
        const mixer::Uscita& x = mix.uscite[u];
        // titolo dell'uscita: "Predefinita" oppure il pulsante per renderla predefinita
        pennello->SetColor(tenue);
        scrivi(x.predefinita ? testi::t(L"USCITA PREDEFINITA", L"DEFAULT OUTPUT") : testi::t(L"ALTRA USCITA", L"OTHER OUTPUT"), fmtSotto, {m, y, PW / 2, y + MIX_TESTA * dpi});
        if (!x.predefinita) {
            const std::wstring t = testi::t(L"Rendi predefinita", L"Make default");
            const float lw = larghezzaTesto(t, fmtSotto) + 16 * dpi;
            const D2D1_RECT_F rp = {PW - m - lw, y + 4 * dpi, PW - m, y + MIX_TESTA * dpi - 4 * dpi};
            evidenzia(aggiungi(rp, A_MIXER_PRED, (int)u * 1000), rp, scuro, 10 * dpi);
            pennello->SetColor(blu);
            scrivi(t, fmtSotto, {rp.left + 8 * dpi, rp.top, rp.right, rp.bottom});
        }
        y += MIX_TESTA * dpi;
        riga(u, -1, x.nome, x.volume, x.muto, nullptr, true, false);
        for (size_t a = 0; a < x.app.size() && y < limite; a++) {
            const mixer::App& p = x.app[a];
            ID2D1Bitmap* ic = p.exe.empty() ? nullptr : iconaSfondo(p.exe, nullptr, L"");
            riga(u, (int)a, p.nome, p.volume, p.muto, ic, false, p.sistema);
        }
        y += MIX_SPAZIO * dpi;
    }
    if (mix.uscite.empty()) {
        pennello->SetColor(tenue);
        scrivi(testi::t(L"Nessuna uscita audio", L"No audio output"), fmtSotto, {m, y, PW - m, y + 40 * dpi});
    }
    // piede: le altre uscite e le impostazioni
    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rp = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_ALTRE_USCITE, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Uscite e impostazioni audio", L"Outputs and sound settings"), fmtVoce, {m, rp.top, PW - m - 20 * dpi, rp.bottom});
    chevronDestra(PW - m - 4 * dpi, (rp.top + rp.bottom) / 2);
}

// "App in background": icone di notifica delle app in esecuzione, in una griglia come su iOS
inline auto Motore::disegnaSfondo(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    pennello->SetColor(ink);
    // (il titolo e' nella testata della vista)
    const float tw = (PW - 2 * m) / 4, th = 86 * dpi, top = 10 * dpi;
    if (appSfondo.empty()) {
        pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.6f});
        scrivi(testi::t(L"Nessuna app in background", L"No apps in the background"), fmtSotto, {m, top, PW - m, top + 40 * dpi});
    }
    for (size_t i = 0; i < appSfondo.size() && i < 24; i++) {
        const float x = m + (i % 4) * tw, y = top + (i / 4) * th;
        const D2D1_RECT_F r = {x + 2 * dpi, y, x + tw - 2 * dpi, y + th - 6 * dpi};
        const int e = aggiungi(r, A_APP, (int)i);
        evidenzia(e, r, scuro, 6 * dpi);
        const float s = (e == pPremuto) ? 0.9f : 1.0f;   // si "schiaccia" alla pressione
        const float cx = (r.left + r.right) / 2, cy = r.top + 30 * dpi, l = 22 * dpi * s;
        if (appSfondo[i].icona) dc->DrawBitmap(appSfondo[i].icona, D2D1::RectF(cx - l, cy - l, cx + l, cy + l), 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        else { pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.9f)); dc->FillRoundedRectangle({{cx - l, cy - l, cx + l, cy + l}, 10 * dpi, 10 * dpi}, pennello); }
        pennello->SetColor(ink);
        scrivi(appSfondo[i].nome, fmtNome, {r.left + 3 * dpi, cy + 26 * dpi, r.right - 3 * dpi, cy + 44 * dpi});
    }
    // piede: il pannello di Windows, per i menu col tasto destro delle singole app
    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rp = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_TUTTE, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Pannello di Windows", L"Windows panel"), fmtVoce, {m, rp.top, PW - m - 20 * dpi, rp.bottom});
    chevronDestra(PW - m - 4 * dpi, (rp.top + rp.bottom) / 2);
}

// ---- notifiche e calendario (clic sull'ora) ----

// altezza massima di un pannello adesso: quella della sua superficie e lo spazio sopra l'isola
inline auto Motore::altezzaMassimaP() const -> float { return std::min(PHMAX, phDisponibile > 0 ? phDisponibile : PHMAX); }

inline auto Motore::schedeVisibili() const -> int {
    const int spazio = (int)((altezzaMassimaP() / dpi - TESTA - N_TESTA - N_CAL - N_TITOLO - N_PIEDE - 10) / N_SCHEDA);
    return std::max(1, std::min((int)listaN.size(), spazio));
}

inline auto Motore::altezzaNotifiche() const -> float {
    const float schede = (!permessoN || listaN.empty()) ? 56 : schedeVisibili() * N_SCHEDA + ((int)listaN.size() > schedeVisibili() ? 22 : 0);
    return std::min(altezzaMassimaP() - std::round(TESTA * dpi), std::round((N_TESTA + N_CAL + N_TITOLO + schede + N_PIEDE) * dpi));
}

// dopo aver tolto notifiche (gia' tolte anche da listaN): pannello della nuova altezza (il bordo in basso resta fermo),
// poi l'elenco vero dal thread. Le letture partite prima non valgono piu': avrebbero ancora quelle tolte
inline auto Motore::ricaricaNotifiche() -> void {
    const float nuova = altezzaVista(P_NOTIFICHE);
    if (nuova != PH) { PH = nuova; pAnimazione = true; }   // l'altezza ci arriva con la molla (il bordo in basso resta fermo)
    pSopra = pPremuto = -1; evidP.clear(); pDirty = true;
    chiediNotifiche();
    genValida = genN;
}

// ---- lettura delle notifiche in un thread a parte (vedi WM_NOTIFICHE_LETTE) ----
inline DWORD WINAPI Motore::threadNotifiche(LPVOID p) {
    Motore* m = (Motore*)p;
    RoInitialize(RO_INIT_MULTITHREADED);
    {
        notifiche::Lettore l;   // suo: gli oggetti di Windows restano su questo thread
        while (!m->fineN) {
            if (WaitForSingleObject(m->eventoN, INFINITE) != WAIT_OBJECT_0) break;   // (attesa fallita: niente giri a vuoto)
            if (m->fineN) break;
            const LONG g = m->genN;   // richieste arrivate durante la lettura: ne rifara' un'altra (l'evento resta acceso)
            std::vector<notifiche::Notifica> lista;
            const bool ok = l.leggi(lista);
            EnterCriticalSection(&m->csN); m->lettaN = std::move(lista); m->permessoLetto = ok; m->genLetta = g; LeaveCriticalSection(&m->csN);
            PostMessageW(m->icone, WM_NOTIFICHE_LETTE, 0, 0);
        }
        l.chiudi();   // prima di RoUninitialize (FW-AUDIT-011)
    }
    RoUninitialize();
    return 0;
}

inline auto Motore::chiediNotifiche() -> void {
    if (!csNOk) {
        InitializeCriticalSection(&csN); csNOk = true;
        eventoN = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        // il thread solo con l'evento: senza, la sua attesa fallirebbe subito e rileggerebbe le notifiche in un ciclo
        // continuo (R20261121-001738-S11)
        threadNH = eventoN ? CreateThread(nullptr, 0, threadNotifiche, this, 0, nullptr) : nullptr;
        if (threadNH) SetThreadPriority(threadNH, THREAD_PRIORITY_BELOW_NORMAL);
    }
    if (!threadNH) {   // (senza thread: come prima, sul thread principale)
        Cronometro cr(this, "notifiche"); permessoN = lettoreN.leggi(listaN); letteN = true; return;
    }
    chiestaN = GetTickCount64();
    InterlockedIncrement(&genN);
    SetEvent(eventoN);
}

// elenco nuovo dal thread: se il pannello delle notifiche e' aperto cambia altezza con la molla e si ridisegna
inline auto Motore::notificheLette() -> void {
    if (!csNOk) return;   // (messaggio arrivato prima che il lettore esista: la sezione critica non c'e', S3)
    EnterCriticalSection(&csN);
    const bool vecchia = genLetta < genValida;
    if (!vecchia) { listaN = lettaN; permessoN = permessoLetto; }
    LeaveCriticalSection(&csN);
    if (vecchia) return;
    letteN = true;
    if (registro) { char b[80]; snprintf(b, 80, "notifiche lette: %zu (in %llu ms)", listaN.size(), GetTickCount64() - chiestaN); scrivi(b); }
    if (pannelloTipo != P_NOTIFICHE || pChiusura) return;
    const float nuova = altezzaVista(P_NOTIFICHE);
    if (nuova != PH) { PH = nuova; pAnimazione = true; }
    pSopra = pPremuto = -1; evidP.clear(); pDirty = true;
}

// all'uscita: si aspetta la lettura in corso (al massimo 2 s), poi il thread finisce
inline auto Motore::fermaNotifiche() -> void {
    // il lettore del thread principale (eliminare notifiche dal centro): rilasciato anche lui, sul suo thread
    // (R20261113-010114-S5); se serve ancora si riprepara da solo alla prossima eliminazione
    lettoreN.chiudi();
    if (!threadNH) return;
    fineN = 1; SetEvent(eventoN);
    WaitForSingleObject(threadNH, 2000);
    CloseHandle(threadNH); threadNH = nullptr;
}

inline auto Motore::quandoN(INT64 t) -> std::wstring {
    FILETIME f; GetSystemTimeAsFileTime(&f);
    const INT64 ora = ((INT64)f.dwHighDateTime << 32) | f.dwLowDateTime;
    const INT64 s = std::max<INT64>(0, (ora - t) / 10000000);
    wchar_t b[32];
    if (s < 60) return testi::t(L"adesso", L"now");
    if (s < 3600) { swprintf(b, 32, testi::t(L"%d min fa", L"%d min ago"), (int)(s / 60)); return b; }
    if (s < 86400) { swprintf(b, 32, testi::t(L"%d h fa", L"%d h ago"), (int)(s / 3600)); return b; }
    FILETIME ft = {(DWORD)t, (DWORD)(t >> 32)}, lt; SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &lt); FileTimeToSystemTime(&lt, &st);
    GetDateFormatEx(testi::locale(), 0, &st, testi::t(L"d MMM", L"MMM d"), b, 32, nullptr);
    return b;
}

inline auto Motore::disegnaNotifiche(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F scheda = scuro ? D2D1::ColorF(1, 1, 1, 0.07f) : D2D1::ColorF(1, 1, 1, 0.5f);
    // ora grande e data
    pennello->SetColor(ink);
    scrivi(testoOra, fmtGrande, {m, 8 * dpi, PW - m, 52 * dpi});
    std::wstring data = testoDataLunga; if (!data.empty()) data[0] = (wchar_t)towupper(data[0]);
    pennello->SetColor(tenue);
    scrivi(data, fmtVoce, {m + 2 * dpi, 52 * dpi, PW - m, 72 * dpi});

    // calendario del mese, oggi in un cerchio blu. Gregoriano: la settimana inizia di lunedi', come sempre. Con un
    // altro calendario scelto in Windows (persiano, hijri, ebraico, giapponese...; issue #24) mese, giorni e oggi sono
    // i suoi (calendario.h, ICU di Windows) e la settimana parte dal primo giorno scelto in Windows
    const float ct = N_TESTA * dpi, cb = ct + (N_CAL - 10) * dpi;
    pennello->SetColor(scheda);
    dc->FillRoundedRectangle({{m, ct, PW - m, cb}, 12 * dpi, 12 * dpi}, pennello);
    SYSTEMTIME oggi; GetLocalTime(&oggi);
    const calendario::Mese& cm = calendario::meseUtente(testi::locale());
    std::wstring mese;
    // (il primo giorno della settimana scelto in Windows vale anche per il gregoriano: prima solo per i calendari di
    // ICU, e con la domenica scelta la griglia gregoriana partiva comunque di lunedi', R20261121-001738-S17)
    int giorni = 0, inizio = 0, oggiG = oggi.wDay;   // inizio: colonna del primo del mese
    const int primoSett = calendario::primoGiornoUtente();
    if (cm.ok) {
        mese = cm.titolo; giorni = cm.giorni; oggiG = cm.oggi;
        inizio = (cm.lunediPrimo - primoSett + 7) % 7;
    } else {
        wchar_t b[64] = L""; GetDateFormatEx(testi::locale(), 0, &oggi, L"MMMM yyyy", b, 64, nullptr);
        mese = b;
        if (!mese.empty()) mese[0] = (wchar_t)towupper(mese[0]);
        SYSTEMTIME primo = oggi; primo.wDay = 1;
        FILETIME fp; SystemTimeToFileTime(&primo, &fp); FileTimeToSystemTime(&fp, &primo);   // giorno della settimana del primo
        inizio = ((primo.wDayOfWeek + 6) % 7 - primoSett + 7) % 7;   // (wDayOfWeek + 6) % 7: 0 = lunedi'
        static const int giorniMese[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        giorni = giorniMese[oggi.wMonth - 1];
        if (oggi.wMonth == 2 && ((oggi.wYear % 4 == 0 && oggi.wYear % 100 != 0) || oggi.wYear % 400 == 0)) giorni = 29;
    }
    pennello->SetColor(ink);
    scrivi(mese, fmtVoce, {m + 12 * dpi, ct + 8 * dpi, PW - m, ct + 28 * dpi});
    const float cw = (PW - 2 * m - 16 * dpi) / 7, x0 = m + 8 * dpi, rh = 18 * dpi, y0 = ct + 54 * dpi;
    for (int g = 0; g < 7; g++) {   // iniziali dei giorni nella lingua dell'utente (lunedi' 1/1/2024), dal primo giorno
        SYSTEMTIME s{}; s.wYear = 2024; s.wMonth = 1; s.wDay = (WORD)(1 + (g + primoSett) % 7);
        wchar_t n[16] = L""; GetDateFormatEx(testi::locale(), 0, &s, L"ddd", n, 16, nullptr);
        std::wstring iniziale(1, (wchar_t)towupper(n[0]));
        pennello->SetColor(tenue);
        scrivi(iniziale, fmtNome, {x0 + g * cw, ct + 32 * dpi, x0 + (g + 1) * cw, ct + 48 * dpi});
    }
    for (int d = 1; d <= giorni; d++) {
        const int cella = inizio + d - 1;
        const float x = x0 + (cella % 7) * cw, y = y0 + (cella / 7) * rh;
        if (d == oggiG) {
            pennello->SetColor(D2D1::ColorF(0.04f, 0.52f, 1.0f, 1));
            dc->FillEllipse({{x + cw / 2, y + rh / 2}, 9 * dpi, 9 * dpi}, pennello);
            pennello->SetColor(D2D1::ColorF(1, 1, 1, 1));
        } else pennello->SetColor((cella + primoSett) % 7 >= 5 ? tenue : ink);   // sabato e domenica piu' tenui
        scrivi(std::to_wstring(d), fmtNome, {x, y, x + cw, y + rh});
    }

    // notifiche
    const float nt = (N_TESTA + N_CAL) * dpi;
    pennello->SetColor(ink);
    scrivi(testi::t(L"Notifiche", L"Notifications"), fmtTitolo, {m, nt, PW - m, nt + 28 * dpi});
    if (permessoN && !listaN.empty()) {
        const float lw = larghezzaTesto(testi::t(L"Cancella tutto", L"Clear all"), fmtSotto) + 16 * dpi;
        const D2D1_RECT_F rc = {PW - m - lw, nt + 3 * dpi, PW - m, nt + 25 * dpi};
        evidenzia(aggiungi(rc, A_CANCELLA, 0), rc, scuro, 11 * dpi);
        pennello->SetColor(D2D1::ColorF(0.04f, 0.52f, 1.0f, 1));
        scrivi(testi::t(L"Cancella tutto", L"Clear all"), fmtSotto, {rc.left + 8 * dpi, rc.top, rc.right, rc.bottom});
    }
    float y = nt + N_TITOLO * dpi;
    if (!permessoN || listaN.empty()) {
        pennello->SetColor(scheda);
        dc->FillRoundedRectangle({{m, y, PW - m, y + 46 * dpi}, 12 * dpi, 12 * dpi}, pennello);
        pennello->SetColor(tenue);
        // (prima lettura ancora in corso: "…", non "consenti l'accesso", che sarebbe falso)
        scrivi(!letteN ? L"…" : permessoN ? testi::t(L"Nessuna notifica", L"No notifications")
                         : testi::t(L"Consenti l'accesso alle notifiche nelle impostazioni", L"Allow access to notifications in Settings"),
               fmtSotto, {m + 14 * dpi, y, PW - m - 10 * dpi, y + 46 * dpi});
    } else {
        const int quante = schedeVisibili();
        for (int i = 0; i < quante; i++) {
            const notifiche::Notifica& n = listaN[i];
            const D2D1_RECT_F r = {m, y, PW - m, y + (N_SCHEDA - 8) * dpi};
            pennello->SetColor(scheda);
            dc->FillRoundedRectangle({r, 12 * dpi, 12 * dpi}, pennello);
            const int e = aggiungi(r, A_NOTIFICA, i);
            evidenzia(e, r, scuro, 12 * dpi);
            // icona dell'app (dal suo AppUserModelID): la prepara il thread delle icone, intanto l'iniziale
            auto it = iconeN.find(n.aumid);
            if (it == iconeN.end()) {
                it = iconeN.emplace(n.aumid, nullptr).first;
                // l'icona dall'eseguibile se il dock conosce l'app (quella vera), altrimenti dall'AppUserModelID
                const std::wstring exe = exeDiApp(n.aumid, n.app);
                if (!exe.empty()) { iconeNDaExe[exe] = n.aumid; chiediIcona(exe, 64); }
                else if (!n.aumid.empty()) chiediIcona(L"shell:AppsFolder\\" + n.aumid, 64);
            }
            const D2D1_RECT_F ri = {r.left + 12 * dpi, r.top + 12 * dpi, r.left + 40 * dpi, r.top + 40 * dpi};
            if (it != iconeN.end() && it->second) dc->DrawBitmap(it->second, ri, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            else {
                pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.6f));
                dc->FillRoundedRectangle({ri, 7 * dpi, 7 * dpi}, pennello);
                pennello->SetColor(D2D1::ColorF(1, 1, 1, 1));
                scrivi(std::wstring(1, n.app.empty() ? L'?' : (wchar_t)towupper(n.app[0])), fmtNome, ri);
            }
            const float tx = r.left + 50 * dpi;
            const std::wstring q = quandoN(n.quando);
            const float qw = larghezzaTesto(q, fmtSotto);
            const bool sopra = pMouseDentro && (pSopra == e || (pSopra == e + 1));
            pennello->SetColor(tenue);
            scrivi(n.app, fmtSotto, {tx, r.top + 8 * dpi, r.right - qw - 34 * dpi, r.top + 24 * dpi});
            if (!sopra) scrivi(q, fmtSotto, {r.right - qw - 12 * dpi, r.top + 8 * dpi, r.right, r.top + 24 * dpi});
            pennello->SetColor(ink);
            scrivi(n.titolo.empty() ? n.app : n.titolo, fmtVoce, {tx, r.top + 24 * dpi, r.right - 12 * dpi, r.top + 42 * dpi});
            pennello->SetColor(tenue);
            scrivi(n.testo, fmtSotto, {tx, r.top + 42 * dpi, r.right - 12 * dpi, r.bottom - 4 * dpi});
            // X per togliere la notifica, solo col mouse sopra
            const D2D1_RECT_F rx = {r.right - 30 * dpi, r.top + 6 * dpi, r.right - 6 * dpi, r.top + 30 * dpi};
            const int ex = aggiungi(rx, A_RIMUOVI, i);
            if (sopra) {
                const double h = evidenzia(ex, rx, scuro, 12 * dpi);
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.14f + 0.1f * (float)h) : D2D1::ColorF(0, 0, 0, 0.08f + 0.06f * (float)h));
                dc->FillEllipse({{(rx.left + rx.right) / 2, (rx.top + rx.bottom) / 2}, 10 * dpi, 10 * dpi}, pennello);
                pennello->SetColor(ink);
                linea(-3.5f, -3.5f, 3.5f, 3.5f, (rx.left + rx.right) / 2, (rx.top + rx.bottom) / 2, 1.5f);
                linea(3.5f, -3.5f, -3.5f, 3.5f, (rx.left + rx.right) / 2, (rx.top + rx.bottom) / 2, 1.5f);
            }
            y += N_SCHEDA * dpi;
        }
        if ((int)listaN.size() > quante) {
            wchar_t b[48]; swprintf(b, 48, testi::t(L"+ altre %d", L"+ %d more"), (int)listaN.size() - quante);
            pennello->SetColor(tenue);
            scrivi(b, fmtSotto, {m + 4 * dpi, y - 4 * dpi, PW - m, y + 16 * dpi});
        }
    }

    // piede: impostazioni delle notifiche
    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rp = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rp, A_IMPOST_NOTIFICHE, 0), rp, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Impostazioni notifiche", L"Notification settings"), fmtVoce, {m, rp.top, PW - m - 20 * dpi, rp.bottom});
    chevronDestra(PW - m - 4 * dpi, (rp.top + rp.bottom) / 2);
}

// ---- Monitor AI ----
static constexpr float AI_TESTA = 62, AI_SCHEDA = 66, AI_PIEDE = 48;

inline auto Motore::sincronizzaAI() -> void {
    const uint64_t v = aiMon.versione.load(std::memory_order_relaxed);
    if (v == aiVer) return;
    ai::Riepilogo nuovo = aiMon.copia();
    const bool aiAperto = (pannelloTipo == P_AI && !pChiusura);
    if (aiAperto) {
        aiLetto = true;
    } else {
        for (const auto& a : nuovo.agenti) {
            if (a.stato != ai::Stato::Completato && a.stato != ai::Stato::InAttesa) continue;
            bool giaNotato = false;
            for (const auto& old : aiStato.agenti) {
                if (old.id == a.id && old.stato == a.stato && old.aggiornatoT == a.aggiornatoT) {
                    giaNotato = true;
                    break;
                }
            }
            if (!giaNotato) { aiLetto = false; break; }
        }
    }
    bool haAvviso = false;
    int avvisoCode = 0;
    std::wstring avvisoMsg;
    if (aiVer > 0 && aiAvvisi && !comodita::silenzio()) {
        const ai::Agente* scelto = nullptr;
        int sceltoCode = -1;
        const wchar_t* sceltoSuf = nullptr;
        for (const auto& a : nuovo.agenti) {
            ai::Stato prev = ai::Stato::Inattivo;
            for (const auto& old : aiStato.agenti) {
                if (old.id == a.id) { prev = old.stato; break; }
            }
            int code = -1;
            const wchar_t* suf = nullptr;
            if (a.stato == ai::Stato::InAttesa && prev != ai::Stato::InAttesa) {
                code = 1;
                suf = testi::t(L"In attesa", L"Needs input");
            } else if (a.stato == ai::Stato::Errore && prev == ai::Stato::Occupato) {
                code = 2;
                suf = testi::t(L"Errore", L"Error");
            } else if (a.stato == ai::Stato::Completato && prev == ai::Stato::Occupato) {
                code = 0;
                suf = testi::t(L"Fatto", L"Done");
            }
            if (code < 0) continue;
            if (!scelto || (sceltoCode == 0 && code != 0)) {
                scelto = &a;
                sceltoCode = code;
                sceltoSuf = suf;
                if (sceltoCode != 0) break;
            }
        }
        if (scelto) {
            std::wstring label = !scelto->titolo.empty()
                ? scelto->titolo
                : (!scelto->nome.empty() ? scelto->nome : ai::dettagli::nomeFonte(scelto->fonte));
            if (label.size() > 28) {
                label.resize(27);
                if (!label.empty() && label.back() >= 0xD800 && label.back() <= 0xDBFF) label.pop_back();
                while (!label.empty() && label.back() == L' ') label.pop_back();
                label += L"…";
            }
            haAvviso = true;
            avvisoCode = sceltoCode;
            avvisoMsg = label + L" · " + sceltoSuf;
        }
    }
    aiStato = std::move(nuovo);
    aiVer = v;
    dirty = true;
    if (mostraAI && aiNascondiCLI) {
        const auto primaCli = aiCliFinestre;
        aggiornaCLIAINascoste();
        if (aiCliFinestre != primaCli) {
            appDaAggiornare = true;
            if (attivo) aggiornaApp();
            controllaFinestre(true);
        }
    } else if (!aiCliNascosteSwHide.empty() || !aiCliFinestre.empty()) {
        ripristinaCLIAINascoste();
        appDaAggiornare = true;
        if (attivo) aggiornaApp();
    }
    if (haAvviso) ilNotch().avviso(avvisoMsg, sensori::S_AI, avvisoCode, true);
    if (aiAperto) {
        const float nuova = altezzaVista(P_AI);
        if (nuova != PH) { PH = nuova; pAnimazione = true; }
        pSopra = pPremuto = -1;
        evidP.clear();
        pDirty = true;
    }
}

inline auto Motore::altezzaAI() const -> float {
    const float corpo = aiStato.agenti.empty() ? 72.0f : (float)aiStato.agenti.size() * AI_SCHEDA + 6.0f;
    return std::min(altezzaMassimaP(), std::round((AI_TESTA + corpo + AI_PIEDE) * dpi));
}

inline auto Motore::focusAgente(const ai::Agente& a) -> void {
    HWND target = ai::trovaEAttivaFinestraAgente(a, &aiCliNascosteSwHide);
    if (target) {
        aiCliNascosteSwHide.erase(target);
        chiudiPannello();
        if (IsIconic(target)) ShowWindow(target, SW_RESTORE);
        portaDavanti(target);
        return;
    }
    if (!a.cwd.empty() && GetFileAttributesW(a.cwd.c_str()) != INVALID_FILE_ATTRIBUTES) {
        chiudiPannello();
        ShellExecuteW(nullptr, L"open", a.cwd.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

inline auto Motore::disegnaAI(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi;
    const float rp = std::max(6.0f, raggio::vetro() - 10.0f) * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F scheda = scuro ? D2D1::ColorF(1, 1, 1, 0.08f) : D2D1::ColorF(1, 1, 1, 0.52f);
    const D2D1_COLOR_F blu = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1);

    auto coloreStato = [&](ai::Stato st) -> D2D1_COLOR_F {
        switch (st) {
            case ai::Stato::Occupato:   return D2D1::ColorF(0.20f, 0.76f, 1.0f, 1.0f);
            case ai::Stato::InAttesa:   return D2D1::ColorF(0.98f, 0.65f, 0.12f, 1.0f);
            case ai::Stato::Errore:     return D2D1::ColorF(0.95f, 0.28f, 0.25f, 1.0f);
            case ai::Stato::Completato: return D2D1::ColorF(0.20f, 0.78f, 0.35f, 1.0f);
            case ai::Stato::Inattivo:   return scuro ? D2D1::ColorF(1, 1, 1, 0.38f) : D2D1::ColorF(0, 0, 0, 0.32f);
        }
        return tenue;
    };
    auto testoStato = [&](ai::Stato st) -> std::wstring {
        switch (st) {
            case ai::Stato::Occupato:   return testi::t(L"Occupato", L"Busy");
            case ai::Stato::InAttesa:   return testi::t(L"In attesa", L"Waiting");
            case ai::Stato::Errore:     return testi::t(L"Errore", L"Error");
            case ai::Stato::Completato: return testi::t(L"Fatto", L"Done");
            case ai::Stato::Inattivo:   return testi::t(L"Inattivo", L"Idle");
        }
        return L"";
    };

    // Testata interna: titolo, pillola stato, pulsante Pulisci, pulsante Nuova chat, totale token
    const std::wstring titolo = testi::t(L"Monitor AI", L"AI Monitor");
    const float lt = larghezzaTesto(titolo, fmtTitolo);
    pennello->SetColor(ink);
    scrivi(titolo, fmtTitolo, {m, 10 * dpi, m + lt + 8 * dpi, 34 * dpi});

    const D2D1_RECT_F rPlus = {PW - m - 24 * dpi, 10 * dpi, PW - m, 34 * dpi};
    pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f));
    dc->FillRoundedRectangle({rPlus, 12 * dpi, 12 * dpi}, pennello);
    evidenzia(aggiungi(rPlus, A_AI_NUOVA_CHAT, 0), rPlus, scuro, 12 * dpi);
    {
        const float cxP = (rPlus.left + rPlus.right) / 2, cyP = (rPlus.top + rPlus.bottom) / 2, arm = 4.5f * dpi;
        pennello->SetColor(ink);
        dc->DrawLine({cxP - arm, cyP}, {cxP + arm, cyP}, pennello, 1.6f * dpi, tratto);
        dc->DrawLine({cxP, cyP - arm}, {cxP, cyP + arm}, pennello, 1.6f * dpi, tratto);
    }

    const bool haCompletati = std::any_of(aiStato.agenti.begin(), aiStato.agenti.end(), [](const ai::Agente& a) {
        return a.stato == ai::Stato::Completato || a.stato == ai::Stato::Errore;
    });
    float limPill = rPlus.left - 8 * dpi;
    if (haCompletati) {
        const std::wstring cl = testi::t(L"Pulisci", L"Clear");
        const float cw = larghezzaTesto(cl, fmtSotto) + 18 * dpi;
        const D2D1_RECT_F rc = {rPlus.left - 6 * dpi - cw, 11 * dpi, rPlus.left - 6 * dpi, 33 * dpi};
        evidenzia(aggiungi(rc, A_AI_PULISCI, 0), rc, scuro, 11 * dpi);
        pennello->SetColor(blu);
        scrivi(cl, fmtNome, rc);
        limPill = rc.left - 8 * dpi;
    }

    std::wstring pillTxt;
    if (aiStato.occupati > 0) pillTxt = std::to_wstring(aiStato.occupati) + testi::t(L" attivi", L" Busy");
    else if (aiStato.inAttesa > 0) pillTxt = testi::t(L"In attesa", L"Waiting");
    else if (aiStato.statoGlobale == ai::Stato::Errore) pillTxt = testi::t(L"Errore", L"Error");
    else if (aiStato.completati > 0) pillTxt = testi::t(L"Fatto", L"Done");
    else pillTxt = testi::t(L"Inattivo", L"Idle");

    const float px0 = m + lt + 12 * dpi;
    const float pw = std::min(larghezzaTesto(pillTxt, fmtNome) + 16 * dpi, std::max(0.0f, limPill - px0));
    if (pw >= 24 * dpi) {
        const D2D1_RECT_F rpPill = {px0, 13 * dpi, px0 + pw, 31 * dpi};
        const D2D1_COLOR_F scCol = coloreStato(aiStato.statoGlobale);
        pennello->SetColor(aiStato.statoGlobale == ai::Stato::Inattivo
                           ? (scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f))
                           : D2D1::ColorF(scCol.r, scCol.g, scCol.b, 0.18f));
        dc->FillRoundedRectangle({rpPill, 9 * dpi, 9 * dpi}, pennello);
        pennello->SetColor(aiStato.statoGlobale == ai::Stato::Inattivo ? tenue : scCol);
        scrivi(pillTxt, fmtNome, rpPill);
    }

    std::wstring sommario;
    if (aiStato.agenti.empty()) {
        sommario = testi::t(L"Nessuna sessione attiva", L"No active sessions");
    } else {
        const int nSess = (int)aiStato.agenti.size();
        if (nSess == 1) {
            sommario = testi::t(L"1 sessione", L"1 session");
        } else {
            wchar_t b[48];
            swprintf(b, 48, testi::t(L"%d sessioni", L"%d sessions"), nSess);
            sommario = b;
        }
        const uint64_t tokTot = aiStato.tokInTot + aiStato.tokOutTot;
        if (tokTot > 0) {
            sommario += L" · " + ai::formattaToken(tokTot) + L" " + testi::t(L"token", L"tokens");
        }
    }
    pennello->SetColor(tenue);
    scrivi(sommario, fmtSotto, {m, 36 * dpi, PW - m, 54 * dpi});

    const float listTop = AI_TESTA * dpi;
    const float listBottom = PH - AI_PIEDE * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({m, listTop - 2 * dpi}, {PW - m, listTop - 2 * dpi}, pennello, 1.0f);

    if (aiStato.agenti.empty()) {
        aiScroll = 0;
        aiScrollMax = 0;
        const D2D1_RECT_F re = {m, listTop + 8 * dpi, PW - m, listTop + 66 * dpi};
        pennello->SetColor(scheda);
        dc->FillRoundedRectangle({re, rp, rp}, pennello);
        pennello->SetColor(ink);
        scrivi(testi::t(L"Nessun agente AI attivo", L"No active AI agents"), fmtVoce, {re.left + 14 * dpi, re.top + 10 * dpi, re.right - 14 * dpi, re.top + 30 * dpi});
        pennello->SetColor(tenue);
        scrivi(testi::t(L"Avvia Antigravity, Claude Code o Ollama, o abilita gli hook CLI", L"Start Antigravity, Claude Code or Ollama, or enable CLI hooks"), fmtSotto, {re.left + 14 * dpi, re.top + 30 * dpi, re.right - 14 * dpi, re.bottom - 8 * dpi});
    } else {
        const double nowEpoch = ai::dettagli::adessoEpoch();
        const float contentH = (float)aiStato.agenti.size() * AI_SCHEDA * dpi;
        const float viewH = std::max(0.0f, listBottom - listTop - 6 * dpi);
        aiScrollMax = std::max(0.0f, contentH - viewH);
        aiScroll = std::clamp(aiScroll, 0.0f, aiScrollMax);

        dc->PushAxisAlignedClip({0, listTop, PW, listBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
        const size_t zona0 = elementi.size();
        for (size_t i = 0; i < aiStato.agenti.size(); i++) {
            const float cy0 = listTop + 6 * dpi + (float)i * AI_SCHEDA * dpi - aiScroll;
            if (cy0 + (AI_SCHEDA - 6) * dpi < listTop || cy0 > listBottom) continue;
            const ai::Agente& a = aiStato.agenti[i];
            const D2D1_RECT_F r = {m, cy0, PW - m, cy0 + (AI_SCHEDA - 6) * dpi};
            pennello->SetColor(scheda);
            dc->FillRoundedRectangle({r, rp, rp}, pennello);
            evidenzia(aggiungi(r, A_AI_AGENTE, (int)i), r, scuro, rp);

            const D2D1_COLOR_F dotCol = coloreStato(a.stato);
            const D2D1_POINT_2F dotC = {r.left + 16 * dpi, r.top + 20 * dpi};
            if (a.stato == ai::Stato::Occupato) {
                const float pulse = 0.5f + 0.5f * std::sin((float)adesso() * 3.8f);
                const float haloR = (6.5f + 2.5f * pulse) * dpi;
                const float haloA = 0.15f + 0.23f * pulse;
                pennello->SetColor(D2D1::ColorF(dotCol.r, dotCol.g, dotCol.b, haloA));
                dc->FillEllipse({dotC, haloR, haloR}, pennello);
                const float coreR = (3.6f + 0.7f * pulse) * dpi;
                pennello->SetColor(dotCol);
                dc->FillEllipse({dotC, coreR, coreR}, pennello);
                pAnimazione = true;
            } else {
                pennello->SetColor(dotCol);
                dc->FillEllipse({dotC, 4.0f * dpi, 4.0f * dpi}, pennello);
            }

            float limTit = r.right - 12 * dpi;
            std::wstring pill;
            D2D1_COLOR_F pillBg = scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f);
            D2D1_COLOR_F pillFg = tenue;
            if (a.ctxTok > 0 && a.ctxMax > 0) {
                const int pct = std::clamp((int)std::lround(100.0 * (double)a.ctxTok / (double)a.ctxMax), 1, 100);
                wchar_t b[32];
                swprintf(b, 32, L"%d%% ctx", pct);
                pill = b;
                if (pct >= 85) {
                    const D2D1_COLOR_F rosso = scuro ? D2D1::ColorF(1.0f, 0.42f, 0.38f, 1.0f) : D2D1::ColorF(0.86f, 0.22f, 0.20f, 1.0f);
                    pillBg = D2D1::ColorF(rosso.r, rosso.g, rosso.b, scuro ? 0.20f : 0.14f);
                    pillFg = rosso;
                } else if (pct >= 65) {
                    const D2D1_COLOR_F ambra = scuro ? D2D1::ColorF(0.98f, 0.72f, 0.25f, 1.0f) : D2D1::ColorF(0.82f, 0.50f, 0.04f, 1.0f);
                    pillBg = D2D1::ColorF(ambra.r, ambra.g, ambra.b, scuro ? 0.20f : 0.14f);
                    pillFg = ambra;
                }
            } else if (a.tokIn + a.tokOut > 0) {
                pill = ai::formattaToken(a.tokIn + a.tokOut) + L" tok";
            }
            if (!pill.empty()) {
                const float tw = std::max(34 * dpi, larghezzaTesto(pill, fmtNome) + 14 * dpi);
                const D2D1_RECT_F rt = {r.right - tw - 10 * dpi, r.top + 10 * dpi, r.right - 10 * dpi, r.top + 28 * dpi};
                pennello->SetColor(pillBg);
                dc->FillRoundedRectangle({rt, 9 * dpi, 9 * dpi}, pennello);
                pennello->SetColor(pillFg);
                scrivi(pill, fmtNome, rt);
                limTit = rt.left - 8 * dpi;
            }

            const std::wstring src = a.fonte == ai::Fonte::Processo ? a.nome : ai::dettagli::nomeFonte(a.fonte);
            const std::wstring riga1 = !a.titolo.empty() ? a.titolo : src;
            pennello->SetColor(ink);
            scrivi(riga1, fmtVoce, {r.left + 28 * dpi, r.top + 10 * dpi, limTit, r.top + 30 * dpi});

            std::wstring riga2 = src;
            const std::wstring modPretty = ai::formattaModello(a.modello);
            if (!modPretty.empty()) riga2 += (riga2.empty() ? L"" : L" · ") + modPretty;
            std::wstring det;
            if (!a.strumento.empty()) {
                det = a.strumento;
            } else {
                det = testoStato(a.stato);
                if (a.stato != ai::Stato::Occupato && a.aggiornatoT > 0) {
                    const std::wstring tempoFa = ai::formattaTempoFa(a.aggiornatoT, nowEpoch);
                    if (!tempoFa.empty()) {
                        if (a.stato == ai::Stato::Completato || a.stato == ai::Stato::Errore) {
                            wchar_t b[64];
                            swprintf(b, 64, testi::t(L"%ls %ls fa", L"%ls %ls ago"), det.c_str(), tempoFa.c_str());
                            det = b;
                        } else {
                            det += L" " + tempoFa;
                        }
                    }
                }
            }
            if (!det.empty()) riga2 += (riga2.empty() ? L"" : L" · ") + det;
            pennello->SetColor(tenue);
            scrivi(riga2, fmtSotto, {r.left + 28 * dpi, r.top + 32 * dpi, r.right - 12 * dpi, r.bottom - 8 * dpi});
        }
        dc->PopAxisAlignedClip();

        for (size_t k = zona0; k < elementi.size();) {
            D2D1_RECT_F& zr = elementi[k].r;
            zr.top = std::max(zr.top, listTop);
            zr.bottom = std::min(zr.bottom, listBottom);
            if (zr.bottom <= zr.top) elementi.erase(elementi.begin() + (std::ptrdiff_t)k);
            else k++;
        }

        if (aiScrollMax > 0) {
            const float hb = std::max(18 * dpi, viewH * viewH / contentH);
            const float yb = listTop + 4 * dpi + (viewH - hb) * (aiScroll / aiScrollMax);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.22f) : D2D1::ColorF(0, 0, 0, 0.16f));
            dc->FillRoundedRectangle({{PW - 7 * dpi, yb, PW - 4 * dpi, yb + hb}, 1.5f * dpi, 1.5f * dpi}, pennello);
        }
    }

    // Piede: stato hook CLI
    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rPiede = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rPiede, A_AI_HOOK_MENU, 0), rPiede, scuro, 6 * dpi);
    pennello->SetColor(ink);
    scrivi(testi::t(L"Hook CLI", L"CLI Hooks"), fmtVoce, {m, rPiede.top, PW * 0.55f, rPiede.bottom});

    const bool hAg = ai::hookAntigravityInstallati(), hCl = ai::hookClaudeInstallati();
    const std::wstring hSum = (hAg && hCl) ? L"Antigravity · Claude"
                            : hAg ? L"Antigravity"
                            : hCl ? L"Claude"
                            : std::wstring(testi::t(L"Spenti", L"Off"));
    pennello->SetColor(tenue);
    const float sw = larghezzaTesto(hSum, fmtSotto);
    scrivi(hSum, fmtSotto, {PW - m - sw - 16 * dpi, rPiede.top, PW - m - 14 * dpi, rPiede.bottom});
    chevronDestra(PW - m - 4 * dpi, (rPiede.top + rPiede.bottom) / 2);
}

// ---- Widget personalizzati (JSON) ----
static constexpr float WP_TESTA = 62, WP_TESTA_COMP = 52, WP_SCHEDA = 70, WP_PIEDE = 48;

inline auto Motore::sincronizzaWPlugin() -> void {
    const uint64_t v = wplugMon.versione.load(std::memory_order_relaxed);
    if (v == wplugVer) return;
    wplugin::Riepilogo nuovo = wplugMon.copia();
    auto attivaFirma = [](const wplugin::Riepilogo& r) {
        std::vector<std::pair<std::wstring, std::wstring>> out;
        for (const auto& w : r.widgets) if (w.abilitato) out.emplace_back(w.id, w.nome);
        return out;
    };
    const bool listaCambiata = attivaFirma(nuovo) != attivaFirma(wplugStato);
    wplugStato = std::move(nuovo);
    wplugVer = v;
    if (listaCambiata && attivo) aggiornaApp();
    dirty = true;
    if (pannelloTipo == P_WPLUGIN && !pChiusura) {
        const wplugin::Widget* pw = trovaWPlugin(wplugIdAperto);
        if (!pw || !pw->abilitato) {
            chiudiPannello();
        } else {
            const float nuova = altezzaVista(P_WPLUGIN);
            if (nuova != PH) { PH = nuova; pAnimazione = true; }
            pSopra = pPremuto = -1;
            evidP.clear();
            pDirty = true;
        }
    }
}

inline auto Motore::apriWPlugin(const std::wstring& id) -> void {
    if (!attivo || nascostoSchermoIntero || id.empty()) return;
    if (lAperto) {
        wplugIdAperto = id;
        if (!lChiusura) chiudiLauncher();
        if (dopo != 2) apriDopo(2, P_WPLUGIN);
        return;
    }
    if (pannelloTipo == P_WPLUGIN && !pChiusura && wplugIdAperto == id) {
        chiudiPannello();
        return;
    }
    if (pannelloTipo != P_NESSUNO && !(pannelloTipo == P_WPLUGIN && pChiusura && wplugIdAperto == id)) {
        nascondiPannello();
    }
    wplugIdAperto = id;
    wplugScroll = 0;
    apriPannello(P_WPLUGIN);
}

inline auto Motore::altezzaWPlugin() const -> float {
    const wplugin::Widget* pw = trovaWPlugin(wplugIdAperto);
    const float testa = (pw && !pw->sottotitolo.empty()) ? WP_TESTA : WP_TESTA_COMP;
    const float corpo = (!pw || pw->elementi.empty()) ? 74.0f : (float)pw->elementi.size() * WP_SCHEDA + 6.0f;
    return std::min(altezzaMassimaP(), std::round((testa + corpo + WP_PIEDE) * dpi));
}

inline auto Motore::disegnaWPlugin(bool scuro, D2D1_COLOR_F ink) -> void {
    const wplugin::Widget* pw = trovaWPlugin(wplugIdAperto);
    if (!pw) return;
    const wplugin::Widget& w = *pw;
    const float m = 16 * dpi;
    const float rp = std::max(6.0f, raggio::vetro() - 10.0f) * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.6f};
    const D2D1_COLOR_F scheda = scuro ? D2D1::ColorF(1, 1, 1, 0.08f) : D2D1::ColorF(1, 1, 1, 0.52f);
    const float testaH = w.sottotitolo.empty() ? WP_TESTA_COMP : WP_TESTA;

    const float togW = 40 * dpi, togH = 22 * dpi;
    const float togX = PW - m - togW;
    const float togY = w.sottotitolo.empty() ? 15 * dpi : 11 * dpi;
    const float rightLimit = w.haToggle ? (togX - 10 * dpi) : (PW - m);

    float pwPill = 0;
    D2D1_COLOR_F pillBg = scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f);
    D2D1_COLOR_F pillFg = tenue;
    if (!w.stato.empty()) {
        pwPill = std::min(larghezzaTesto(w.stato, fmtNome) + 16 * dpi, (rightLimit - m) * 0.45f);
        if (w.statoColore.valido) {
            pillFg = D2D1::ColorF(w.statoColore.r, w.statoColore.g, w.statoColore.b, 1.0f);
            pillBg = D2D1::ColorF(pillFg.r, pillFg.g, pillFg.b, scuro ? 0.20f : 0.14f);
        } else {
            pillFg = scuro ? D2D1::ColorF(0.40f, 0.68f, 1.0f, 1.0f) : D2D1::ColorF(0.0f, 0.42f, 0.95f, 1.0f);
            pillBg = D2D1::ColorF(pillFg.r, pillFg.g, pillFg.b, scuro ? 0.20f : 0.14f);
        }
    }

    const float titleTop = w.sottotitolo.empty() ? 14 * dpi : 10 * dpi;
    const float titleBot = titleTop + 24 * dpi;
    const float maxTitleW = std::max(40 * dpi, rightLimit - m - (pwPill >= 24 * dpi ? pwPill + 12 * dpi : 0));
    const float lt = std::min(larghezzaTesto(w.nome, fmtTitolo), maxTitleW);
    pennello->SetColor(ink);
    scrivi(w.nome, fmtTitolo, {m, titleTop, std::min(rightLimit, m + lt + 6 * dpi), titleBot});

    if (pwPill >= 24 * dpi) {
        const float px0 = m + lt + 12 * dpi;
        const float pTop = w.sottotitolo.empty() ? 17 * dpi : 13 * dpi;
        const D2D1_RECT_F rpPill = {px0, pTop, std::min(rightLimit, px0 + pwPill), pTop + 18 * dpi};
        if (rpPill.right - rpPill.left >= 20 * dpi) {
            pennello->SetColor(pillBg);
            dc->FillRoundedRectangle({rpPill, 9 * dpi, 9 * dpi}, pennello);
            pennello->SetColor(pillFg);
            scrivi(w.stato, fmtNome, rpPill);
        }
    }

    if (w.haToggle) {
        const D2D1_RECT_F togRect = {togX, togY, togX + togW, togY + togH};
        const D2D1_RECT_F togHit = {togX - 4 * dpi, togY - 4 * dpi, togX + togW + 4 * dpi, togY + togH + 4 * dpi};
        const int eTog = aggiungi(togHit, A_WPLUGIN_TOGGLE, 0);
        const bool hover = (eTog == pSopra && pMouseDentro);
        D2D1_COLOR_F trackCol;
        if (w.toggleStato) {
            if (w.statoColore.valido) {
                trackCol = D2D1::ColorF(w.statoColore.r, w.statoColore.g, w.statoColore.b, 1.0f);
            } else if (w.iconaColore.valido) {
                trackCol = D2D1::ColorF(w.iconaColore.r, w.iconaColore.g, w.iconaColore.b, 1.0f);
            } else {
                trackCol = D2D1::ColorF(0.19f, 0.82f, 0.35f, 1.0f);
            }
            if (hover) {
                trackCol.r += (1.0f - trackCol.r) * 0.14f;
                trackCol.g += (1.0f - trackCol.g) * 0.14f;
                trackCol.b += (1.0f - trackCol.b) * 0.14f;
            }
        } else {
            trackCol = scuro
                ? D2D1::ColorF(1, 1, 1, hover ? 0.24f : 0.16f)
                : D2D1::ColorF(0, 0, 0, hover ? 0.20f : 0.14f);
        }
        pennello->SetColor(trackCol);
        dc->FillRoundedRectangle({togRect, togH * 0.5f, togH * 0.5f}, pennello);

        const float knobR = togH * 0.5f - 2.5f * dpi;
        const float knobX = w.toggleStato ? (togX + togW - togH * 0.5f) : (togX + togH * 0.5f);
        const float knobY = togY + togH * 0.5f;
        pennello->SetColor(D2D1::ColorF(0, 0, 0, 0.14f));
        dc->FillEllipse({{knobX, knobY + 0.8f * dpi}, knobR, knobR}, pennello);
        pennello->SetColor(D2D1::ColorF(1, 1, 1, (eTog == pPremuto) ? 0.92f : 1.0f));
        dc->FillEllipse({{knobX, knobY}, knobR, knobR}, pennello);
    }

    if (!w.sottotitolo.empty()) {
        pennello->SetColor(tenue);
        scrivi(w.sottotitolo, fmtSotto, {m, 36 * dpi, PW - m, 54 * dpi});
    }

    const float listTop = testaH * dpi;
    const float listBottom = PH - WP_PIEDE * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.08f));
    dc->DrawLine({m, listTop - 2 * dpi}, {PW - m, listTop - 2 * dpi}, pennello, 1.0f);

    if (w.elementi.empty()) {
        wplugScroll = 0;
        wplugScrollMax = 0;
        const D2D1_RECT_F re = {m, listTop + 8 * dpi, PW - m, listTop + 68 * dpi};
        pennello->SetColor(scheda);
        dc->FillRoundedRectangle({re, rp, rp}, pennello);
        pennello->SetColor(ink);
        scrivi(testi::t(L"Nessun elemento", L"No items"), fmtVoce, {re.left + 14 * dpi, re.top + 10 * dpi, re.right - 14 * dpi, re.top + 30 * dpi});
        pennello->SetColor(tenue);
        scrivi(testi::t(L"Aggiorna il file JSON per mostrare dati", L"Update the JSON file to display items"),
               fmtSotto, {re.left + 14 * dpi, re.top + 31 * dpi, re.right - 14 * dpi, re.bottom - 8 * dpi});
    } else {
        const float contentH = (float)w.elementi.size() * WP_SCHEDA * dpi;
        const float viewH = std::max(0.0f, listBottom - listTop - 6 * dpi);
        wplugScrollMax = std::max(0.0f, contentH - viewH);
        wplugScroll = std::clamp(wplugScroll, 0.0f, wplugScrollMax);

        dc->PushAxisAlignedClip({0, listTop, PW, listBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
        const size_t zona0 = elementi.size();
        for (size_t i = 0; i < w.elementi.size(); i++) {
            const float cy0 = listTop + 6 * dpi + (float)i * WP_SCHEDA * dpi - wplugScroll;
            if (cy0 + (WP_SCHEDA - 6) * dpi < listTop || cy0 > listBottom) continue;
            const wplugin::Elemento& el = w.elementi[i];
            const D2D1_RECT_F r = {m, cy0, PW - m, cy0 + (WP_SCHEDA - 6) * dpi};
            pennello->SetColor(scheda);
            dc->FillRoundedRectangle({r, rp, rp}, pennello);
            if (!el.url.empty() || !el.copia.empty()) {
                evidenzia(aggiungi(r, A_WPLUGIN_ITEM, (int)i), r, scuro, rp);
            }

            float tx = r.left + 14 * dpi;
            if (el.colore.valido) {
                pennello->SetColor(D2D1::ColorF(el.colore.r, el.colore.g, el.colore.b, 1.0f));
                dc->FillEllipse({{r.left + 16 * dpi, r.top + 20 * dpi}, 4.0f * dpi, 4.0f * dpi}, pennello);
                tx = r.left + 28 * dpi;
            }

            float limTit = r.right - 12 * dpi;
            if (!el.badge.empty()) {
                const float tw = std::clamp(larghezzaTesto(el.badge, fmtNome) + 14 * dpi, 34 * dpi, 120 * dpi);
                const D2D1_RECT_F rt = {r.right - tw - 10 * dpi, r.top + 10 * dpi, r.right - 10 * dpi, r.top + 28 * dpi};
                const D2D1_COLOR_F bc = el.colore.valido ? D2D1::ColorF(el.colore.r, el.colore.g, el.colore.b, 1.0f) : tenue;
                pennello->SetColor(el.colore.valido
                                   ? D2D1::ColorF(bc.r, bc.g, bc.b, scuro ? 0.20f : 0.14f)
                                   : (scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.06f)));
                dc->FillRoundedRectangle({rt, 9 * dpi, 9 * dpi}, pennello);
                pennello->SetColor(bc);
                scrivi(el.badge, fmtNome, rt);
                limTit = rt.left - 8 * dpi;
            }

            if (!el.titolo.empty()) {
                pennello->SetColor(ink);
                scrivi(el.titolo, fmtVoce, {tx, r.top + 10 * dpi, limTit, r.top + 30 * dpi});
            }
            if (!el.sotto.empty()) {
                pennello->SetColor(tenue);
                scrivi(el.sotto, fmtSotto, {tx, r.top + 31 * dpi, r.right - 12 * dpi, r.top + 49 * dpi});
            }

            if (el.progresso >= 0) {
                const D2D1_RECT_F track = {r.left + 12 * dpi, r.bottom - 7.5f * dpi, r.right - 12 * dpi, r.bottom - 4.5f * dpi};
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f) : D2D1::ColorF(0, 0, 0, 0.08f));
                dc->FillRoundedRectangle({track, 1.5f * dpi, 1.5f * dpi}, pennello);
                if (el.progresso > 0) {
                    const float fw = std::max(3.0f * dpi, (track.right - track.left) * (std::clamp(el.progresso, 0, 100) / 100.0f));
                    const D2D1_COLOR_F barCol = el.colore.valido
                        ? D2D1::ColorF(el.colore.r, el.colore.g, el.colore.b, 1.0f)
                        : D2D1::ColorF(0.04f, 0.52f, 1.0f, 1.0f);
                    pennello->SetColor(barCol);
                    dc->FillRoundedRectangle({{track.left, track.top, track.left + fw, track.bottom}, 1.5f * dpi, 1.5f * dpi}, pennello);
                }
            }
        }
        dc->PopAxisAlignedClip();

        for (size_t k = zona0; k < elementi.size();) {
            D2D1_RECT_F& zr = elementi[k].r;
            zr.top = std::max(zr.top, listTop);
            zr.bottom = std::min(zr.bottom, listBottom);
            if (zr.bottom <= zr.top) elementi.erase(elementi.begin() + (std::ptrdiff_t)k);
            else k++;
        }

        if (wplugScrollMax > 0) {
            const float hb = std::max(18 * dpi, viewH * viewH / contentH);
            const float yb = listTop + 4 * dpi + (viewH - hb) * (wplugScroll / wplugScrollMax);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.22f) : D2D1::ColorF(0, 0, 0, 0.16f));
            dc->FillRoundedRectangle({{PW - 7 * dpi, yb, PW - 4 * dpi, yb + hb}, 1.5f * dpi, 1.5f * dpi}, pennello);
        }
    }

    const float py = PH - 46 * dpi;
    pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.10f));
    dc->DrawLine({m, py}, {PW - m, py}, pennello, 1.0f);
    const D2D1_RECT_F rPiede = {m - 8 * dpi, py + 6 * dpi, PW - m + 8 * dpi, PH - 8 * dpi};
    evidenzia(aggiungi(rPiede, A_WPLUGIN_FOOTER, 0), rPiede, scuro, 6 * dpi);
    pennello->SetColor(ink);
    const std::wstring lbl = !w.piedeTesto.empty() ? w.piedeTesto : std::wstring(testi::t(L"Apri cartella widget", L"Open widgets folder"));
    scrivi(lbl, fmtVoce, {m, rPiede.top, PW - m - 20 * dpi, rPiede.bottom});
    chevronDestra(PW - m - 4 * dpi, (rPiede.top + rPiede.bottom) / 2);
}

// "Centro di controllo": rete, Bluetooth, volume a capsula, uscita audio, scorciatoie
inline auto Motore::disegnaControllo(bool scuro, D2D1_COLOR_F ink) -> void {
    // schermi bassi (portatili 1280x720 al 125%...): versione compatta, stesse cose un po' piu' basse
    const auto& misure = controlloCompatto() ? controlloStretto : controlloNormale;
    const float th = misure.tessera * dpi, tg = misure.spazioRiga * dpi, sh = misure.cursore * dpi;
    const float m = 12 * dpi, larg = PW - 2 * (16 * dpi), mezzo = (larg - 10 * dpi) / 2;
    // dock ai lati: l'altezza che avanza si divide fra i gruppi (piu' aria sopra e fra le sezioni, vedi riempiControllo)
    const float ex = riempiControllo;
    float y = m + ex * 0.16f;
    // Wi-Fi: interruttore vero se c'e' la scheda; senza (PC col cavo) lo stato della rete, e il clic apre le impostazioni
    const int wf = sis.wifi, bt = sis.bluetooth;
    // il nome della rete collegata, non quello della scheda ("Wi-Fi"): ssidCollegato() in wifi.h
    std::wstring sottoWifi = testi::t(L"Spento", L"Off");
    if (wf == 1) { const std::wstring reteOra = sis.ssid(); sottoWifi = reteOra.empty() ? testi::t(L"Acceso", L"On") : reteOra; }
    if (wf >= 0) piastrella({16 * dpi, y, 16 * dpi + mezzo, y + th}, A_RETE, wf == 1, L"Wi-Fi", sottoWifi, scuro, ink, 34);   // (34: spazio per la freccia)
    else piastrella({16 * dpi, y, 16 * dpi + mezzo, y + th}, A_RETE, rete != 0, rete == 2 ? L"Wi-Fi" : rete == 1 ? L"Ethernet" : testi::t(L"Rete", L"Network"),
                    rete ? testi::t(L"Connessa", L"Connected") : testi::t(L"Non connessa", L"Not connected"), scuro, ink);
    // Con la scheda Wi-Fi: la parte destra della piastrella e' una freccia che apre l'elenco delle reti (come in
    // Windows 11; issue #24). Aggiunta dopo la piastrella: nelle zone vince (elementoIn parte dall'ultima)
    if (wf >= 0) {
        const D2D1_RECT_F rf = {16 * dpi + mezzo - 30 * dpi, y + 6 * dpi, 16 * dpi + mezzo - 2 * dpi, y + th - 6 * dpi};
        const int ef = aggiungi(rf, A_WIFI_RETI, 0);
        evidenzia(ef, rf, scuro, 8 * dpi);
        pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.55f});
        chevronDestra((rf.left + rf.right) / 2 + 1 * dpi, (rf.top + rf.bottom) / 2);
    }
    // Bluetooth: sotto il nome del dispositivo collegato (come Windows 11), o quanti sono; la freccia apre l'elenco
    std::wstring sottoBt = testi::t(L"Non disponibile", L"Unavailable");
    if (bt >= 0) {
        sottoBt = testi::t(L"Spento", L"Off");
        if (bt == 1) {
            const int quanti = sis.bluetoothQuanti();
            if (quanti == 0) sottoBt = testi::t(L"Acceso", L"On");
            else if (quanti == 1) sottoBt = sis.bluetoothNome();
            else { wchar_t b[40]; swprintf(b, 40, testi::t(L"%d collegati", L"%d connected"), quanti); sottoBt = b; }
        }
    }
    piastrella({16 * dpi + mezzo + 10 * dpi, y, PW - 16 * dpi, y + th}, A_BLUETOOTH, bt == 1, L"Bluetooth", sottoBt,
               scuro, ink, bt >= 0 ? 34 : 8);   // (34: spazio per la freccia dei dispositivi)
    if (bt >= 0) {
        const D2D1_RECT_F rb = {PW - 16 * dpi - 30 * dpi, y + 6 * dpi, PW - 16 * dpi - 2 * dpi, y + th - 6 * dpi};
        const int eb = aggiungi(rb, A_BLUETOOTH_RETI, 0);
        evidenzia(eb, rb, scuro, 8 * dpi);
        pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.55f});
        chevronDestra((rb.left + rb.right) / 2 + 1 * dpi, (rb.top + rb.bottom) / 2);
    }
    y += th + tg;
    const bool tScuro = sistema::Sistema::temaScuro();
    piastrella({16 * dpi, y, 16 * dpi + mezzo, y + th}, A_TEMA, tScuro, testi::t(L"Tema scuro", L"Dark theme"), tScuro ? testi::t(L"Attivo", L"On") : testi::t(L"Spento", L"Off"), scuro, ink);
    piastrella({16 * dpi + mezzo + 10 * dpi, y, PW - 16 * dpi, y + th}, A_FLUIDWIN, false, L"FluidWin", testi::t(L"Impostazioni", L"Settings"), scuro, ink);
    // tieni sveglio e non disturbare (comodita.h): il clic apre il menu delle durate
    y += th + tg;
    piastrella({16 * dpi, y, 16 * dpi + mezzo, y + th}, A_SVEGLIO, comodita::sveglio(), testi::t(L"Non dormire", L"Keep awake"),
               comodita::descrivi(comodita::stato().svegliaFino, comodita::stato().svegliaOra), scuro, ink);
    piastrella({16 * dpi + mezzo + 10 * dpi, y, PW - 16 * dpi, y + th}, A_SILENZIO, comodita::silenzio(), testi::t(L"Silenzioso", L"Silent"),
               comodita::descrivi(comodita::stato().silenzioFino, comodita::stato().silenzioOra), scuro, ink);
    // timer e microfono (sensori.h): il clic apre un menu
    y += th + tg;
    {
        std::wstring st = testi::t(L"Spento", L"Off");
        if (comodita::timerSuona()) st = testi::t(L"Finito", L"Done");
        else if (comodita::timerAttivo()) st = comodita::durata(comodita::timerResto()) + testi::t(L" rimasti", L" left");
        piastrella({16 * dpi, y, 16 * dpi + mezzo, y + th}, A_TIMER, comodita::timerAttivo() || comodita::timerSuona(), testi::t(L"Timer", L"Timer"), st, scuro, ink);
        const sensori::Sensori& se = sensori::Sensori::io();
        std::wstring sm = !se.micC ? std::wstring(testi::t(L"Nessuno", L"None")) : se.micMuto ? std::wstring(testi::t(L"Muto", L"Muted"))
                        : se.micApp.empty() ? std::wstring(testi::t(L"Non in uso", L"Not in use")) : se.micApp[0];
        piastrella({16 * dpi + mezzo + 10 * dpi, y, PW - 16 * dpi, y + th}, A_MICROFONO, !se.micApp.empty() || !se.camApp.empty(),
                   testi::t(L"Microfono", L"Microphone"), sm, scuro, ink);
    }

    // volume: capsula riempita di bianco come su iOS; si trascina, la rotella regola, l'altoparlante disattiva
    y += th + 12 * dpi + ex * 0.24f;
    const D2D1_RECT_F rv = {16 * dpi, y, PW - 16 * dpi, y + sh};
    const float rr = sh / 2, v = (audioOk && !muto) ? volume : 0.0f;
    aggiungi(rv, A_VOLUME, 0);
    pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f) : D2D1::ColorF(0, 0, 0, 0.08f));
    dc->FillRoundedRectangle({rv, rr, rr}, pennello);
    dc->PushAxisAlignedClip({rv.left, rv.top, rv.left + larg * v, rv.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    pennello->SetColor(D2D1::ColorF(1, 1, 1, scuro ? 0.92f : 0.97f));
    dc->FillRoundedRectangle({rv, rr, rr}, pennello);
    dc->PopAxisAlignedClip();
    const D2D1_RECT_F rm = {rv.left, rv.top, rv.left + 48 * dpi, rv.bottom};
    const int em = aggiungi(rm, A_MUTO, 0);
    const float sm = (em == pPremuto) ? 0.88f : 1.0f;
    dc->SetTransform(D2D1::Matrix3x2F::Scale(sm, sm, {rv.left + 26 * dpi, (rv.top + rv.bottom) / 2}) * baseVista);
    pennello->SetColor(scuro && v < 0.12f ? ink : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.85f));
    simboloVolume(rv.left + 26 * dpi, (rv.top + rv.bottom) / 2);
    dc->SetTransform(baseVista);
    wchar_t pc[16]; swprintf(pc, 16, muto ? testi::t(L"muto", L"muted") : L"%d%%", (int)std::lround(volume * 100));
    pennello->SetColor(scuro && v < 0.9f ? ink : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.7f));
    scrivi(pc, fmtNome, {rv.right - 56 * dpi, rv.top, rv.right - 8 * dpi, rv.bottom});

    // luminosita' del monitor (solo se si puo' regolare via DDC/CI)
    const int lum = sis.luminosita;
    if (rigaLuminosita()) {
        y += sh + 6 * dpi;
        const D2D1_RECT_F rl = {16 * dpi, y, PW - 16 * dpi, y + sh};
        const float vl = lum / 100.0f;
        aggiungi(rl, A_LUMINOSITA, 0);
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f) : D2D1::ColorF(0, 0, 0, 0.08f));
        dc->FillRoundedRectangle({rl, rr, rr}, pennello);
        dc->PushAxisAlignedClip({rl.left, rl.top, rl.left + larg * vl, rl.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        pennello->SetColor(D2D1::ColorF(1, 1, 1, scuro ? 0.92f : 0.97f));
        dc->FillRoundedRectangle({rl, rr, rr}, pennello);
        dc->PopAxisAlignedClip();
        pennello->SetColor(scuro && vl < 0.12f ? ink : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.85f));
        simboloSole(rl.left + 26 * dpi, (rl.top + rl.bottom) / 2);
        wchar_t pl[16]; swprintf(pl, 16, L"%d%%", lum);
        pennello->SetColor(scuro && vl < 0.9f ? ink : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.7f));
        scrivi(pl, fmtNome, {rl.right - 56 * dpi, rl.top, rl.right - 8 * dpi, rl.bottom});
    }

    // batteria (portatili): carica, se si sta caricando e quanto manca. Riempita come il volume: verde in carica,
    // rossa sotto il 20% a batteria, bianca altrimenti. Il clic apre Alimentazione e batteria di Windows
    if (const sensori::Sensori& se = sensori::Sensori::io(); rigaBatteria()) {
        y += sh + 6 * dpi;
        const D2D1_RECT_F rb = {16 * dpi, y, PW - 16 * dpi, y + sh};
        const float vb = std::clamp(se.batteria / 100.0f, 0.0f, 1.0f), riempito = larg * vb;
        aggiungi(rb, A_ENERGIA, 0);
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f) : D2D1::ColorF(0, 0, 0, 0.08f));
        dc->FillRoundedRectangle({rb, rr, rr}, pennello);
        const bool verde = se.inCarica, rosso = !se.inCarica && se.batteria <= 20;
        const D2D1_COLOR_F pieno = verde ? D2D1::ColorF(0.20f, 0.78f, 0.35f, 1) : rosso ? D2D1::ColorF(1.0f, 0.27f, 0.23f, 1)
                                         : D2D1::ColorF(1, 1, 1, scuro ? 0.92f : 0.97f);
        const D2D1_COLOR_F suPieno = (verde || rosso) ? D2D1::ColorF(1, 1, 1, 0.95f) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.85f);
        dc->PushAxisAlignedClip({rb.left, rb.top, rb.left + riempito, rb.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        pennello->SetColor(pieno);
        dc->FillRoundedRectangle({rb, rr, rr}, pennello);
        dc->PopAxisAlignedClip();
        // stato: in carica, collegato (carica completa), oppure a batteria con il tempo che manca
        std::wstring stato;
        if (se.caricando) stato = testi::t(L"In carica", L"Charging");
        else if (se.inCarica) stato = testi::t(L"Collegato", L"Plugged in");
        else if (se.minutiRestanti >= 0) {
            wchar_t b[64];
            if (se.minutiRestanti >= 60) swprintf(b, 64, testi::t(L"%d h %02d min rimasti", L"%d h %02d min left"), se.minutiRestanti / 60, se.minutiRestanti % 60);
            else swprintf(b, 64, testi::t(L"%d min rimasti", L"%d min left"), se.minutiRestanti);
            stato = b;
        } else stato = testi::t(L"A batteria", L"On battery");
        wchar_t pb[16]; swprintf(pb, 16, L"%d%%", se.batteria);
        // simbolo e testi si disegnano due volte, ritagliati: chiari sul pieno, col colore del tema sul vuoto. Cosi' una
        // scritta a cavallo del bordo del pieno (batteria bassa) si legge anche col tema chiaro
        auto sopra = [&](const D2D1_COLOR_F& colore) {
            pennello->SetColor(colore);
            // simbolo: la pila con la sua carica, e il fulmine con l'alimentatore collegato
            {
                const float cx = rb.left + 26 * dpi, cy = (rb.top + rb.bottom) / 2, w = 10 * dpi, h = 5.5f * dpi;
                dc->DrawRoundedRectangle({{cx - w, cy - h, cx + w - 2 * dpi, cy + h}, 2 * dpi, 2 * dpi}, pennello, 1.4f * dpi);
                dc->FillRoundedRectangle({{cx + w - 1 * dpi, cy - 2 * dpi, cx + w + 1 * dpi, cy + 2 * dpi}, 0.8f * dpi, 0.8f * dpi}, pennello);
                if (se.inCarica) {   // fulmine
                    disegnaGeo(geoFulmine.Get(), cx, cy);
                } else {             // carica dentro la pila
                    const float l = (2 * w - 5 * dpi) * vb;
                    dc->FillRoundedRectangle({{cx - w + 1.5f * dpi, cy - h + 1.5f * dpi, cx - w + 1.5f * dpi + l, cy + h - 1.5f * dpi}, 1 * dpi, 1 * dpi}, pennello);
                }
            }
            scrivi(stato, fmtSotto, {rb.left + 48 * dpi, rb.top, rb.right - 64 * dpi, rb.bottom});   // (a sinistra, dopo il simbolo)
            scrivi(pb, fmtNome, {rb.right - 56 * dpi, rb.top, rb.right - 8 * dpi, rb.bottom});
        };
        if (riempito > 0) {
            dc->PushAxisAlignedClip({rb.left, rb.top, rb.left + riempito, rb.bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
            sopra(suPieno);
            dc->PopAxisAlignedClip();
        }
        if (riempito < larg) {
            dc->PushAxisAlignedClip({rb.left + riempito, rb.top, rb.right, rb.bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
            sopra(ink);
            dc->PopAxisAlignedClip();
        }
    }

    // uscita audio
    y += sh + 6 * dpi + ex * 0.22f;
    // (il tasto del risparmio energia e' un quadrato con la foglia, a destra: il resto della riga va all'uscita audio,
    // il cui nome prima si tagliava presto; la scritta "Risparmio energia" occupava meta' riga, richiesta dell'utente)
    // (con due o piu' tastiere in Windows, a sinistra della foglia un quadrato uguale con la sigla della tastiera: clic
    // la successiva, tasto destro l'elenco; vedi aggiornaLingua in dock.h)
    const float latoEnergia = 32 * dpi;
    const bool conLingua = lingue.size() > 1;
    const D2D1_RECT_F ru = {8 * dpi, y, PW - 16 * dpi - 6 * dpi - latoEnergia - (conLingua ? latoEnergia + 6 * dpi : 0), y + 32 * dpi};
    evidenzia(aggiungi(ru, A_AUDIO, 0), ru, scuro, 6 * dpi);
    pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.62f});
    scrivi(testi::t(L"Uscita", L"Output"), fmtSotto, {16 * dpi, y, 76 * dpi, y + 32 * dpi});
    pennello->SetColor(ink);
    scrivi(nomeUscita.empty() ? std::wstring(testi::t(L"Nessun dispositivo", L"No device")) : nomeUscita, fmtVoce, {56 * dpi, y, ru.right - 24 * dpi, ru.bottom});
    chevronDestra(ru.right - 12 * dpi, y + 16 * dpi);
    const D2D1_RECT_F re = {PW - 16*dpi - latoEnergia, y, PW - 16*dpi, ru.bottom};
    const bool risparmio = risparmioEnergiaAttivo();
    pennello->SetColor(risparmio ? D2D1::ColorF(.1f,.65f,.32f,.30f) :
                      D2D1::ColorF(ink.r,ink.g,ink.b,.08f));
    dc->FillRoundedRectangle({re,8*dpi,8*dpi},pennello);
    evidenzia(aggiungi(re, A_RISPARMIO, 0),re,scuro,8*dpi);
    pennello->SetColor(ink);
    simboloFoglia((re.left + re.right) / 2, (re.top + re.bottom) / 2, risparmio);
    if (conLingua) {
        const D2D1_RECT_F rl = {re.left - 6 * dpi - latoEnergia, y, re.left - 6 * dpi, ru.bottom};
        pennello->SetColor(D2D1::ColorF(ink.r, ink.g, ink.b, .08f));
        dc->FillRoundedRectangle({rl, 8 * dpi, 8 * dpi}, pennello);
        evidenzia(aggiungi(rl, A_LINGUA, 0), rl, scuro, 8 * dpi);
        pennello->SetColor(ink);
        scrivi(siglaLingua, fmtNome, rl);
    }

    // scorciatoie tonde
    y += 32 * dpi + 10 * dpi + ex * 0.22f;
    const wchar_t* nomi[4] = {testi::t(L"Widget", L"Widget"), testi::t(L"In background", L"In background"), testi::t(L"Notifiche", L"Notifications"), testi::t(L"Appunti", L"Clipboard")};
    const Azione az[4] = {A_WIDGET, A_SFONDO, A_NOTIFICHE, A_APPUNTI};
    const float mezzaCella = larg / 8;
    for (int i = 0; i < 4; i++) {
        const float rc = misure.raggioScorciatoia * dpi, cx = 16 * dpi + larg * (i + 0.5f) / 4, cy = y + rc;
        const D2D1_RECT_F r = {cx - mezzaCella + 4 * dpi, y - 4 * dpi, cx + mezzaCella - 4 * dpi, cy + rc + 22 * dpi};
        const int e = aggiungi(r, az[i], 0);
        const double h = evidenzia(e, {0, 0, 0, 0}, scuro, 0);   // solo il valore: l'evidenziazione e' il cerchio
        const float s = (e == pPremuto) ? 0.9f : 1.0f;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f + 0.06f * (float)h) : D2D1::ColorF(0, 0, 0, 0.06f + 0.05f * (float)h));
        dc->FillEllipse({{cx, cy}, rc * s, rc * s}, pennello);
        pennello->SetColor(ink);
        if (i == 0) simboloWidget(cx, cy); else if (i == 1) simboloFreccia(cx, cy); else if (i == 2) simboloCampana(cx, cy); else simboloAppunti(cx, cy);
        pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.75f});
        // (il nome usa tutta la cella, senza il margine della zona: "In background" finiva coi puntini)
        scrivi(nomi[i], fmtNome, {cx - mezzaCella, cy + rc + 4 * dpi, cx + mezzaCella, r.bottom});
    }
}

// ---- widget: meteo e notizie ----

// Altezza della scheda del meteo con la ricerca della citta' aperta: campo (34), fino a 6 risultati da 44, unita' (32),
// margini. W_FISSA: tutto tranne i risultati
static constexpr float W_SCHEDA = 168, W_CAMPO = 34, W_RIGA = 44, W_UNITA = 32, W_FISSA = 12 + W_CAMPO + 8 + 8 + W_UNITA + 12;

inline auto Motore::disegnaWidget(bool scuro, D2D1_COLOR_F ink) -> void {
    const float m = 16 * dpi, rp = std::max(6.0f, raggio::vetro() - 10.0f) * dpi;
    const D2D1_COLOR_F tenue = {ink.r, ink.g, ink.b, ink.a * 0.62f};
    // ricerca della citta': la scheda si allunga verso il basso (spingendo giu' le notizie) mentre il meteo svanisce e
    // compaiono campo, risultati e unita'; chiudendo, lo stesso movimento al contrario
    {
        const double obj = wCitta ? 1.0 : 0.0;
        if (wK != obj) {
            wK += (obj - wK) * (1 - std::exp(-dtFotogramma / 0.075));
            if (std::abs(wK - obj) < 0.003) wK = obj; else pAnimazione = true;
        }
    }
    auto tratto01 = [](float x, float a, float b) { return std::clamp((x - a) / (b - a), 0.0f, 1.0f); };
    const float ek = (float)(wK * wK * (3 - 2 * wK));
    const bool fa = widD.fahrenheit();
    // Quanti risultati entrano: il pannello e' alto al massimo quanto lo spazio sopra il dock (altezzaVista), e su uno
    // schermo basso con la scala alta sei righe spingevano le unita' sotto il bordo, dove non si potevano toccare
    // (R20261119-132417-S2). PH qui e' l'altezza del contenuto; resta un margine di 16 sopra e sotto la scheda
    wRighe = std::clamp((int)std::floor((PH / dpi - 32 - W_FISSA) / W_RIGA), 1, 6);
    const float hRicerca = W_FISSA + wRighe * W_RIGA;
    // meteo: una scheda azzurra come l'app Meteo di iOS
    const D2D1_RECT_F rm = {m, m, PW - m, m + (W_SCHEDA + (hRicerca - W_SCHEDA) * ek) * dpi};
    ID2D1GradientStopCollection* stop = nullptr;
    const D2D1_GRADIENT_STOP gs[2] = {{0, D2D1::ColorF(0.24f, 0.52f, 0.92f, 1)}, {1, D2D1::ColorF(0.42f, 0.70f, 0.98f, 1)}};
    dc->CreateGradientStopCollection(gs, 2, &stop);
    ID2D1LinearGradientBrush* sf = nullptr;
    if (stop) dc->CreateLinearGradientBrush({{rm.left, rm.top}, {rm.left, rm.bottom}}, stop, &sf);
    if (sf) { dc->FillRoundedRectangle({rm, rp, rp}, sf); sf->Release(); }
    if (stop) stop->Release();
    const D2D1_COLOR_F bianco = D2D1::ColorF(1, 1, 1, 1), biancoT = D2D1::ColorF(1, 1, 1, 0.8f);
    // freccia in giu' dei menu e delle scelte (accanto a un testo)
    auto freccia = [&](float cx, float cy) { linea(-3.5f, -1.5f, 0, 2, cx, cy, 1.6f); linea(0, 2, 3.5f, -1.5f, cx, cy, 1.6f); };

    // 1) il meteo, che svanisce mentre si apre la ricerca
    const float aMeteo = 1 - tratto01(ek, 0.0f, 0.55f);
    if (aMeteo > 0.01f) {
        dc->PushLayer(D2D1::LayerParameters1(rm, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), aMeteo), nullptr);
        // il nome della citta' si tocca per cambiarla (issue #12, #14: prima stava solo nel registro)
        const float lc = std::min(larghezzaTesto(widD.citta, fmtVoce), rm.right - rm.left - 120 * dpi);
        const D2D1_RECT_F rc = {rm.left + 8 * dpi, rm.top + 7 * dpi, rm.left + 16 * dpi + lc + 22 * dpi, rm.top + 37 * dpi};
        if (!wCitta) evidenzia(aggiungi(rc, A_W_CITTA, 0), rc, true, 8 * dpi);
        pennello->SetColor(bianco);
        scrivi(widD.citta, fmtVoce, {rm.left + 16 * dpi, rm.top + 12 * dpi, rm.left + 16 * dpi + lc, rm.top + 32 * dpi});
        pennello->SetColor(biancoT);
        freccia(rm.left + 16 * dpi + lc + 10 * dpi, rm.top + 22 * dpi);
        if (wid.meteoOk) {
            // i dati arrivano in Celsius e km/h: Fahrenheit e mph si calcolano qui (cambiare unita' non riscarica niente)
            wchar_t t[16]; swprintf(t, 16, L"%d°", (int)std::lround(widD.gradi(wid.temp)));
            pennello->SetColor(bianco);
            scrivi(t, fmtGrande, {rm.left + 16 * dpi, rm.top + 30 * dpi, rm.left + 140 * dpi, rm.top + 74 * dpi});
            simboloMeteo(wid.codice, rm.right - 40 * dpi, rm.top + 44 * dpi, 1.4f);
            pennello->SetColor(biancoT);
            wchar_t d[96];
            const int vento = (int)std::lround(fa ? wid.vento / 1.609344 : wid.vento);
            swprintf(d, 96, fa ? testi::t(L"%ls · umidità %d%% · %d mph", L"%ls · humidity %d%% · %d mph") : testi::t(L"%ls · umidità %d%% · %d km/h", L"%ls · humidity %d%% · %d km/h"),
                     widget::descrizione(wid.codice), (int)std::lround(wid.umidita), vento);
            scrivi(d, fmtSotto, {rm.left + 16 * dpi, rm.top + 76 * dpi, rm.right - 16 * dpi, rm.top + 94 * dpi});
            // i prossimi giorni
            const size_t n = std::min<size_t>(5, wid.giorni.size());
            for (size_t i = 0; i < n; i++) {
                const float cw = (rm.right - rm.left - 16 * dpi) / 5, cx = rm.left + 8 * dpi + cw * (i + 0.5f), y = rm.top + 104 * dpi;
                const auto& g = wid.giorni[i];
                pennello->SetColor(biancoT);
                scrivi(widget::nomeGiorno(g), fmtNome, {cx - cw / 2, y, cx + cw / 2, y + 14 * dpi});
                pennello->SetColor(bianco);
                simboloMeteo(g.codice, cx, y + 27 * dpi, 0.8f);
                wchar_t mm[32]; swprintf(mm, 32, L"%d°  %d°", (int)std::lround(widD.gradi(g.max)), (int)std::lround(widD.gradi(g.min)));
                scrivi(mm, fmtNome, {cx - cw / 2, y + 40 * dpi, cx + cw / 2, y + 56 * dpi});
            }
        } else {
            pennello->SetColor(biancoT);
            scrivi(testi::t(L"Meteo in arrivo…", L"Loading weather…"), fmtSotto, {rm.left + 16 * dpi, rm.top + 40 * dpi, rm.right - 16 * dpi, rm.top + 60 * dpi});
        }
        dc->PopLayer();
    }

    // 2) la ricerca della citta': campo, risultati, unita'
    const float aRicerca = tratto01(ek, 0.35f, 1.0f);
    if (aRicerca > 0.01f) {
        dc->PushLayer(D2D1::LayerParameters1(rm, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), aRicerca), nullptr);
        const float sale = 10 * dpi * (1 - aRicerca);   // il contenuto arriva scendendo appena, insieme alla dissolvenza
        // campo e "Annulla"
        const std::wstring annulla = testi::t(L"Annulla", L"Cancel");
        const float la = larghezzaTesto(annulla, fmtVoce);
        const D2D1_RECT_F rf = {rm.left + 12 * dpi, rm.top + 12 * dpi - sale, rm.right - la - 28 * dpi, rm.top + (12 + W_CAMPO) * dpi - sale};
        const D2D1_RECT_F ra = {rf.right + 4 * dpi, rf.top, rm.right - 8 * dpi, rf.bottom};
        if (wCitta) evidenzia(aggiungi(ra, A_W_ANNULLA, 0), ra, true, 8 * dpi);
        pennello->SetColor(bianco);
        scrivi(annulla, fmtVoce, {ra.left + 8 * dpi, ra.top, ra.right, ra.bottom});
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 0.22f));
        dc->FillRoundedRectangle({rf, 10 * dpi, 10 * dpi}, pennello);
        const float lx = rf.left + 18 * dpi, ly = (rf.top + rf.bottom) / 2;
        pennello->SetColor(biancoT);
        dc->DrawEllipse({{lx - 2 * dpi, ly - 2 * dpi}, 5.5f * dpi, 5.5f * dpi}, pennello, 1.7f * dpi);
        linea(2, 2, 6, 6, lx, ly, 1.7f);
        const D2D1_RECT_F rt = {lx + 14 * dpi, rf.top, rf.right - 10 * dpi, rf.bottom};
        if (wTesto.empty()) { pennello->SetColor(D2D1::ColorF(1, 1, 1, 0.65f)); scrivi(testi::t(L"Cerca una città", L"Search for a city"), fmtVoce, rt); }
        else { pennello->SetColor(bianco); scrivi(wTesto, fmtVoce, rt); }
        // cursore dopo il testo (fermo, come nel launcher); con un testo piu' lungo del campo resta in fondo
        const float lt = wTesto.empty() ? 0 : std::min(larghezzaTesto(wTesto, fmtVoce), rt.right - rt.left - 2 * dpi);
        pennello->SetColor(bianco);
        dc->DrawLine({rt.left + lt + 1.5f * dpi, ly - 8 * dpi}, {rt.left + lt + 1.5f * dpi, ly + 8 * dpi}, pennello, 1.6f * dpi);

        // risultati
        float y = rf.bottom + 8 * dpi;
        if (wLuoghi.empty()) {
            const wchar_t* msg = wStato == widget::R_CERCA ? testi::t(L"Cerco…", L"Searching…")
                               : wStato == widget::R_ERRORE ? testi::t(L"Nessuna connessione: premi Invio per riprovare", L"No connection: press Enter to try again")
                               : wStato == widget::R_PRONTA && wTesto == wCercato ? testi::t(L"Nessuna città trovata", L"No city found")
                               : testi::t(L"Scrivi il nome della città", L"Type the name of the city");
            pennello->SetColor(biancoT);
            scrivi(msg, fmtSotto, {rm.left + 18 * dpi, y + 6 * dpi, rm.right - 18 * dpi, y + 26 * dpi});
        }
        for (size_t i = 0; i < wLuoghi.size() && (int)i < wRighe; i++) {
            const D2D1_RECT_F r = {rm.left + 6 * dpi, y, rm.right - 6 * dpi, y + W_RIGA * dpi};
            if (wCitta) {
                const int e = aggiungi(r, A_W_LUOGO, (int)i);
                if ((int)i == wSel) { pennello->SetColor(D2D1::ColorF(1, 1, 1, 0.14f)); dc->FillRoundedRectangle({r, 10 * dpi, 10 * dpi}, pennello); }
                evidenzia(e, r, true, 10 * dpi);
            }
            pennello->SetColor(bianco);
            scrivi(wLuoghi[i].nome, fmtVoce, {r.left + 12 * dpi, r.top + 4 * dpi, r.right - 12 * dpi, r.top + 24 * dpi});
            pennello->SetColor(biancoT);
            scrivi(wLuoghi[i].dove, fmtSotto, {r.left + 12 * dpi, r.top + 23 * dpi, r.right - 12 * dpi, r.top + 40 * dpi});
            y += W_RIGA * dpi;
        }

        // unita': Automatica / °C / °F, la scelta e' una pillola bianca che scorre fino al suo posto
        const D2D1_RECT_F ru = {rm.left + 12 * dpi, rm.top + (hRicerca - 12 - W_UNITA) * dpi + sale, rm.right - 12 * dpi, rm.top + (hRicerca - 12) * dpi + sale};
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 0.18f));
        dc->FillRoundedRectangle({ru, 9 * dpi, 9 * dpi}, pennello);
        const float sw = (ru.right - ru.left) / 3;
        if (wUnitaPos < 0) wUnitaPos = widD.unita;
        if (wUnitaPos != widD.unita) {
            wUnitaPos += (widD.unita - wUnitaPos) * (1 - std::exp(-dtFotogramma / 0.06));
            if (std::abs(wUnitaPos - widD.unita) < 0.003) wUnitaPos = widD.unita; else pAnimazione = true;
        }
        const D2D1_RECT_F rs = {ru.left + 3 * dpi + sw * (float)wUnitaPos, ru.top + 3 * dpi, ru.left - 3 * dpi + sw * (float)(wUnitaPos + 1), ru.bottom - 3 * dpi};
        pennello->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
        dc->FillRoundedRectangle({rs, 7 * dpi, 7 * dpi}, pennello);
        const wchar_t* nomiU[3] = {testi::t(L"Automatica", L"Automatic"), L"°C", L"°F"};
        for (int i = 0; i < 3; i++) {
            const D2D1_RECT_F r = {ru.left + sw * i, ru.top, ru.left + sw * (i + 1), ru.bottom};
            if (wCitta) aggiungi(r, A_W_UNITA, i);
            // sopra la pillola il testo diventa azzurro (vicino: la pillola scorre, il colore la segue)
            const float vicino = std::clamp(1 - std::abs((float)wUnitaPos - i), 0.0f, 1.0f);
            pennello->SetColor(D2D1::ColorF(1 + (0.16f - 1) * vicino, 1 + (0.42f - 1) * vicino, 1 + (0.88f - 1) * vicino, 1));
            scrivi(nomiU[i], fmtNome, r);
        }
        dc->PopLayer();
    }

    // notizie: la fonte si sceglie toccando il suo nome (di serie segue la lingua; issue #12, #14)
    const int fe = widD.fonteEffettiva();
    float y = rm.bottom + 16 * dpi;
    pennello->SetColor(ink);
    scrivi(testi::t(L"Notizie", L"News"), fmtTitolo, {m, y, PW - m, y + 22 * dpi});
    {
        const std::wstring nomeF = fe == widget::F_NESSUNA ? testi::t(L"Spente", L"Off") : widget::infoFonte(fe).nome;
        const float lf = larghezzaTesto(nomeF, fmtSotto);
        const D2D1_RECT_F rf = {PW - m - lf - 26 * dpi, y - 3 * dpi, PW - m + 6 * dpi, y + 25 * dpi};
        if (!wCitta) evidenzia(aggiungi(rf, A_W_FONTE, 0), rf, scuro, 8 * dpi);
        pennello->SetColor(tenue);
        scrivi(nomeF, fmtSotto, {PW - m - lf - 16 * dpi, y + 2 * dpi, PW - m - 12 * dpi, y + 20 * dpi});
        freccia(PW - m - 4 * dpi, y + 11 * dpi);
    }
    y += 28 * dpi;
    if (fe == widget::F_NESSUNA) { pennello->SetColor(tenue); scrivi(testi::t(L"Notizie spente: scegli una fonte qui sopra", L"News is off: pick a source above"), fmtSotto, {m, y, PW - m, y + 20 * dpi}); return; }
    if (wid.notizie.empty()) { pennello->SetColor(tenue); scrivi(testi::t(L"Notizie in arrivo…", L"Loading news…"), fmtSotto, {m, y, PW - m, y + 20 * dpi}); }
    for (size_t i = 0; i < wid.notizie.size() && y + 56 * dpi < PH - m; i++) {
        const auto& nz = wid.notizie[i];
        const D2D1_RECT_F r = {m - 8 * dpi, y, PW - m + 8 * dpi, y + 56 * dpi};
        evidenzia(aggiungi(r, A_NOTIZIA, (int)i), r, scuro, std::min(rp, 12 * dpi));
        pennello->SetColor(ink);
        // due righe al massimo: quello che non entra finisce con i puntini
        IDWriteTextLayout* lay = nullptr;
        if (SUCCEEDED(fdw->CreateTextLayout(nz.titolo.c_str(), (UINT32)nz.titolo.size(), fmtNotizia, PW - 2 * m - 44 * dpi, 34 * dpi, &lay))) {
            dc->DrawTextLayout({m, y + 6 * dpi}, lay, pennello, D2D1_DRAW_TEXT_OPTIONS_CLIP); lay->Release();
        }
        pennello->SetColor(tenue);
        scrivi(nz.quando, fmtSotto, {PW - m - 36 * dpi, y + 6 * dpi, PW - m, y + 22 * dpi});
        y += 58 * dpi;
    }
}

// Apre la ricerca della citta' nella scheda del meteo. Il timer della finestra del pannello aspetta 0,3 s dopo
// l'ultimo tasto prima di chiedere (una richiesta per parola, non per lettera) e raccoglie i risultati del thread
inline auto Motore::apriRicercaCitta() -> void {
    if (pannelloTipo != P_WIDGET || pChiusura || wCitta) return;
    wCitta = true;
    wTesto.clear(); wCercato.clear(); wLuoghi.clear(); wStato = widget::R_VUOTA; wSel = 0;
    widD.cerca(L"");   // (annulla una ricerca rimasta in corso da prima)
    widD.ricercaPronta = false;
    pSopra = pPremuto = -1; evidP.clear();
    SetTimer(pannello, TIMER_CITTA, 50, nullptr);
    pAnimazione = true; pDirty = true;
    scrivi("widget: ricerca della citta' aperta");
}

inline auto Motore::chiudiRicercaCitta() -> void {
    if (!wCitta) return;
    wCitta = false;
    widD.cerca(L"");
    KillTimer(pannello, TIMER_CITTA);
    pSopra = pPremuto = -1; evidP.clear();
    pAnimazione = true; pDirty = true;
}

// Fa partire la ricerca del testo scritto e porta SUBITO lo stato del pannello a quello di Dati ("cerco", o vuoto
// con un testo corto): finche' non arrivano i luoghi del testo nuovo, Invio non puo' scegliere un luogo dell'elenco
// vecchio. R20261119-133013-S1: prima lo stato locale si aggiornava solo al passo del timer (fino a 50 ms dopo), e due
// Invio ravvicinati dopo aver cambiato il testo sceglievano un luogo del testo di prima. L'avviso ricercaPronta resta
// acceso: se il thread finisce subito, il timer rilegge comunque
inline auto Motore::cercaCitta() -> void {
    wCercato = wTesto;
    widD.cerca(wTesto);
    int s = widget::R_VUOTA;
    wLuoghi = widD.risultati(s);
    wStato = s; wSel = 0;
    pSopra = pPremuto = -1; evidP.clear();
    pDirty = true;
}

// dal timer: la ricerca parte 0,3 s dopo l'ultimo tasto; i risultati del thread arrivano qui
inline auto Motore::passoCitta() -> void {
    if (wTesto != wCercato && adesso() - wCambiato >= 0.3) cercaCitta();
    if (widD.ricercaPronta.exchange(false)) {
        int s = widget::R_VUOTA;
        wLuoghi = widD.risultati(s);
        wStato = s; wSel = 0;
        // (anche il premuto: un clic iniziato su una riga dell'elenco di prima non deve scegliere il luogo nuovo
        // che ora sta nella stessa riga)
        pSopra = pPremuto = -1; evidP.clear();
        pDirty = true;
    }
}

inline auto Motore::carattereCitta(wchar_t c) -> void {
    const std::wstring prima = wTesto;
    if (c == 13) {   // Invio: il luogo scelto, se i risultati sono quelli del testo scritto; altrimenti si cerca subito
        if (wTesto == wCercato && wStato == widget::R_PRONTA && wSel >= 0 && wSel < (int)wLuoghi.size()) scegliLuogo(wSel);
        else if (wStato != widget::R_CERCA || wTesto != wCercato) {
            // la richiesta parte qui, senza passare dal confronto dei testi di passoCitta: con lo stesso testo di una
            // ricerca fallita (rete tornata) prima non ripartiva niente (R20261119-132417-S3). Non durante una
            // ricerca dello stesso testo gia' in corso
            cercaCitta();
            scrivi("widget: ricerca chiesta con Invio");
        }
        return;
    }
    if (c == 8) { if (!wTesto.empty()) wTesto.pop_back(); }
    else if (c == 127) {   // Ctrl+Backspace: via l'ultima parola
        while (!wTesto.empty() && wTesto.back() == L' ') wTesto.pop_back();
        while (!wTesto.empty() && wTesto.back() != L' ') wTesto.pop_back();
    }
    else if (c == 22) {   // Ctrl+V: la prima riga degli appunti
        if (OpenClipboard(pannello)) {
            if (HANDLE g = GetClipboardData(CF_UNICODETEXT)) {
                // (mai oltre il blocco: un testo senza terminatore faceva leggere memoria dopo la fine, S2)
                if (const wchar_t* t = (const wchar_t*)GlobalLock(g)) {
                    const size_t n = GlobalSize(g) / sizeof(wchar_t);
                    for (size_t k = 0; k < n && t[k] && t[k] != L'\r' && t[k] != L'\n' && wTesto.size() < 60; k++) if (t[k] >= 32) wTesto += t[k];
                    GlobalUnlock(g);
                }
            }
            CloseClipboard();
        }
    }
    else if (c >= 32 && wTesto.size() < 60) wTesto += c;
    if (wTesto != prima) { wCambiato = adesso(); pDirty = true; }
}

inline auto Motore::scegliLuogo(int i) -> void {
    // (anche col mouse solo se i risultati sono del testo scritto: prima un clic nei 300 ms dopo aver cambiato il testo
    // salvava una citta' della ricerca di prima, R20261121-001738-S16)
    if (!wCitta || i < 0 || i >= (int)wLuoghi.size() || wTesto != wCercato || wStato != widget::R_PRONTA) return;
    widD.impostaLuogo(wLuoghi[i]);
    wid = widD.copia();   // (il meteo della citta' di prima e' gia' tolto: "Meteo in arrivo...")
    scrivi("widget: citta' cambiata");   // (il nome no: e' dove sta l'utente)
    chiudiRicercaCitta();
}

// menu della fonte delle notizie, sotto il suo nome
inline auto Motore::menuFonte(const D2D1_RECT_F& r) -> void {
    const int f = widD.fonte;
    std::vector<menu::Voce> voci = {menu::titolo(testi::t(L"Fonte delle notizie", L"News source"))};
    auto v = menu::voce(testi::t(L"Automatica (segue la lingua)", L"Automatic (follows the language)"), 1 + widget::F_AUTO);
    v.spuntata = f == widget::F_AUTO; voci.push_back(v);
    for (int i = widget::F_ANSA; i <= widget::F_ALJAZEERA; i++) {
        auto x = menu::voce(widget::infoFonte(i).nome, (UINT)(1 + i)); x.spuntata = f == i; voci.push_back(x);
    }
    voci.push_back(menu::separatore());
    auto n = menu::voce(testi::t(L"Nascondi le notizie", L"Hide news"), 1 + widget::F_NESSUNA);
    n.spuntata = f == widget::F_NESSUNA; voci.push_back(n);
    POINT pt = {(LONG)r.left, (LONG)r.bottom}; ClientToScreen(pannello, &pt);
    const UINT s = menuScheda(voci, pt, pannello);
    if (s >= 1 && s <= 1 + widget::F_NESSUNA) {
        widD.impostaFonte((int)s - 1);
        wid = widD.copia();
        if (registro) { char b[48]; snprintf(b, 48, "widget: fonte delle notizie %u", s - 1); scrivi(b); }
    }
    pDirty = true;
}

// simboli del meteo (scala 1 = circa 24 px)
inline auto Motore::simboloMeteo(int c, float cx, float cy, float s) -> void {
    const float d = dpi * s;
    auto sole = [&](float x, float y, float r) {
        dc->FillEllipse({{x, y}, r * d, r * d}, pennello);
        for (int i = 0; i < 8; i++) {
            const float a = i * (float)M_PI / 4;
            dc->DrawLine({x + std::cos(a) * (r + 2.5f) * d, y + std::sin(a) * (r + 2.5f) * d}, {x + std::cos(a) * (r + 5) * d, y + std::sin(a) * (r + 5) * d}, pennello, 1.6f * d, tratto);
        }
    };
    auto nuvola = [&](float x, float y) {
        dc->FillEllipse({{x - 5 * d, y + 2 * d}, 6 * d, 5 * d}, pennello);
        dc->FillEllipse({{x + 1 * d, y - 2 * d}, 7 * d, 7 * d}, pennello);
        dc->FillEllipse({{x + 7 * d, y + 2 * d}, 5.5f * d, 5 * d}, pennello);
        dc->FillRoundedRectangle({{x - 11 * d, y + 1 * d, x + 12.5f * d, y + 7 * d}, 3 * d, 3 * d}, pennello);
    };
    if (c == 0) { sole(cx, cy, 6); return; }
    if (c <= 2) { sole(cx - 4 * d, cy - 4 * d, 4.5f); nuvola(cx + 2 * d, cy + 3 * d); return; }   // sole e nuvola
    nuvola(cx, cy - 2 * d);
    if (c == 45 || c == 48) { for (int i = 0; i < 2; i++) dc->DrawLine({cx - 9 * d, cy + (9 + i * 4) * d}, {cx + 9 * d, cy + (9 + i * 4) * d}, pennello, 1.6f * d, tratto); return; }
    if ((c >= 51 && c <= 67) || (c >= 80 && c <= 82)) { for (int i = -1; i <= 1; i++) dc->DrawLine({cx + i * 5 * d, cy + 8 * d}, {cx + i * 5 * d - 2 * d, cy + 13 * d}, pennello, 1.6f * d, tratto); return; }
    if ((c >= 71 && c <= 77) || c == 85 || c == 86) { for (int i = -1; i <= 1; i++) dc->FillEllipse({{cx + i * 5 * d, cy + 11 * d}, 1.5f * d, 1.5f * d}, pennello); return; }
    if (c >= 95) {   // fulmine
        dc->DrawLine({cx + 1 * d, cy + 6 * d}, {cx - 2 * d, cy + 11 * d}, pennello, 1.8f * d, tratto);
        dc->DrawLine({cx - 2 * d, cy + 11 * d}, {cx + 2 * d, cy + 11 * d}, pennello, 1.8f * d, tratto);
        dc->DrawLine({cx + 2 * d, cy + 11 * d}, {cx - 1 * d, cy + 16 * d}, pennello, 1.8f * d, tratto);
    }
}

inline auto Motore::simboloBluetooth(float cx, float cy) -> void {
    linea(-4, -4.5f, 4, 3.5f, cx, cy, 1.6f); linea(4, 3.5f, 0, 7.5f, cx, cy, 1.6f); linea(0, 7.5f, 0, -7.5f, cx, cy, 1.6f);
    linea(0, -7.5f, 4, -3.5f, cx, cy, 1.6f); linea(4, -3.5f, -4, 4.5f, cx, cy, 1.6f);
}

// Sole che diventa luna (e viceversa) quando cambia il tema: i raggi rientrano, un'ombra rotonda scivola sul
// disco fino a lasciare una falce, e il tutto ruota un poco
inline auto Motore::simboloTema(float cx, float cy) -> void {
    const double obj = sistema::Sistema::temaScuro() ? 1.0 : 0.0;
    if (temaK < 0) temaK = obj;
    const double passo = dtFotogramma / 0.5;   // mezzo secondo da un capo all'altro, a velocita' costante (la curva la fa k)
    temaK = std::abs(obj - temaK) <= passo ? obj : temaK + (obj > temaK ? passo : -passo);
    if (temaK != obj) pAnimazione = true;
    const float k = (float)(temaK * temaK * (3 - 2 * temaK));   // morbida all'inizio e alla fine
    dc->SetTransform(D2D1::Matrix3x2F::Rotation(-90.0f * (1 - k), {cx, cy}) * baseVista);
    // raggi del sole: si accorciano fino a sparire
    if (k < 0.98f) {
        const float r0 = (6.6f + 1.5f * k) * dpi, r1 = (9.2f - 2.6f * k) * dpi;
        for (int i = 0; i < 8; i++) {
            const float a = i * (float)M_PI / 4, c = std::cos(a), s = std::sin(a);
            if (r1 > r0 + 0.3f * dpi) dc->DrawLine({cx + c * r0, cy + s * r0}, {cx + c * r1, cy + s * r1}, pennello, 1.8f * dpi, tratto);
        }
    }
    // disco: piccolo da sole, piu' grande da luna; l'ombra arriva da in alto a destra
    const float r = (4.2f + 3.3f * k) * dpi;
    const float ox = cx + (r * 2.2f) - (r * 2.2f - 4.5f * dpi) * k, oy = cy - (r * 1.6f) + (r * 1.6f - 3.5f * dpi) * k;
    ID2D1EllipseGeometry *a = nullptr, *b = nullptr; ID2D1PathGeometry* g = nullptr;
    f2d->CreateEllipseGeometry({{cx, cy}, r, r}, &a);
    f2d->CreateEllipseGeometry({{ox, oy}, r * 0.86f, r * 0.86f}, &b);
    ID2D1GeometrySink* s = nullptr;   // (Open puo' fallire anche con la geometria creata: R20261121-001738-S4)
    if (a && b && SUCCEEDED(f2d->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&s))) {
        a->CombineWithGeometry(b, D2D1_COMBINE_MODE_EXCLUDE, nullptr, s);
        s->Close(); s->Release();
        dc->FillGeometry(g, pennello);
    }
    for (IUnknown* o : std::initializer_list<IUnknown*>{a, b, g}) if (o) o->Release();
    dc->SetTransform(baseVista);
}

// timer: quadrante con una lancetta e il pulsante in cima
inline auto Motore::simboloTimer(float cx, float cy) -> void {
    const float d = dpi;
    dc->DrawEllipse({{cx, cy + 1 * d}, 7.5f * d, 7.5f * d}, pennello, 1.6f * d);
    linea(0, 1, 0, -3.5f, cx, cy, 1.6f);
    linea(0, 1, 3, 3, cx, cy, 1.6f);
    linea(-2.5f, -9, 2.5f, -9, cx, cy, 1.6f);
}

// microfono: capsula, archetto e asta (rosso barrato se e' muto)
inline auto Motore::simboloMicrofono(float cx, float cy, bool) -> void {
    const float d = dpi;
    dc->FillRoundedRectangle({{cx - 3.5f * d, cy - 9 * d, cx + 3.5f * d, cy + 2 * d}, 3.5f * d, 3.5f * d}, pennello);
    disegnaGeo(geoArcoMic.Get(), cx, cy, 1.5f * d);
    linea(0, 5.5f, 0, 9, cx, cy, 1.5f);
    if (sensori::Sensori::io().micMuto) linea(-7, -8, 7, 8, cx, cy, 1.6f);
}

// tazzina di caffe' (tieni sveglio): tazza, manico e un filo di vapore
inline auto Motore::simboloCaffe(float cx, float cy) -> void {
    const float d = dpi;
    dc->FillRoundedRectangle({{cx - 6.5f * d, cy - 1.5f * d, cx + 4.5f * d, cy + 7.5f * d}, 2.5f * d, 2.5f * d}, pennello);
    dc->DrawEllipse({{cx + 5.5f * d, cy + 2.5f * d}, 2.6f * d, 2.6f * d}, pennello, 1.5f * d);
    linea(-3.5f, -4.5f, -3.5f, -8.5f, cx, cy, 1.4f);
    linea(0.5f, -4.0f, 0.5f, -9.0f, cx, cy, 1.4f);
}

inline auto Motore::simboloLuna(float cx, float cy) -> void {
    disegnaGeo(geoLuna.Get(), cx, cy);
}

// goccia: il simbolo di FluidWin
inline auto Motore::simboloGoccia(float cx, float cy) -> void {
    disegnaGeo(geoGoccia.Get(), cx, cy);
}

inline auto Motore::simboloSole(float cx, float cy) -> void {
    dc->DrawEllipse({{cx, cy}, 3.8f * dpi, 3.8f * dpi}, pennello, 1.8f * dpi);
    for (int i = 0; i < 8; i++) {
        const float a = i * (float)M_PI / 4, c = std::cos(a), s = std::sin(a);
        linea(c * 6.8f, s * 6.8f, c * 8.8f, s * 8.8f, cx, cy, 1.8f);
    }
}

inline auto Motore::simboloEnergia(float cx, float cy) -> void {
    disegnaGeo(geoArcoEnergia.Get(), cx, cy, 1.9f * dpi);
    linea(0, -9, 0, -2, cx, cy, 1.9f);
}

// foglia del risparmio energia: contorno e nervatura che continua nel gambo; acceso, anche piena (leggera)
inline auto Motore::simboloFoglia(float cx, float cy, bool acceso) -> void {
    if (acceso && geoFoglia) {
        const D2D1_COLOR_F c = pennello->GetColor();
        pennello->SetColor({c.r, c.g, c.b, c.a * 0.35f});
        disegnaGeo(geoFoglia.Get(), cx, cy);
        pennello->SetColor(c);
    }
    disegnaGeo(geoFoglia.Get(), cx, cy, 1.6f * dpi);
    linea(-8.5f, 8.5f, 3, -3, cx, cy, 1.6f);
}

inline auto Motore::simboloIngranaggio(float cx, float cy) -> void {
    dc->DrawEllipse({{cx, cy}, 3.15f * dpi, 3.15f * dpi}, pennello, 1.9f * dpi);
    for (int i = 0; i < 6; ++i) {
        const float a = (i + .5f) * float(M_PI) / 3;
        const float x = std::cos(a), y = std::sin(a);
        linea(x * 3.55f, y * 3.55f, x * 4.95f, y * 4.95f, cx, cy, 1.65f);
    }
}

// campanella delle notifiche: cupola, bordo in basso e batacchio
inline auto Motore::simboloCampana(float cx, float cy) -> void {
    disegnaGeo(geoCampana.Get(), cx, cy, 1.9f * dpi);
    linea(-2.2f, 7.2f, 2.2f, 7.2f, cx, cy, 2.0f);
    linea(0, -8.6f, 0, -7.6f, cx, cy, 2.0f);
}

// ---- dati dei pannelli ----

// "{GUID cartella nota}\resto" -> percorso vero (cosi' Windows salva i percorsi delle icone di notifica)
inline auto Motore::risolviCartella(const std::wstring& p) -> std::wstring {
    if (p.size() < 39 || p[0] != L'{') return p;
    const size_t fine = p.find(L'}');
    if (fine == std::wstring::npos) return p;
    GUID g; if (FAILED(CLSIDFromString(p.substr(0, fine + 1).c_str(), &g))) return p;
    PWSTR base = nullptr; std::wstring r = p;
    if (SUCCEEDED(SHGetKnownFolderPath(g, 0, nullptr, &base))) r = std::wstring(base) + p.substr(fine + 1);
    CoTaskMemFree(base);
    return r;
}

inline auto Motore::bitmapDaPng(const BYTE* d, DWORD n) -> ID2D1Bitmap* {
    IWICImagingFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return nullptr;
    IWICStream* s = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
    ID2D1Bitmap1* out = nullptr;
    if (SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromMemory((BYTE*)d, n)) &&
        SUCCEEDED(f->CreateDecoderFromStream(s, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr)) &&
        SUCCEEDED(f->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        dc->CreateBitmapFromWicBitmap(cv, (const D2D1_BITMAP_PROPERTIES1*)nullptr, &out);
    for (IUnknown* u : std::initializer_list<IUnknown*>{cv, fr, dec, s, f}) if (u) u->Release();
    return out;
}

inline auto Motore::iconaSfondo(const std::wstring& exe, HKEY, const wchar_t* sotto) -> ID2D1Bitmap* {
    chiaviSfondo[exe] = sotto;
    // app di pacchetto (WhatsApp, Impostazioni...): l'icona vera e' quella del pacchetto, l'exe ne da' una generica
    const std::wstring fonte = exe.find(L"\\windowsapps\\") != std::wstring::npos ? avvioPacchetto(exe) : L"";
    auto it = cacheIcone.find(exe);
    if (it == cacheIcone.end() && !fonte.empty()) it = cacheIcone.find(fonte);
    if (it != cacheIcone.end()) return it->second;
    chiediIcona(fonte.empty() ? exe : fonte, 128);
    return nullptr;
}

inline auto Motore::fotoIconaSfondo(const std::wstring& exe) -> ID2D1Bitmap* {
    auto k = chiaviSfondo.find(exe);
    if (k == chiaviSfondo.end()) return nullptr;
    HKEY chiave = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &chiave) != ERROR_SUCCESS) return nullptr;
    ID2D1Bitmap* b = nullptr;
    DWORD n = 0;
    if (RegGetValueW(chiave, k->second.c_str(), L"IconSnapshot", RRF_RT_REG_BINARY, nullptr, nullptr, &n) == ERROR_SUCCESS && n && n < 4 * 1024 * 1024) {
        std::vector<BYTE> png(n);
        if (RegGetValueW(chiave, k->second.c_str(), L"IconSnapshot", RRF_RT_REG_BINARY, nullptr, png.data(), &n) == ERROR_SUCCESS) b = bitmapDaPng(png.data(), n);
    }
    RegCloseKey(chiave);
    return b;
}

// AppUserModelID dell'app di una famiglia di pacchetti che compare nell'elenco delle app, letto dal manifesto del pacchetto
// installato: la prima <Application> senza AppListEntry="none" (Teams, per esempio, ha anche tre app nascoste di
// servizio). Se sono tutte nascoste vale la prima lo stesso: anche le Foto ce l'hanno, e l'icona del pacchetto e' quella
// giusta. ~1-7 ms, contro ~0,9 s per elencare tutte le app. "" se non si trova
static std::wstring aumidDalManifesto(const std::wstring& famiglia) {
    UINT32 n = 0, len = 0;
    std::wstring ripiego;   // la prima Application con un Id, se sono tutte AppListEntry="none"
    if (GetPackagesByPackageFamily(famiglia.c_str(), &n, nullptr, &len, nullptr) != ERROR_INSUFFICIENT_BUFFER || !n) return L"";
    std::vector<PWSTR> nomi(n); std::vector<WCHAR> buf(len);
    if (GetPackagesByPackageFamily(famiglia.c_str(), &n, nomi.data(), &len, buf.data()) != ERROR_SUCCESS) return L"";
    for (UINT32 i = 0; i < n; i++) {
        UINT32 pl = 0;
        if (GetPackagePathByFullName(nomi[i], &pl, nullptr) != ERROR_INSUFFICIENT_BUFFER || !pl) continue;
        std::vector<WCHAR> pb(pl);
        if (GetPackagePathByFullName(nomi[i], &pl, pb.data()) != ERROR_SUCCESS) continue;
        HANDLE f = CreateFileW((std::wstring(pb.data()) + L"\\AppxManifest.xml").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) continue;
        // (un manifesto vero e' di qualche decina di KB: oltre 1 MB non lo si legge e resta la via lenta)
        const DWORD dim = GetFileSize(f, nullptr);
        std::string x(dim == INVALID_FILE_SIZE || dim > 1024 * 1024 ? 0 : dim, '\0');
        DWORD letti = 0;
        if (!x.empty()) ReadFile(f, &x[0], (DWORD)x.size(), &letti, nullptr);
        CloseHandle(f);
        x.resize(letti);
        // la famiglia con le maiuscole vere, dal nome completo (nome_versione_architettura_risorsa_editore)
        const std::wstring pieno = nomi[i];
        const size_t u = pieno.find(L'_'), e = pieno.rfind(L'_');
        if (u == std::wstring::npos || e == std::wstring::npos) continue;
        const std::wstring fam = pieno.substr(0, u) + pieno.substr(e);
        for (size_t p = x.find("<Application "); p != std::string::npos; p = x.find("<Application ", p + 1)) {
            const size_t fine = x.find('>', p);
            if (fine == std::string::npos) break;
            // solo il tag di apertura: AppListEntry="none" sta anche dentro <uap:VisualElements> (le Foto ce l'hanno)
            const std::string tag = x.substr(p, fine - p);
            // l'attributo Id del tag di apertura, intero (" Id=" con lo spazio): altri attributi finiscono in "Id"
            // (uap10:HostId) e darebbero un ID sbagliato invece della via lenta
            const size_t a = tag.find(" Id=\"");
            if (a == std::string::npos) continue;
            const size_t b = tag.find('"', a + 5);
            if (b == std::string::npos) continue;
            const std::string id = tag.substr(a + 5, b - a - 5);
            const std::wstring aumid = fam + L"!" + std::wstring(id.begin(), id.end());
            if (tag.find("AppListEntry=\"none\"") == std::string::npos) return aumid;
            if (ripiego.empty()) ripiego = aumid;
        }
    }
    return ripiego;
}

// app dello Store: dal percorso ...\WindowsApps\Nome_versione_arch__editore\... all'AppUserModelID
// La chiamano due thread: il lavoro in sottofondo delle app in background e il thread principale (aggiornaApp, per
// un'app dello Store fissata e poi aggiornata). Prima la cache non aveva protezione: la si poteva riempire e leggere
// insieme (audit FW-AUDIT-015). Ora l'elenco si costruisce in una copia locale, senza lucchetto (costa ~1 s di shell),
// e si pubblica e si legge sotto il mutex
inline auto Motore::avvioPacchetto(const std::wstring& exe) -> std::wstring {
    static std::mutex mx;
    static std::unordered_map<std::wstring, std::wstring> aumidPacchetti;   // famiglia del pacchetto -> AppUserModelID
    const size_t p = exe.find(L"\\windowsapps\\");
    if (p == std::wstring::npos) return L"";
    const size_t a = p + 13, b = exe.find(L'\\', a);
    const std::wstring pac = exe.substr(a, b - a);
    const size_t u = pac.find(L'_'), e = pac.rfind(L"__");
    if (u == std::wstring::npos || e == std::wstring::npos) return L"";
    const std::wstring famiglia = pac.substr(0, u) + L"_" + pac.substr(e + 2);
    // la via veloce: il manifesto del pacchetto installato, letto una volta sola per famiglia (la chiama anche la riga
    // dell'interfaccia: 5 ms a ogni fotogramma si sentono). L'elenco di tutte le app (~0,9 s, sotto) resta come riserva
    static std::mutex mxManifesti;
    static std::unordered_map<std::wstring, std::wstring> manifesti;   // famiglia -> AppUserModelID
    std::wstring man;
    {
        const std::lock_guard<std::mutex> k(mxManifesti);
        auto it = manifesti.find(famiglia);
        if (it == manifesti.end()) it = manifesti.emplace(famiglia, aumidDalManifesto(famiglia)).first;
        man = it->second;
    }
    if (!man.empty()) return L"shell:AppsFolder\\" + man;
    auto cerca = [&]() -> std::wstring {
        auto it = aumidPacchetti.find(famiglia);
        return it == aumidPacchetti.end() ? L"" : L"shell:AppsFolder\\" + it->second;
    };
    {
        const std::lock_guard<std::mutex> k(mx);
        if (!aumidPacchetti.empty()) return cerca();
    }
    std::unordered_map<std::wstring, std::wstring> elenco;   // elenco delle app installate (finche' non riesce)
    {
        IShellItem* cart = nullptr;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&cart)))) {
            IEnumShellItems* en = nullptr;
            if (SUCCEEDED(cart->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&en)))) {
                IShellItem* it = nullptr;
                while (en->Next(1, &it, nullptr) == S_OK) {
                    LPWSTR n = nullptr;
                    if (SUCCEEDED(it->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &n))) {
                        const std::wstring id = n; const size_t k = id.find(L'!');
                        if (k != std::wstring::npos) elenco.emplace(minuscolo(id.substr(0, k)), id);
                        CoTaskMemFree(n);
                    }
                    it->Release();
                }
                en->Release();
            }
            cart->Release();
        }
    }
    const std::lock_guard<std::mutex> k(mx);
    if (aumidPacchetti.empty()) aumidPacchetti = std::move(elenco);   // (se l'altro thread l'ha gia' pubblicato, vale il suo)
    return cerca();
}

// il tooltip e' il nome che l'app mostra di se': si tolgono stato ("Steam - sincronizzazione") e versioni ("B26.0730.1")
inline auto Motore::nomeDaTooltip(std::wstring t) -> std::wstring {
    for (const wchar_t* sep : {L" - ", L"\n", L"\r"}) { const size_t p = t.find(sep); if (p != std::wstring::npos) t = t.substr(0, p); }
    // ultime parole con cifre (versioni) e spazi in fondo
    for (;;) {
        while (!t.empty() && t.back() == L' ') t.pop_back();
        const size_t sp = t.rfind(L' ');
        if (sp == std::wstring::npos || t.find_first_of(L"0123456789", sp) == std::wstring::npos) break;
        t = t.substr(0, sp);
    }
    return t;
}

inline auto Motore::leggiAppSfondo() -> void {
    if (lavoroSfondo) return;
    lavoroSfondo = true;
    auto ris = std::make_shared<std::vector<AppSfondo>>();
    inSottofondo([ris] { *ris = elencaAppSfondo(); }, [this, ris] {
        lavoroSfondo = false;
        for (auto& a : *ris) a.icona = iconaSfondo(a.exe, nullptr, a.chiaveReg.c_str());
        appSfondo = std::move(*ris);
        // pannello aperto: si allunga o si accorcia con le righe di icone (il bordo in basso resta fermo)
        if (pannelloTipo == P_SFONDO && !pChiusura) {
            const float nuova = altezzaVista(P_SFONDO);
            if (nuova != PH) { PH = nuova; pAnimazione = true; }   // con la molla, dal bordo in basso
            pSopra = pPremuto = -1; evidP.clear(); pDirty = true;
        }
    });
}

inline auto Motore::altezzaSfondo() const -> float {
    // righe di app: quante ce ne sono (massimo 6) e quante ne entrano nello spazio sopra l'isola
    const int entrano = std::max(1, (int)((altezzaMassimaP() / dpi - TESTA - 10 - 52) / 86));
    const int righe = std::max(1, std::min({(int)std::min<size_t>(6, (appSfondo.size() + 3) / 4), entrano}));
    return std::round((10 + righe * 86 + 52) * dpi);
}

inline auto Motore::elencaAppSfondo() -> std::vector<AppSfondo> {
    std::unordered_set<std::wstring> attivi;
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
    if (sn != INVALID_HANDLE_VALUE && Process32FirstW(sn, &pe)) do {
        if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID)) {
            wchar_t b[MAX_PATH]; DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(p, 0, b, &n)) attivi.insert(minuscolo(b));
            CloseHandle(p);
        }
    } while (Process32NextW(sn, &pe));
    if (sn != INVALID_HANDLE_VALUE) CloseHandle(sn);
    wchar_t buf[MAX_PATH]; GetModuleFileNameW(nullptr, buf, MAX_PATH); const std::wstring proprio = minuscolo(buf);
    GetWindowsDirectoryW(buf, MAX_PATH); const std::wstring dirWin = minuscolo(buf) + L"\\";

    std::vector<AppSfondo> nuove;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        wchar_t sub[256];
        for (DWORD i = 0;; i++) {
            DWORD n = 256;
            if (RegEnumKeyExW(k, i, sub, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            wchar_t percorso[1024]; DWORD sz = sizeof(percorso);
            if (RegGetValueW(k, sub, L"ExecutablePath", RRF_RT_REG_SZ, nullptr, percorso, &sz) != ERROR_SUCCESS) continue;
            const std::wstring exe = minuscolo(risolviCartella(percorso));
            if (!attivi.count(exe) || exe == dirWin + L"explorer.exe") continue;   // explorer: volume, rete... gia' nell'isola
            if (std::any_of(nuove.begin(), nuove.end(), [&](const AppSfondo& a) { return a.exe == exe; })) continue;
            AppSfondo a; a.exe = exe;
            wchar_t tip[256] = L""; DWORD ts = sizeof(tip);
            RegGetValueW(k, sub, L"InitialTooltip", RRF_RT_REG_SZ, nullptr, tip, &ts);
            a.nome = exe == proprio ? L"FluidWin" : exe.find(L"securityhealthsystray") != std::wstring::npos ? testi::t(L"Sicurezza di Windows", L"Windows Security") : nomeDaTooltip(tip);
            if (a.nome.empty()) a.nome = nomeExe(exe);
            a.chiaveReg = sub;   // l'icona la chiede poi il thread principale
            // come si apre: rilanciarle e' il modo ufficiale (le app da area di notifica mostrano la loro finestra)
            if (exe == proprio) a.avvio = L"*fluidwin";
            else if (exe.find(L"securityhealthsystray") != std::wstring::npos) a.avvio = L"windowsdefender:";
            else if (exe.rfind(dirWin, 0) == 0) a.avvio = L"";                    // componenti di Windows: pannello nativo
            else if (exe.find(L"\\windowsapps\\") != std::wstring::npos) a.avvio = avvioPacchetto(exe);
            else a.avvio = percorsoVero(exe);   // (le maiuscole vere: G-Helper le confronta, #39; qui siamo nel thread)
            nuove.push_back(std::move(a));
        }
        RegCloseKey(k);
    }
    std::sort(nuove.begin(), nuove.end(), [](const AppSfondo& a, const AppSfondo& b) { return minuscolo(a.nome) < minuscolo(b.nome); });
    return nuove;
}

inline auto Motore::leggiUscita() -> void {
    static const PROPERTYKEY NOME_DISPOSITIVO = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
    nomeUscita.clear();
    IMMDevice* d = nullptr;
    if (!audio || FAILED(audio->GetDefaultAudioEndpoint(eRender, eConsole, &d))) return;
    IPropertyStore* ps = nullptr;
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(NOME_DISPOSITIVO, &v)) && v.vt == VT_LPWSTR && v.pwszVal) nomeUscita = v.pwszVal;
        PropVariantClear(&v); ps->Release();
    }
    d->Release();
}

inline auto Motore::impostaVolume(float l, bool togliMuto) -> void {
    if (!volumeAttivo) agganciaVolumeAudio();
    if (!volumeAttivo) return;
    volumeAttivo->SetMasterVolumeLevelScalar(std::clamp(l, 0.0f, 1.0f), nullptr);
    if (togliMuto) volumeAttivo->SetMute(FALSE, nullptr);
    leggiVolume(); pDirty = true;
}

inline auto Motore::volumeDaMouse(float x) -> void {
    for (auto& e : elementi) if (e.azione == A_VOLUME) {
        impostaVolume((x - e.r.left) / (e.r.right - e.r.left), true);
        return;
    }
}

inline auto Motore::luminositaDaMouse(float x) -> void {
    for (auto& e : elementi) if (e.azione == A_LUMINOSITA) {
        sis.impostaLuminosita((int)std::lround(std::clamp((x - e.r.left) / (e.r.right - e.r.left), 0.0f, 1.0f) * 100));
        pDirty = true;
        return;
    }
}

// tema cambiato (dal centro di controllo o dalle Impostazioni): i vetri seguono il chiaro/scuro
inline auto Motore::aggiornaTemaVetri() -> void {
    BOOL s = temaScuro(true);
    for (HWND v : {vetro, vetroPannello, vetroLauncher}) if (v) DwmSetWindowAttribute(v, DWMWA_USE_IMMERSIVE_DARK_MODE, &s, sizeof(s));
    dirty = true; pDirty = true; lDirty = true;
}

inline auto Motore::apriPagina(const wchar_t* uri) -> void { ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL); }

// il pannello delle icone nascoste di Windows (fa risalire la barra): resta per i menu delle singole app
inline auto Motore::pannelloWindows() -> void { tastiWin('B'); SetTimer(icone, TIMER_INVIO, 220, nullptr); }

inline auto Motore::apriAppSfondo(const AppSfondo& a) -> void {
    if (a.avvio == L"*fluidwin") {   // FluidWin stesso: il suo menu (pausa, esci)
        nascondiPannello();   // il menu blocca il disegno finche' resta aperto: niente dissolvenza a meta'
        PostMessageW(FindWindowW(L"FluidWin.Messaggi", nullptr), WM_APP + 1, 1, WM_LBUTTONUP);
    } else if (a.avvio.empty()) {
        pannelloWindows();
    } else {
        const std::wstring dir = cartellaDi(a.avvio);
        ShellExecuteW(nullptr, L"open", a.avvio.c_str(), nullptr, dir.empty() ? nullptr : dir.c_str(), SW_SHOWNORMAL);
    }
}

inline auto Motore::eseguiPannello(const Elemento& e) -> void {
    switch (e.azione) {
        case A_APP:          chiudiPannello(); if (e.indice < (int)appSfondo.size()) apriAppSfondo(appSfondo[e.indice]); break;
        case A_TUTTE:        chiudiPannello(); pannelloWindows(); break;
        // Wi-Fi e Bluetooth: interruttori (se la scheda c'e'); il tasto destro apre comunque le impostazioni
        case A_RETE:
            if (sis.wifi >= 0) { sis.impostaRadio(1, sis.wifi != 1); pDirty = true; }
            else { chiudiPannello(); apriPagina(L"ms-settings:network-status"); }
            break;
        case A_BLUETOOTH:
            if (sis.bluetooth >= 0) { sis.impostaRadio(3, sis.bluetooth != 1); pDirty = true; }
            else { chiudiPannello(); apriPagina(L"ms-settings:bluetooth"); }
            break;
        case A_TEMA:
            sistema::Sistema::impostaTema(!sistema::Sistema::temaScuro());
            aggiornaTemaVetri(); dirty = true; pDirty = true;
            break;
        case A_FLUIDWIN: {   // le impostazioni crescono dal vetro del pannello salendo e ingrandendosi per piena leggibilita'
            if (centroDalDock && mostraPaginaImpostazioni) {
                paginaImpostazioni = true;
                pDirty = pAnimazione = true;
                const int staccoBase = (int)std::lround(staccoCentroSeparato * dpi);
                LONG spazioW = schermo.right - schermo.left - 16;
                if (lato == 2) spazioW = schermo.right - (centroSeparato ? baseVetroCentro.right + staccoBase : rettPannello.left) - 16;
                else if (lato == 3) spazioW = (centroSeparato ? baseVetroCentro.left - staccoBase : rettPannello.right) - schermo.left - 16;

                const LONG obiettivoW = LONG(std::lround(std::max(PW + larghezzaExtraImpostazioni * dpi, LARGHEZZA_IMPOSTAZIONI * dpi)));
                const LONG larghezzaEspansa = std::min({LONG(larghezzaSuperficieCentro), std::max(LONG(PWMAX), spazioW), obiettivoW});
                extraImpostazioniObiettivo = float(std::max(0L, larghezzaEspansa - LONG(PW)));

                const float hIdeale = std::min(PHMAX, std::round(ALTEZZA_IMPOSTAZIONI * dpi));
                float salita = 0.0f;
                float hArrivo = std::min(altezzaMassimaP(), hIdeale);
                if (centroSeparato) {
                    if (!verticale()) {
                        const LONG spazioDispY = (lato == 1)
                            ? (schermo.bottom - (baseVetroCentro.bottom + staccoBase) - LONG(16 * dpi))
                            : ((baseVetroCentro.top - staccoBase) - schermo.top - LONG(16 * dpi));
                        const float avanzoY = std::max(0.0f, float(spazioDispY) - hIdeale);
                        salita = std::min(88.0f * dpi, avanzoY * 0.45f);
                        hArrivo = std::min(PHMAX, std::max(PH, std::min(hIdeale, float(spazioDispY) - salita)));
                    } else {
                        const float avanzoX = std::max(0.0f, float(spazioW - larghezzaEspansa));
                        salita = std::min(68.0f * dpi, avanzoX * 0.35f);
                        hArrivo = std::min({PHMAX, float(schermo.bottom - schermo.top - LONG(24 * dpi)), hIdeale});
                    }
                }
                salitaImpostazioniObiettivo = salita;
                PH = hArrivo;
                mostraPaginaImpostazioni(pannello, larghezzaEspansa, LONG(std::lround(hArrivo)));
                break;
            }
            RECT r = rettPannello;
            const bool da = impostazioni && (centroDalDock || GetWindowRect(vetroPannello, &r)) && !IsRectEmpty(&r);
            if (da) cediPannello(); else chiudiPannello();
            if (impostazioni) impostazioni(da ? &r : nullptr);
            break;
        }
        case A_TIMER: {
            std::vector<menu::Voce> voci = {menu::titolo(testi::t(L"Timer", L"Timer"))};
            const int minuti[] = {1, 3, 5, 10, 15, 25, 30, 45, 60};
            for (int i = 0; i < 9; i++) {
                wchar_t b[32]; swprintf(b, 32, minuti[i] == 60 ? testi::t(L"1 ora", L"1 hour") : testi::t(L"%d minuti", L"%d minutes"), minuti[i]);
                if (minuti[i] == 1) wcscpy(b, testi::t(L"1 minuto", L"1 minute"));
                voci.push_back(menu::voce(b, (UINT)(i + 1)));
            }
            if (comodita::timerAttivo() || comodita::timerSuona()) { voci.push_back(menu::separatore()); voci.push_back(menu::voce(testi::t(L"Ferma il timer", L"Stop the timer"), 100)); }
            POINT pt = {(LONG)e.r.left, (LONG)e.r.bottom}; ClientToScreen(pannello, &pt);
            const UINT s = menuScheda(voci, pt, pannello);
            if (s == 100) comodita::fermaTimer();
            else if (s >= 1 && s <= 9) { comodita::avviaTimer(minuti[s - 1] * 60000ULL); if (registro) { char b[48]; snprintf(b, 48, "timer: %d min", minuti[s - 1]); scrivi(b); } }
            pDirty = true;
            break;
        }
        case A_MICROFONO: {   // chi usa microfono e webcam, muto del microfono, privacy
            sensori::Sensori& se = sensori::Sensori::io();
            auto elenco = [](const std::vector<std::wstring>& v) { std::wstring r; for (auto& x : v) r += (r.empty() ? L"" : L", ") + x; return r; };
            std::vector<menu::Voce> voci = {menu::titolo(testi::t(L"Microfono e webcam", L"Microphone and camera"))};
            auto riga = [&](const wchar_t* chi, const std::vector<std::wstring>& v) {
                menu::Voce x = menu::voce(std::wstring(chi) + L": " + (v.empty() ? std::wstring(testi::t(L"non in uso", L"not in use")) : elenco(v)), 0);
                x.disattivata = true; voci.push_back(x);
            };
            riga(testi::t(L"Microfono", L"Microphone"), se.micApp);
            riga(L"Webcam", se.camApp);
            voci.push_back(menu::separatore());
            if (se.micC) voci.push_back(menu::voce(se.micMuto ? testi::t(L"Riattiva il microfono", L"Unmute the microphone") : testi::t(L"Silenzia il microfono", L"Mute the microphone"), 1));
            voci.push_back(menu::voce(testi::t(L"Privacy del microfono", L"Microphone privacy"), 2));
            voci.push_back(menu::voce(testi::t(L"Privacy della webcam", L"Camera privacy"), 3));
            POINT pt = {(LONG)e.r.left, (LONG)e.r.bottom}; ClientToScreen(pannello, &pt);
            const UINT s = menuScheda(voci, pt, pannello);
            if (s == 1) se.muta(!se.micMuto);
            else if (s == 2) { chiudiPannello(); apriPagina(L"ms-settings:privacy-microphone"); }
            else if (s == 3) { chiudiPannello(); apriPagina(L"ms-settings:privacy-webcam"); }
            pDirty = true;
            break;
        }
        case A_SVEGLIO:
        case A_SILENZIO: {   // durate in un menu
            const bool sv = e.azione == A_SVEGLIO;
            const bool acceso = sv ? comodita::sveglio() : comodita::silenzio();
            std::vector<menu::Voce> voci = {menu::titolo(sv ? testi::t(L"Tieni sveglio il PC", L"Keep the PC awake") : testi::t(L"Non disturbare", L"Do not disturb")),
                                            menu::voce(testi::t(L"Per 1 ora", L"For 1 hour"), 1)};
            if (sv) {
                voci.push_back(menu::voce(testi::t(L"Per 2 ore", L"For 2 hours"), 2));
                voci.push_back(menu::voce(testi::t(L"Finché non lo spengo", L"Until I turn it off"), 3));
            } else {
                voci.push_back(menu::voce(testi::t(L"Per 3 ore", L"For 3 hours"), 2));
                voci.push_back(menu::voce(testi::t(L"Fino a domani mattina", L"Until tomorrow morning"), 3));
            }
            if (acceso) { voci.push_back(menu::separatore()); voci.push_back(menu::voce(testi::t(L"Spegni", L"Turn off"), 4)); }
            POINT pt = {(LONG)e.r.left, (LONG)e.r.bottom}; ClientToScreen(pannello, &pt);
            const UINT s = menuScheda(voci, pt, pannello);
            if (s >= 1 && s <= 4) {
                const ULONGLONG ora = 3600000ULL;
                const ULONGLONG ms = s == 4 ? 0 : s == 1 ? ora : s == 2 ? (sv ? 2 : 3) * ora : (sv ? comodita::SEMPRE : comodita::finoADomani(8));
                if (sv) comodita::tieniSveglio(ms); else comodita::nonDisturbare(ms);
                if (registro) { char b[96]; snprintf(b, 96, "%s: %llu ms", sv ? "tieni sveglio" : "non disturbare", (unsigned long long)ms); scrivi(b); }
                pDirty = true;
            }
            break;
        }
        // le viste interne si aprono dentro la stessa finestra, dal pulsante toccato
        case A_WIDGET:       cambiaVista(P_WIDGET, {(e.r.left + e.r.right) / 2, e.r.top + 30 * dpi}); break;
        case A_SFONDO:       cambiaVista(P_SFONDO, {(e.r.left + e.r.right) / 2, e.r.top + 30 * dpi}); break;
        case A_NOTIFICHE:    cambiaVista(P_NOTIFICHE, {(e.r.left + e.r.right) / 2, e.r.top + 30 * dpi}); break;
        case A_INDIETRO:     tornaIndietro(); break;
        case A_NOTIZIA:      if (e.indice < (int)wid.notizie.size()) { chiudiPannello(); apriPagina(wid.notizie[e.indice].link.c_str()); } break;
        case A_W_CITTA:      apriRicercaCitta(); break;
        case A_W_ANNULLA:    chiudiRicercaCitta(); break;
        case A_W_LUOGO:      scegliLuogo(e.indice); break;
        case A_W_UNITA:      widD.impostaUnita(e.indice); pDirty = true; if (registro) { char b[48]; snprintf(b, 48, "widget: unita' %d", e.indice); scrivi(b); } break;
        case A_W_FONTE:      menuFonte(e.r); break;
        // reti Wi-Fi (wifi.h; issue #24)
        case A_WIFI_RETI:    cambiaVista(P_WIFI, {(e.r.left + e.r.right) / 2, (e.r.top + e.r.bottom) / 2}); break;
        case A_WIFI_RADIO:   sis.impostaRadio(1, sis.wifi != 1); wlCercataT = adesso() - 8; pDirty = true; break;   // (riacceso: si cerca fra 2 s)
        case A_WIFI_RETE:
            if (e.indice >= 0 && e.indice < (int)wlReti.size()) {
                const wifi::Rete n = wlReti[e.indice];
                if (n.connessa) break;
                // gia' usata (Windows ha la password) o aperta: ci si collega da qui; nuova protetta: le impostazioni di
                // Windows, che chiedono la password (FluidWin non ne tocca: scelta dell'utente)
                if (n.profilo || n.aperta) { wlan.collega(n.ssid, n.profilo); copiaWifi(); scrivi(n.profilo ? "wifi: collegamento a una rete salvata" : "wifi: collegamento a una rete aperta"); }
                else { scrivi("wifi: rete nuova protetta, impostazioni di Windows"); chiudiPannello(); apriPagina(L"ms-settings:network-wifi"); }
                pDirty = true;
            }
            break;
        case A_WIFI_SCOLLEGA: wlan.scollega(); scrivi("wifi: scollega"); pDirty = true; break;
        case A_WIFI_IMPOSTAZIONI: chiudiPannello(); apriPagina(L"ms-settings:network-wifi"); break;
        case A_WIFI_PRIVACY: chiudiPannello(); apriPagina(L"ms-settings:privacy-location"); break;
        // dispositivi Bluetooth: l'elenco e l'interruttore; un dispositivo o "Aggiungi un dispositivo" aprono le
        // impostazioni di Windows, dove ci sono Connect/Disconnect, Remove device e l'associazione con PIN
        // (Windows non ha un'API pubblica per collegare un dispositivo)
        case A_BLUETOOTH_RETI: cambiaVista(P_BLUETOOTH, {(e.r.left + e.r.right) / 2, (e.r.top + e.r.bottom) / 2}); break;
        case A_BLUETOOTH_RADIO: sis.impostaRadio(3, sis.bluetooth != 1); btLettoT = adesso() - 3; pDirty = true; break;
        case A_BLUETOOTH_DISPOSITIVO:
        case A_BLUETOOTH_AGGIUNGI: chiudiPannello(); apriPagina(L"ms-settings:bluetooth"); break;
        case A_LUMINOSITA:   break;
        case A_MIXER_VOL:    break;   // si trascina (procPannello)
        // la riga dell'uscita apre il mixer (volume per uscita e per app)
        case A_AUDIO:        cambiaVista(P_MIXER, {(e.r.left + e.r.right) / 2, (e.r.top + e.r.bottom) / 2}); break;
        case A_ALTRE_USCITE: menuUscite(e.r); break;
        case A_APPUNTI:      cambiaVista(P_APPUNTI, {(e.r.left + e.r.right) / 2, e.r.top + 30 * dpi}); break;
        case A_APPUNTI_VOCE: if (appunti::Cronologia::io().ricopia((UINT)e.indice)) chiudiPannello(); break;   // di nuovo negli appunti
        case A_APPUNTI_TOGLI: appunti::Cronologia::io().togli((UINT)e.indice); break;
        case A_APPUNTI_SVUOTA: appunti::Cronologia::io().svuota(); break;
        case A_MIXER_MUTO:   mix.muto(e.indice / 1000, e.indice % 1000 - 1); leggiVolume(); pDirty = true; break;
        case A_MIXER_PRED: {
            const size_t u = e.indice / 1000;
            if (u < mix.uscite.size()) { sistema::Sistema::impostaUscita(mix.uscite[u].id); agganciaVolumeAudio(); leggiUscita(); leggiVolume(); rileggiMixer(); }
            break;
        }
        case A_SCHERMO:      chiudiPannello(); apriPagina(L"ms-settings:display"); break;
        case A_ENERGIA:      chiudiPannello(); apriPagina(L"ms-settings:powersleep"); break;
        case A_RISPARMIO:
            if (!sistema::Sistema::cambiaRisparmioEnergia(!risparmioEnergiaAttivo()))
                scrivi("risparmio energia: comando diretto non disponibile");
            break;
        case A_LINGUA:       linguaSuccessiva(); break;
        case A_IMPOSTAZIONI: chiudiPannello(); apriPagina(L"ms-settings:"); break;
        case A_NOTIFICA:
            // come toccare una notifica: si apre l'app e la notifica se ne va
            if (e.indice < (int)listaN.size()) {
                const notifiche::Notifica n = listaN[e.indice];
                chiudiPannello();
                // la notifica se ne va solo se l'app si e' aperta: app disinstallata o non attivabile, la notifica resta
                // nel centro notifiche di Windows (R20261121-001738-S13)
                // (la finestra gia' aperta dell'app, se c'e': #54)
                const bool aperta = apriAppNotifica(n.aumid, n.app);
                if (aperta) lettoreN.rimuovi(n.id);
            }
            break;
        case A_RIMUOVI:
            if (e.indice < (int)listaN.size()) { lettoreN.rimuovi(listaN[e.indice].id); listaN.erase(listaN.begin() + e.indice); ricaricaNotifiche(); }
            break;
        case A_CANCELLA:   // quelle dell'elenco (le prime 50): se ce n'erano di piu', la lettura nuova mostra le altre
            for (const auto& n : listaN) lettoreN.rimuovi(n.id);
            listaN.clear(); ricaricaNotifiche(); break;
        case A_IMPOST_NOTIFICHE: chiudiPannello(); apriPagina(permessoN ? L"ms-settings:notifications" : L"ms-settings:privacy-notifications"); break;
        case A_MUTO: {
            if (!volumeAttivo) agganciaVolumeAudio();
            if (volumeAttivo) { BOOL m = FALSE; volumeAttivo->GetMute(&m); volumeAttivo->SetMute(!m, nullptr); }
            leggiVolume(); pDirty = true;
            break;
        }
        case A_VOLUME: break;
        case A_AI_AGENTE:
            if (e.indice >= 0 && e.indice < (int)aiStato.agenti.size()) focusAgente(aiStato.agenti[e.indice]);
            break;
        case A_AI_PULISCI:
            aiMon.pulisciCompletati();
            sincronizzaAI();
            break;
        case A_AI_NUOVA_CHAT: {
            const auto lista = ai::elencoAvviabili();
            const ai::Avviabile* primoCli = ai::primoTerminale(lista);
            std::vector<menu::Voce> vv = {menu::titolo(testi::t(L"Nuova chat AI", L"New AI chat"))};
            if (lista.empty()) {
                auto nv = menu::voce(testi::t(L"Nessun agente trovato", L"No agents found"), 0);
                nv.disattivata = true;
                vv.push_back(nv);
            } else {
                for (size_t i = 0; i < lista.size(); i++) {
                    vv.push_back(menu::voce(lista[i].nome, (UINT)(i + 1)));
                }
                if (primoCli) {
                    vv.push_back(menu::separatore());
                    vv.push_back(menu::voce(testi::t(L"Scegli cartella…", L"Choose folder…"), 1000));
                }
            }
            POINT pt = {(LONG)e.r.left, (LONG)e.r.bottom};
            ClientToScreen(pannello, &pt);
            const UINT s = menuScheda(vv, pt, pannello);
            if (s >= 1 && s <= (UINT)lista.size()) {
                const std::wstring defCwd = ai::cartellaPredefinita(aiStato);
                chiudiPannello();
                ai::avviaNuovaChat(lista[s - 1], defCwd);
            } else if (s == 1000 && primoCli) {
                const std::wstring defCwd = ai::cartellaPredefinita(aiStato);
                chiudiPannello();
                const std::wstring dir = ai::scegliCartella(icone, defCwd);
                if (!dir.empty()) ai::avviaNuovaChat(*primoCli, dir);
            }
            pDirty = true;
            break;
        }
        case A_AI_HOOK_MENU: {
            std::vector<menu::Voce> vv = {menu::titolo(testi::t(L"Hook CLI", L"CLI Hooks"))};
            auto ha = menu::voce(L"Antigravity CLI", 1);
            ha.spuntata = ai::hookAntigravityInstallati();
            vv.push_back(ha);
            auto hc = menu::voce(L"Claude Code", 2);
            hc.spuntata = ai::hookClaudeInstallati();
            vv.push_back(hc);
            vv.push_back(menu::separatore());
            auto av = menu::voce(testi::t(L"Avvisi nel notch", L"Notch alerts"), 4);
            av.spuntata = aiAvvisi;
            vv.push_back(av);
            vv.push_back(menu::separatore());
            vv.push_back(menu::voce(testi::t(L"Apri cartella hook", L"Open hooks folder"), 3));
            POINT pt = {(LONG)e.r.left, (LONG)e.r.top};
            ClientToScreen(pannello, &pt);
            const UINT s = menuScheda(vv, pt, pannello);
            if (s == 1) ai::installaHookAntigravity(!ai::hookAntigravityInstallati());
            else if (s == 2) ai::installaHookClaude(!ai::hookClaudeInstallati());
            else if (s == 3) {
                const std::wstring dir = ai::cartellaHook();
                if (!dir.empty()) {
                    ai::dettagli::creaCartelle(dir);
                    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            } else if (s == 4) {
                impostaAIAvvisi(!aiAvvisi);
            }
            pDirty = true;
            break;
        }
        case A_WPLUGIN_TOGGLE:
            for (auto& w : wplugStato.widgets) {
                if (w.id == wplugIdAperto && w.haToggle) {
                    w.toggleStato = !w.toggleStato;
                    wplugin::scriviAzioneToggle(w.id, w.toggleChiave, w.toggleStato);
                    pDirty = true;
                    break;
                }
            }
            break;
        case A_WPLUGIN_ITEM:
            if (const wplugin::Widget* pw = trovaWPlugin(wplugIdAperto)) {
                if (e.indice >= 0 && e.indice < (int)pw->elementi.size()) {
                    const std::wstring url = pw->elementi[e.indice].url;
                    const std::wstring copia = pw->elementi[e.indice].copia;
                    chiudiPannello();
                    wplugin::eseguiAzione(url, copia, icone);
                }
            }
            break;
        case A_WPLUGIN_FOOTER: {
            const wplugin::Widget* pw = trovaWPlugin(wplugIdAperto);
            const std::wstring url = pw ? pw->piedeUrl : std::wstring();
            chiudiPannello();
            if (!url.empty()) wplugin::eseguiAzione(url, L"", icone);
            else wplugin::apriCartellaWidget();
            break;
        }
    }
}

inline auto Motore::elementoIn(float x, float y) const -> int {
    if (centroDalDock && (pK < .98 || pChiusura)) return -1;
    if (tVista >= 0) return -1;   // cambio di vista in corso: le zone sono quelle della vista di prima
    for (int i = (int)elementi.size() - 1; i >= 0; i--) {   // gli ultimi aggiunti stanno sopra (es. l'altoparlante sul volume)
        const auto& r = elementi[i].r;
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

inline LRESULT CALLBACK Motore::procPannello(HWND h, UINT m, WPARAM w, LPARAM l) {
    Motore* d = gIstanza();
    if (!d || h != d->pannello) return DefWindowProcW(h, m, w, l);
    if (d->paginaImpostazioni && d->ingressoImpostazioni &&
        ((m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_KEYDOWN || m == WM_MOUSELEAVE || m == WM_CAPTURECHANGED)) {
        if (m == WM_MOUSELEAVE) d->pMouseDentro = false;
        HWND input = d->ingressoImpostazioni();
        if (input) return SendMessageW(input,m,w,l);
    }
    const float x = (float)GET_X_LPARAM(l), y = (float)GET_Y_LPARAM(l);
    switch (m) {
        case WM_MOUSEMOVE:
            if (!d->pMouseDentro) { TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, h, 0}; TrackMouseEvent(&tm); d->pMouseDentro = true; }
            if (d->trascinaMixer >= 0) d->mixerDaMouse(x);
            else if (d->trascinaVolume) d->volumeDaMouse(x);
            else if (d->trascinaLum) d->luminositaDaMouse(x);
            else { const int s = d->elementoIn(x, y); if (s != d->pSopra) { d->pSopra = s; d->pDirty = true; } }
            return 0;
        case WM_MOUSELEAVE: d->pMouseDentro = false; d->pSopra = -1; d->pDirty = true; return 0;
        case WM_LBUTTONDOWN: {
            const int e = d->elementoIn(x, y);
            d->pPremuto = e; d->pDirty = true;
            if (e >= 0 && d->elementi[e].azione == A_VOLUME) { d->trascinaVolume = true; SetCapture(h); d->volumeDaMouse(x); }
            if (e >= 0 && d->elementi[e].azione == A_LUMINOSITA) { d->trascinaLum = true; SetCapture(h); d->luminositaDaMouse(x); }
            if (e >= 0 && d->elementi[e].azione == A_MIXER_VOL) { d->trascinaMixer = d->elementi[e].indice; SetCapture(h); d->mixerDaMouse(x); }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (d->trascinaVolume || d->trascinaLum || d->trascinaMixer >= 0) { d->trascinaVolume = d->trascinaLum = false; d->trascinaMixer = -1; ReleaseCapture(); }
            else { const int e = d->elementoIn(x, y); if (e >= 0 && e == d->pPremuto) d->eseguiPannello(d->elementi[e]); }
            d->pPremuto = -1; d->pDirty = true;
            return 0;
        }
        case WM_RBUTTONUP: {   // app in background: menu con l'alternativa del pannello di Windows
            const int e = d->elementoIn(x, y);
            if (e >= 0 && d->elementi[e].azione == A_RETE) { d->chiudiPannello(); apriPagina(L"ms-settings:network-status"); return 0; }
            if (e >= 0 && d->elementi[e].azione == A_BLUETOOTH) { d->chiudiPannello(); apriPagina(L"ms-settings:bluetooth"); return 0; }
            if (e >= 0 && d->elementi[e].azione == A_LINGUA) { POINT pt{(LONG)x, (LONG)y}; ClientToScreen(h, &pt); d->menuLingue(pt, h); return 0; }
            if (e < 0 || d->elementi[e].azione != A_APP) return 0;
            POINT pt{(LONG)x, (LONG)y}; ClientToScreen(h, &pt);
            const int indice = d->elementi[e].indice;
            const std::wstring exe = indice >= 0 && indice < (int)d->appSfondo.size() ? d->appSfondo[indice].exe : L"";
            const int s = (int)d->menuScheda({menu::voce(testi::t(L"Apri", L"Open"), 1), menu::separatore(),
                                               menu::voce(testi::t(L"Altre opzioni (pannello di Windows)", L"More options (Windows panel)"), 2)}, pt, h);
            // nel frattempo l'elenco puo' essere stato riletto (in ordine di nome): si ritrova la stessa app
            if (s == 1) {
                for (size_t k = 0; k < d->appSfondo.size(); k++)
                    if (d->appSfondo[k].exe == exe) { d->eseguiPannello(Elemento{{}, A_APP, (int)k}); break; }
            }
            else if (s == 2) { d->chiudiPannello(); d->pannelloWindows(); }
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (d->pannelloTipo == P_CONTROLLO) d->cambiaVolume(GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA * 0.02f), d->pDirty = true;
            else if (d->pannelloTipo == P_AI) {
                d->aiScroll = std::clamp(d->aiScroll - GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA * 44.0f * d->dpi, 0.0f, d->aiScrollMax);
                d->pDirty = true;
            }
            else if (d->pannelloTipo == P_WPLUGIN) {
                d->wplugScroll = std::clamp(d->wplugScroll - GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA * 44.0f * d->dpi, 0.0f, d->wplugScrollMax);
                d->pDirty = true;
            }
            return 0;
        // Esc chiude tutto; Backspace (o Alt+freccia sinistra) torna al centro di controllo da una vista interna
        case WM_APP + 4: if (d->pannelloTipo != P_NESSUNO && !d->pChiusura) prendiFuoco(h); return 0;
        // ricerca della citta' aperta (widget): i tasti scrivono nel campo. Esc chiude solo la ricerca, Backspace
        // cancella (non torna al centro di controllo), le frecce scelgono il luogo, Invio lo conferma (WM_CHAR)
        case WM_CHAR:
            if (d->pannelloTipo == P_WIDGET && d->wCitta && !d->pChiusura && w != 27) d->carattereCitta((wchar_t)w);
            return 0;
        case WM_TIMER:
            if (w == TIMER_CITTA) {
                if (d->pannelloTipo == P_WIDGET && d->wCitta && !d->pChiusura) d->passoCitta();
                else KillTimer(h, TIMER_CITTA);
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (d->pannelloTipo == P_WIDGET && d->wCitta && !d->pChiusura) {
                if (w == VK_ESCAPE) d->chiudiRicercaCitta();
                else if ((w == VK_UP || w == VK_DOWN) && !d->wLuoghi.empty()) {
                    d->wSel = std::clamp(d->wSel + (w == VK_DOWN ? 1 : -1), 0, std::min(d->wRighe, (int)d->wLuoghi.size()) - 1);
                    d->pDirty = true;
                }
                return 0;
            }
            if (w == VK_ESCAPE) d->chiudiTutte(); else if (w == VK_BACK) d->tornaIndietro();
            return 0;
        case WM_SYSKEYDOWN: if (w == VK_LEFT) { d->tornaIndietro(); return 0; } break;
        case WM_CLOSE: d->chiudiTutte(); return 0;   // Alt+F4: come Esc (la finestra non si distrugge, si riusa)
        // il fuoco va altrove (non all'altra carta): si chiudono tutte e due, una dopo l'altra
        case WM_ACTIVATE:
            if (d->paginaImpostazioni) return 0;
            if (LOWORD(w) != WA_INACTIVE && h == d->pannello) d->pFuocoAvuto = true;
            if (LOWORD(w) == WA_INACTIVE && !d->schedaFinestra((HWND)l)) {
                // primo piano perso appena aperto e senza nessun clic: e' Windows che lo rimbalza, non l'utente che va altrove
                // (su alcuni PC succede piu' volte di fila): lo si riprende. Un clic altrove invece chiude, qui o con controllaClicFuori
                const bool clic = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
                if (d->pannelloTipo != P_NESSUNO && !d->pChiusura && !clic && adesso() - d->pT0 < 1.0) {
                    d->pRipreso = true; d->scrivi("centro di controllo: primo piano perso appena aperto, lo riprende");
                    PostMessageW(h, WM_APP + 4, 0, 0);
                    return 0;
                }
                // il fuoco va via perche' si e' cliccata l'isola: decide quel clic (apre, chiude o cambia pannello).
                // Chiudendo qui, il clic subito dopo riaprirebbe quello appena chiuso
                POINT pt; GetCursorPos(&pt); const RECT is = d->rettIsolaSchermo(), ia = d->rettAISchermo();
                if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) && (PtInRect(&is, pt) || PtInRect(&ia, pt) || d->suIconaWPluginSchermo(pt))) return 0;
                d->chiudiTutte();
            }
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// tasti del volume (intercettati da FluidWin): +1 alza, -1 abbassa (passi del 2%, come Windows), 0 muto
inline auto Motore::volumeTasto(int verso, float& livello, bool& silenzio) -> void {
    if (verso) cambiaVolume(verso * 0.02f);
    else {
        if (!volumeAttivo) agganciaVolumeAudio();
        if (volumeAttivo) { BOOL m = FALSE; volumeAttivo->GetMute(&m); volumeAttivo->SetMute(!m, nullptr); }
        leggiVolume();
    }
    if (pannelloTipo == P_CONTROLLO) pDirty = true;
    livello = volume; silenzio = muto;
}

// tutte le app (nome, comando d'avvio), per la ricerca rapida
inline auto Motore::elencoApp() -> std::vector<std::pair<std::wstring, std::wstring>> {
    if (tutteApp.empty()) leggiTutteApp(true);              // la prima volta serve subito
    else if (adesso() - lLetto > 600) leggiTutteApp();      // poi si rinfresca in sottofondo
    std::vector<std::pair<std::wstring, std::wstring>> r;
    for (const auto& a : tutteApp) r.push_back({a.nome, a.avvio});
    return r;
}

// l'icona del centro di controllo a riposo, in coordinate della finestra del dock (non si muove con l'ingrandimento:
// e' il punto da cui il centro di controllo nasce e a cui torna)
inline auto Motore::rettCentro() const -> D2D1_RECT_F {
    const auto pos = posizioniRiposo();
    float x = W - S - 12 * dpi;
    for (size_t i = 0; i < voci.size() && i < pos.size(); i++) if (voci[i].avvio == AVVIO_CONTROLLO) x = pos[i];
    const float yb = yBaseRiposo();
    return {x, yb - S, x + S, yb};
}

inline auto Motore::rettAI() const -> D2D1_RECT_F {
    const auto pos = posizioniRiposo();
    float x = W - S * 2 - GAP - 12 * dpi;
    for (size_t i = 0; i < voci.size() && i < pos.size(); i++) if (voci[i].avvio == AVVIO_AI) x = pos[i];
    const float yb = yBaseRiposo();
    return {x, yb - S, x + S, yb};
}

inline auto Motore::rettWPlugin(const std::wstring& id) const -> D2D1_RECT_F {
    const auto pos = posizioniRiposo();
    float x = W - S * 2 - GAP - 12 * dpi;
    const std::wstring av = AVVIO_WPLUGIN_PREF + id;
    for (size_t i = 0; i < voci.size() && i < pos.size(); i++) if (voci[i].avvio == av) { x = pos[i]; break; }
    const float yb = yBaseRiposo();
    return {x, yb - S, x + S, yb};
}

// ... sullo schermo (per i banner delle notifiche, che escono da li', e per i clic sull'icona a pannello aperto)
inline auto Motore::rettIsolaSchermo() const -> RECT {
    const D2D1_RECT_F r = rettCentro();
    return aSchermo({r.left, r.top - PAD, r.right, r.bottom + PAD});   // (sul lato del dock)
}

inline auto Motore::rettAISchermo() const -> RECT {
    if (!mostraAI) return RECT{};
    const D2D1_RECT_F r = rettAI();
    return aSchermo({r.left, r.top - PAD, r.right, r.bottom + PAD});
}

inline auto Motore::rettWPluginSchermo(const std::wstring& id) const -> RECT {
    const wplugin::Widget* pw = trovaWPlugin(id);
    if (!pw || !pw->abilitato) return RECT{};
    const D2D1_RECT_F r = rettWPlugin(id);
    return aSchermo({r.left, r.top - PAD, r.right, r.bottom + PAD});
}

inline auto Motore::suIconaWPluginSchermo(POINT pt) const -> bool {
    for (const auto& w : wplugStato.widgets) {
        if (!w.abilitato) continue;
        const RECT r = rettWPluginSchermo(w.id);
        if (PtInRect(&r, pt)) return true;
    }
    return false;
}

inline auto Motore::isolaVisibile() const -> bool { return attivo && !nascostoSchermoIntero; }

// apre il centro di controllo da fuori (1 app in background, 2 centro di controllo, 3 notifiche, 4 widget)
inline auto Motore::apriPannelloIsola(int tipo) -> void { if (attivo && tipo >= P_SFONDO && tipo <= P_WPLUGIN) apriCentro(tipo); }

// Il centro di controllo (icona a destra nel dock, notch, Win+N...): si apre sulla vista chiesta. Gia' aperto: la
// stessa vista lo chiude, un'altra ci passa dentro la stessa finestra. Col launcher aperto prima si chiude lui
inline auto Motore::apriCentro(int tipo) -> void {
    if (registro) { char b[120]; snprintf(b, 120, "centro di controllo: chiesta vista %d (attivo %d, schermo intero %d, launcher %d, vista ora %d%s)", tipo, (int)attivo, (int)nascostoSchermoIntero, (int)lAperto, pannelloTipo, pChiusura ? ", si chiude" : ""); scrivi(b); }
    if (!attivo || nascostoSchermoIntero) return;
    if (lAperto) { if (!lChiusura) chiudiLauncher(); if (dopo != 2) apriDopo(2, tipo); return; }
    if (pannelloTipo != P_NESSUNO && !pChiusura) {
        if (pannelloTipo == tipo || (tipo == P_CONTROLLO && pannelloTipo != P_AI && pannelloTipo != P_WPLUGIN)) { chiudiPannello(); return; }
        if (tipo == P_AI || pannelloTipo == P_AI || tipo == P_WPLUGIN || pannelloTipo == P_WPLUGIN) { nascondiPannello(); apriPannello(tipo); return; }
        cambiaVista(tipo, {PW / 2, PH / 2});   // (da fuori: la vista nuova si apre dal centro)
        return;
    }
    // la stessa vista appena chiusa da un clic fuori (controllaClicFuori): e' lo stesso clic, arrivato anche a chi la
    // apre (il notch, che non e' escluso dal clic fuori perche' i suoi clic sulla musica aprono l'app). Senza, il
    // pannello si chiudeva e si riapriva subito, come faceva la data del dock (stress test della 1.5.0)
    if (pChiusura && pannelloTipo == tipo && adesso() - chiusoDaClicFuori < 0.4) { scrivi("centro di controllo: gia' chiuso dallo stesso clic"); return; }
    apriPannello(tipo);
}

inline auto Motore::apriDopo(int cosa, int tipo) -> void { dopo = cosa; dopoTipo = tipo; dopoT0 = adesso(); SetTimer(icone, TIMER_DOPO, 15, nullptr); }

inline auto Motore::suTimerDopo() -> void {
    const bool pronto = dopo == 1 ? nessunaScheda() : !lAperto;
    if (!pronto && adesso() - dopoT0 < 1.0) return;   // (al massimo un secondo: poi si apre comunque)
    KillTimer(icone, TIMER_DOPO);
    const int cosa = dopo; dopo = 0;
    if (cosa == 1) apriLauncher();
    else if (cosa == 2) apriCentro(dopoTipo);
}

}  // namespace dock
