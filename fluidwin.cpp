// FluidWin - Windows reimmaginato: dock, capsula dei tasti, finestre di gelatina e animazioni in stile macOS/iOS,
// senza iniettare codice nelle app.
//
// Come funziona:
//  - ascolta gli eventi delle finestre con SetWinEventHook (fuori dal processo delle app)
//  - quando si preme "riduci a icona" (il tasto dell'app o quello della capsula, o l'icona nel dock) fotografa la
//    finestra e la rende trasparente: si riduce sotto la sua foto, che entra nell'icona del dock con l'effetto genio
//    (disegnato dalla GPU in un overlay); da ridotta la finestra resta trasparente, pronta per il ripristino
//  - ingrandimento e ripristino, apertura (dal dock col genio, altrimenti crescendo dal centro) e chiusura sono
//    animati da FluidWin (le animazioni native di Windows sono spente sulle finestre delle app); le riduzioni non
//    anticipate restano quelle di Windows
//  - un processo guardiano rimette a posto finestre e barra di Windows se FluidWin termina in modo anomalo

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cwchar>
#include <vector>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <algorithm>
#include <atomic>
#include <tlhelp32.h>
#include "ritmo.h"
#include "genio.h"
#include "viva.h"
#include <memory>
#include "scala.h"
#include "dock.h"
#include "menu.h"
#include "impostazioni.h"
#include "osd.h"
#include "panoramica.h"
#include "ricerca.h"
#include "banner.h"
#include "destro.h"
#include "aggiorna.h"
#include "affianca.h"
#include "proposte.h"

// ---------------------------------------------------------------------------------------------
// Parametri

static const wchar_t* PROP_NASCOSTA = L"FluidWin.Nascosta";   // finestra resa trasparente da noi
static const wchar_t* PROP_TRANSIZ  = L"FluidWin.Transizioni"; // animazioni native spente da noi
static const wchar_t* PROP_ALFA     = L"FluidWin.AlfaApp";     // trasparenza originale delle finestre gia' layered
// stile layered aggiunto da noi, finestra gia' opaca, stile ancora da togliere (lo toglie un thread: vedi togliStile).
// Resta sulla finestra anche dopo l'uscita di FluidWin: ripristinaTutte (uscita, guardiano, avvio) ci riprova
static const wchar_t* PROP_STILE    = L"FluidWin.Stile";
// "sempre in primo piano" (Ctrl+Win+T) messo da noi: il segno sta sulla finestra, cosi' lo trovano anche il guardiano e
// il prossimo avvio (prima lo sapeva solo questo processo: dopo un crash la finestra restava in primo piano, FW-AUDIT-002)
static const wchar_t* PROP_PRIMO_PIANO = L"FluidWin.PrimoPiano";
static const UINT     WM_STILE_TOLTO = WM_APP + 16;            // wParam finestra, lParam 1 se lo stile e' stato tolto
static const UINT     WM_TRAY       = WM_APP + 1;

struct Molla {
    double risposta;     // secondi per un'oscillazione (come "response" di SwiftUI)
    double smorzamento;  // 1 = nessun rimbalzo, < 1 = leggero rimbalzo
    double velocita;     // velocita' iniziale, in frazioni del tragitto al secondo (0 = parte da ferma)
    double omega() const { return 2.0 * M_PI / risposta; }
    // distanza dall'arrivo (1 all'inizio, 0 all'arrivo) al tempo t
    double distanza(double t) const {
        const double w = omega(), z = smorzamento, v0 = -velocita;
        if (z < 1.0) {
            const double wd = w * std::sqrt(1.0 - z * z);
            return std::exp(-z * w * t) * (std::cos(wd * t) + ((v0 + z * w) / wd) * std::sin(wd * t));
        }
        return std::exp(-w * t) * (1.0 + (v0 + w) * t);
    }
    double valore(double t) const { return 1.0 - distanza(t); }
    // limite superiore della distanza ancora da percorrere (frazione del tragitto) al tempo t
    double residuo(double t) const {
        const double w = omega(), z = smorzamento, v0 = -velocita;
        if (z < 1.0) { const double wd = w * std::sqrt(1.0 - z * z); return std::exp(-z * w * t) * (1.0 + std::abs(v0 + z * w) / wd); }
        return std::exp(-w * t) * (1.0 + std::abs(v0 + w) * t);
    }
};

static const Molla  MOLLA_RIDUCI     {0.36, 1.00, 0.0};
// tragitti lunghi: quasi senza rimbalzo (strisciando al pixel si vedrebbe); parte gia' lanciata per non sembrare in ritardo
static const Molla  MOLLA_RIPRISTINA {0.36, 0.94, 3.0};
// Ingrandisci, ripristina dall'ingrandita e caselle dell'affiancamento (1.3.0, richiesta dell'utente): niente piu'
// molle (prima l'angolo in alto a destra con una molla veloce e il resto gelatinoso, con un rimbalzo all'arrivo). Tutta
// la foto insieme, lineare e morbida come l'ingrandimento di Windows ma che parte lenta e accelera fino all'arrivo
// (due fotogrammi chiave "easy ease" con la velocita' alla fine): 1 - cos, velocita' 0 all'inizio e massima alla fine
static const double DURATA_INGRANDIMENTO = 0.30;   // s
static double curvaIngrandimento(double dt) {
    const double x = std::clamp(dt / DURATA_INGRANDIMENTO, 0.0, 1.0);
    return 1.0 - std::cos(x * M_PI / 2);
}
// Solo l'ingrandimento ha una preparazione; il ripristino arriva direttamente alla misura normale.
struct PassoZoom { double viaggio, contrazione; };
static constexpr double PREPARAZIONE_ZOOM = 0.110;
static constexpr double TRAGITTO_ZOOM = 0.130;
static constexpr double durataZoomMolla(bool ingrandisce) {
    return ingrandisce ? PREPARAZIONE_ZOOM + TRAGITTO_ZOOM : TRAGITTO_ZOOM;
}
static PassoZoom passoZoomMolla(double t, bool ingrandisce) {
    auto raccordo = [](double x) {
        x = std::clamp(x, 0.0, 1.0);
        return x * x * (3.0 - 2.0 * x);
    };
    if (!ingrandisce) return {raccordo(t / TRAGITTO_ZOOM), 0.0};
    const double viaggio = raccordo((t - PREPARAZIONE_ZOOM) / TRAGITTO_ZOOM);
    const double carica = 0.12 * raccordo(t / PREPARAZIONE_ZOOM) * (1.0 - viaggio);
    return {viaggio, carica};
}
static const int    LARGHEZZA_BARRA  = 72;     // px: dimensione della finestra quando "entra" nella barra
static const double SFUMA_OMBRA      = 0.080;  // s: mentre il pulsante e' premuto l'ombra vera sfuma sotto la copia
static const double ANNULLA_DOPO     = 0.150;  // s: pulsante rilasciato senza riduzione = clic annullato
static const double RAMPA_FINESTRA   = 0.150;  // s: la finestra vera (e la sua ombra) ricompare sotto la miniatura
static const double SFUMA_FOTO       = 0.120;  // s: la foto del genio sfuma (solo a finestra vera gia' opaca)
static const double MARGINE_OPACA    = 0.035;  // s: ~2 fotogrammi: DWM applica l'alfa della finestra un poco dopo
static const double ALZA_OMBRA       = 0.20;   // s: l'ombra della gelatina passa da posata a sollevata (e indietro)
static const double DISSOLVENZA_MINI = 0.050;  // s: la miniatura sfuma sulla finestra vera
static const double ATTESA_STILE     = 0.150;  // s: poi si toglie lo stile layered
static const double DURATA_GENIO_RIDUCI     = 0.50;  // s
static const double DURATA_GENIO_RIPRISTINA = 0.45;  // s
static double inversaRipristino(double p);   // (piu' sotto: tempo del ripristino dal punto raggiunto, genio o caduta)
static const int    LARGHEZZA_ICONA         = 48;    // px: la "bocca" sulla barra in cui entra il genio
static const double DURATA_CRESCITA         = 0.45;  // s: finestra aperta fuori dal dock che cresce dal centro...
static const double SCALA_CRESCITA          = 0.08;  // ... partendo da questa frazione della sua misura
// Finestra vera "nascosta" sotto la sua foto mentre FluidWin la anima al suo posto (ingrandimento, ripristino dal
// dock, gelatina): alfa 1 e non 0. Ad alfa 0 Windows la salta nell'hit test e il clic passa alla finestra che sta
// dietro (misurato con WindowFromPoint; in una prova un trascinamento iniziato durante un ingrandimento ha spostato
// un'altra app). Ad alfa 1 su 255 resta cliccabile e a occhio non si vede (al massimo un livello di colore su 255)
static const BYTE   ALFA_INVISIBILE         = 1;

// ---------------------------------------------------------------------------------------------
// Stato

enum class Tipo { Pronta, Riduci, Ripristina };

struct Anim {
    HWND       hwnd = nullptr;
    HTHUMBNAIL thumb = nullptr;
    Tipo       tipo = Tipo::Pronta;
    Molla      molla{};
    RECT       da{}, a{};        // rettangoli visibili di partenza e arrivo (coordinate schermo)
    RECT       sorgente{};       // parte visibile della finestra dentro la miniatura
    double     t0 = 0;
    // Pronta: 0 premuto, 1 rilasciato (in attesa della riduzione)
    // Riduci: 0 molla
    // Ripristina: 0 molla, 1 compare la finestra vera, 2 sfuma la miniatura, 3 attesa prima di togliere lo stile
    int        fase = 0;
    double     tFase = 0;
    double     ampiezza = 1;     // spostamento massimo in pixel, per capire quando la molla e' ferma
    RECT       attuale{};
    // effetto genio: al posto della miniatura si disegna la foto della finestra deformata dalla GPU
    bool       genio = false;
    std::shared_ptr<viva::Cattura> catturaGenio;
    bool       fotoGenioAggiornata = false;
    int        fotogrammiGenio = 0;  // la miniatura resta sotto i primi fotogrammi del genio, finche' e' sicuramente a schermo
    double     pGenio = 0;           // punto raggiunto dal genio (0 finestra, 1 icona): un nuovo clic lo inverte da qui
    bool       sobbalzo = false;     // caduta nel dock: il riquadro ha gia' toccato le icone (sobbalzo dato, una volta)
    bool       scartaClic = false;   // doppio clic sulla barra, ripristino comandato da FluidWin: i trattenuti non ripartono
    // caduta nel dock: foto, tinta e bordo del chip (2x2 vertici ciascuno), tagliati dove entrano dietro le icone
    std::vector<genio::Vertice> magliaC, magliaT, magliaB;
    bool       cresce = false;       // apertura fuori dal dock: la foto cresce dal centro della finestra (senza icona)
    RECT       fin{};                // Pronta: GetWindowRect alla pressione (se cambia, la finestra si e' mossa davvero)
    bool       zoom = false;         // ingrandimento o ripristino: la copia va dal vecchio rettangolo al nuovo, con la capsula
    // Ingrandimento atteso (vedi preparaZoom): pressione su un tasto della barra o primo clic di un possibile doppio
    // clic. Se la finestra si ingrandisce o si ripristina dopo la copertura si parte da qui (avviaZoom), altrimenti si
    // annulla. attesa: 0 foto in corso (thread), 1 foto pronta (si copre solo se 'coprire'), 2 foto a schermo da
    // qualche fotogramma, 3 finestra coperta (alfa 1 sotto la foto: invisibile ma ancora cliccabile)
    bool       zoomAtteso = false;
    bool       zoomMolla = false;     // solo passaggi fra normale e ingrandita
    int        attesa = 0;
    bool       coprire = false;          // false: solo la foto (primo clic sulla barra), si copre al secondo clic
    bool       zoomAllaPressione = false;  // IsZoomed alla pressione: se cambia, e' l'ingrandimento (o il ripristino)
    double     tLimite = 0;              // primo clic sulla barra: oltre questo istante il doppio clic non c'e' piu'
    bool       chiudi = false;           // annullata: la finestra e' gia' tornata opaca, la foto sparisce al passo dopo
    double     tCoperta = 0;             // quando la finestra e' stata coperta (attesa 3)
    // Win+Su / Win+Giu trattenuti dal gancio: il comando (SC_MAXIMIZE / SC_RESTORE) lo da' FluidWin dopo la copertura,
    // o subito se la preparazione non va in porto (il tasto non deve mai andare perso)
    UINT       comando = 0;
    bool       comandoDato = false;
    // affiancamento (affianca.h): comando COMANDO_POSIZIONA, la finestra va nel rettangolo 'dove' (GetWindowRect)
    RECT       dove{};
    // ingrandimento: la miniatura sta in una finestrella sua grande quanto lei (non layered: DWM le arrotonda gli
    // angoli come alle finestre vere e le da' l'ombra), invece che nell'overlay a tutto schermo
    HWND       vetrina = nullptr;
    // ... poi, appena c'e' la foto della finestra alla nuova misura, la disegna la GPU come la gelatina: griglia
    // tirata dall'angolo in alto a destra, angoli tondi e ombra nello shader, tutto nello stesso fotogramma
    genio::Immagine fotoZ;
    genio::Immagine fotoPrima;       // lo stato di prima (se lo si sapeva in anticipo: tasto della capsula): sfuma nella nuova
    int        passiZ = 0;           // 0 foto da fare, 1..2 foto a schermo sotto la finestrella, 3 animazione
    std::vector<genio::Vertice> magliaZ, ombraZ;
    std::vector<genio::Vertice> magliaNuova, magliaVecchia, magliaPrima;   // magliaZ con le uv ritagliate per ogni foto
    // La foto alla misura nuova si rifa' in sottofondo durante l'animazione: le app come Chromium ridisegnano la
    // pagina alla misura nuova solo dopo qualche fotogramma, e la prima foto (fatta subito) ha ancora l'impaginazione
    // vecchia, ancorata in alto a sinistra (contenuto spostato, che non segue la finestra). La foto nuova arriva
    // sfumando sopra quella di prima
    stampa::Lavoro* rilettura = nullptr;   // foto in corso nel thread
    genio::Motore::Carico* carico = nullptr;   // ... e poi mandata alle schede in un altro (vedi genio::Motore::Carico)
    RECT wrRilettura{};                    // rettangolo della finestra quando e' partita
    int riletture = 0;
    // prima foto: quando riprovare (vedi fasciaNuova). lenti: fotogrammi in ritardo del volo, perZ il periodo
    // dello schermo; tSfuma: da quando sfuma la foto di prima
    int lenti = 0;
    bool incerta = false;                  // la prima foto potrebbe avere ancora la pagina vecchia
    double tRiprova = 0, tPasso = 0, perZ = 0, tSfuma = -1;
    std::vector<UINT> bordoPrima;          // campioni del bordo destro e basso della finestra alla misura di prima
    std::vector<UINT> dentroPrima;         // ... e una griglia sul suo contenuto (vedi dentroUguale)
    genio::Immagine fotoZVecchia;          // la foto sostituita, che sfuma
    double tCambioZ = -1, alfaVecchia = 0, sfumaVecchia = 0.12;   // (sfumaVecchia: quanto dura, vedi rileggiFotoZoom)
    // La foto di prima copre finche' non c'e' quella nuova, poi sfuma durante la crescita (tSfuma)
    std::vector<UINT> firmaZ;              // pochi pixel campione dell'ultima rilettura
    LONG passati = 0;                      // gPassati all'inizio della preparazione (vedi invisibileInVolo)
    double alfaPrima = 1;
    double alfaFine = 0;                   // alfaPrima all'arrivo
    double tFotoZ = -1, dtZ = 0;           // quando e' arrivata la prima foto alla misura nuova; tempo della curva (vedi primaFotoZoom)
};

// libera tutte le foto di un'animazione di ingrandimento (e la foto in corso, se c'e')
static void lasciaFotoInCorso(Anim& a) {
    if (a.rilettura) { stampa::abbandona(a.rilettura); a.rilettura = nullptr; }
    if (a.carico) { genio::Motore::lasciaCarico(a.carico); a.carico = nullptr; }
}
static void liberaFotoZoom(Anim& a) {
    a.fotoZ.libera(); a.fotoPrima.libera(); a.fotoZVecchia.libera();
    lasciaFotoInCorso(a);
}

static void logf(const char* fmt, ...);
// ---- Clic trattenuti durante la preparazione dell'ingrandimento ----
// L'evento di Windows sul cambio di misura arriva solo dopo che l'app ha finito il suo WM_SIZE (misurato: 62 ms con
// un WM_SIZE di 60 ms): per tutto quel tempo la finestra si vede gia' alla misura nuova, e un'animazione che parte
// dopo riparte dalla misura vecchia (lo sfarfallio). L'unico preavviso che vale per ogni tipo di finestra (tasti di
// DWM, tasti disegnati dall'app, Impostazioni senza cattura del mouse) e' l'input, che passa prima dal gancio del
// mouse di FluidWin. Il gancio (thread suo) trattiene il rilascio del tasto sinistro, o la seconda pressione di un
// doppio clic sulla barra, finche' la finestra non e' coperta dalla sua foto; poi li rimanda in ordine con SendInput
// (firma FIRMA_SINISTRO, che il gancio lascia passare). Cosi' l'app cambia misura sempre dopo la copertura.
// Limiti: al massimo GTR_MAX eventi, e dopo GTR_SCADENZA_MS il gancio li rimanda da solo (FluidWin lento o bloccato)
static const ULONG_PTR FIRMA_SINISTRO = 0x464C5753;   // "FLWS": clic sinistro rimandato da FluidWin
static const int GTR_MAX = 6;
static const ULONGLONG GTR_SCADENZA_MS = 350;
static SRWLOCK gTrLock = SRWLOCK_INIT;                 // protegge tutto quello che segue (gancio e thread principale)
struct Trattenuto { DWORD flag; POINT pt; DWORD ora; bool mossa; DWORD dati; };  // MOUSEEVENTF_LEFTDOWN/LEFTUP (o un altro tasto o la rotella, con i suoi dati), punto e ora dell'evento vero; mossa: sempre con un movimento davanti (vedi voloCliccabile)
static const DWORD TR_ROTELLE = MOUSEEVENTF_WHEEL | MOUSEEVENTF_HWHEEL;
static Trattenuto gTrCoda[GTR_MAX]; static int gTrN = 0;   // eventi trattenuti, in ordine
static int gTrInVolo = 0;                              // rimandati e non ancora passati dal gancio
static ULONGLONG gTrDa = 0, gTrVoloDa = 0;             // quando e' stato trattenuto il primo / rimandato l'ultimo
static HWND gTrAttesa = nullptr;                       // preparazione in corso: i rilasci sinistri si trattengono
static bool gTrIngoiaSu = false;                       // scartata una pressione senza il suo rilascio: il prossimo rilascio vero non passa
// doppio clic armato: una pressione dentro gTrFascia entro gTrFino (e vicina a gTrPunto) si trattiene
static RECT gTrFascia{}; static ULONGLONG gTrFino = 0; static POINT gTrPunto{}; static HWND gTrDoppioH = nullptr;
static const int GTR_INPUT = 2 * GTR_MAX + 4;           // gli eventi (due voci quelli che non sono il tasto sinistro), l'ultimo movimento ed eventualmente quello nuovo
// Anche i movimenti del mouse si trattengono finche' c'e' un clic trattenuto o in volo: ripartono dopo di lui (come
// ultimo punto), cosi' un'app che legge GetCursorPos quando elabora il rilascio trova ancora il punto del rilascio
// (R20261114-023921, resto di S3)
static bool gTrMossa = false; static POINT gTrUltimo{};
// Dove passa il cursore mentre la coda riparte (dov'era, e il punto di ogni evento rimandato) e dove lo lascia: finche'
// quell'invio non e' finito il cursore sta in uno dei primi, e gli eventi che arrivano valgono dall'ultimo. Con la sola
// partenza, un clic arrivato mentre il cursore era tornato sul tasto ingrandisci valeva li' (1.6.2-k sul PC AMD: 20
// sbagliati su 240, con "via libera" due volte in pochi millisecondi)
static POINT gTrArrivo{}; static POINT gTrPunti[2 * GTR_MAX + 4]; static int gTrPuntiN = 0;
static void segnaPunto(POINT p) { if (gTrPuntiN < (int)std::size(gTrPunti)) gTrPunti[gTrPuntiN++] = p; }
// Un solo responsabile per estrarre: il thread del gancio. A mandarli e' il thread di invio.h: finche' un invio non e'
// finito (gTrInviando) gli eventi nuovi si trattengono dietro, e quando finisce sveglia il gancio per il resto. Il
// thread principale toglie solo l'attesa e lo sveglia con WM_TR_RIMANDA (R20261114-023921, resto di S2)
static int gTrInviando = 0;   // (sotto gTrLock)
static DWORD gThreadMouse = 0;
static HANDLE gThreadMouseH = nullptr;   // all'uscita si aspetta che abbia rimandato e tolto il gancio (resto di S5)
static const UINT WM_TR_RIMANDA = WM_APP + 42;
static const UINT WM_TR_SCARTA = WM_APP + 43;   // come WM_TR_RIMANDA, ma senza la seconda pressione e il suo rilascio (wParam: finestra)

// (con gTrLock preso) toglie dalla coda gli eventi da rimandare (in[] di GTR_INPUT); li manda chi chiama, fuori dal
// lucchetto. Ogni evento torna nel punto e con l'ora in cui era stato premuto o rilasciato davvero: il cursore intanto
// puo' essersi mosso (un rilascio rimandato fuori dal tasto l'app lo scarterebbe) e un doppio clic e' tale solo se
// le due pressioni stanno nel tempo del doppio clic (R20261114-022427-S3, S4). Alla fine il cursore torna dov'e' adesso
static LONG normaX(LONG x) { const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vw = std::max(2, GetSystemMetrics(SM_CXVIRTUALSCREEN)); return (LONG)std::lround((x - vx) * 65535.0 / (vw - 1)); }
static LONG normaY(LONG y) { const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN), vh = std::max(2, GetSystemMetrics(SM_CYVIRTUALSCREEN)); return (LONG)std::lround((y - vy) * 65535.0 / (vh - 1)); }
static const ULONG_PTR FIRMA_VOLO = 0x464C5756;   // "FLWV": altri tasti rimandati; il gancio li lascia passare, senza rimandarli un'altra volta
static int altroRimandato(INPUT* in, const Trattenuto& e, bool mossa) {   // (il movimento a parte: insieme alla rotella non e' detto che valga prima)
    int k = 0;
    if (mossa) {
        in[k] = INPUT{}; in[k].type = INPUT_MOUSE; in[k].mi.dx = normaX(e.pt.x); in[k].mi.dy = normaY(e.pt.y);
        in[k].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK; in[k].mi.dwExtraInfo = FIRMA_SINISTRO;
        k++;
    }
    in[k] = INPUT{}; in[k].type = INPUT_MOUSE; in[k].mi.dwFlags = e.flag; in[k].mi.mouseData = e.dati; in[k].mi.time = e.ora;
    in[k].mi.dwExtraInfo = (e.flag & TR_ROTELLE) ? FIRMA_SINISTRO : FIRMA_VOLO;
    return k + 1;
}
static bool diPassaggio(POINT p);
static int prendiCodaTr(INPUT* in) {
    const int n = gTrN;
    int k = 0, sinistri = 0;
    // lo spostamento solo se serve: un WM_MOUSEMOVE in piu' a tasto premuto, anche nello stesso punto, per alcune app
    // e' l'inizio di un trascinamento (misurato con tipi.exe: una finestra ingrandita tornava normale)
    // (non leggibile con un altro desktop a schermo, UAC o blocco: senza, il cursore finiva a 0,0)
    POINT qui{};
    if (!GetCursorPos(&qui)) qui = n > 0 && n <= GTR_MAX ? gTrCoda[n - 1].pt : gTrMossa ? gTrUltimo : gTrArrivo;
    const POINT partenza = diPassaggio(qui) ? gTrArrivo : qui;   // (a meta' dell'invio di prima il cursore e' su un suo punto)
    if (gTrInviando <= 0) gTrPuntiN = 0;   // (altrimenti l'invio di prima non e' finito: valgono anche i suoi)
    segnaPunto(qui);
    for (int i = 0; i < n; i++) segnaPunto(gTrCoda[i].pt);
    for (int i = 0; i < n; i++) {
        in[k] = INPUT{}; in[k].type = INPUT_MOUSE;
        if (!(gTrCoda[i].flag & (MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP))) {   // altro tasto o rotella
            k += altroRimandato(in + k, gTrCoda[i], gTrCoda[i].mossa || gTrCoda[i].pt.x != qui.x || gTrCoda[i].pt.y != qui.y);
            qui = gTrCoda[i].pt;
            continue;
        }
        sinistri++;
        in[k].mi.dwFlags = gTrCoda[i].flag;
        if (gTrCoda[i].mossa || gTrCoda[i].pt.x != qui.x || gTrCoda[i].pt.y != qui.y) {
            in[k].mi.dx = normaX(gTrCoda[i].pt.x); in[k].mi.dy = normaY(gTrCoda[i].pt.y);
            in[k].mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
            qui = gTrCoda[i].pt;
        }
        in[k].mi.time = gTrCoda[i].ora; in[k].mi.dwExtraInfo = FIRMA_SINISTRO;
        k++;
    }
    // Dov'e' andato il mouse intanto; se nessun movimento e' passato dal gancio, dov'era: un programma puo' averlo spostato
    // con SetCursorPos, che il gancio non vede. Senza, il cursore restava sul tasto del rilascio e il clic dopo cadeva li':
    // letto come doppio clic nell'ingrandimento, finito alla finestra dietro nel ripristino (PC AMD, 13 dicembre 2026)
    gTrArrivo = gTrMossa ? gTrUltimo : partenza;
    if (gTrArrivo.x != qui.x || gTrArrivo.y != qui.y) {
        in[k] = INPUT{}; in[k].type = INPUT_MOUSE;
        in[k].mi.dx = normaX(gTrArrivo.x); in[k].mi.dy = normaY(gTrArrivo.y);
        in[k].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK; in[k].mi.dwExtraInfo = FIRMA_SINISTRO;
        k++;
    }
    gTrN = 0; gTrMossa = false;
    if (k) gTrInviando++;
    gTrInVolo += sinistri;   // (contano i tasti sinistri: gli altri eventi firmati passano e basta)
    if (n) gTrVoloDa = GetTickCount64();
    return k;
}
// (con gTrLock preso) il punto vero di un tasto o di uno scatto: con i movimenti trattenuti, o non ancora tornati, il cursore
// e' rimasto indietro e Windows da' quello
static bool diPassaggio(POINT p) {   // un punto dell'invio in corso, non dov'e' il mouse
    if (gTrInviando <= 0 && gTrInVolo <= 0) return false;
    for (int i = 0; i < gTrPuntiN; i++) if (gTrPunti[i].x == p.x && gTrPunti[i].y == p.y) return true;
    return false;
}
static POINT puntoVero(POINT pt) {
    const bool passaggio = diPassaggio(pt);   // (il cursore intanto puo' essere gia' andato avanti: non si confronta)
    if (gTrMossa) { POINT qui{}; return passaggio || (GetCursorPos(&qui) && pt.x == qui.x && pt.y == qui.y) ? gTrUltimo : pt; }
    return passaggio ? gTrArrivo : pt;
}
// (con gTrLock preso) un movimento trattenuto. Trattenuto, il cursore non si muove e il prossimo riparte dallo stesso punto:
// si sommano gli spostamenti (tenendo solo l'ultimo, il mouse perdeva strada e il clic dopo cadeva dov'era prima). Quelli
// mandati da un programma, o da desktop remoto, possono essere punti assoluti: vale l'ultimo
static void muoviTrattenuto(const MSLLHOOKSTRUCT& m) {
    POINT qui{};
    if ((m.flags & LLMHF_INJECTED) || GetSystemMetrics(SM_REMOTESESSION) || !GetCursorPos(&qui)) gTrUltimo = m.pt;
    else {
        const POINT da = gTrMossa ? gTrUltimo : diPassaggio(qui) ? gTrArrivo : qui;
        const LONG vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        gTrUltimo.x = std::clamp<LONG>(da.x + m.pt.x - qui.x, vx, vx + std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN)) - 1);
        gTrUltimo.y = std::clamp<LONG>(da.y + m.pt.y - qui.y, vy, vy + std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN)) - 1);
    }
    gTrMossa = true;
}

// (gancio, fuori dal lucchetto) quello che ha dato prendiCodaTr va al thread degli invii
static void trInviato(UINT chiesti, UINT messi);
static void mandaTr(const INPUT* in, int n) {
    if (n <= 0 || invio::manda(in, n, trInviato)) return;
    // invii bloccati: persi, ma niente resta ad aspettarli
    AcquireSRWLockExclusive(&gTrLock);
    if (gTrInviando > 0) gTrInviando--;
    gTrInVolo = 0;
    ReleaseSRWLockExclusive(&gTrLock);
}

// Thread principale: la finestra e' coperta (o la preparazione e' finita): niente piu' attesa, e il thread del gancio
// rimanda quello che ha trattenuto
static void rimandaTrattenuti(HWND h) {
    AcquireSRWLockExclusive(&gTrLock);
    if (!h || gTrAttesa == h) gTrAttesa = nullptr;
    const int n = gTrN;
    ReleaseSRWLockExclusive(&gTrLock);
    if (gThreadMouse) PostThreadMessageW(gThreadMouse, WM_TR_RIMANDA, 0, 0);
    if (n) logf("clic trattenuti: via libera (%d)", n);
}

// Come rimandaTrattenuti, ma i clic trattenuti non ripartono: solo il movimento rimasto in coda (il cursore deve
// arrivare dov'e' il mouse). Per il doppio clic sulla barra di un'ingrandita, quando il ripristino lo comanda FluidWin
// (Snap di Windows spento): rimandata, la seconda pressione cadeva dove la finestra non c'era piu' (era gia' tornata
// piccola) e portava in primo piano la finestra che stava sotto (provato: "clic trattenuti: via libera" e 15 ms dopo
// il primo piano passato allo sfondo di prova). Il sistema non vede ne' quella pressione ne' il suo rilascio.
// Lo scarto lo fa il thread del gancio (WM_TR_SCARTA), nello stesso lucchetto in cui toglie l'attesa e rimanda il
// resto: solo la pressione e il suo rilascio, non i clic fatti dopo (R20261120-031636-S1), e nessun istante in cui un
// movimento nuovo passi davanti a quello vecchio ancora in coda (S2)
static void scartaTrattenuti(HWND h) {
    if (gThreadMouse) PostThreadMessageW(gThreadMouse, WM_TR_SCARTA, (WPARAM)h, 0);
    else rimandaTrattenuti(h);   // (senza gancio non c'e' niente di trattenuto)
    logf("clic trattenuti: si scarta la seconda pressione (il comando lo ha dato FluidWin)");
}

static void liberaTrattenuti(const Anim& a) { if (a.scartaClic) scartaTrattenuti(a.hwnd); else rimandaTrattenuti(a.hwnd); }

static void attendiRilascio(HWND h) { AcquireSRWLockExclusive(&gTrLock); gTrAttesa = h; ReleaseSRWLockExclusive(&gTrLock); }
static void armaDoppioClic(HWND h, const RECT& fascia, POINT pt, UINT ms) {
    AcquireSRWLockExclusive(&gTrLock); gTrDoppioH = h; gTrFascia = fascia; gTrPunto = pt; gTrFino = GetTickCount64() + ms; ReleaseSRWLockExclusive(&gTrLock);
}
static void disarmaDoppioClic() { AcquireSRWLockExclusive(&gTrLock); gTrFino = 0; ReleaseSRWLockExclusive(&gTrLock); }
static HWND gDoppioH = nullptr;   // (thread principale) finestra del primo clic sulla barra, doppio clic armato
// Win+Su / Win+Giu sulla finestra in primo piano: il thread principale pubblica qui quale finestra e in che stato
// (1 normale e non agganciata: Win+Su la ingrandisce; 2 ingrandita: Win+Giu la ripristina). Il gancio trattiene la
// freccia solo se la finestra in primo piano e' ancora quella e lo stato combacia; ogni altro caso (Snap, riduzione,
// Maiusc o Ctrl insieme) resta di Windows
static std::atomic<HWND> gFgZoom{nullptr};
static std::atomic<int> gFgStato{0};
static std::atomic<HWND> gFgNonRaggiungibile{nullptr};   // finestra in primo piano di un livello piu' alto (vedi aggiornaFgZoom)
// comando "vai in questo rettangolo" (affiancamento): non e' un SC_ di Windows
static const UINT COMANDO_POSIZIONA = 0xF00F;
// Il comando a una finestra di un'altra app senza aspettarla: WM_SYSCOMMAND postato, oppure (affiancamento)
// ShowWindowAsync per toglierla da ingrandita e SetWindowPos asincrono (li esegue il suo thread, in ordine)
static void eseguiComando(HWND h, UINT comando, const RECT& dove) {
    if (comando != COMANDO_POSIZIONA) { PostMessageW(h, WM_SYSCOMMAND, comando, 0); return; }
    if (IsZoomed(h)) ShowWindowAsync(h, SW_SHOWNORMAL);
    SetWindowPos(h, nullptr, dove.left, dove.top, dove.right - dove.left, dove.bottom - dove.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}
static void daiComando(Anim& a) {
    if (!a.comando || a.comandoDato) return;
    a.comandoDato = true;
    eseguiComando(a.hwnd, a.comando, a.dove);
    logf("comando %s dato a %p", a.comando == SC_MAXIMIZE ? "ingrandisci" : a.comando == COMANDO_POSIZIONA ? "affianca" : "ripristina", a.hwnd);
}

struct InfoFinestra {
    RECT finestra{};   // GetWindowRect
    RECT visibile{};   // DWMWA_EXTENDED_FRAME_BOUNDS
    bool valida = false;
    // bordi invisibili (visibile dentro finestra), misurati quando lo stile della finestra e' stabile: subito dopo
    // che diventa o smette di essere layered DWM riporta per un po' il rettangolo sbagliato (circa 7 px di differenza)
    RECT bordi{};
    bool bordiOk = false;
    RECT bordiZ{};         // ... e da ingrandita (sono diversi: in alto 0 da normale, 8 da ingrandita)
    bool bordiZOk = false;
    double tStile = -10;   // ultimo cambio dello stile layered fatto da noi
    bool zoom = false;     // ingrandita all'ultima lettura (se cambia: animazione di ingrandimento/ripristino)
};

static HWND gOverlay, gMessaggi;
static POINT gOrigine;                      // angolo in alto a sinistra dello schermo virtuale
static bool gOverlayVisibile = false;
static bool gPausa = false;
// liste e non vector: durante un passo si tengono puntatori agli elementi (foto, griglie) e se ne possono
// aggiungere altri (apertura dal dock, ingrandimento): un vector riallocandosi li lascerebbe appesi
static std::list<Anim> gAnim;
static std::unordered_map<HWND, InfoFinestra> gInfo;
static std::unordered_set<HWND> gNascoste;
static double gFreq;
static FILE* gLog;
static genio::Motore gGenio;
static bool gGenioOk = false;
static std::unordered_map<HWND, genio::Immagine> gFoto;   // foto delle finestre ridotte col genio, per il ripristino
static dock::Motore gDock;
static bool gDockOk = false;
// px a 96 dpi: angoli delle finestre di Windows 11 (quelli di DWM). Per arrotondarli di piu' c'e' solo la mod di
// Windhawk "Custom Window Corner Radius": FluidWin non li simula piu' (due metodi insieme si sovrapponevano)
static const int RAGGIO_ANGOLI = 8;
static const wchar_t* CHIAVE_FLUIDWIN = L"Software\\FluidWin";   // stato originale della barra di Windows, per il recupero
static const wchar_t* NOME_ISTANZA = L"Local\\FluidWin.Istanza";   // mutex dell'istanza unica (anche il guardiano)
// evento che un FluidWin crea finito il ripristino iniziale e tiene aperto finche' vive (il guardiano non lo apre mai
// per tenerlo: con il FluidWin morto sparisce da solo)
static const wchar_t* NOME_PRONTO = L"Local\\FluidWin.Pronto";
static bool prontoAltrui() {
    const HANDLE e = OpenEventW(SYNCHRONIZE, FALSE, NOME_PRONTO);
    if (!e) return false;
    const bool acceso = WaitForSingleObject(e, 0) == WAIT_OBJECT_0;
    CloseHandle(e);
    return acceso;
}
// Un FluidWin morto a meta' (un thread fermo nel kernel, vedi threadPrincipaleDi) tiene aperto il segnale per sempre: lo
// spegne chi prende il mutex dell'istanza, altrimenti ogni avvio dopo uscirebbe subito fino al riavvio del PC
static void spegniPronto() {
    if (const HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, NOME_PRONTO)) { ResetEvent(e); CloseHandle(e); }
}
static void lasciaIstanza(HANDLE mutex) { spegniPronto(); ReleaseMutex(mutex); }

// cartella temporanea con la barra finale, di qualsiasi lunghezza. Prima un buffer MAX_PATH con wcscat: una TEMP lunga
// 250 caratteri piu' il nome del file sforava l'array sullo stack (R20261121-001054-S3)
static std::wstring cartellaTemp() {
    std::wstring s(MAX_PATH + 1, L'\0');
    DWORD n = GetTempPathW((DWORD)s.size(), s.data());
    if (n > s.size()) { s.assign(n + 1, L'\0'); n = GetTempPathW((DWORD)s.size(), s.data()); }
    if (!n || n > s.size()) return {};   // (non la cartella corrente: chi chiama non scrive, R20261121-115445-S6)
    s.resize(n);
    if (s.back() != L'\\') s.push_back(L'\\');
    return s;
}

static double gRaggioBase = RAGGIO_ANGOLI;   // px a 96 dpi: angoli delle finestre (quelli di Windhawk, se c'e')

// angoli di una finestra in pixel, ai DPI del suo monitor (le sue foto sono a quei DPI)
// scala a cui la finestra si vede (1 al 100%, 1.5 al 150%...; vedi scala.h): le distanze in pixel pensate al 100% si
// moltiplicano per questa
static double scalaFinestra(HWND h) { return scala::di(h); }
static double raggioDi(HWND h) { return gRaggioBase * scalaFinestra(h); }

static void tieniFotoPremuta(HWND h, const RECT& vis);   // (piu' avanti: foto del clic)
static void liberaFoto(HWND h) {
    auto it = gFoto.find(h);
    if (it != gFoto.end()) { it->second.libera(); gFoto.erase(it); }
}

static double ora() { LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart / gFreq; }

static void riavvia(const char* perche);
// DPI dello schermo principale (96 = 100%) e quelli che aveva all'avvio
static UINT dpiPrincipale() { return (UINT)std::lround(vetro::dpiMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)) * 96); }
static UINT gDpiAvvio = 96;

static void logf(const char* fmt, ...) {
    if (!gLog) return;
    va_list a; va_start(a, fmt);
    fprintf(gLog, "%10.3f ", ora()); vfprintf(gLog, fmt, a); fputc('\n', gLog); fflush(gLog);
    va_end(a);
}

// ---------------------------------------------------------------------------------------------
// Finestre

static bool finestraApp(HWND h) {
    if (!IsWindow(h) || GetAncestor(h, GA_ROOT) != h) return false;
    DWORD pid; GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId()) return false;
    const LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (st & WS_CHILD) return false;
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return false;
    // Una cornice personalizzata puo' perdere WS_CAPTION quando la finestra si ingrandisce.
    // I bordi ridimensionabili e i comandi di riduzione e ingrandimento la distinguono da un popup a tutto schermo.
    constexpr LONG_PTR corniceIngrandita = WS_MAXIMIZE | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if ((st & WS_CAPTION) != WS_CAPTION && (st & corniceIngrandita) != corniceIngrandita) return false;
    if (GetWindow(h, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return false;
    wchar_t c[64]; GetClassNameW(h, c, 64);
    static const wchar_t* escluse[] = {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Progman", L"WorkerW",
                                       L"#32768", L"TaskManagerWindow", L"Windows.UI.Core.CoreWindow",
                                       L"XamlExplorerHostIslandWindow", L"ForegroundStaging", L"MultitaskingViewFrame"};
    for (auto e : escluse) if (!wcscmp(c, e)) return false;
    return true;
}

static bool leggiRettangoli(HWND h, InfoFinestra& i) {
    if (IsIconic(h)) return false;
    RECT w; if (!GetWindowRect(h, &w)) return false;
    if (w.left <= -32000 || w.right - w.left < 40 || w.bottom - w.top < 40) return false;
    RECT v; if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &v, sizeof(v)))) v = w;
    const bool instabile = GetPropW(h, PROP_NASCOSTA) || ora() - i.tStile < 1.5;
    const bool z = IsZoomed(h) != FALSE;
    RECT& bo = z ? i.bordiZ : i.bordi;
    bool& boOk = z ? i.bordiZOk : i.bordiOk;
    if (instabile && boOk) {
        v = {w.left + bo.left, w.top + bo.top, w.right - bo.right, w.bottom - bo.bottom};
    } else if (instabile && z) {
        // ingrandita senza bordi ancora misurati: e' l'area di lavoro del suo monitor
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) v = mi.rcWork;
    } else if (!instabile) {
        const RECT b = {v.left - w.left, v.top - w.top, w.right - v.right, w.bottom - v.bottom};
        if (b.left >= 0 && b.top >= 0 && b.right >= 0 && b.bottom >= 0 && b.left <= 24 && b.top <= 24 && b.right <= 24 && b.bottom <= 24) {
            bo = b; boOk = true;
        }
    }
    i.finestra = w; i.visibile = v; i.valida = true; i.zoom = IsZoomed(h) != FALSE;
    return true;
}

static void segnaCambioStile(HWND h) {
    auto it = gInfo.find(h);
    if (it != gInfo.end()) it->second.tStile = ora();
}

// Ingrandimento e ripristino li anima FluidWin (con la capsula attaccata): sulle finestre delle app le animazioni
// native restano spente finche' FluidWin e' attivo, non in pausa e con le animazioni accese
// "Effetti di animazione" di Windows (Accessibilita' > Effetti visivi): spenti, FluidWin non muove le finestre (genio,
// gelatina, crescita, chiusura, ingrandimento, onda); restano le dissolvenze dei suoi pannelli. Riletto a ogni
// WM_SETTINGCHANGE
static bool gMovimento = true;
static void leggiMovimento() {
    BOOL si = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &si, 0)) si = TRUE;
    gMovimento = si != FALSE;
}
static bool zoomAnimato() { return !gPausa && gGenioOk && gMovimento && impostazioni::valori().genio; }

static void spegniTransizioniNative(HWND h) {
    if (GetPropW(h, PROP_TRANSIZ)) return;
    BOOL si = TRUE;
    if (SUCCEEDED(DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &si, sizeof(si))))
        SetPropW(h, PROP_TRANSIZ, (HANDLE)1);
}

static InfoFinestra* traccia(HWND h) {
    auto it = gInfo.find(h);
    if (it != gInfo.end()) return &it->second;
    if (!finestraApp(h)) return nullptr;
    InfoFinestra& i = gInfo[h];
    leggiRettangoli(h, i);
    if (zoomAnimato()) spegniTransizioniNative(h);
    return &i;
}

// forza = riaccese comunque (pausa, animazioni spente, uscita); senza, sulle finestre seguite restano spente
static void riaccendiTransizioniNative(HWND h, bool forza = false) {
    if (!GetPropW(h, PROP_TRANSIZ)) return;
    if (!forza && zoomAnimato() && gInfo.count(h)) return;
    BOOL no = FALSE; DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &no, sizeof(no));
    RemovePropW(h, PROP_TRANSIZ);
}

// pausa, ripresa o animazioni accese/spente nelle impostazioni: tutte le finestre seguite si adeguano
static void aggiornaTransizioni() {
    for (auto& [h, i] : gInfo) {
        if (!IsWindow(h)) continue;
        if (zoomAnimato()) spegniTransizioniNative(h);
        else if (!GetPropW(h, PROP_NASCOSTA)) riaccendiTransizioniNative(h, true);
    }
}

// Finestre gia' layered per conto loro (Chromium, Electron: Claude, Brave...): si possono nascondere solo se usano
// una trasparenza unica (SetLayeredWindowAttributes con LWA_ALPHA), che poi si rimette com'era
static bool layeredDaSola(HWND h) {
    return (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) && !GetPropW(h, PROP_NASCOSTA);
}
static bool nascondibile(HWND h) {
    if (!layeredDaSola(h)) return true;
    COLORREF k; BYTE a = 0; DWORD fl = 0;
    return GetLayeredWindowAttributes(h, &k, &a, &fl) && (fl & LWA_ALPHA) && !(fl & LWA_COLORKEY) && a > 0;
}

// ---- Finestra invisibile del tutto durante il volo ----
// Ad alfa 1 DWM compone comunque tutta la finestra sotto la foto: su una Vega 11 a 2560x1440 l'ingrandimento andava a
// 58-72 fotogrammi al secondo, ad alfa 0 (e con una foto sola) a 102-124. Ma ad alfa 0 Windows la salta nell'hit test e il
// clic andrebbe alla finestra dietro (vedi ALFA_INVISIBILE). Quindi, per il tempo del volo:
//  - alla prima pressione o rotella il gancio del mouse la riporta ad alfa 1 e rimanda quell'evento dietro a un movimento
//    nello stesso punto. Lasciarlo passare non basta: Windows lo da' alla finestra trovata all'ultimo movimento (lo
//    scudo) e, quando lo scudo lo ritira, sotto il mouse c'e' gia' la finestra vera e il clic si perde (contando i
//    messaggi arrivati all'app: 18 prove sbagliate su 24; WindowFromPoint invece diceva gia' quella giusta);
//  - subito sotto di lei c'e' lo scudo, una finestra nostra senza superficie (a DWM non costa niente) che prende quello che
//    il gancio non vede o lascia stare: passaggi del mouse, rilasci, tocco e penna non arrivano a chi sta dietro.
// Una finestra alla volta; senza gancio, o con lo scudo occupato da un'altra, resta l'alfa 1 di prima
static HHOOK gHookMouse = nullptr;
static SRWLOCK gVoloLock = SRWLOCK_INIT;
static HWND gVoloH = nullptr;    // (sotto gVoloLock: la azzera anche il gancio)
static ULONGLONG gVoloFino = 0;  // (sotto gVoloLock) a volo finito gli eventi si rimandano ancora fino a qui
static const ULONGLONG CODA_VOLO_MS = 150;
// Pressioni e scatti di rotella veri visti dal gancio fuori da un volo (non la seconda pressione di un doppio clic sulla
// barra, che e' lei a far partire l'ingrandimento). L'app li legge quando puo': se intanto la finestra passa ad alfa 0,
// Windows non gliela trova piu' sotto il mouse e si perdono (persi quelli da 1 a 4 ms prima del volo; sulla Vega 11, con
// l'app piu' lenta, 10 su 18)
static LONG gPassati = 0;        // (sotto gVoloLock)
static LONG passatiFinora() { AcquireSRWLockShared(&gVoloLock); const LONG n = gPassati; ReleaseSRWLockShared(&gVoloLock); return n; }
// Finestra trascinata con la gelatina: ad alfa 1 DWM la compone intera sotto la foto, a ogni spostamento. Su una Vega 11 a
// 2560x1440 una finestra di 1800x1000 andava a 96-118 spostamenti al secondo, ad alfa 0 a 139-140 (carico di DWM da 85% a
// 40%). Finche' il tasto e' premuto il mouse e' di chi l'ha catturato e l'hit test non conta; al rilascio il gancio la
// riporta ad alfa 1 prima che Windows lo veda, cosi' il clic dopo trova lei e non la finestra dietro
static HWND gPresaH = nullptr;      // (sotto gVoloLock: la azzera anche il gancio)
static bool gTastoPreso = false;    // (sotto gVoloLock) sinistro o destro premuto, visto dal gancio
static void presaMouse(bool giu) {  // (thread del gancio)
    AcquireSRWLockExclusive(&gVoloLock);
    gTastoPreso = giu;
    if (!giu && gPresaH) { SetLayeredWindowAttributes(gPresaH, 0, ALFA_INVISIBILE, LWA_ALPHA); gPresaH = nullptr; }
    ReleaseSRWLockExclusive(&gVoloLock);
}
static void lasciaPresa(HWND h) {   // (thread principale, prima di cambiarle l'alfa)
    AcquireSRWLockExclusive(&gVoloLock);
    if (gPresaH == h) gPresaH = nullptr;
    ReleaseSRWLockExclusive(&gVoloLock);
}
static void nonContare() { AcquireSRWLockExclusive(&gVoloLock); gPassati--; ReleaseSRWLockExclusive(&gVoloLock); }
static HWND gScudo = nullptr, gScudoDi = nullptr;   // (thread principale)
static bool creaScudo() {
    if (gScudo) return true;
    WNDCLASSW c{};
    c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        return m == WM_MOUSEACTIVATE ? MA_NOACTIVATEANDEAT : DefWindowProcW(h, m, w, l);
    };
    c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"FluidWin.Scudo"; c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&c);
    gScudo = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    return gScudo != nullptr;
}
// il volo di h e' finito: da qui il gancio non la tocca piu' (prima di cambiarle l'alfa, o la sua scrittura arriverebbe dopo)
static void lasciaVolo(HWND h) {
    lasciaPresa(h);
    if (gScudoDi != h) return;
    AcquireSRWLockExclusive(&gVoloLock);
    if (gVoloH == h) gVoloH = nullptr;
    // Lo scudo c'e' ancora, e anche tolto Windows da' la pressione alla finestra trovata all'ultimo movimento finche' il
    // mouse non si muove: senza questa coda un clic proprio all'arrivo non arrivava a nessuno (RX 7700 XT, 4 su 96)
    gVoloFino = GetTickCount64() + CODA_VOLO_MS;
    ReleaseSRWLockExclusive(&gVoloLock);
}
static void togliScudo(HWND h) {
    if (gScudoDi != h || !h) return;
    ShowWindow(gScudo, SW_HIDE);
    gScudoDi = nullptr;
    AcquireSRWLockExclusive(&gVoloLock);
    gVoloFino = GetTickCount64() + CODA_VOLO_MS;
    ReleaseSRWLockExclusive(&gVoloLock);
}
// (thread del gancio) una pressione o la rotella durante il volo: la finestra torna cliccabile prima che Windows scelga
static bool voloCliccabile(bool vero) {   // (vero: non rimandato da noi. true: era in volo, o lo era un attimo fa: va rimandato)
    AcquireSRWLockExclusive(&gVoloLock);
    const bool inVolo = gVoloH != nullptr || GetTickCount64() < gVoloFino;
    if (gVoloH) { SetLayeredWindowAttributes(gVoloH, 0, ALFA_INVISIBILE, LWA_ALPHA); gVoloH = nullptr; }
    if (vero && !inVolo) gPassati++;
    ReleaseSRWLockExclusive(&gVoloLock);
    return inVolo;
}

// Rende la finestra vera trasparente (con l'alfa indicato); false se non si puo'
static bool rendiLayered(HWND h, BYTE alfa) {
    lasciaVolo(h);
    // il thread che toglie il nostro stile layered non ha ancora finito: niente animazione (lo stile cambierebbe sotto
    // l'animazione), e la finestra non va scambiata per una layered di suo
    if (GetPropW(h, PROP_STILE)) { logf("stile layered ancora da togliere %p: niente trasparenza", h); return false; }
    if (!GetPropW(h, PROP_NASCOSTA)) {
        // un'alfa rimasta da sola (FluidWin caduto fra le due rimozioni di rendiVisibileFinestra) e' vecchia: l'app
        // intanto puo' aver cambiato stile, e riusarla lascerebbe la finestra semitrasparente (R20261121-115445-S3)
        RemovePropW(h, PROP_ALFA);
        // cambiare lo stile aspetta l'app senza limite (vedi altrui.h): bloccata, niente animazione. L'attesa viene
        // prima di leggere lo stile: un'app che diventa layered intanto non va trattata da opaca (R20261121-001054-S9)
        // Si sonda anche se la finestra smette di essere layered fra le due letture: altrimenti il cambio di stile
        // sincrono poteva arrivare a un'app mai sondata (R20261121-122837-S2)
        const bool primaLayered = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
        if (!primaLayered && !risponde(h, 300)) { logf("finestra che non risponde %p: niente trasparenza", h); return false; }
        const bool layered = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
        if (primaLayered && !layered && !risponde(h, 300)) { logf("finestra che non risponde %p: niente trasparenza", h); return false; }
        if (layered) {
            // gia' layered dall'app: si ricorda la sua trasparenza (1..255) e lo stile resta suo
            COLORREF k; BYTE a = 0; DWORD fl = 0;
            if (!GetLayeredWindowAttributes(h, &k, &a, &fl) || !(fl & LWA_ALPHA) || (fl & LWA_COLORKEY) || a == 0) return false;
            // i segni servono al ripristino (anche al guardiano): senza, la finestra non si tocca (R20261121-001054-S5)
            if (!SetPropW(h, PROP_ALFA, (HANDLE)(INT_PTR)a)) return false;
            if (!SetPropW(h, PROP_NASCOSTA, (HANDLE)1)) { RemovePropW(h, PROP_ALFA); return false; }
            gNascoste.insert(h);
        } else {
            if (!SetPropW(h, PROP_NASCOSTA, (HANDLE)1)) return false;
            // (riletto dopo l'attesa: l'app puo' aver cambiato i suoi stili intanto, R20261121-001054-S9)
            SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_LAYERED);
            segnaCambioStile(h);
            gNascoste.insert(h);
        }
    }
    // la trasparenza dell'app e' il massimo: la finestra non diventa mai piu' opaca di com'era
    if (const INT_PTR orig = (INT_PTR)GetPropW(h, PROP_ALFA)) alfa = (BYTE)std::max<INT_PTR>(alfa > 0 ? 1 : 0, alfa * orig / 255);   // (mai 0 se non si chiede 0: vedi ALFA_INVISIBILE)
    if (!SetLayeredWindowAttributes(h, 0, alfa, LWA_ALPHA)) {
        if (!GetPropW(h, PROP_ALFA)) SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        RemovePropW(h, PROP_NASCOSTA); RemovePropW(h, PROP_ALFA);
        gNascoste.erase(h);
        togliScudo(h);
        return false;
    }
    togliScudo(h);
    return true;
}

static void alfaFinestra(HWND h, BYTE alfa) {
    if (!GetPropW(h, PROP_NASCOSTA)) return;
    lasciaVolo(h);
    if (const INT_PTR orig = (INT_PTR)GetPropW(h, PROP_ALFA)) alfa = (BYTE)std::max<INT_PTR>(alfa > 0 ? 1 : 0, alfa * orig / 255);   // (mai 0 se non si chiede 0: vedi ALFA_INVISIBILE)
    SetLayeredWindowAttributes(h, 0, alfa, LWA_ALPHA);
    togliScudo(h);   // (dopo: finche' la finestra e' ad alfa 0 serve lui)
}

// Invisibile del tutto finche' la si trascina (vedi gPresaH). Solo col gancio attivo, il tasto premuto e il mouse catturato
// dal thread della finestra: un'app che si sposta da sola senza catturarlo, ad alfa 0 non riceverebbe piu' i movimenti.
// Resta ad ALFA_INVISIBILE in tutti gli altri casi (trascinata con la tastiera, col tocco)
static void invisibileInPresa(HWND h) {
    GUITHREADINFO gi{}; gi.cbSize = sizeof(gi);
    if (!gHookMouse || !GetPropW(h, PROP_NASCOSTA) || !GetGUIThreadInfo(GetWindowThreadProcessId(h, nullptr), &gi) || !gi.hwndCapture) return;
    AcquireSRWLockExclusive(&gVoloLock);
    const bool si = gTastoPreso;
    if (si) { gPresaH = h; SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA); }
    ReleaseSRWLockExclusive(&gVoloLock);
    if (gLog) logf("gelatina %p: finestra %s", h, si ? "invisibile del tutto finche' la si trascina" : "cliccabile (tasto gia' lasciato)");
}

// Invisibile per il tempo di un'animazione che la copre: alfa 0 con lo scudo, se si puo'; se no ALFA_INVISIBILE
// passati: i clic contati quando e' cominciata la preparazione; se ne e' passato un altro, l'app forse non l'ha ancora letto e
// questo volo resta ad ALFA_INVISIBILE (-1: non si guarda)
static void invisibileInVolo(HWND h, LONG passati = -1) {
    RECT r{};
    if (!GetPropW(h, PROP_NASCOSTA)) return;
    if (!gHookMouse || (gScudoDi && gScudoDi != h) || !creaScudo() || !GetWindowRect(h, &r) ||
        !SetWindowPos(gScudo, h, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW)) { alfaFinestra(h, ALFA_INVISIBILE); return; }
    gScudoDi = h;
    AcquireSRWLockExclusive(&gVoloLock);
    const bool clic = passati >= 0 && gPassati != passati;
    if (!clic) { gVoloH = h; SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA); }
    ReleaseSRWLockExclusive(&gVoloLock);
    if (clic) {   // (la finestra e' gia' ad ALFA_INVISIBILE dalla preparazione; lo scudo non serve)
        ShowWindow(gScudo, SW_HIDE); gScudoDi = nullptr;
        logf("volo con la finestra cliccabile %p: un clic o la rotella appena prima", h);
    }
}

// Toglie lo stile layered aggiunto da noi, in un thread: SetWindowLongPtr aspetta l'app senza limite (vedi altrui.h),
// anche se un attimo prima ha risposto. La finestra e' gia' opaca; finche' lo stile non e' tolto resta PROP_STILE.
// Un'app bloccata a lungo: si riprova ogni secondo finche' risponde, sparisce o FluidWin esce (allora ripristinaTutte)
static std::atomic<LONG> gTogliendo{0};   // thread in corso (all'uscita si aspettano un poco, come gNascondendo)
static std::atomic<bool> gFineStile{false};   // FluidWin esce: i thread smettono di riprovare (atomici: FW-AUDIT-006)
// Toglie WS_EX_LAYERED; false solo se SetWindowLongPtr e' fallito davvero (0 con un errore: per esempio un'app avviata
// come amministratore). Se riesce ma l'app si rimette lo stile da sola (WM_STYLECHANGING), lo stile e' suo: non lo si
// combatte, e il segno si toglie lo stesso (togliendolo all'uscita si romperebbe una sua finestra layered).
// Prima il risultato non si guardava e il segno spariva anche quando non era stato tolto niente (FW-AUDIT-005)
static bool togliLayered(HWND h) {
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE) & ~WS_EX_LAYERED;
    SetLastError(0);   // subito prima del setter: lo zero di SetWindowLongPtr e' ambiguo senza (R20261112-190918, nota su 005)
    const LONG_PTR r = SetWindowLongPtrW(h, GWL_EXSTYLE, ex);
    return r != 0 || GetLastError() == 0;
}

static DWORD WINAPI togliStile(LPVOID p) {
    const HWND h = (HWND)p;
    BOOL tolto = FALSE;
    int falliti = 0;
    while (!gFineStile && IsWindow(h) && GetPropW(h, PROP_STILE)) {
        if (risponde(h, 1000)) {
            if (!togliLayered(h)) {   // rifiutato: qualche tentativo, poi il segno resta (ci riprova ripristinaTutte)
                if (++falliti >= 3) break;
                Sleep(1000);
                continue;
            }
            // alcune app (il nuovo Blocco note) dopo il cambio di stile possono lasciare un pezzo non ridisegnato: si
            // chiede di ridisegnare tutto (senza aspettare l'app). Solo qui: le layered di loro non cambiano stile
            RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
            tolto = TRUE;
            break;
        }
        Sleep(1000);   // (con un'app che Windows da' gia' per bloccata risponde torna subito)
    }
    PostMessageW(gMessaggi, WM_STILE_TOLTO, (WPARAM)h, tolto);
    gTogliendo--;
    return 0;
}

// risposta del thread (thread principale): il segno si toglie qui, dove si decide se animare la finestra
static void stileTolto(HWND h, bool tolto) {
    // (non tolto dal thread: finestra sparita, FluidWin in uscita, o tolto intanto da ripristinaTutte)
    if (!tolto) { logf("stile layered: il thread ha finito senza toglierlo %p", h); return; }
    if (IsWindow(h)) { RemovePropW(h, PROP_STILE); segnaCambioStile(h); }
}

// Rimette la finestra com'era: opaca (o con la trasparenza sua), senza lo stile layered aggiunto da noi
// e con le animazioni native
static void rendiVisibileFinestra(HWND h) {
    riaccendiTransizioniNative(h);
    lasciaVolo(h);
    struct Scudo { HWND h; ~Scudo() { togliScudo(h); } } scudo{h};   // (via in ogni uscita, a finestra gia' opaca)
    if (!GetPropW(h, PROP_NASCOSTA)) { gNascoste.erase(h); return; }
    if (const INT_PTR orig = (INT_PTR)GetPropW(h, PROP_ALFA)) {
        SetLayeredWindowAttributes(h, 0, (BYTE)orig, LWA_ALPHA);   // layered per conto suo: resta layered
        // prima via il segno della trasparenza, poi l'alfa sua: cadendo fra le due il guardiano non la scambia per una
        // finestra opaca a cui togliere lo stile (R20261121-001054-S4)
        RemovePropW(h, PROP_NASCOSTA);
        RemovePropW(h, PROP_ALFA);
    } else {
        // Ordine: segno dello stile, via il segno della trasparenza, POI alfa 255. Il thread nascondiNata puo' stare
        // scrivendo alfa 0 proprio adesso: se trova il segno ancora li' non ripara niente, quindi il segno deve
        // sparire prima dell'alfa 255, e l'ultima scrittura resta la nostra (R20261113-014029-S2). Con FluidWin che
        // cade tra le due righe, il segno dello stile basta al guardiano: togliendo lo stile la finestra ricompare
        SetPropW(h, PROP_STILE, (HANDLE)1);
        RemovePropW(h, PROP_NASCOSTA);
        SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);   // (non aspetta l'app: con questo torna gia' visibile)
        // lo stile invece lo toglie un thread (togliStile): il thread principale non aspetta mai l'app. Il segno va
        // messo prima del thread: se FluidWin si chiudesse male, il guardiano lo trova
        gTogliendo++;
        if (!pool::lancia(togliStile, h, THREAD_PRIORITY_NORMAL, true)) {
            gTogliendo--;
            logf("thread per togliere lo stile non partito %p: lo togliera' ripristinaTutte all'uscita", h);
        }
    }
    RemovePropW(h, PROP_NASCOSTA);
    gNascoste.erase(h);
}

// Rimette la barra di Windows com'era prima del dock (se FluidWin si e' chiuso male lo fa il guardiano)
static void ripristinaBarra() {
    DWORD stato = 0, n = sizeof(stato);
    if (RegGetValueW(HKEY_CURRENT_USER, CHIAVE_FLUIDWIN, L"StatoBarra", RRF_RT_REG_DWORD, nullptr, &stato, &n) != ERROR_SUCCESS) return;
    APPBARDATA tb{}; tb.cbSize = sizeof(tb); tb.lParam = stato;
    SHAppBarMessage(ABM_SETSTATE, &tb);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CHIAVE_FLUIDWIN, L"StatoBarra");
}

// false: non salvato. Allora il dock non mette la barra a scomparsa: dopo un crash il guardiano non saprebbe com'era
// (R20261121-001054-S7, R20261121-001416-S3)
static bool salvaStatoBarra() {
    APPBARDATA tb{}; tb.cbSize = sizeof(tb);
    const DWORD stato = (DWORD)SHAppBarMessage(ABM_GETSTATE, &tb);
    return RegSetKeyValueW(HKEY_CURRENT_USER, CHIAVE_FLUIDWIN, L"StatoBarra", REG_DWORD, &stato, sizeof(stato)) == ERROR_SUCCESS;
}

// Con il dock la barra di Windows sparisce del tutto (non risale neanche col mouse in fondo allo schermo):
// la sua finestra viene solo nascosta, Explorer continua a funzionare. All'uscita, o dal guardiano, ricompare.
static void mostraBarreWindows(bool si) {
    for (const wchar_t* cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND t = nullptr;
        while ((t = FindWindowExW(nullptr, t, cls, nullptr))) ShowWindowAsync(t, si ? SW_SHOWNA : SW_HIDE);
    }
}

// Controllo ogni mezzo secondo: una barra di Windows visibile si rinasconde. L'evento di comparsa non basta: Explorer
// ricrea la barra del secondo schermo gia' visibile (cambi di schermo, riavvio di Explorer) e quell'evento non arriva;
// la barra restava li', a scomparsa, e risaliva insieme al dock col mouse in fondo al secondo schermo
static void rinascondiBarreWindows() {
    for (const wchar_t* cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND t = nullptr;
        while ((t = FindWindowExW(nullptr, t, cls, nullptr)))
            if (IsWindowVisible(t)) { ShowWindowAsync(t, SW_HIDE); logf("barra di Windows visibile senza evento (%ls %p): rinascosta", cls, t); }
    }
}

// Controllo ogni mezzo secondo: le finestre di FluidWin ridotte a icona da un altro programma (strumenti di cattura,
// "Mostra desktop" di terzi, macro) tornano com'erano. Prima restavano ridotte, a 160x28 in basso, e il dock e il genio
// non funzionavano piu' fino al riavvio (audit sul doppio schermo, P9). Solo le finestre del thread principale (tutte
// quelle di FluidWin che restano a schermo); SW_SHOWNOACTIVATE le rimette dov'erano senza rubare il primo piano
static void rimettiFinestreRidotte() {
    EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM) -> BOOL {
        // (solo finestre visibili e con classe di FluidWin: una ridotta e poi nascosta resta WS_MINIMIZE e SW_SHOWNOACTIVATE
        // la rimostrerebbe; una finestra di una estensione della shell sul thread principale non va toccata. Revisione
        // indipendente prima della 1.6.1)
        if (h != gMessaggi && IsIconic(h) && IsWindowVisible(h)) {
            wchar_t c[64] = L""; GetClassNameW(h, c, 64);
            if (wcsncmp(c, L"FluidWin", 8) != 0) return TRUE;
            ShowWindowAsync(h, SW_SHOWNOACTIVATE);
            logf("finestra di FluidWin ridotta a icona da fuori (%ls %p): rimessa", c, (void*)h);
        }
        return TRUE;
    }, 0);
}

// Usata dal guardiano e all'avvio: rimette a posto qualsiasi finestra lasciata nascosta o senza animazioni
// Una finestra: tutto quello che FluidWin le ha cambiato e di cui resta il segno (proprieta')
static void ripristinaFinestra(HWND h) {
        if (GetPropW(h, PROP_NASCOSTA)) {
            if (const INT_PTR orig = (INT_PTR)GetPropW(h, PROP_ALFA)) {
                SetLayeredWindowAttributes(h, 0, (BYTE)orig, LWA_ALPHA);
                RemovePropW(h, PROP_NASCOSTA);   // (prima di PROP_ALFA: vedi rendiVisibileFinestra)
                RemovePropW(h, PROP_ALFA);
            } else {   // (stesso ordine di rendiVisibileFinestra: alfa 255 per ultima, R20261113-014029-S2)
                SetPropW(h, PROP_STILE, (HANDLE)1);   // lo stile si toglie qui sotto, o al prossimo giro se non risponde
                RemovePropW(h, PROP_NASCOSTA);
                SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);   // (questo non aspetta la finestra: torna visibile)
            }
            RemovePropW(h, PROP_NASCOSTA);
        }
        // stile layered aggiunto da noi e non ancora tolto: se non risponde il segno resta, e ci riprova il prossimo
        // giro (guardiano o prossimo avvio di FluidWin) invece di perderlo
        if (GetPropW(h, PROP_STILE)) {
            if (!risponde(h, 300)) logf("ripristino: %p non risponde, stile layered ancora da togliere (segno lasciato)", h);
            else if (togliLayered(h)) RemovePropW(h, PROP_STILE);
            else logf("ripristino: stile layered di %p non tolto (errore %lu), segno lasciato", h, GetLastError());
        }
        if (GetPropW(h, PROP_TRANSIZ)) {
            BOOL no = FALSE; DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &no, sizeof(no));
            RemovePropW(h, PROP_TRANSIZ);
        }
        // "sempre in primo piano" messo da un FluidWin che non ha fatto in tempo a toglierlo (crash, guardiano, avvio).
        // Asincrono: non aspetta l'app, quindi niente blocchi nemmeno nel guardiano
        // Il segno si toglie solo quando la finestra risulta gia' normale: la richiesta asincrona puo' non essere ancora
        // eseguita (app ferma) o fallire, e senza segno nessuno ci riproverebbe (R20261112-190918-S4). Finche' resta
        // in primo piano il segno rimane e il giro dopo (guardiano, avvio, uscita) ripete la richiesta
        // Sempre in coda, anche se l'app risponde: risponde() misura solo WM_NULL, e un'app che si blocca in
        // WM_WINDOWPOSCHANGING teneva fermo un SetWindowPos sincrono, cioe' l'avvio di FluidWin o suCrash
        // (R20261113-005324-S1). Il segno di una finestra gia' normale si toglie subito; quello di una finestra con la
        // richiesta in coda all'avvio lo rilascia controllaPrimoPiano appena la vede normale (riprendiPrimoPiano)
        if (GetPropW(h, PROP_PRIMO_PIANO)) {
            if (!(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST)) RemovePropW(h, PROP_PRIMO_PIANO);
            else SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
        // finestre classiche a cui FluidWin ha tolto i tasti originali (WS_SYSMENU): tornano com'erano
        // (il segno si toglie solo a ripristino fatto: prima spariva anche se la finestra non rispondeva, FW-AUDIT-029)
        if (GetPropW(h, L"FluidWin.SenzaTasti") && risponde(h, 300)) {
            const LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE) | WS_SYSMENU;
            SetLastError(0);   // subito prima del setter (come togliLayered)
            const LONG_PTR r = SetWindowLongPtrW(h, GWL_STYLE, st);
            if (r != 0 || GetLastError() == 0) {
                SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
                RemovePropW(h, L"FluidWin.SenzaTasti");
            }
        }
}

static bool haSegni(HWND h) {
    for (const wchar_t* p : {PROP_NASCOSTA, PROP_STILE, PROP_TRANSIZ, PROP_PRIMO_PIANO, L"FluidWin.SenzaTasti"})
        if (GetPropW(h, p)) return true;
    return false;
}

// conLimite (solo il guardiano): ogni finestra segnata in un thread suo, con un limite di tempo. risponde() misura solo
// WM_NULL: un'app che risponde e si blocca subito dopo (durante WM_STYLECHANGING, per esempio) teneva fermo il
// guardiano, e con lui il ripristino di tutte le altre finestre (audit FW-AUDIT-001). Il thread rimasto appeso finisce
// con il processo del guardiano; la finestra tiene il suo segno e ci riprova il prossimo avvio di FluidWin.
// Fuori dal guardiano (uscita, crash, avvio) resta tutto sul thread che chiama, come prima
static void ripristinaTutte(bool conLimite = false) {
    cursori::ripristinaSeServe();   // cursori di FluidWin rimasti da un FluidWin caduto: tornano quelli di Windows
    affianca::rimettiSnap();        // Snap di Windows spento da un FluidWin caduto (segno SnapDaRimettere): torna acceso
    ripristinaBarra();
    dock::togliAppbarRimasta();   // spazio riservato al dock rimasto da un FluidWin terminato male
    mostraBarreWindows(true);
    if (!conLimite) {
        EnumWindows([](HWND h, LPARAM) -> BOOL { ripristinaFinestra(h); return TRUE; }, 0);
        return;
    }
    std::vector<HWND> segnate;   // (GetPropW non aspetta le finestre: l'elenco si fa senza rischi)
    EnumWindows([](HWND h, LPARAM l) -> BOOL { if (haSegni(h)) ((std::vector<HWND>*)l)->push_back(h); return TRUE; }, (LPARAM)&segnate);
    // Un thread per ogni thread UI delle app, con una sola scadenza di 3 s per tutti: in serie (3 s ciascuna) cento
    // finestre appese facevano durare il ripristino oltre i 5 minuti dopo cui il guardiano vecchio smette di aspettare
    // (R20261121-142449, S2). Le finestre della stessa app vanno una dopo l'altra: due ripristini insieme sullo stesso
    // thread UI si ostacolavano (la sonda dell'una scadeva mentre l'altra cambiava stile, R20261121-142831-S1). Passata
    // la scadenza un thread non comincia altre finestre: i segni restano per il prossimo giro
    // Prima di tutto ogni finestra torna opaca (alfa sua o 255): SetLayeredWindowAttributes non aspetta l'app, e cosi'
    // una finestra non resta invisibile perche' la precedente dello stesso gruppo si e' bloccata (R20261121-143243-S1).
    // I segni restano: il resto lo fanno i thread qui sotto (o il prossimo giro)
    for (HWND h : segnate)
        if (GetPropW(h, PROP_NASCOSTA)) {
            const INT_PTR orig = (INT_PTR)GetPropW(h, PROP_ALFA);
            SetLayeredWindowAttributes(h, 0, orig ? (BYTE)orig : 255, LWA_ALPHA);
        }
    struct Gruppo { std::vector<HWND> finestre; ULONGLONG fine = 0; };
    const ULONGLONG fine = GetTickCount64() + 3000;
    std::unordered_map<DWORD, std::vector<HWND>> perThread;   // (GetWindowThreadProcessId non aspetta l'app)
    for (HWND h : segnate) perThread[GetWindowThreadProcessId(h, nullptr)].push_back(h);
    std::vector<std::pair<DWORD, HANDLE>> lanciati;   // (thread UI del gruppo, per il registro)
    for (auto& [tid, fin] : perThread) {
        // (il vettore si sposta, non si copia: niente allocazioni che possano lanciare a meta' ripristino, S2)
        Gruppo* g = new (std::nothrow) Gruppo{};
        if (!g) { logf("ripristino: memoria finita per il gruppo del thread %lu: solo opacita', segni lasciati", (unsigned long)tid); continue; }
        g->finestre = std::move(fin); g->fine = fine;
        HANDLE t = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
            Gruppo* x = (Gruppo*)p;
            for (HWND h : x->finestre) { if (GetTickCount64() >= x->fine) break; ripristinaFinestra(h); }
            delete x;
            return 0;
        }, g, 0, nullptr);
        // Senza thread non si ripiega sul ripristino completo: SetWindowLongPtr potrebbe fermare il guardiano senza
        // limite (R20261113-011012-S1). L'opacita' e' gia' tornata qui sopra; il resto lo fa il prossimo avvio
        if (!t) {
            const DWORD e = GetLastError();
            logf("ripristino: thread non creato per il gruppo del thread %lu (%zu finestre, errore %lu): solo opacita', segni lasciati",
                 (unsigned long)tid, g->finestre.size(), (unsigned long)e);
            delete g;
            continue;
        }
        lanciati.emplace_back(tid, t);
    }
    for (const auto& [tid, t] : lanciati) {
        const ULONGLONG ora = GetTickCount64();
        if (WaitForSingleObject(t, ora < fine ? (DWORD)(fine - ora) : 0) == WAIT_TIMEOUT)
            logf("ripristino: il gruppo del thread %lu non ha finito entro la scadenza comune, segni rimasti per il prossimo giro", (unsigned long)tid);
        CloseHandle(t);
    }
}

// ---------------------------------------------------------------------------------------------
// Barra delle applicazioni: dove "va" la finestra quando si riduce

// Barra delle applicazioni del monitor della finestra; false se su quel monitor non c'e'
static bool barraDi(HWND h, RECT& barra, MONITORINFO& mi) {
    HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    mi = {}; mi.cbSize = sizeof(mi); GetMonitorInfoW(mon, &mi);
    barra = {0, 0, 0, 0};
    for (const wchar_t* cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND t = nullptr;
        while ((t = FindWindowExW(nullptr, t, cls, nullptr))) {
            RECT r; GetWindowRect(t, &r);
            if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL) == mon) barra = r;
        }
    }
    return barra.right > barra.left;
}

// Dove entra il genio: una "bocca" al centro della barra. Solo con la barra orizzontale in basso,
// l'unico caso per cui la curva e' pensata; altrimenti si usa l'animazione a molla.
static bool iconaBarra(HWND h, RECT& out) {
    if (gDockOk && gDock.iconaPer(h, out)) return true;   // con il dock: l'icona dell'app
    RECT barra; MONITORINFO mi;
    if (!barraDi(h, barra, mi)) return false;
    if (barra.right - barra.left <= barra.bottom - barra.top) return false;            // verticale
    if (barra.top < (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2) return false;         // in alto
    const int cx = (barra.left + barra.right) / 2;
    out = {cx - LARGHEZZA_ICONA / 2, barra.top + 6, cx + LARGHEZZA_ICONA / 2, barra.bottom - 6};
    return true;
}

static RECT puntoBarra(HWND h) {
    RECT barra; MONITORINFO mi;
    if (!barraDi(h, barra, mi))   // nessuna barra trovata: centro del bordo inferiore
        barra = {mi.rcMonitor.left, mi.rcMonitor.bottom - 48, mi.rcMonitor.right, mi.rcMonitor.bottom};
    RECT ic;
    if (gDockOk && gDock.iconaPer(h, ic)) barra = ic;   // con il dock: verso l'icona dell'app
    // piccola copia con le stesse proporzioni della finestra, centrata sulla barra
    RECT v{}; if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &v, sizeof(v))) || IsIconic(h)) {
        auto it = gInfo.find(h); if (it != gInfo.end() && it->second.valida) v = it->second.visibile; else v = {0, 0, 4, 3};
    }
    const double prop = std::clamp((double)(v.bottom - v.top) / std::max(1L, v.right - v.left), 0.3, 2.0);
    const int w = LARGHEZZA_BARRA, hh = (int)std::lround(LARGHEZZA_BARRA * prop);
    const int cx = (barra.left + barra.right) / 2, cy = (barra.top + barra.bottom) / 2;
    return {cx - w / 2, cy - hh / 2, cx - w / 2 + w, cy - hh / 2 + hh};
}

// ---------------------------------------------------------------------------------------------
// Pausa automatica con giochi e app a schermo intero

static const char* gPercheSchermoIntero = "";   // perche' l'ultimo controllo ha detto "schermo intero" (registro)

static bool schermoInteroAttivo() {
    QUERY_USER_NOTIFICATION_STATE s;
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    // In primo piano una finestra di FluidWin (ricerca, panoramica, impostazioni, copertura di un'animazione): non e'
    // mai un'app a schermo intero. Prima qui si chiedeva lo stato a Windows, che diceva "occupato" per l'app ingrandita
    // rimasta dietro: il dock spariva aprendo la ricerca e subito dopo un ripristino col genio, poi ricompariva
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) return false;
    wchar_t c[64] = L""; GetClassNameW(fg, c, 64);
    if (!wcscmp(c, L"Progman") || !wcscmp(c, L"WorkerW")) return false;
    // la finestra in primo piano copre esattamente tutto il suo schermo?
    RECT r; GetWindowRect(fg, &r);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi); GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& m = mi.rcMonitor;
    const bool tuttoSchermo = r.left <= m.left && r.top <= m.top && r.right >= m.right && r.bottom >= m.bottom;
    // giochi in Direct3D esclusivo e modalita' presentazione: lo dice Windows. "Occupato" invece Windows lo dice anche
    // per una finestra solo ingrandita (con la sua barra nascosta copre tutto): vale solo se la finestra in primo piano
    // copre davvero tutto lo schermo e non e' un'app ingrandita (video e giochi a tutto schermo non sono "ingranditi")
    const bool ingrandita = IsZoomed(fg) && finestraApp(fg);
    if (!gOverlayVisibile && !gGenio.visibile && SUCCEEDED(SHQueryUserNotificationState(&s))) {
        if (s == QUNS_RUNNING_D3D_FULL_SCREEN) { gPercheSchermoIntero = "gioco Direct3D a schermo intero"; return true; }
        if (s == QUNS_PRESENTATION_MODE) { gPercheSchermoIntero = "modalita' presentazione"; return true; }
        if (s == QUNS_BUSY && tuttoSchermo && !ingrandita) { gPercheSchermoIntero = "app a tutto schermo (occupato)"; return true; }
    }
    if (finestraApp(fg) || !tuttoSchermo) return false;
    gPercheSchermoIntero = "finestra senza bordi grande quanto lo schermo";
    return true;
}

// A schermo intero c'e' un gioco? Lo dice Windows per i giochi Direct3D esclusivi; per gli altri (quasi tutti oggi
// sono finestre senza bordi) si guarda il nome dell'eseguibile nell'elenco dei giochi che Windows ha riconosciuto
// (Game Bar: HKCU\System\GameConfigStore\Children\*\MatchedExeFullPath) e in quello dell'utente
// (HKCU\Software\FluidWin\Giochi, piu' righe: nomi come "gioco.exe"). Il nome si legge dall'istantanea dei processi
// di Windows, senza aprire il processo del gioco (gli anti-cheat controllano chi lo apre).
static std::wstring minuscolo(std::wstring s) { for (auto& c : s) c = towlower(c); return s; }

static const std::unordered_set<std::wstring>& giochiNoti() {
    static std::unordered_set<std::wstring> el;
    static ULONGLONG letto = 0;
    if (letto && GetTickCount64() - letto < 60000) return el;   // si rilegge ogni minuto (giochi installati nel frattempo)
    letto = GetTickCount64();
    el.clear();
    HKEY c = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &c) == ERROR_SUCCESS) {
        for (DWORD i = 0; i < 2000; i++) {
            wchar_t nome[128]; DWORD ln = 128;
            if (RegEnumKeyExW(c, i, nome, &ln, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            wchar_t p[MAX_PATH * 2] = L""; DWORD n = sizeof(p) - sizeof(wchar_t);
            if (RegGetValueW(c, nome, L"MatchedExeFullPath", RRF_RT_REG_SZ, nullptr, p, &n) == ERROR_SUCCESS) {
                const wchar_t* b = wcsrchr(p, L'\\');
                el.insert(minuscolo(b ? b + 1 : p));
            }
        }
        RegCloseKey(c);
    }
    std::vector<wchar_t> b(8192); DWORD n = (DWORD)(b.size() * sizeof(wchar_t)) - 4;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"Giochi", RRF_RT_REG_MULTI_SZ, nullptr, b.data(), &n) == ERROR_SUCCESS)
        for (const wchar_t* p = b.data(); *p; p += wcslen(p) + 1) el.insert(minuscolo(p));
    // giochi aggiunti a mano nella raccolta del launcher (PR #25): righe "nome<Tab>percorso"; contano solo gli .exe
    // (collegamenti .lnk e .url non dicono quale processo sara' il gioco)
    DWORD cb = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"GiochiAggiunti", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &cb) == ERROR_SUCCESS && cb > sizeof(wchar_t)) {
        std::vector<wchar_t> g(cb / sizeof(wchar_t) + 2, L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"GiochiAggiunti", RRF_RT_REG_MULTI_SZ, nullptr, g.data(), &cb) == ERROR_SUCCESS)
            for (const wchar_t* p = g.data(); *p; p += wcslen(p) + 1) {
                const wchar_t* t = wcschr(p, L'\t'); const wchar_t* s = t ? t + 1 : p;
                if (const wchar_t* f = wcsrchr(s, L'\\')) s = f + 1;
                const std::wstring exe = minuscolo(s);
                if (exe.size() > 4 && exe.compare(exe.size() - 4, 4, L".exe") == 0) el.insert(exe);
            }
    }
    static size_t prima = (size_t)-1;
    if (el.size() != prima) { prima = el.size(); logf("giochi riconosciuti (Game Bar, lista dell'utente e raccolta del launcher): %zu", prima); }
    return el;
}

// nome dell'eseguibile del processo, in minuscolo (solo il file, come szExeFile). Si chiede al processo stesso: prima
// si fotografavano tutti i processi del sistema (CreateToolhelp32Snapshot) per trovarne uno, 5-9 ms a ogni finestra
// nata (misurato, audit 1.5.0 P-01). PROCESS_QUERY_LIMITED_INFORMATION basta anche per i processi elevati
static std::wstring nomeProcesso(DWORD pid) {
    static DWORD ultimo = 0; static std::wstring nome;
    if (pid == ultimo) return nome;
    ultimo = pid; nome.clear();
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t b[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, b, &n)) { const wchar_t* f = wcsrchr(b, L'\\'); nome = minuscolo(f ? f + 1 : b); }
        CloseHandle(p);
    }
    return nome;
}

// Finestre dei motori dei giochi (PR #34): molti giochi senza bordi non sono nell'elenco della Game Bar (per esempio
// i titoli Unreal Engine 5), ma la classe della finestra la mette il motore
static bool classeFinestraGioco(const wchar_t* c) {
    static const wchar_t* const classi[] = {
        L"UnrealWindow", L"LaunchUnrealUWindowsClient", L"UnityWndClass", L"Valve001", L"RiotWindowClass", L"grcWindow",
        L"CryENGINE", L"Frostbite", L"W2ViewportClass", L"LWJGL", L"Direct3DWindowClass", L"SDL_app", L"GLFW30"};
    for (const wchar_t* g : classi) if (!_wcsicmp(c, g)) return true;
    return false;
}

// eseguibili dei giochi Unreal pubblicati: "<nome>-Win64-Shipping.exe" e simili (PR #34)
static bool exeGiocoUnreal(const std::wstring& n) {
    for (const wchar_t* s : {L"-win64-shipping.exe", L"-wingdk-shipping.exe", L"-win32-shipping.exe"}) {
        const size_t l = wcslen(s);
        if (n.size() > l && n.compare(n.size() - l, l, s) == 0) return true;
    }
    return false;
}

// da chiamare quando schermoInteroAttivo() ha appena detto si'
static bool giocoASchermoIntero() {
    if (!strcmp(gPercheSchermoIntero, "gioco Direct3D a schermo intero")) return true;
    const HWND fg = GetForegroundWindow();
    wchar_t c[64] = L"";
    if (fg && GetClassNameW(fg, c, 64) > 0 && classeFinestraGioco(c)) return true;
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    if (!pid) return false;
    const std::wstring n = nomeProcesso(pid);   // (gia' in minuscolo)
    return !n.empty() && (giochiNoti().count(n) > 0 || exeGiocoUnreal(n));
}

// ---------------------------------------------------------------------------------------------
// Sempre in primo piano (Ctrl+Win+T): la finestra attiva resta sopra le altre anche lavorando con altre finestre,
// finche' non si ripreme. E' lo stile "sempre in primo piano" di Windows (WS_EX_TOPMOST), messo da fuori con
// SetWindowPos: niente iniezione. All'uscita di FluidWin le finestre tornano normali.
static std::unordered_set<HWND> gInPrimoPiano;
static const int TASTO_PRIMO_PIANO = 1;

static void primoPiano() {
    HWND h = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (!h || pid == GetCurrentProcessId()) return;
    wchar_t c[64] = L""; GetClassNameW(h, c, 64);
    if (!wcscmp(c, L"Progman") || !wcscmp(c, L"WorkerW") || !wcscmp(c, L"Shell_TrayWnd")) return;
    // SetWindowPos aspetta l'app senza limite (vedi altrui.h): se non risponde non si cambia niente. Non asincrona: la
    // richiesta resterebbe in coda, una seconda pressione leggerebbe ancora lo stato vecchio (e non la annullerebbe) e
    // potrebbe essere applicata dopo l'uscita di FluidWin, lasciando la finestra in primo piano
    if (!risponde(h, 300)) {
        logf("sempre in primo piano: %ls non risponde, niente cambiato", c);
        if (gDockOk) gDock.ilNotch().avviso(testi::t(L"L'app non risponde", L"The app is not responding"), sensori::S_PUNTINA, -1, false);
        return;
    }
    const bool era = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    // il segno prima del cambio (se FluidWin cadesse a meta'); senza segno niente cambio: una finestra in primo piano
    // senza segno non la rimetterebbe a posto nessuno (R20261112-190918-S3)
    if (!era && !SetPropW(h, PROP_PRIMO_PIANO, (HANDLE)1)) { logf("sempre in primo piano: segno non salvato (%lu, %ls), niente cambiato", GetLastError(), c); return; }
    const BOOL fatto = SetWindowPos(h, era ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (era) { if (fatto) { gInPrimoPiano.erase(h); RemovePropW(h, PROP_PRIMO_PIANO); } }
    else if (fatto) gInPrimoPiano.insert(h);
    else RemovePropW(h, PROP_PRIMO_PIANO);
    if (!fatto) { logf("sempre in primo piano: SetWindowPos non riuscito (%lu, %ls)", GetLastError(), c); return; }
    wchar_t t[128] = L""; GetWindowTextW(h, t, 128);
    std::wstring testo = era ? testi::t(L"Non più in primo piano", L"No longer on top") : testi::t(L"Sempre in primo piano", L"Always on top");
    if (t[0]) testo += std::wstring(L" · ") + t;
    logf("sempre in primo piano: %s (%ls)", era ? "tolto" : "messo", c);
    if (gDockOk) gDock.ilNotch().avviso(testo, sensori::S_PUNTINA, -1, !era);
}

// All'uscita. Una finestra che non risponde prima si saltava e restava in primo piano: ora la richiesta resta in coda
// (SWP_ASYNCWINDOWPOS, non aspetta l'app) e l'app la esegue quando si riprende
// Il segno si toglie solo a cambio riuscito; con la richiesta in coda resta, e il guardiano (che parte subito dopo
// l'uscita) o il prossimo avvio lo tolgono quando vedono la finestra normale (R20261112-190918-S4)
static void togliPrimoPiano() {
    for (HWND h : gInPrimoPiano) {
        if (!IsWindow(h) || !GetPropW(h, PROP_PRIMO_PIANO)) continue;
        const UINT f = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
        if (risponde(h, 300)) {
            if (SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, f)) RemovePropW(h, PROP_PRIMO_PIANO);
            else logf("sempre in primo piano: %p non tolto (%lu), segno lasciato", h, GetLastError());
        } else { SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, f | SWP_ASYNCWINDOWPOS); logf("sempre in primo piano: %p non risponde, tolto in coda (segno lasciato)", h); }
    }
    gInPrimoPiano.clear();
}

// Ogni 500 ms: una finestra tornata normale da sola (l'app, o l'utente con un altro programma) non e' piu' "nostra":
// il segno si rilascia, cosi' una sua scelta successiva di stare in primo piano non viene annullata all'uscita
// (R20261112-190918-S5). Limite: un ritorno normale e di nuovo in primo piano entro 500 ms non si vede
static void controllaPrimoPiano() {
    for (auto it = gInPrimoPiano.begin(); it != gInPrimoPiano.end();) {
        const HWND h = *it;
        if (!IsWindow(h)) { it = gInPrimoPiano.erase(it); continue; }
        if (!(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST)) {   // (non aspetta la finestra: legge lo stile)
            RemovePropW(h, PROP_PRIMO_PIANO);
            logf("sempre in primo piano: %p tornata normale da sola, segno rilasciato", h);
            it = gInPrimoPiano.erase(it); continue;
        }
        ++it;
    }
}

// All'avvio, dopo ripristinaTutte: le finestre che hanno ancora il segno (richiesta di tornare normali in coda) restano
// "nostre" finche' controllaPrimoPiano non le vede normali e ne rilascia il segno; se all'uscita sono ancora in primo
// piano, togliPrimoPiano ci riprova. Senza, il segno restava su una finestra gia' normale e un "sempre in primo piano"
// scelto poi dall'utente con un altro programma sarebbe stato annullato al prossimo ripristino
static void riprendiPrimoPiano() {
    EnumWindows([](HWND h, LPARAM) -> BOOL { if (GetPropW(h, PROP_PRIMO_PIANO)) gInPrimoPiano.insert(h); return TRUE; }, 0);
    if (!gInPrimoPiano.empty()) logf("sempre in primo piano: %zu finestre ancora da rimettere normali (in coda)", gInPrimoPiano.size());
}

// ---------------------------------------------------------------------------------------------
// Overlay e miniature

static void aggiornaOrigine() {
    gOrigine = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
    if (gOverlayVisibile)
        SetWindowPos(gOverlay, HWND_TOPMOST, gOrigine.x, gOrigine.y,
                     GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN), SWP_NOACTIVATE);
}

// Come per il genio: fuori dalle animazioni l'overlay e' piccolo e fuori schermo, per non sembrare un'app a schermo intero
static void mostraOverlay(bool si) {
    if (si == gOverlayVisibile) return;
    gOverlayVisibile = si;
    if (si) SetWindowPos(gOverlay, HWND_TOPMOST, gOrigine.x, gOrigine.y, GetSystemMetrics(SM_CXVIRTUALSCREEN),
                         GetSystemMetrics(SM_CYVIRTUALSCREEN), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else { ShowWindow(gOverlay, SW_HIDE); SetWindowPos(gOverlay, nullptr, -32000, -32000, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER); }
}

static RECT sorgenteDa(const InfoFinestra& i) {
    return {i.visibile.left - i.finestra.left, i.visibile.top - i.finestra.top,
            i.visibile.right - i.finestra.left, i.visibile.bottom - i.finestra.top};
}

static bool impostaMiniatura(Anim& a, const RECT& dest, BYTE opacita) {
    DWM_THUMBNAIL_PROPERTIES p{};
    p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY | DWM_TNP_VISIBLE | DWM_TNP_SOURCECLIENTAREAONLY;
    p.rcDestination = {dest.left - gOrigine.x, dest.top - gOrigine.y, dest.right - gOrigine.x, dest.bottom - gOrigine.y};
    if (a.vetrina) {
        SetWindowPos(a.vetrina, HWND_TOPMOST, dest.left, dest.top, dest.right - dest.left, dest.bottom - dest.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        p.rcDestination = {0, 0, dest.right - dest.left, dest.bottom - dest.top};
    }
    p.rcSource = a.sorgente;
    p.opacity = opacita;
    p.fVisible = TRUE;
    p.fSourceClientAreaOnly = FALSE;
    return SUCCEEDED(DwmUpdateThumbnailProperties(a.thumb, &p));
}

static void chiudiMiniatura(Anim& a) {
    if (a.thumb) DwmUnregisterThumbnail(a.thumb);
    a.thumb = nullptr;
    if (a.vetrina) { DestroyWindow(a.vetrina); a.vetrina = nullptr; }
}

// le finestre di FluidWin non si distruggono con WM_CLOSE (Alt+F4, o un programma che chiede di chiudere):
// FluidWin le riusa, e distrutte smetterebbe di funzionare. Si chiude solo la finestra dei messaggi (uscita pulita)
static LRESULT CALLBACK procSenzaChiusura(HWND h, UINT m, WPARAM w, LPARAM l) { return m == WM_CLOSE ? 0 : DefWindowProcW(h, m, w, l); }

// (la "vetrina", finestrella con la miniatura viva per l'ingrandimento non preparato, non serve piu': senza
// preparazione non si anima)

static Anim* animDi(HWND h) {
    for (auto& a : gAnim) if (a.hwnd == h) return &a;
    return nullptr;
}

static void annullaAnimDi(HWND h) {
    for (auto it = gAnim.begin(); it != gAnim.end();) {
        if (it->hwnd == h) {
            // ingrandimento interrotto (riduzione, chiusura...): finestra e capsula tornano normali
            // (una preparazione non ancora coperta non ha toccato la finestra: magari e' la gelatina a tenerla nascosta)
            if (it->zoom && IsWindow(h) && !(it->zoomAtteso && it->attesa < 3)) rendiVisibileFinestra(h);
            liberaFotoZoom(*it);   // (anche il genio ha la sua rilettura: prima restava appesa, R20261121-001054-S17)
            // preparazione: i clic trattenuti per lei ripartono, il doppio clic armato su di lei si spegne
            if (it->zoomAtteso) { liberaTrattenuti(*it); if (gDoppioH == h) { gDoppioH = nullptr; disarmaDoppioClic(); } if (IsWindow(h)) daiComando(*it); }
            chiudiMiniatura(*it); it = gAnim.erase(it);
        } else ++it;
    }
}

static LONG distanzaMassima(const RECT& x, const RECT& y) {
    return std::max({std::abs(x.left - y.left), std::abs(x.top - y.top), std::abs(x.right - y.right), std::abs(x.bottom - y.bottom), 1L});
}

// Istante in cui il prossimo fotogramma composto arrivera' sullo schermo: le posizioni si calcolano su questo,
// cosi' il movimento resta regolare anche se il nostro ciclo ha un ritardo
static double tempoProssimoFotogramma() {
    DWM_TIMING_INFO ti{}; ti.cbSize = sizeof(ti);
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod) {
        const double periodo = ti.qpcRefreshPeriod / gFreq, adesso = ora();
        double vb = ti.qpcVBlank / gFreq;
        while (vb <= adesso) vb += periodo;
        return vb + periodo;   // aggiornato ora, composto al prossimo vblank, mostrato a quello dopo
    }
    return ora();
}

static Anim* nuovaAnim(HWND h, Tipo tipo, const RECT& da, const RECT& a, const InfoFinestra& info, BYTE opacita, bool miniatura = true) {
    Anim n;
    n.hwnd = h; n.tipo = tipo; n.da = da; n.a = a; n.attuale = da;
    n.t0 = n.tFase = tempoProssimoFotogramma();
    n.ampiezza = (double)distanzaMassima(da, a);
    n.molla = tipo == Tipo::Ripristina ? MOLLA_RIPRISTINA : MOLLA_RIDUCI;
    n.sorgente = sorgenteDa(info);
    if (miniatura) {
        if (FAILED(DwmRegisterThumbnail(gOverlay, h, &n.thumb))) { logf("miniatura non registrata %p", h); return nullptr; }
        impostaMiniatura(n, da, opacita);
        mostraOverlay(true);
    }
    gAnim.push_back(n);
    logf("anim %d su %p da %ld,%ld-%ld,%ld a %ld,%ld-%ld,%ld", (int)tipo, h, da.left, da.top, da.right, da.bottom,
         a.left, a.top, a.right, a.bottom);
    return &gAnim.back();
}

// Interpola centro e dimensione separatamente. Vicino all'arrivo la dimensione si blocca su quella esatta:
// la miniatura allora si sposta soltanto, senza essere ridimensionata (e quindi sfocata) di frazioni di pixel,
// e non c'e' ne' tremolio da arrotondamento ne' uno scatto di nitidezza quando arriva la finestra vera.
static RECT interpola(const RECT& x, const RECT& y, double p) {
    const double wx = x.right - x.left, hx = x.bottom - x.top, wy = y.right - y.left, hy = y.bottom - y.top;
    double w = wx + (wy - wx) * p, h = hx + (hy - hx) * p;
    if (std::abs(w - wy) < 1.5) w = wy;
    if (std::abs(h - hy) < 1.5) h = hy;
    const double cxx = (x.left + x.right) / 2.0, cyx = (x.top + x.bottom) / 2.0;
    const double cxy = (y.left + y.right) / 2.0, cyy = (y.top + y.bottom) / 2.0;
    double cx = cxx + (cxy - cxx) * p, cy = cyx + (cyy - cyx) * p;
    if (std::abs(cx - cxy) < 0.75) cx = cxy;
    if (std::abs(cy - cyy) < 0.75) cy = cyy;
    const LONG W = (LONG)std::lround(w), H = (LONG)std::lround(h);
    const LONG L = (w == wy && cx == cxy) ? y.left : (LONG)std::lround(cx - w / 2.0);
    const LONG T = (h == hy && cy == cyy) ? y.top : (LONG)std::lround(cy - h / 2.0);
    return {L, T, L + W, T + H};
}

static double morbido(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3.0 - 2.0 * x); }

// Il pulsante non ha ridotto la finestra: la copia torna finestra vera (ombra in dissolvenza) e si smonta
static void annullaPronta(Anim& a, double t) {
    logf("clic annullato %p", a.hwnd);
    a.tipo = Tipo::Ripristina;
    if (a.genio) { a.fase = 0; a.t0 = t - inversaRipristino(a.pGenio) * DURATA_GENIO_RIPRISTINA; return; }   // ripristino invertito: riprende
    a.fase = 1; a.tFase = t;
}

// ---------------------------------------------------------------------------------------------
// Finestre gelatinose: mentre si trascina una finestra, al suo posto si disegna la sua foto su una griglia
// elastica. Il punto afferrato segue il mouse; il resto della finestra lo insegue con molle sempre piu'
// morbide man mano che ci si allontana, e oscilla un poco quando si ferma.

static const int GEL_C = 14, GEL_R = 11;   // vertici della griglia

struct Gelatina {
    HWND hwnd = nullptr;
    genio::Immagine foto;
    RECT inizio{};                // rettangolo visibile all'inizio (dimensioni della foto)
    RECT inizioFin{};             // GetWindowRect all'inizio: movimenti e dimensioni si confrontano su questo, che non
                                  // salta quando la finestra diventa trasparente (quello "visibile" di DWM si')
    RECT bordi{};                 // differenza fra i due (bordi invisibili per il ridimensionamento)
    double u0 = 0.5, v0 = 0.05;   // punto afferrato (0..1 sulla finestra)
    std::vector<double> x, y, vx, vy;
    // -1 in attesa del primo spostamento, 0 trascinata, 1 si assesta, 2 ricompare la finestra vera,
    // 3 la foto sfuma, 4 attesa prima di togliere lo stile layered
    int fase = -1;
    int fotogrammi = 0;
    bool nascosta = false;        // finestra vera resa trasparente
    bool rinascondi = false;      // ripresa mentre ricompariva: la finestra torna trasparente fra un paio di fotogrammi
    bool lasciata = false;        // fine del trascinamento
    bool presa = false;           // gia' chiesto di renderla invisibile del tutto, per questa presa (invisibileInPresa)
    int diverse = 0;              // letture di fila con una misura diversa da quella iniziale (vedi misuraDiversa)
    double tFase = 0, tUltimo = 0;
    double alza = 0;              // 0..1: l'ombra passa da "posata" a "sollevata" mentre la si tiene (e torna lasciandola)
    std::vector<genio::Vertice> maglia, ombra;
    // contenuto vivo (Windows.Graphics.Capture): mentre la si trascina si vede la finestra com'e' adesso. 'viva' parte
    // come copia della foto e riceve le immagini nuove
    std::shared_ptr<viva::Cattura> cattura;   // condivisa col thread che la avvia
    bool vivaControllata = false; double tViva = 0;
    genio::Immagine viva;
    bool vivaPronta = false;      // e' arrivata almeno un'immagine viva: si disegna 'viva' invece di 'foto'
    int immaginiVive = 0;
    // senza diretta: 0 la foto, 1 la tavola del colore della finestra col logo. Sale appena la si sposta (la foto
    // ferma di un video stona) e resta piena fino alla fine: al rilascio ricompare sotto la finestra vera e la tavola
    // sfuma via con la foto (fasi 2 e 3)
    double vuoto = 0;
};
static std::list<Gelatina> gGelatine;

static Gelatina* gelatinaDi(HWND h) {
    for (auto& g : gGelatine) if (g.hwnd == h) return &g;
    return nullptr;
}

// Contenuto vivo della gelatina: parte all'inizio del trascinamento (e quando la si riafferra), si ferma quando
// ricompare la finestra vera. Si avvia in sottofondo (35-55 ms dentro Windows): fino ad allora si vede la foto.
// Se non si puo' (Windows vecchio, finestra protetta, misure diverse) resta la foto
static void avviaViva(Gelatina& g) {
    if (g.cattura) return;   // in avvio o gia' attiva
    // "Finestre dal vivo" spento (di serie): niente cattura, la gelatina diventa una tavola (vedi passoGelatine).
    // Ogni sessione di cattura lascia al processo un'immagine della finestra che Windows non libera (B2)
    if (!impostazioni::valori().diretta) return;
    // finestre che chiedono di non essere catturate (password manager, app protette): si rispetta, resta la foto
    DWORD aff = WDA_NONE;
    if (GetWindowDisplayAffinity(g.hwnd, &aff) && aff != WDA_NONE) { logf("gelatina %p: finestra protetta, niente contenuto vivo", g.hwnd); return; }
    // finestre a misura fissa (Proprieta', altre finestre di dialogo): le immagini di Windows.Graphics.Capture non
    // combaciano con la finestra (piu' piccole di qualche pixel, o spostate: restava una fascia di sfondo attaccata
    // alla gelatina). Il loro contenuto e' fermo: basta la foto, che e' giusta
    if (!(GetWindowLongPtrW(g.hwnd, GWL_STYLE) & WS_THICKFRAME)) { logf("gelatina %p: finestra a misura fissa, niente contenuto vivo", g.hwnd); return; }
    // (senza mipmap: si disegna a grandezza naturale e ogni immagine nuova le avrebbe da rifare; vedi aggiornaViva)
    if (!g.viva.tex && !gGenio.copiaLivello0(g.foto, g.viva, false)) return;
    g.cattura = std::make_shared<viva::Cattura>();
    g.vivaControllata = false; g.tViva = ora();
    viva::avviaInSottofondo(g.cattura, gGenio.dispositivo(), g.hwnd);
}

static void fermaViva(Gelatina& g) {
    if (!g.cattura) return;
    if (g.cattura->attiva()) logf("gelatina %p: contenuto vivo fermato (%d immagini)", g.hwnd, g.immaginiVive);
    g.cattura.reset();   // ancora in avvio: la chiude il thread dell'avvio quando ha finito
}

// appena pronta: le immagini devono combaciare con la foto pixel per pixel
static bool controllaViva(Gelatina& g) {
    if (g.vivaControllata) return true;
    const int st = g.cattura->statoAvvio();
    if (st == 0) return false;   // ancora in avvio
    if (st < 0) { logf("gelatina %p: contenuto vivo non disponibile", g.hwnd); g.cattura.reset(); return false; }
    if (g.cattura->larghezza() != g.viva.w || g.cattura->altezza() != g.viva.h) {
        logf("gelatina %p: contenuto vivo %dx%d diverso dalla foto %dx%d, resta la foto", g.hwnd, g.cattura->larghezza(), g.cattura->altezza(), g.viva.w, g.viva.h);
        g.cattura.reset(); return false;
    }
    g.vivaControllata = true;
    logf("gelatina %p: contenuto vivo pronto dopo %.0f ms", g.hwnd, (ora() - g.tViva) * 1000);
    return true;
}

// l'ultima immagine arrivata (se ce n'e' una nuova) va in 'viva'
static void aggiornaViva(Gelatina& g) {
    if (!g.cattura || !g.viva.tex || !controllaViva(g)) return;
    ID3D11DeviceContext* ctx = gGenio.contesto();
    // Niente mipmap qui: prima si rifacevano a ogni immagine (una finestra di 1920x1011 a ogni fotogramma), e su un PC
    // poco potente i fotogrammi della gelatina duravano 30-50 ms invece di 16,7 (registro di un PC di prova, 1920x1080
    // al 150%: 266 "disegni lenti", quasi tutti durante la gelatina col contenuto vivo). Le fa preparaCopia, una
    // volta, se l'immagine passa al genio
    if (!g.cattura->copia(ctx, g.viva.tex, 0, 0, RECT{0, 0, g.viva.w, g.viva.h})) return;
    g.viva.versione++;
    g.vivaPronta = true; g.immaginiVive++;
}

// rettangolo visibile della gelatina adesso: quello della finestra meno i bordi invisibili misurati all'inizio
static const int SCARTO_MISURA = 8;   // px: sotto, puo' essere una lettura a meta' spostamento (vedi misuraDiversa)
static RECT rettGelatina(const Gelatina& g) {
    RECT f{}; GetWindowRect(g.hwnd, &f);
    const LONG w = g.inizioFin.right - g.inizioFin.left, h = g.inizioFin.bottom - g.inizioFin.top;
    if (std::abs(f.right - f.left - w) <= SCARTO_MISURA && std::abs(f.bottom - f.top - h) <= SCARTO_MISURA) { f.right = f.left + w; f.bottom = f.top + h; }
    return {f.left + g.bordi.left, f.top + g.bordi.top, f.right - g.bordi.right, f.bottom - g.bordi.bottom};
}

// Trascinamento iniziato da finestra ingrandita: Windows la rimette normale sotto al mouse solo dopo qualche pixel.
// La gelatina parte allora (al primo spostamento a finestra gia' normale e ridisegnata)
static HWND gDaIngrandita = nullptr;
static double gSganciata = 0;
// staccata da FluidWin (staccaPasso, con lo Snap di Windows spento): la gelatina aspetta che si ridisegni
static HWND gStaccata = nullptr;
static double gStaccataT = 0;
// finestra in un trascinamento di Windows (tra MOVESIZESTART e MOVESIZEEND)
static HWND gInSpostamento = nullptr;
// Trascinamento fatto dall'app per conto suo (senza il ciclo di spostamento di Windows, quindi senza MOVESIZESTART):
// si riconosce da una finestra che cambia posto, con la stessa misura, mentre il tasto sinistro e' premuto. La fine
// si riconosce dal tasto rilasciato (controllo del timer da 60 ms)
static std::unordered_map<HWND, RECT> gUltimoPosto;
static HWND gTrascinoApp = nullptr;
// Gelatina rinviata: la finestra afferrata mentre un'altra animazione finiva, o con lo stile layered ancora da togliere
// (il thread togliStile non aveva finito). Prima il trascinamento restava senza gelatina fino al successivo; ora si
// riprova a ogni spostamento dello stesso trascinamento, dalla posizione di quel momento (R20261114-011820-S9)
static HWND gGelatinaRiprova = nullptr;
// La foto della pressione (preparaZoom) e' ancora in corso e la gelatina aspetta quella, invece di farne un'altra: in quel
// momento uno spostamento non la annulla. Al massimo 0,1 s dalla pressione, poi si fa come senza
static bool fotoPerGelatina(const Anim* a) {
    if (!a || a->hwnd != gGelatinaRiprova || !a->zoomAtteso || a->coprire || a->chiudi || a->attesa != 0 || ora() - a->t0 > 0.1) return false;
    RECT wr;
    return GetWindowRect(a->hwnd, &wr) && wr.right - wr.left == a->fin.right - a->fin.left && wr.bottom - wr.top == a->fin.bottom - a->fin.top;
}

static void suInizioSpostamento(HWND h) {
    gInSpostamento = h;
    POINT pt; GetCursorPos(&pt);
    if ((!impostazioni::valori().gelatina || !gMovimento) && !gelatinaDi(h)) return;   // gelatina spenta nelle impostazioni
    // staccata da FluidWin un attimo fa (staccaPasso): e' gia' normale, ma il contenuto e' ancora impaginato da
    // ingrandita. Come per lo stacco di Windows, la gelatina parte 150 ms dopo lo stacco (LOCATIONCHANGE, gDaIngrandita)
    if (h == gStaccata) {
        gStaccata = nullptr;
        if (ora() - gStaccataT < 1.0 && !gelatinaDi(h)) { gDaIngrandita = h; gSganciata = gStaccataT; return; }
    }
    if (IsZoomed(h) && !gelatinaDi(h)) { gDaIngrandita = h; gSganciata = 0; return; }
    if (Gelatina* g = gelatinaDi(h)) {
        // ripresa mentre oscillava o stava ricomparendo: si riafferra dal nuovo punto, con la stessa foto
        // (rifarla adesso, con la finestra appena tornata normale, verrebbe nera)
        if (g->fase == -1) return;
        const RECT v = rettGelatina(*g);
        // afferrata dal bordo esterno: e' un ridimensionamento. Prima la si riprendeva lo stesso e la foto si stirava
        // e si ripiegava con la misura nuova (riprodotto: spostata, lasciata e ridimensionata dall'angolo entro 1,5 s).
        // Non la si riprende: appena cambia misura la chiude passoGelatine (che svuota anche l'overlay) e la
        // ridimensiona Windows, col contenuto vero
        if (!PtInRect(&v, pt)) { logf("gelatina %p: afferrata dal bordo (ridimensionamento), non ripresa", h); return; }
        g->u0 = std::clamp((pt.x - v.left) / (double)std::max(1L, v.right - v.left), 0.0, 1.0);
        g->v0 = std::clamp((pt.y - v.top) / (double)std::max(1L, v.bottom - v.top), 0.0, 1.0);
        g->lasciata = false; g->presa = false;
        // la foto torna a schermo, poi sparisce la finestra. Senza diretta la tavola riparte dalla foto e risfuma: era gia'
        // ricomparsa la finestra vera, e la tavola piena tornava sopra di colpo (segnalato dall'utente: "la dissolvenza
        // iniziale non c'e'", riprendendo la finestra entro un secondo dal rilascio)
        if (g->fase >= 2) { g->rinascondi = true; g->fotogrammi = 0; g->vuoto = 0; }
        g->fase = 0;
        avviaViva(*g);   // si era fermato quando era ricomparsa la finestra vera
        logf("gelatina ripresa %p", h);
        return;
    }
    // ogni rinuncia finisce nel registro col suo motivo (per capire le finestre che non diventano di gelatina)
    auto no = [h](const char* perche) { logf("gelatina no %p: %s", h, perche); };
    if (gPausa || !gGenioOk) return;
    if (!finestraApp(h)) { no("non e' una finestra d'app"); return; }
    if (IsZoomed(h) || IsIconic(h)) { no("ingrandita o ridotta"); return; }
    // (il primo clic sulla barra prepara solo una foto per un possibile doppio clic: niente e' cambiato sullo schermo,
    // non conta. Windows segnala l'inizio del trascinamento gia' alla pressione; se la finestra si muove, la
    // preparazione si annulla da sola senza toccare la finestra)
    // (rinvii: una riga sola nel registro, non una a ogni spostamento)
    if (const Anim* z = animDi(h); z && !(z->zoomAtteso && !z->coprire)) { if (gGelatinaRiprova != h) no("in animazione (si riprova)"); gGelatinaRiprova = h; return; }
    if (GetPropW(h, PROP_STILE)) { if (gGelatinaRiprova != h) no("stile layered ancora da togliere (si riprova)"); gGelatinaRiprova = h; return; }
    if (layeredDaSola(h) && !nascondibile(h)) { no("trasparente per conto suo"); return; }
    if (schermoInteroAttivo()) { no("schermo intero"); return; }
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) { no("rettangoli non letti"); return; }
    if (!PtInRect(&i->visibile, pt)) return;   // ridimensionamento dal bordo esterno
    Gelatina g;
    g.hwnd = h; g.inizio = i->visibile;
    GetWindowRect(h, &g.inizioFin);
    g.bordi = {std::clamp(g.inizio.left - g.inizioFin.left, 0L, 24L), std::clamp(g.inizio.top - g.inizioFin.top, 0L, 24L),
               std::clamp(g.inizioFin.right - g.inizio.right, 0L, 24L), std::clamp(g.inizioFin.bottom - g.inizio.bottom, 0L, 24L)};
    const double t1 = ora();
    gGenio.fotoDaSchermo = false;
    // La pressione sulla barra ha gia' fatto partire la foto per un possibile doppio clic (preparaZoom): se e' pronta si usa
    // quella, la stessa texture. Rifarla ferma il ciclo per 22-32 ms (RX 7700 XT + Vega 11) proprio alla partenza. La
    // preparazione resta com'e': la pressione puo' ancora diventare un doppio clic
    // Se e' ancora in corso si aspetta quella: la gelatina parte appena e' pronta (vedi fotoPerGelatina)
    const Anim* pr = animDi(h);
    const HWND riprovaPrima = gGelatinaRiprova;
    gGelatinaRiprova = h;
    if (fotoPerGelatina(pr)) return;
    gGelatinaRiprova = riprovaPrima;
    const bool pronta = pr && pr->zoomAtteso && pr->attesa == 1 && pr->fotoPrima.srv && ora() - pr->t0 < 0.6 &&
                        pr->da.right - pr->da.left == g.inizio.right - g.inizio.left && pr->da.bottom - pr->da.top == g.inizio.bottom - g.inizio.top;
    if (pronta) g.foto = pr->fotoPrima.condivisa();
    else if (!gGenio.cattura(h, g.inizio, g.foto, true)) { no("foto non riuscita"); return; }
    if (gGenio.fotoDaSchermo) logf("gelatina %p: foto presa dallo schermo", h);
    const double w = g.inizio.right - g.inizio.left, hh = g.inizio.bottom - g.inizio.top;
    g.u0 = (pt.x - g.inizio.left) / w; g.v0 = (pt.y - g.inizio.top) / hh;
    const int n = GEL_C * GEL_R;
    g.x.resize(n); g.y.resize(n); g.vx.assign(n, 0); g.vy.assign(n, 0);
    for (int r = 0; r < GEL_R; r++) for (int c = 0; c < GEL_C; c++) {
        g.x[r * GEL_C + c] = g.inizio.left + w * c / (GEL_C - 1);
        g.y[r * GEL_C + c] = g.inizio.top + hh * r / (GEL_R - 1);
    }
    g.tUltimo = ora();
    if (gGelatinaRiprova == h) { gGelatinaRiprova = nullptr; logf("gelatina partita al nuovo tentativo %p", h); }
    gGelatine.push_back(std::move(g));
    avviaViva(gGelatine.back());
    logf("gelatina pronta %p (foto %s%.1f ms)", h, pronta ? "gia' fatta alla pressione, " : "", (ora() - t1) * 1000);
}

// ---- affiancamento (affianca.h): trascinamento sui bordi e Win+Sinistra/Destra ----
static affianca::Anteprima gAffAnteprima;
static HWND gAffH = nullptr;                    // finestra trascinata (spostamento, non ridimensionamento)
static affianca::Zona gAffZona = affianca::NESSUNA;
static HMONITOR gAffMon = nullptr;
static RECT gAffCasella{};                      // casella scelta nel riquadro dei layout trascinando (gAffSuCasella)
static bool gAffSuCasella = false;
static std::vector<RECT> gAffAltre;             // ... e le altre della stessa disposizione
static POINT gAffFermoPt{};                     // bordo fra due schermi e bordo in alto: da quando il mouse e' li'
static affianca::Zona gAffFermaZona = affianca::NESSUNA;
static double gAffFermoT = 0;
static affianca::Riquadro gAffRiquadro;
static const UINT TIMER_BARRA = 44;       // la barra di Windows ha preso il primo piano: un secondo controllo poco dopo
static const UINT TIMER_RICHIESTA = 43;   // richiesta di amministratore in attesa (vedi controllaRichiesta)
static void proponiResto(HWND h, std::vector<RECT> resto, HMONITOR m);
static void smettiProposte();
static void lasciaArrivo(HWND h);
static bool misuraDiversa(int dw, int dh, int& volte);
static int gAffDiverse = 0;
static SIZE gAffMisura{};                       // misura della finestra all'inizio del trascinamento (0: non ancora)
static POINT gPremuto{};                        // ultima pressione del tasto sinistro (gancio del mouse) e quando
static double gPremutoT = -10;
static HWND gPremutoH = nullptr;                // finestra premuta sulla barra e cosa ha risposto in quel momento (hit test)
static DWORD_PTR gPremutoColpo = 0;
static float gAffDpi = 0;                       // scala dello schermo su cui stava quando e' stata presa la misura
static bool gAffAttivo = false;                 // affiancamento di FluidWin acceso (Snap di Windows spento)
static std::atomic<HWND> gFgAff{nullptr};       // finestra in primo piano che si puo' affiancare da tastiera (gancio)
static const UINT WM_AFFIANCA_TASTO = WM_APP + 44;   // Win+Sinistra/Destra trattenuti (wParam 0 sinistra, 1 destra)
static const UINT WM_CAMBIO_DESKTOP = WM_APP + 45;   // Ctrl+Win+Sinistra/Destra trattenuti (wParam: la freccia)
static bool preparaZoom(HWND h, const InfoFinestra& i, bool coprire, const char* perche);

// Il comando da dare a una preparazione (Win+frecce, affiancamento): se e' gia' coperta (copertura ereditata) parte
// subito, altrimenti quando la copertura e' pronta (passo, attesa 2 -> 3). Prima solo l'affiancamento gestiva il caso
// gia' coperto, e Win+Su durante una gelatina restava fermo fino alla scadenza di 5 s (R20261116-010212-S3)
static void comandoPreparato(Anim& a, UINT comando, const RECT& dove) {
    a.comando = comando; a.dove = dove;
    if (a.attesa == 3) { daiComando(a); a.fase = 1; a.tFase = ora(); }
}

// Mette la finestra nella casella z dello schermo m: preparata (copertura, poi il comando, poi l'animazione) se si
// puo', altrimenti subito. PIENO e' l'ingrandimento vero di Windows (che ricorda la misura di prima da solo)
static void affiancaInRett(HWND h, bool pieno, const RECT& v, const char* perche);
static void affiancaIn(HWND h, affianca::Zona z, HMONITOR m, const char* perche) {
    if (!IsWindow(h) || z == affianca::NESSUNA || !m) return;
    logf("affianca %p: casella %d (%s)", h, (int)z, perche);
    affiancaInRett(h, z == affianca::PIENO, affianca::rettZona(m, z), perche);
}
// la finestra nel rettangolo visibile v (o ingrandita, se 'pieno'): preparata se si puo', altrimenti subito
static void affiancaInRett(HWND h, bool pieno, const RECT& v, const char* perche) {
    if (!IsWindow(h)) return;
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) return;
    UINT comando = COMANDO_POSIZIONA; RECT dove{};
    if (pieno) { if (IsZoomed(h)) return; comando = SC_MAXIMIZE; }
    else {
        // bordi da finestra normale (dopo il comando lo sara'): da ingrandita sono altri (in alto 8 invece di 0), e
        // con quelli la meta' veniva spostata di qualche pixel (misurato: -1,-8-901,1441 invece di 0,0-900,1440)
        RECT b = {i->visibile.left - i->finestra.left, i->visibile.top - i->finestra.top, i->finestra.right - i->visibile.right, i->finestra.bottom - i->visibile.bottom};
        if (IsZoomed(h)) {
            const LONG s = std::lround(7 * scalaFinestra(h));
            b = i->bordiOk ? i->bordi : RECT{s, 0, s, s};   // (Windows 11: 7 punti ai lati e sotto, 0 in alto)
        }
        dove = {v.left - b.left, v.top - b.top, v.right + b.right, v.bottom + b.bottom};
    }
    if (!IsZoomed(h) || !pieno) {
        if (!animDi(h) && preparaZoom(h, *i, true, perche)) {
            if (Anim* a = animDi(h)) { comandoPreparato(*a, comando, dove); return; }
        }
    }
    eseguiComando(h, comando, dove);   // senza animazione, ma la finestra ci va comunque
    logf("affianca %p senza preparazione: comando dato subito", h);
}

// fine del trascinamento seguito, per qualsiasi motivo: via l'anteprima e il riquadro dei layout
static void affiancaVia() {
    KillTimer(gMessaggi, 24); gAffAnteprima.togli();
    if (gAffRiquadro.trascinando()) gAffRiquadro.chiudi();
    gAffH = nullptr; gAffZona = affianca::NESSUNA; gAffSuCasella = false;
}
static void affiancaPasso() {
    if (!gAffH || !IsWindow(gAffH)) { affiancaVia(); return; }
    // cambiata di misura durante il gesto: era un ridimensionamento, niente casella
    if (RECT wr; !IsZoomed(gAffH) && GetWindowRect(gAffH, &wr)) {
        const SIZE s = {wr.right - wr.left, wr.bottom - wr.top};
        // passata su uno schermo con un'altra scala: l'app si ridimensiona da sola (WM_DPICHANGED), non e' un
        // ridimensionamento dell'utente: la misura di riferimento si aggiorna (R20261116-011042-S2)
        const float dpiOra = vetro::dpiMonitor(MonitorFromWindow(gAffH, MONITOR_DEFAULTTONEAREST));
        if (!gAffMisura.cx || std::fabs(dpiOra - gAffDpi) > 0.01f) { gAffMisura = s; gAffDpi = dpiOra; }
        else if (misuraDiversa(s.cx - gAffMisura.cx, s.cy - gAffMisura.cy, gAffDiverse)) {
            logf("affianca %p: cambiata di misura durante il trascinamento, niente casella", gAffH);
            affiancaVia(); return;
        }
    }
    POINT pt{};
    if (!GetCursorPos(&pt)) return;   // (richiesta UAC o schermo bloccato)
    HMONITOR m = nullptr; bool comune = false;
    affianca::Zona z = affianca::zonaDalPunto(pt, m, comune);
    // da quanto il mouse e' nella stessa zona
    if (z != gAffFermaZona || m != MonitorFromPoint(gAffFermoPt, MONITOR_DEFAULTTONEAREST)) { gAffFermaZona = z; gAffFermoT = ora(); }
    gAffFermoPt = pt;
    const double fermo = ora() - gAffFermoT;
    // bordo fra due schermi: il mouse ci passa per andare di la', la casella vale solo se ci resta
    if (comune && fermo < 0.18) z = affianca::NESSUNA;
    // bordo in alto: dopo un attimo esce il riquadro dei layout (chi lascia subito ingrandisce, come sempre)
    if (z == affianca::PIENO && fermo >= 0.25 && !gAffRiquadro.aperta()) gAffRiquadro.mostraTrascinando(gAffH, pt, m);
    if (gAffRiquadro.trascinando()) {
        RECT c{};
        if (!gAffRiquadro.vicino(pt)) { gAffRiquadro.chiudi(); gAffSuCasella = false; gAffZona = affianca::NESSUNA; gAffMon = nullptr; gAffAnteprima.togli(); }
        else if (gAffRiquadro.sceltaTrascinando(pt, c, gAffAltre)) {
            if (!gAffSuCasella || !EqualRect(&c, &gAffCasella)) gAffAnteprima.verso(c, pt, gAffH);
            gAffSuCasella = true; gAffCasella = c; gAffZona = affianca::NESSUNA; gAffMon = m;
            return;
        } else if (gAffSuCasella) { gAffSuCasella = false; gAffMon = nullptr; }   // (uscito dalle caselle: si ricalcola)
    }
    if (z != gAffZona || m != gAffMon) {
        gAffZona = z; gAffMon = m;
        if (z != affianca::NESSUNA) gAffAnteprima.verso(affianca::rettZona(m, z), pt, gAffH); else gAffAnteprima.togli();
    }
}

static void affiancaInizio(HWND h) {
    smettiProposte(); lasciaArrivo(h);
    gAffH = nullptr; gAffZona = affianca::NESSUNA; gAffMon = nullptr; gAffSuCasella = false; gAffFermaZona = affianca::NESSUNA;
    if (!gAffAttivo || gPausa || !finestraApp(h) || IsIconic(h) || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return;
    // spostamento o ridimensionamento: lo dice la finestra (hit test nel punto preso). Solo barra (HTCAPTION) o zona
    // normale (HTCLIENT: app che si spostano da sole) sono spostamenti. Prima bastava il punto dentro il rettangolo
    // visibile, ma su Windows 11 il bordo in alto per ridimensionare e' dentro la finestra (R20261116-010212-S5)
    POINT pt; GetCursorPos(&pt);
    DWORD_PTR colpo = 0;
    if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo)) return;
    // L'evento arriva dopo la pressione: tirando su in fretta il mouse e' gia' sul bordo in alto della finestra, ancora
    // ferma, e uno spostamento passava per un ridimensionamento: niente caselle (issue #79, misurato: premuto a 16 px dal
    // bordo, hit test 12). Vale la risposta presa alla pressione. Senza (animazioni spente: suSinistro non la chiede) si
    // riprova sul punto premuto: la finestra puo' essersi gia' mossa sotto quel punto, quindi basta che non sia un bordo;
    // se era davvero un ridimensionamento lo dice poi la misura che cambia (affiancaPasso)
    if (colpo != HTCAPTION && colpo != HTCLIENT && ora() - gPremutoT < 3) {
        DWORD_PTR primo = 0; RECT wr{};
        if (gPremutoH == h) primo = gPremutoColpo;
        else if (!GetWindowRect(h, &wr) || !PtInRect(&wr, gPremuto) ||
                 !SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(gPremuto.x, gPremuto.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &primo)) primo = 0;
        if (primo == HTCAPTION || primo == HTCLIENT) {
            if (gLog) logf("affianca %p: hit test %d dove sta il mouse, ma presa dalla barra", h, (int)colpo);
            colpo = HTCAPTION;
        }
    }
    if (colpo != HTCAPTION && colpo != HTCLIENT) { if (gLog) logf("affianca %p: preso il bordo (hit test %d), e' un ridimensionamento", h, (int)colpo); return; }
    gAffH = h;
    // misura di partenza (per riconoscere un ridimensionamento): da ingrandita la si prende appena Windows la rimette
    // normale sotto il mouse (all'inizio del trascinamento cambia misura per conto suo)
    gAffMisura = {}; gAffDiverse = 0;
    gAffDpi = vetro::dpiMonitor(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    if (RECT wr; !IsZoomed(h) && GetWindowRect(h, &wr)) gAffMisura = {wr.right - wr.left, wr.bottom - wr.top};
    SetTimer(gMessaggi, 24, 15, nullptr);
}

static bool gAngoloArmato = true;                // angolo della panoramica (controllaAngolo): si riarma quando il mouse esce
static bool nellAngolo(POINT pt);
static void affiancaFine(HWND h) {
    // (trascinamento piu' corto di un giro di controllaAngolo: il tasto premuto non l'ha visto)
    if (POINT pt{}; GetCursorPos(&pt) && nellAngolo(pt)) gAngoloArmato = false;
    if (h != gAffH) return;
    KillTimer(gMessaggi, 24);
    affiancaPasso();   // (l'ultima posizione del mouse)
    const affianca::Zona z = gAffZona; const HMONITOR m = gAffMon;
    const bool suCasella = gAffSuCasella; const RECT casella = gAffCasella;
    affiancaVia();
    // finito con Esc (tasto del mouse ancora giu'): Windows ha rimesso la finestra dov'era, niente casella
    if ((GetAsyncKeyState(VK_ESCAPE) | GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON)) & 0x8000) {
        logf("affianca %p: trascinamento annullato", h); return;
    }
    if (suCasella) {
        logf("affianca %p: casella dal riquadro dei layout, trascinando", h);
        affiancaInRett(h, false, casella, "riquadro dei layout");
        proponiResto(h, gAffAltre, m);
    } else if (z != affianca::NESSUNA) { affiancaIn(h, z, m, "trascinamento sul bordo"); proponiResto(h, affianca::restoDi(z, m), m); }
}

// ---- stacco dall'ingrandita: presa dalla barra e trascinata, torna normale sotto il mouse ----
// Con lo Snap di Windows spento (affiancamento di FluidWin) Windows non stacca piu' la finestra ingrandita trascinata
// dalla barra: provato con SPI_SETWINARRANGING a 0 la finestra resta ingrandita e ferma, a 1 si stacca. Lo fa FluidWin:
// la pressione sulla barra di un'ingrandita arma lo stacco; passata la soglia di trascinamento col tasto ancora giu', la
// finestra torna normale con il punto preso sotto il mouse (in proporzione in orizzontale, alla stessa altezza nella
// barra) e le si posta SC_MOVE|HTCAPTION: parte il trascinamento vero di Windows (provato: MOVESIZESTART, la finestra
// segue il mouse fino al rilascio), quindi gelatina e caselle come sempre
static bool livelloRaggiungibile(HWND h);
static HWND gStaccaH = nullptr;                 // finestra armata (premuta sulla barra da ingrandita)
static POINT gStaccaDa{};
static RECT gStaccaVis{};
static void staccaDisarma() { if (gStaccaH) KillTimer(gMessaggi, 25); gStaccaH = nullptr; }
// alla pressione del tasto sinistro (suSinistro): si arma solo sulla barra vera (HTCAPTION) di un'ingrandita, fuori
// dai tasti. Le barre disegnate dall'app che rispondono HTCLIENT si spostano per conto loro: non si toccano
static void staccaForse(POINT pt) {
    staccaDisarma();
    // ultimo clic sulla barra di un'ingrandita, per il doppio clic non trattenuto (vedi sotto). Ogni pressione lo
    // consuma: vale solo se e' la pressione subito prima (un clic in mezzo, altrove, interrompe la sequenza:
    // R20261116-112214-S3)
    static HWND barraH = nullptr; static POINT barraPt{}; static ULONGLONG barraT = 0;
    const HWND primaH = barraH; const POINT primaPt = barraPt; const ULONGLONG primaT = barraT;
    barraH = nullptr;
    if (!gAffAttivo || gPausa) return;
    HWND h = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    if (!h || !IsZoomed(h) || !finestraApp(h) || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return;
    RECT v;
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &v, sizeof v))) return;
    if (!PtInRect(&v, pt) || pt.y > v.top + (LONG)(56 * scalaFinestra(h))) return;
    if (!livelloRaggiungibile(h)) return;   // (elevata: i messaggi postati non arrivano)
    DWORD_PTR colpo = 0;
    if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo)) return;
    if (colpo == HTCLIENT) {   // barra fatta da una finestra figlia (Esplora file): risponde lei
        if (HWND f = WindowFromPoint(pt); f && f != h && GetAncestor(f, GA_ROOT) == h) {
            DWORD_PTR cf = 0;
            if (SendMessageTimeoutW(f, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &cf)) colpo = cf;
        }
    }
    if (colpo != HTCAPTION) return;
    // sui tasti delle barre classiche l'hit test di Windows 11 risponde spesso HTCAPTION (vedi suSinistro): vale il
    // rettangolo dei tasti di DWM. Prima del doppio clic: una pressione su un tasto non e' un clic sulla barra
    // (R20261116-112214-S1)
    TITLEBARINFOEX tb{}; tb.cbSize = sizeof(tb);
    DWORD_PTR ok = 0;
    if (SendMessageTimeoutW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb, SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &ok))
        for (int k = 2; k <= 5; k++)
            if (tb.rgrect[k].right > tb.rgrect[k].left && PtInRect(&tb.rgrect[k], pt) && !(tb.rgstate[k] & STATE_SYSTEM_INVISIBLE)) return;
    // seconda pressione di un doppio clic arrivata fin qui: non l'ha trattenuta il gancio (animazioni spente, foto non
    // riuscita), quindi non la ripristina nessuno. Con lo Snap di Windows spento Windows non lo fa (vedi suSinistro)
    const ULONGLONG adesso = GetTickCount64();
    if (h == primaH && adesso - primaT <= GetDoubleClickTime() && std::abs(pt.x - primaPt.x) <= GetSystemMetrics(SM_CXDOUBLECLK) &&
        std::abs(pt.y - primaPt.y) <= GetSystemMetrics(SM_CYDOUBLECLK)) {
        PostMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0);
        logf("doppio clic sulla barra di %p ingrandita: ripristinata da FluidWin (senza preparazione)", h);
        return;
    }
    barraH = h; barraPt = pt; barraT = adesso;
    gStaccaH = h; gStaccaDa = pt; gStaccaVis = v;
    SetTimer(gMessaggi, 25, 15, nullptr);
}
// timer 25: col tasto ancora giu' e il mouse oltre la soglia, la finestra si stacca
static void staccaPasso() {
    const HWND h = gStaccaH;
    if (!h || !IsWindow(h) || !IsZoomed(h)) { staccaDisarma(); return; }
    // (GetAsyncKeyState legge i tasti fisici: con i tasti scambiati il sinistro logico e' il destro)
    if (!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) { staccaDisarma(); return; }
    POINT pt; GetCursorPos(&pt);
    // soglia: quella del trascinamento di Windows, almeno quella del doppio clic (un doppio clic un po' mosso ingrandisce
    // o ripristina, non stacca)
    const UINT dpi = scala::dpiSchermo(MonitorFromPoint(gStaccaDa, MONITOR_DEFAULTTONEAREST));
    const int sx = std::max(GetSystemMetricsForDpi(SM_CXDRAG, dpi), GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi));
    const int sy = std::max(GetSystemMetricsForDpi(SM_CYDRAG, dpi), GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi));
    if (std::abs(pt.x - gStaccaDa.x) <= sx && std::abs(pt.y - gStaccaDa.y) <= sy) return;
    staccaDisarma();
    WINDOWPLACEMENT wp{}; wp.length = sizeof wp;
    if (!GetWindowPlacement(h, &wp)) { logf("stacco %p: posizione normale non letta", h); return; }
    const LONG w = wp.rcNormalPosition.right - wp.rcNormalPosition.left, hh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    if (w <= 0 || hh <= 0) return;
    // bordi invisibili da finestra normale (da ingrandita sono altri; Windows 11: 7 punti ai lati e sotto, 0 in alto)
    const InfoFinestra* i = traccia(h);
    const LONG s7 = std::lround(7 * scalaFinestra(h));
    const RECT b = (i && i->bordiOk) ? i->bordi : RECT{s7, 0, s7, s7};
    const double frac = std::clamp((gStaccaDa.x - gStaccaVis.left) / (double)std::max(1L, gStaccaVis.right - gStaccaVis.left), 0.0, 1.0);
    const LONG vl = pt.x - std::lround(frac * (w - b.left - b.right)), vt = pt.y - (gStaccaDa.y - gStaccaVis.top);
    const RECT dove = {vl - b.left, vt - b.top, vl - b.left + w, vt - b.top + hh};
    gStaccata = h; gStaccataT = ora();
    eseguiComando(h, COMANDO_POSIZIONA, dove);
    // (lParam: il punto, come lo manda DefWindowProc per un trascinamento dalla barra)
    PostMessageW(h, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, MAKELPARAM((short)pt.x, (short)pt.y));
    logf("stacco %p dall'ingrandita: %ldx%ld a %ld,%ld, trascinamento passato a Windows", h, w, hh, dove.left, dove.top);
}

// Win+Sinistra/Destra: meta' schermo; da meta' verso il bordo, sullo schermo accanto (se c'e'); da meta' verso il centro,
// al centro; fra i quarti, quello accanto. Dall'ingrandita: la meta' di quel lato
static void suAffiancaTasto(bool destra, HWND h) {
    using namespace affianca;
    if (!IsWindow(h)) return;
    lasciaArrivo(h);
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) return;
    HMONITOR m = MonitorFromRect(&i->visibile, MONITOR_DEFAULTTONEAREST);
    const Zona ora = IsZoomed(h) ? PIENO : zonaDi(i->visibile, m);
    Zona z = destra ? DESTRA : SINISTRA;
    switch (ora) {
        case SINISTRA: case DESTRA:
            if ((ora == SINISTRA) == destra) z = CENTRO;          // verso il centro: staccata, al centro
            else {                                                 // verso il bordo: sullo schermo accanto, se c'e'
                MONITORINFO mi{}; mi.cbSize = sizeof(mi); GetMonitorInfoW(m, &mi);
                const POINT oltre = {destra ? mi.rcMonitor.right + 1 : mi.rcMonitor.left - 2, (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2};
                const HMONITOR m2 = MonitorFromPoint(oltre, MONITOR_DEFAULTTONULL);
                if (!m2) return;
                m = m2; z = destra ? SINISTRA : DESTRA;
            }
            break;
        case ALTO_SX: case ALTO_DX: z = destra ? ALTO_DX : ALTO_SX; break;
        case BASSO_SX: case BASSO_DX: z = destra ? BASSO_DX : BASSO_SX; break;
        default: break;
    }
    if (z == ora) return;
    affiancaIn(h, z, m, destra ? "Win+Destra" : "Win+Sinistra");
    proponiResto(h, affianca::restoDi(z, m), m);
}

// ---- finestre per lo spazio rimasto (affianca::Proposte, issue #79) ----
// Dopo un affiancamento le caselle libere della stessa disposizione si riempiono una alla volta: il vetro sulla prima
// propone le altre finestre, quella scelta ci va e si passa alla prossima. Il timer 26 lo fa comparire quando
// l'animazione dell'affiancamento e' finita; il 27 controlla che una finestra ridotta, ripristinata, sia nella casella
static affianca::Proposte gProposte;
static std::vector<RECT> gPropResto;            // caselle ancora da riempire, la prima e' quella proposta
static std::vector<HWND> gPropMesse;            // finestre gia' messe in questa disposizione
static HMONITOR gPropMon = nullptr;
static struct { HWND h = nullptr; RECT z{}; double t = 0; } gPropArrivo;
static double gPropDa = 0;                      // ultimo affiancamento chiesto per questa disposizione
// L'utente fa altro con la ridotta appena scelta (Win+freccia, trascinamento) mentre torna: non la si riporta nella
// casella a cose fatte (rilettura della 1.6.3, N2)
static void lasciaArrivo(HWND h) {
    if (h && h == gPropArrivo.h) { KillTimer(gMessaggi, 27); gPropArrivo.h = nullptr; }
}
static void smettiProposte() {
    KillTimer(gMessaggi, 26); gPropResto.clear(); gPropMesse.clear();
    gProposte.chiudi();
}
static void proponiResto(HWND h, std::vector<RECT> resto, HMONITOR m) {
    smettiProposte();
    if (!impostazioni::valori().proponi || resto.empty() || !m) return;
    gPropResto = std::move(resto); gPropMesse = {h}; gPropMon = m; gPropDa = ora();
    SetTimer(gMessaggi, 26, 420, nullptr);
}
static bool vicini(const RECT& a, const RECT& b, LONG q) {
    return std::abs(a.left - b.left) <= q && std::abs(a.top - b.top) <= q && std::abs(a.right - b.right) <= q && std::abs(a.bottom - b.bottom) <= q;
}
// le finestre gia' messe sono ancora li'? Chiusa, ridotta o ingrandita una, la disposizione non c'e' piu'
static bool disposizioneValida() {
    for (HWND h : gPropMesse) if (!IsWindow(h) || IsZoomed(h) || (IsIconic(h) && h != gPropArrivo.h)) return false;
    return !gPropMesse.empty();
}
static void proponiPasso() {
    KillTimer(gMessaggi, 26);
    // Affiancata da ingrandita: resta ingrandita finche' il comando non e' arrivato (copertura della foto, app lenta), e
    // qui sembrava una disposizione disfatta: niente proposte (rilettura della 1.6.3, N1). Si aspetta, con un limite
    if (const HWND u = gPropMesse.empty() ? nullptr : gPropMesse.back(); gAffAttivo && !gPausa && !gInSpostamento && u && IsZoomed(u) &&
        (animDi(u) || ora() - gPropDa < 1.5)) { SetTimer(gMessaggi, 26, 60, nullptr); return; }
    if (!gAffAttivo || gPausa || gInSpostamento || !disposizioneValida()) {
        logf("proposte: niente (affiancamento %d, pausa %d, in spostamento %p, disposizione %d)", (int)gAffAttivo, (int)gPausa, gInSpostamento, (int)disposizioneValida());
        smettiProposte(); return;
    }
    if (gPropArrivo.h && gPropArrivo.h == gPropMesse.back() && IsIconic(gPropArrivo.h)) { SetTimer(gMessaggi, 26, 100, nullptr); return; }   // (sta ancora tornando)
    if (!gPropMesse.empty() && animDi(gPropMesse.back())) { SetTimer(gMessaggi, 26, 60, nullptr); return; }
    // l'utente e' gia' passato ad altro (Alt+Tab, Start, un'app nuova): niente proposte
    if (const HWND f = GetForegroundWindow(); f && std::find(gPropMesse.begin(), gPropMesse.end(), f) == gPropMesse.end()) {
        logf("proposte: in primo piano c'e' %p, niente proposte", f); smettiProposte(); return;
    }
    std::vector<HWND> altre;
    std::vector<std::pair<HWND, RECT>> visibili;
    for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {   // (dalla piu' in alto: la piu' recente)
        if (!IsWindowVisible(h) || !finestraApp(h)) continue;
        DWORD cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl));
        if (cl) { if (gLog) logf("proposte: esclusa %p (nascosta da Windows, %lu)", h, cl); continue; }   // (altro desktop virtuale)
        if (RECT v{}; !IsIconic(h) && SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &v, sizeof(v)))) visibili.push_back({h, v});
        if (std::find(gPropMesse.begin(), gPropMesse.end(), h) != gPropMesse.end()) continue;
        if (const bool bordo = (GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME) != 0; !bordo || !livelloRaggiungibile(h)) {
            if (gLog) logf("proposte: esclusa %p (%s)", h, bordo ? "elevata o non leggibile" : "misura fissa");
            continue;
        }
        altre.push_back(h);
    }
    while (!gPropResto.empty()) {
        const RECT z = gPropResto.front();
        // gia' occupata: la finestra in cima, al centro della casella, e' proprio nella casella
        const POINT c = {(z.left + z.right) / 2, (z.top + z.bottom) / 2};
        const auto su = std::find_if(visibili.begin(), visibili.end(), [&](const auto& f) { return PtInRect(&f.second, c) != FALSE; });
        if (su == visibili.end() || !vicini(su->second, z, 6)) break;
        altre.erase(std::remove(altre.begin(), altre.end(), su->first), altre.end());
        gPropResto.erase(gPropResto.begin());
    }
    if (gPropResto.empty() || altre.empty()) {
        logf("proposte: niente (caselle libere %zu, altre finestre %zu)", gPropResto.size(), altre.size());
        smettiProposte(); return;
    }
    RECT dock{};
    if (gDockOk && IsWindowVisible(gDock.finestraVetro())) GetWindowRect(gDock.finestraVetro(), &dock);
    const bool ok = gProposte.mostra(gPropResto.front(), gPropMon, altre, gDockOk ? gDock.finestraPiuBassa() : nullptr, dock);
    logf("proposte: %zu finestre per la casella %ld,%ld-%ld,%ld (%d)", altre.size(), gPropResto.front().left, gPropResto.front().top,
         gPropResto.front().right, gPropResto.front().bottom, (int)ok);
    if (!ok) smettiProposte();
}
static void propostaScelta(HWND h) {
    if (gPropResto.empty() || !IsWindow(h)) { smettiProposte(); return; }
    const RECT z = gPropResto.front();
    gPropResto.erase(gPropResto.begin()); gPropMesse.push_back(h);
    logf("proposte: scelta %p%s", h, IsIconic(h) ? " (ridotta)" : "");
    if (IsIconic(h)) {
        // ridotta: la posizione normale diventa la casella e la si ripristina, cosi' il genio la porta subito li'.
        // rcNormalPosition e' in coordinate dell'area di lavoro del suo schermo
        WINDOWPLACEMENT wp{}; wp.length = sizeof(wp);
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        if (GetWindowPlacement(h, &wp) && GetMonitorInfoW(gPropMon, &mi)) {
            const auto i = gInfo.find(h);
            const LONG s = std::lround(7 * vetro::dpiMonitor(gPropMon));
            const RECT b = i != gInfo.end() && i->second.bordiOk ? i->second.bordi : RECT{s, 0, s, s};
            const LONG ox = mi.rcWork.left - mi.rcMonitor.left, oy = mi.rcWork.top - mi.rcMonitor.top;
            wp.rcNormalPosition = {z.left - b.left - ox, z.top - b.top - oy, z.right + b.right - ox, z.bottom + b.bottom - oy};
            // (come il ripristino qui sotto: insieme all'app se risponde, accodata se no. Accodata con il ripristino
            // immediato poteva arrivare dopo, e la finestra appena tornata si riduceva di nuovo)
            const bool pronta = risponde(h, 300);
            wp.flags = pronta ? 0 : WPF_ASYNCWINDOWPLACEMENT; wp.showCmd = SW_SHOWMINNOACTIVE;
            SetWindowPlacement(h, &wp);
        }
        // (ripristinaAltrui richiede se l'app risponde, apposta: se si sblocca nel mezzo torna subito, e l'app esegue
        // prima la posizione accodata. Provato 5 su 5; accodando sempre tornava anche due secondi dopo)
        if (ripristinaAltrui(h)) SetForegroundWindow(h);
        gPropArrivo.h = h; gPropArrivo.z = z; gPropArrivo.t = ora();
        SetTimer(gMessaggi, 27, 120, nullptr);
    } else {
        if (!SetForegroundWindow(h)) SwitchToThisWindow(h, TRUE);
        affiancaInRett(h, false, z, "spazio rimasto");
    }
    if (!gPropResto.empty()) { gPropDa = ora(); SetTimer(gMessaggi, 26, 480, nullptr); }
}
// ridotta ripristinata: a posto? (misura minima dell'app, scala di un altro schermo): se no la si affianca come le altre
static void controllaArrivo() {
    const HWND h = gPropArrivo.h;
    if (!h || !IsWindow(h) || ora() - gPropArrivo.t > 3) { KillTimer(gMessaggi, 27); gPropArrivo.h = nullptr; return; }
    if (IsIconic(h) || animDi(h)) return;
    KillTimer(gMessaggi, 27); gPropArrivo.h = nullptr;
    RECT v{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &v, sizeof(v))) || vicini(v, gPropArrivo.z, 2)) return;
    logf("proposte: %p ripristinata a %ld,%ld-%ld,%ld, si porta nella casella", h, v.left, v.top, v.right, v.bottom);
    affiancaInRett(h, false, gPropArrivo.z, "spazio rimasto");
}

// ---- riquadro dei layout (affianca::Riquadro) ----
static bool livelloRaggiungibile(HWND h);
static HWND gIngrH = nullptr;      // finestra col mouse sopra il tasto ingrandisci
static RECT gIngrTasto{};          // il tasto (schermo)
static double gIngrDa = 0;         // da quando il mouse e' fermo li'

// col mouse fermo 0,45 s sul tasto ingrandisci (senza tasti premuti) si apre il riquadro, come in Windows 11. Dal timer
// da 60 ms: costa poco (rettangolo della finestra) finche' il mouse non e' nell'angolo in alto a destra di una finestra
static void controllaTastoIngrandisci() {
    if (!gAffAttivo || gPausa || gAffRiquadro.aperta() || gAffH ||
        ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000)) { gIngrH = nullptr; return; }
    POINT p{};
    if (!GetCursorPos(&p)) { gIngrH = nullptr; return; }   // (richiesta UAC o schermo bloccato, vedi controllaAngolo)
    // cursore fermo e nessuna attesa sul tasto in corso: niente da cambiare (prima WindowFromPoint e le misure della
    // finestra 16 volte al secondo anche a mouse immobile; revisione di Gemini 2.4, 29/11)
    static POINT ultimo{LONG_MIN, LONG_MIN};
    if (!gIngrH && p.x == ultimo.x && p.y == ultimo.y) return;
    ultimo = p;
    const HWND h = GetAncestor(WindowFromPoint(p), GA_ROOT);
    RECT wr;
    if (!h || IsIconic(h) || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_MAXIMIZEBOX) || !GetWindowRect(h, &wr)) { gIngrH = nullptr; return; }
    const double sc = scalaFinestra(h);
    if (p.y > wr.top + (LONG)((IsZoomed(h) ? 8 : 0) + 60 * sc) || p.x < wr.right - (LONG)(260 * sc)) { gIngrH = nullptr; return; }
    if (h == gIngrH && PtInRect(&gIngrTasto, p)) {   // ancora sul tasto: dopo 0,45 s il riquadro
        if (ora() - gIngrDa >= 0.45) {
            gIngrH = nullptr;
            if (finestraApp(h) && livelloRaggiungibile(h)) gAffRiquadro.mostra(h, POINT{(gIngrTasto.left + gIngrTasto.right) / 2, gIngrTasto.bottom}, gIngrTasto, false);
        }
        return;
    }
    // il tasto: rettangolo di DWM (barre classiche) o hit test (barre disegnate dall'app che rispondono HTMAXBUTTON)
    RECT tasto{};
    TITLEBARINFOEX tb{}; tb.cbSize = sizeof(tb);
    DWORD_PTR ok = 0;
    if (SendMessageTimeoutW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb, SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &ok) &&
        tb.rgrect[3].right > tb.rgrect[3].left && !(tb.rgstate[3] & STATE_SYSTEM_INVISIBLE)) tasto = tb.rgrect[3];
    else {
        DWORD_PTR colpo = 0;
        if (SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo) && colpo == HTMAXBUTTON)
            tasto = {p.x - (LONG)(23 * sc), wr.top, p.x + (LONG)(23 * sc), p.y + (LONG)(14 * sc)};
    }
    if (!PtInRect(&tasto, p)) { gIngrH = nullptr; return; }
    gIngrH = h; gIngrTasto = tasto; gIngrDa = ora();
}

// Win+Z: il riquadro per la finestra in primo piano, sotto il suo tasto ingrandisci (o in alto a destra)
static void riquadroDaTastiera(HWND h) {
    if (!IsWindow(h) || gAffRiquadro.aperta()) return;
    RECT wr; if (!GetWindowRect(h, &wr)) return;
    const double sc = scalaFinestra(h);
    RECT tasto = {wr.right - (LONG)(140 * sc), wr.top, wr.right - (LONG)(92 * sc), wr.top + (LONG)(32 * sc)};
    TITLEBARINFOEX tb{}; tb.cbSize = sizeof(tb);
    DWORD_PTR ok = 0;
    if (SendMessageTimeoutW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb, SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &ok) &&
        tb.rgrect[3].right > tb.rgrect[3].left && !(tb.rgstate[3] & STATE_SYSTEM_INVISIBLE)) tasto = tb.rgrect[3];
    gAffRiquadro.mostra(h, POINT{(tasto.left + tasto.right) / 2, tasto.bottom}, tasto, true);
}

// acceso o spento (impostazione, pausa): lo Snap di Windows fa il contrario
static void aggiornaAffiancamento() {
    const bool vuole = impostazioni::valori().affianca && !gPausa;
    if (vuole == gAffAttivo) return;
    // acceso solo se lo Snap di Windows e' davvero spento: con tutti e due attivi reagirebbero allo stesso
    // trascinamento (R20261121-001054-S15). Non riuscito: si riprova alla prossima applicazione delle impostazioni
    if (vuole) { gAffAttivo = affianca::spegniSnap(); if (gAffAttivo) gAffAnteprima.prepara(); return; }
    gAffAttivo = false;
    { affianca::rimettiSnap(); gAffAnteprima.subito(); gAffRiquadro.chiudi(); smettiProposte(); KillTimer(gMessaggi, 27); gPropArrivo.h = nullptr; gAffH = nullptr; gAffSuCasella = false; KillTimer(gMessaggi, 24); }
}

static void suFineSpostamento(HWND h) {
    if (h == gGelatinaRiprova) gGelatinaRiprova = nullptr;
    if (h == gDaIngrandita) gDaIngrandita = nullptr;
    if (h == gInSpostamento) gInSpostamento = nullptr;
    if (Gelatina* g = gelatinaDi(h)) {
        g->lasciata = true;
        if (g->fase == 0) { g->fase = 1; g->tFase = ora(); }
        if (g->nascosta) alfaFinestra(h, ALFA_INVISIBILE);   // (di solito l'ha gia' fatto il gancio; con Esc no)
    }
}

static void liberaGelatina(Gelatina& g) {
    if (g.nascosta && IsWindow(g.hwnd)) rendiVisibileFinestra(g.hwnd);
    fermaViva(g); g.viva.libera();
    g.foto.libera();
}

// Prova (solo con --log). --prova-gelatina-uno: la finestra vera resta ad alfa 1 anche mentre la si trascina, com'era prima
static bool gProvaGelUno = false;

// La misura e' cambiata davvero? Letta mentre la finestra si sposta, GetWindowRect ogni tanto da' 1-4 pixel in piu' o in
// meno per un istante (angoli di due momenti diversi), e la gelatina si spegneva a meta' trascinamento (3 volte su 18 col
// mouse a 1000 movimenti al secondo). Si crede solo a una differenza che resta per piu' letture di fila
static bool misuraDiversa(int dw, int dh, int& volte) {
    const int d = std::max(std::abs(dw), std::abs(dh));
    if (!d) { volte = 0; return false; }
    return ++volte >= (d > SCARTO_MISURA ? 2 : 6);
}
static void passoGelatine(double t, std::vector<genio::Elemento>& elementi) {
    for (auto it = gGelatine.begin(); it != gGelatine.end();) {
        Gelatina& g = *it;
        bool finita = !IsWindow(g.hwnd) || IsIconic(g.hwnd);
        const RECT v = finita ? g.inizio : rettGelatina(g);
        const double w = v.right - v.left, hh = v.bottom - v.top;
        const double dt = std::clamp(t - g.tUltimo, 1.0 / 240, 1.0 / 30);
        g.tUltimo = t;

        if (!finita && g.fase == -1) {
            RECT f; GetWindowRect(g.hwnd, &f);
            // la finestra cambia dimensione: e' un ridimensionamento, niente gelatina
            if (misuraDiversa((f.right - f.left) - (g.inizioFin.right - g.inizioFin.left), (f.bottom - f.top) - (g.inizioFin.bottom - g.inizioFin.top), g.diverse)) {
                finita = true; logf("gelatina: ridimensionamento %p", g.hwnd);
            }
            else if (g.diverse) {}   // (da confermare: intanto non parte)
            else if (f.left != g.inizioFin.left || f.top != g.inizioFin.top) { g.fase = 0; logf("gelatina in movimento %p", g.hwnd); }
            else if (g.lasciata) finita = true;   // solo un clic sulla barra del titolo
        }
        if (!finita && g.fase >= 0) {
            // cambiata di misura gia' in movimento (bordi interni delle app senza cornice come Discord, Snap ai lati dello
            // schermo, passaggio a uno schermo con un'altra scala, ripresa dal bordo interno): la foto si stirerebbe e si
            // ripiegherebbe. Torna subito la finestra vera, che Windows ridimensiona col suo contenuto
            RECT f;
            if (GetWindowRect(g.hwnd, &f) && misuraDiversa((f.right - f.left) - (g.inizioFin.right - g.inizioFin.left), (f.bottom - f.top) - (g.inizioFin.bottom - g.inizioFin.top), g.diverse)) {
                finita = true; logf("gelatina: cambiata di misura in movimento %p, torna la finestra vera", g.hwnd);
            }
        }
        if (!finita && g.fase >= 0) {
            // ombra: si solleva in 0,2 s mentre la si tiene, si riposa in 0,2 s quando la si lascia
            g.alza = std::clamp(g.alza + (g.fase == 0 ? dt : -dt) / ALZA_OMBRA, 0.0, 1.0);
            // molle: ogni vertice insegue il suo posto sulla finestra vera; vicino al punto afferrato la molla e'
            // rigida (e quel punto resta incollato al mouse), lontano e' morbida e oscilla
            const double diag = std::hypot(w, hh);
            // (molle uguali a ogni misura di finestra: renderle piu' rigide per le finestre grandi, per gli schermi
            // larghi, cambiava la gelatina di quasi tutte le finestre sugli schermi da 1440p e l'utente non la voleva
            // cosi'. Si adattano solo alla scala: al 100% e' identica a prima)
            const double sc = scalaFinestra(g.hwnd);
            const double maxDist = 80 * sc;   // deformazione massima (80 punti)
            const int passi = 4; const double h2 = dt / passi;
            bool ferma = true;
            for (int r = 0; r < GEL_R; r++) for (int c = 0; c < GEL_C; c++) {
                const int k = r * GEL_C + c;
                const double u = (double)c / (GEL_C - 1), vv = (double)r / (GEL_R - 1);
                const double ox = v.left + u * w, oy = v.top + vv * hh;
                const double d = std::hypot((u - g.u0) * w, (vv - g.v0) * hh) / std::max(1.0, diag);
                const double rig = 300 + 1500 * std::exp(-(d * d) / (0.35 * 0.35));
                const double sm = 2 * std::sqrt(rig) * 0.50;
                for (int s = 0; s < passi; s++) {
                    g.vx[k] += (rig * (ox - g.x[k]) - sm * g.vx[k]) * h2; g.x[k] += g.vx[k] * h2;
                    g.vy[k] += (rig * (oy - g.y[k]) - sm * g.vy[k]) * h2; g.y[k] += g.vy[k] * h2;
                }
                // il punto afferrato e il suo intorno restano esattamente sotto il mouse
                const double colla = std::exp(-(d * d) / (0.06 * 0.06));
                g.x[k] += (ox - g.x[k]) * colla; g.y[k] += (oy - g.y[k]) * colla;
                // mai oltre maxDist dal posto giusto, anche lanciandola velocissima
                const double dx = g.x[k] - ox, dy = g.y[k] - oy, dist = std::hypot(dx, dy);
                if (dist > maxDist) { g.x[k] = ox + dx * maxDist / dist; g.y[k] = oy + dy * maxDist / dist; }
                if (dist > 0.6 * sc || std::hypot(g.vx[k], g.vy[k]) > 10 * sc) ferma = false;
            }
            if (g.fase == 1 && ((ferma && g.alza <= 0) || t - g.tFase > 2.5)) {
                for (int k = 0; k < GEL_C * GEL_R; k++) {
                    g.x[k] = v.left + w * (k % GEL_C) / (GEL_C - 1); g.y[k] = v.top + hh * (k / GEL_C) / (GEL_R - 1);
                    g.vx[k] = g.vy[k] = 0;
                }
                g.fase = 2; g.tFase = t;
                fermaViva(g);   // ricompare la finestra vera: per la dissolvenza basta l'ultima immagine
            }
        }
        double alfaFoto = 1.0, alfaOmbra = g.fase >= 2 ? 0.0 : 1.0;
        if (!finita && g.fase == 2) {
            // ferma: la finestra vera (con la sua ombra) ricompare sotto la foto, poi la foto sfuma. La nostra ombra
            // sfuma mentre torna quella vera, cosi' non c'e' un attimo senza
            const double k = morbido((t - g.tFase) / RAMPA_FINESTRA);
            alfaOmbra = 1.0 - k;
            if (g.nascosta) alfaFinestra(g.hwnd, (BYTE)std::max<long>(ALFA_INVISIBILE, std::lround(k * 255)));   // (mai 0: R20261114-022427-S7)
            if (k >= 1.0) { g.fase = 3; g.tFase = t; }
        } else if (!finita && g.fase == 3) {
            // (la tavola e' molto diversa dalla finestra: sfuma in 0,25 s, che si veda la finestra riempirsi; la foto
            // quasi uguale in 0,1 s)
            const double k = morbido((t - g.tFase) / (g.vuoto > 0 ? 0.25 : DISSOLVENZA_MINI * 2));
            alfaFoto = 1.0 - k;
            if (k >= 1.0) { g.fase = 4; g.tFase = t; }
        } else if (!finita && g.fase == 4) {
            // la finestra resta pronta (trasparente al 100%, quindi uguale) ancora un secondo: se la si riafferra
            // subito la gelatina riparte con la stessa foto
            alfaFoto = 0;
            if (t - g.tFase >= 1.0) finita = true;
        }

        if (finita) { logf("gelatina finita %p", g.hwnd); liberaGelatina(g); it = gGelatine.erase(it); continue; }
        if (g.fase >= 0 && g.fase <= 3) {
            // la finestra vera sparisce solo quando la foto e' gia' a schermo da un paio di fotogrammi (niente lampi)
            if (g.rinascondi && ++g.fotogrammi > 2) {
                g.rinascondi = false;
                alfaFinestra(g.hwnd, ALFA_INVISIBILE);
            }
            if (!g.nascosta && ++g.fotogrammi > 2) {
                if (rendiLayered(g.hwnd, ALFA_INVISIBILE)) g.nascosta = true;
                else { logf("gelatina: finestra non nascondibile %p", g.hwnd); liberaGelatina(g); it = gGelatine.erase(it); continue; }
            }
            if (g.fase == 0 && g.nascosta && !g.rinascondi && !g.presa) { g.presa = true; if (!gProvaGelUno) invisibileInPresa(g.hwnd); }
            // griglia della foto e, sotto, quella dell'ombra: un anello in piu' attorno, 80 px fuori (la sfumatura e'
            // lunga; lo spostamento verso il basso lo fa lo shader)
            g.maglia.resize(GEL_C * GEL_R);
            for (int k = 0; k < GEL_C * GEL_R; k++)
                g.maglia[k] = {(float)g.x[k], (float)g.y[k], (float)(k % GEL_C) / (GEL_C - 1), (float)(k / GEL_C) / (GEL_R - 1)};
            const int OC = GEL_C + 2, OR = GEL_R + 2;
            const double fw = g.foto.w, fh = g.foto.h, M = 80 * scalaFinestra(g.hwnd);
            g.ombra.resize(OC * OR);
            for (int r = 0; r < OR; r++) for (int c = 0; c < OC; c++) {
                const int ci = std::clamp(c - 1, 0, GEL_C - 1), ri = std::clamp(r - 1, 0, GEL_R - 1), k = ri * GEL_C + ci;
                const double sx = c == 0 ? -1 : (c == OC - 1 ? 1 : 0), sy = r == 0 ? -1 : (r == OR - 1 ? 1 : 0);
                const double u = (double)ci / (GEL_C - 1) + sx * M / fw, vv = (double)ri / (GEL_R - 1) + sy * M / fh;
                g.ombra[r * OC + c] = {(float)(g.x[k] + sx * M), (float)(g.y[k] + sy * M), (float)u, (float)vv};
            }
            // "Finestre dal vivo" spento a gelatina in corso: si torna alla foto (poi la tavola). Prima restava l'ultima
            // immagine viva, ferma, e la tavola non partiva (R20261204-220029-S3)
            if (!impostazioni::valori().diretta && (g.cattura || g.vivaPronta)) {
                logf("gelatina %p: finestre dal vivo spente a gelatina in corso, torna la foto", g.hwnd);
                fermaViva(g); g.vivaPronta = false; g.viva.libera();
            }
            if (g.fase <= 1) aggiornaViva(g);   // trascinata o in assestamento: la finestra com'e' adesso
            const genio::Immagine* img = g.vivaPronta ? &g.viva : &g.foto;
            // senza contenuto vivo la foto sfuma nella tavola in 0,2 s dall'inizio del movimento
            // (con la diretta accesa ma non disponibile, finestre protette o a misura fissa, resta la foto come prima)
            // (solo in movimento, fasi 0-1: in fase 2-3 la durata della dissolvenza finale dipende da vuoto, e farlo
            // salire a meta' la cambiava facendo risalire l'opacita', R20261204-222117-S1)
            if (!impostazioni::valori().diretta && !g.vivaPronta && g.fase <= 1) g.vuoto = std::min(1.0, g.vuoto + dt / 0.2);
            if (alfaFoto > 0) {
                genio::Elemento o{img, v, v, 0, alfaFoto * alfaOmbra};   // l'ombra vera torna con la finestra
                o.maglia = g.ombra.data(); o.colonne = OC; o.righe = OR; o.ombra = true; o.alza = morbido(g.alza);
                o.raggio = raggioDi(g.hwnd);
                elementi.push_back(o);
                genio::Elemento e{img, v, v, 0, alfaFoto};
                e.maglia = g.maglia.data(); e.colonne = GEL_C; e.righe = GEL_R; e.raggio = o.raggio; e.bordo = true;
                if (g.vuoto > 0) {
                    e.vuoto = morbido(g.vuoto);
                    if (img->tinta[0] >= 0) std::copy(img->tinta, img->tinta + 3, e.tinta);
                    else { const float c = vetro::temaScuro() ? 0.13f : 0.95f; e.tinta[0] = e.tinta[1] = e.tinta[2] = c; }   // (colore non letto: quello del tema)
                    // logo: un sesto del lato corto, fra 40 e 120 punti dello schermo della finestra (mai oltre meta'
                    // del lato corto, nelle finestre piccolissime)
                    const double s = scalaFinestra(g.hwnd), corto = std::min<double>(g.foto.w, g.foto.h);
                    e.logo = std::min(std::clamp(corto / 6.0, 40 * s, 120 * s), corto * 0.5);
                }
                elementi.push_back(e);
            }
        }
        ++it;
    }
}

// ---------------------------------------------------------------------------------------------
// Apertura: una finestra appena comparsa resta trasparente finche' l'app non l'ha disegnata (la foto non e' piu'
// nera). Poi, se e' la prima finestra di un'app lanciata dal dock, esce dalla sua icona col genio, come un
// ripristino; se e' stata aperta in un altro modo (Start, ricerca, collegamenti, un'altra app) cresce dal centro.

struct Apertura {
    HWND hwnd; RECT icona; double t0; bool dalDock;
    double prova = -1;                 // ultima foto tentata
    stampa::Lavoro* lavoro = nullptr;  // foto in corso nel thread (l'app appena partita puo' rispondere tardi)
    RECT wr{};                         // rettangolo della finestra quando e' partita la foto
};
static std::vector<Apertura> gAperture;

static bool aperturaDi(HWND h) {
    for (auto& a : gAperture) if (a.hwnd == h) return true;
    return false;
}

// Finestre comparse ancora nascoste da DWM (le app di Windows come Impostazioni: la cornice compare "velata" e si
// svela quando il contenuto e' pronto): l'apertura si anima allo svelamento. Svelamenti di finestre non appena
// comparse (cambio di desktop virtuale) non contano
static std::unordered_map<HWND, double> gNateVelate;

// Finestre rese trasparenti appena create, in attesa di comparire. All'evento di comparsa sarebbe tardi: arriva
// qualche millisecondo dopo, quando DWM l'ha gia' mostrata (un lampo della finestra vuota) o ha gia' avviato la
// sua dissolvenza (la finestra vera si vedrebbe sotto la crescita).
// Lo stile layered lo cambia un thread: il cambio aspetta che l'app risponda, e un'app appena creata e' spesso
// ancora occupata ad avviarsi (Mappa caratteri: 400 ms con FluidWin fermo). Finche' il thread non ha finito
// ("in corso") la finestra non si tocca: chi vuole rimostrarla lo segna e lo fa la risposta del thread.
// Se l'app mostra la finestra prima di rispondere al thread (Paint: 256 ms), la finestra si vedrebbe per un attimo:
// alla creazione, quando non si vede ancora, si fotografa lo schermo dove comparira' ("copertura"), e finche' il
// thread non ha finito la si disegna sopra di lei (l'overlay sta sopra). La copertura esiste solo in quell'attesa.
static const UINT WM_NATA_NASCOSTA = WM_APP + 12;   // wParam finestra, lParam 1 se resa trasparente
struct Attesa { double t; bool pronta = false; bool annulla = false; genio::Immagine copertura{}; RECT rc{}; };
static std::unordered_map<HWND, Attesa> gInAttesa;

// Moonlight usa una finestra Qt Quick: rendendola layered durante la creazione il suo thread UI puo' restare
// occupato anche dopo aver ripristinato lo stile. La crescita usa invece due immagini nell'overlay di FluidWin.
struct SfondoApertura {
    double t = ora();
    RECT monitor{};
    genio::Immagine foto;
    ~SfondoApertura() { foto.libera(); }
};
struct AperturaComposta {
    double apparsa = -1, inizio = -1;
    RECT finestra{};
    std::shared_ptr<SfondoApertura> sfondo;
    std::shared_ptr<viva::Cattura> cattura;
    genio::Immagine foto;
    genio::Vertice ritaglio[4]{};
    ~AperturaComposta() { foto.libera(); }
};
static std::unordered_map<HWND, AperturaComposta> gApertureComposte;
static std::weak_ptr<SfondoApertura> gSfondoApertura;

static bool apertureComposteAttive() {
    return std::any_of(gApertureComposte.begin(), gApertureComposte.end(), [](const auto& p) { return p.second.apparsa >= 0; });
}

static void segnaAperturaComposta(HWND h) {
    auto it = gApertureComposte.find(h);
    if (it == gApertureComposte.end() || it->second.apparsa >= 0) return;
    const double t = ora();
    if (t - it->second.sfondo->t > 3.0) { gApertureComposte.erase(it); return; }
    it->second.apparsa = t;
    logf("apertura composta %p: finestra mostrata", h);
}

static bool aperturaComposta(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return pid && nomeProcesso(pid) == L"moonlight.exe";
}

// foto dello schermo in r (quello che c'e' dietro una finestra che sta per comparire)
static bool fotoSchermo(const RECT& r, genio::Immagine& out) {
    const int w = r.right - r.left, hh = r.bottom - r.top;
    if (w <= 0 || hh <= 0 || (long long)w * hh > 16000000) return false;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -hh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC scr = GetDC(nullptr), mem = CreateCompatibleDC(scr);
    HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (dib && bits && mem) {
        HGDIOBJ vecchio = SelectObject(mem, dib);
        // (il grosso del tempo e' qui: BitBlt aspetta che DWM restituisca lo schermo, 3,5-15 ms anche per una finestra
        // piccola, misura del 29/11; caricare la foto ne costa 0,2-1,7)
        if (BitBlt(mem, 0, 0, w, hh, scr, r.left, r.top, SRCCOPY)) {
            GdiFlush();
            auto rit = gGenio.ritocco; gGenio.ritocco = nullptr;   // (niente capsula: e' lo sfondo)
            ok = gGenio.carica(nullptr, r, r, (const UINT*)bits, out, false);   // (si disegna a misura piena: niente mipmap)
            gGenio.ritocco = rit;
        }
        SelectObject(mem, vecchio);
    }
    if (dib) DeleteObject(dib);
    if (mem) DeleteDC(mem);
    ReleaseDC(nullptr, scr);
    return ok;
}

static void preparaAperturaComposta(HWND h) {
    if (gApertureComposte.count(h)) return;
    // (la sua immagine viene solo dalla cattura: con "Finestre dal vivo" spento compare senza animazione, B2)
    if (!impostazioni::valori().diretta) { logf("apertura composta %p: finestre dal vivo spente, niente animazione", h); return; }
    if (IsWindowVisible(h)) { logf("apertura composta %p: gia' visibile alla creazione", h); return; }
    MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    auto sfondo = gSfondoApertura.lock();
    if (!sfondo || ora() - sfondo->t > 0.5 || !EqualRect(&sfondo->monitor, &monitor.rcMonitor)) {
        sfondo = std::make_shared<SfondoApertura>();
        sfondo->monitor = monitor.rcMonitor;
        if (!fotoSchermo(sfondo->monitor, sfondo->foto)) return;
        gSfondoApertura = sfondo;
    }
    gApertureComposte.try_emplace(h).first->second.sfondo = std::move(sfondo);
    logf("apertura composta %p: sfondo pronto", h);
}

static genio::Elemento elementoCrescita(const genio::Immagine& foto, HWND h, const RECT& area, double x) {
    const double scala = SCALA_CRESCITA + (1.0 - SCALA_CRESCITA) * (1.0 - std::exp(-7.0 * x) * std::cos(5.4 * x));
    const double cx = (area.left + area.right) / 2.0, cy = (area.top + area.bottom) / 2.0;
    const double w = (area.right - area.left) * scala / 2.0, altezza = (area.bottom - area.top) * scala / 2.0;
    const RECT r = x >= 1.0 ? area : RECT{(LONG)std::lround(cx - w), (LONG)std::lround(cy - altezza), (LONG)std::lround(cx + w), (LONG)std::lround(cy + altezza)};
    genio::Elemento e{&foto, r, r, 0.0, morbido(x / 0.4)};
    e.raggio = raggioDi(h) * scala;
    return e;
}

static void passoApertureComposte(double t, std::vector<genio::Elemento>& elementi) {
    for (auto it = gApertureComposte.begin(); it != gApertureComposte.end();) {
        const HWND h = it->first;
        auto& a = it->second;
        if (a.apparsa < 0) { ++it; continue; }
        InfoFinestra i;
        RECT area{};
        const RECT& monitor = a.sfondo->monitor;
        if (!impostazioni::valori().apertura || !impostazioni::valori().diretta || !IsWindow(h)) {
            it = gApertureComposte.erase(it); continue;
        }
        // Si anima la parte sul monitor: una finestra puo' sporgere di qualche pixel al primo avvio.
        const bool pronta = IsWindowVisible(h) && leggiRettangoli(h, i) && IntersectRect(&area, &i.visibile, &monitor);
        if (a.inizio < 0) {
            if (t - a.apparsa > 0.75 || (a.cattura && a.cattura->statoAvvio() < 0)) {
                logf("apertura composta %p: foto non pronta", h); it = gApertureComposte.erase(it); continue;
            }
            if (!pronta || GetForegroundWindow() != h) { ++it; continue; }
            if (!a.cattura) {
                a.cattura = std::make_shared<viva::Cattura>();
                viva::avviaInSottofondo(a.cattura, gGenio.dispositivo(), h);
            }
            if (!a.cattura->attiva()) { ++it; continue; }
            const RECT sorgente{area.left - i.visibile.left, area.top - i.visibile.top, area.right - i.visibile.left, area.bottom - i.visibile.top};
            if (sorgente.right > a.cattura->larghezza() || sorgente.bottom > a.cattura->altezza()) { ++it; continue; }
            const int w = area.right - area.left, altezzaFoto = area.bottom - area.top;
            if ((!a.foto.tex || a.foto.w != w || a.foto.h != altezzaFoto) && !gGenio.creaImmagine(w, altezzaFoto, a.foto)) { ++it; continue; }
            int larghezza = 0, altezza = 0;
            if (!a.cattura->copia(gGenio.contesto(), a.foto.tex, 0, 0, sorgente, &larghezza, &altezza) || sorgente.right > larghezza || sorgente.bottom > altezza) { ++it; continue; }
            gGenio.rifaiMips(a.foto); a.foto.versione++;
            a.cattura.reset();
            a.finestra = area;
            a.inizio = t;
            const float u0 = (float)(area.left - monitor.left) / a.sfondo->foto.w, u1 = (float)(area.right - monitor.left) / a.sfondo->foto.w;
            const float v0 = (float)(area.top - monitor.top) / a.sfondo->foto.h, v1 = (float)(area.bottom - monitor.top) / a.sfondo->foto.h;
            a.ritaglio[0] = {(float)area.left, (float)area.top, u0, v0};
            a.ritaglio[1] = {(float)area.right, (float)area.top, u1, v0};
            a.ritaglio[2] = {(float)area.left, (float)area.bottom, u0, v1};
            a.ritaglio[3] = {(float)area.right, (float)area.bottom, u1, v1};
            logf("apertura composta %p: animazione avviata", h);
        }
        const double x = (t - a.inizio) / DURATA_CRESCITA;
        if (x >= 1.0 || !pronta || GetForegroundWindow() != h || !EqualRect(&area, &a.finestra)) {
            it = gApertureComposte.erase(it); continue;
        }
        genio::Elemento sfondo{&a.sfondo->foto, area, area, 0.0, 1.0};
        sfondo.maglia = a.ritaglio; sfondo.colonne = sfondo.righe = 2; sfondo.raggio = 0;
        elementi.push_back(sfondo);
        elementi.push_back(elementoCrescita(a.foto, h, area, x));
        ++it;
    }
}

// coperture da disegnare adesso: thread ancora in corso, finestra gia' visibile e ancora dove era alla creazione
// (se l'app l'ha spostata, la foto dello sfondo starebbe nel posto sbagliato: meglio niente)
static bool coperturaServe(HWND h, const Attesa& a) {
    if (a.pronta || !a.copertura.srv || !IsWindowVisible(h)) return false;
    RECT wr; return GetWindowRect(h, &wr) && EqualRect(&wr, &a.rc);
}
static bool copertureAttive() {
    for (const auto& [h, a] : gInAttesa) if (coperturaServe(h, a)) return true;
    return false;
}
static void elementiCoperture(std::vector<genio::Elemento>& el) {
    for (auto& [h, a] : gInAttesa) {
        if (!coperturaServe(h, a)) continue;
        genio::Elemento e{&a.copertura, a.rc, a.rc, 0.0, 1.0};
        e.raggio = 0;   // rettangolo pieno: e' lo sfondo
        el.push_back(e);
    }
}
static std::atomic<LONG> gNascondendo{0};   // thread ancora in corso (all'uscita si aspettano un poco)

static DWORD WINAPI nascondiNata(LPVOID p) {
    const HWND h = (HWND)p;
    BOOL ok = FALSE;
    // l'app ha 3 s per rispondere (si puo' star ancora avviando); una finestra che non legge mai i messaggi (vedi
    // risponde) non si tocca: SetWindowLongPtr la aspetterebbe per sempre, tenendo occupato il thread
    // (solo se ha ancora il segno messo da suCreata: un HWND riusato da una finestra nuova non ce l'ha, FW-AUDIT-007)
    // Lo stile si rilegge dopo l'attesa: l'app puo' averne aggiunti intanto, e la copia di prima li cancellava
    // (R20261121-001054-S9); se nel frattempo e' diventata layered da sola non si tocca
    const bool pronta = !(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) && GetPropW(h, PROP_NASCOSTA) && risponde(h, 3000) && GetPropW(h, PROP_NASCOSTA);
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (pronta && !(ex & WS_EX_LAYERED)) {
        SetWindowLongPtrW(h, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        ok = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) && SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA);
        if (!ok && IsWindow(h)) SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        // Il segno puo' essere stato tolto dal thread principale tra il controllo qui sopra e il cambio di stile
        // (rendiVisibileFinestra, che con la finestra non ancora layered non poteva renderla opaca): nessuno la
        // rimetterebbe visibile. La disfa questo thread, che l'ha appena cambiata (R20261113-010114-S1). Non lo fa il
        // completamento sul thread principale: dopo il PostMessage l'HWND potrebbe essere di un'altra finestra
        // (R20261113-011618-S1)
        if (ok && !GetPropW(h, PROP_NASCOSTA)) {
            SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);
            SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) & ~WS_EX_LAYERED);
            ok = FALSE;
        }
    }
    PostMessageW(gMessaggi, WM_NATA_NASCOSTA, (WPARAM)h, ok);
    gNascondendo--;
    return 0;
}

// Finestre di cui si e' gia' vista la comparsa. Aprendo una cartella con "explorer.exe <cartella>" puo' arrivare prima
// EVENT_OBJECT_SHOW e circa 350 ms dopo EVENT_OBJECT_CREATE (PC con due schede AMD, 8 volte su 8): resa trasparente alla
// creazione, la finestra aspettava una comparsa gia' passata e restava invisibile per 6-7 s
static std::unordered_set<HWND> gComparse;
static void segnaComparsa(HWND h) {
    if (GetAncestor(h, GA_ROOT) != h) return;
    if (gComparse.size() > 512) std::erase_if(gComparse, [](HWND x) { return !IsWindow(x); });
    gComparse.insert(h);
}

// Finestre dei giochi: preparano la scheda video sulla finestra stessa, e lo stile non si cambia sotto di loro. Compaiono
// senza animazione
static bool finestraDiGioco(HWND h) {
    wchar_t c[64] = L"";
    GetClassNameW(h, c, 64);
    if (!classeFinestraGioco(c)) return false;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    return pid && nomeProcesso(pid) != L"steamwebhelper.exe";   // (Steam disegna le sue finestre con la libreria dei giochi, SDL)
}
// Senza i comandi della finestra ne' i bordi da ridimensionare: una schermata di caricamento o una finestra di servizio
static bool senzaComandi(HWND h) { return !(GetWindowLongPtrW(h, GWL_STYLE) & (WS_SYSMENU | WS_THICKFRAME)); }

// Alla nascita si rende trasparente solo una vera finestra principale. Una schermata di caricamento con la barra del
// titolo che poi si disegna con UpdateLayeredWindow, trovando la trasparenza gia' messa da FluidWin, riceve l'errore 87 e
// resta invisibile (finto_splash: 4 casi su 5 con la 1.6.3). After Effects all'avvio crea finestre di servizio mai
// mostrate (NVOpenGLPbuffer, OpenColorIO: solo WS_CAPTION, o 136x39), e la 1.6.3 cambiava lo stile anche a quelle
static std::unordered_set<HWND> gPiccole;   // nate piccole, da riguardare se crescono prima di comparire
static bool piccolaAllaNascita(HWND h) { RECT r{}; return !GetWindowRect(h, &r) || r.right - r.left < 200 || r.bottom - r.top < 120; }
static bool daNascondereAllaNascita(HWND h) {
    if (senzaComandi(h) || (GetWindowLongPtrW(h, GWL_STYLE) & WS_DISABLED) || finestraDiGioco(h)) return false;
    if (!piccolaAllaNascita(h)) return true;
    // piccola ma con i bordi: puo' essere la finestra vera di un'app che la crea a misura zero e la ingrandisce prima di
    // mostrarla (Java): si riguarda appena cresce (EVENT_OBJECT_LOCATIONCHANGE), finche' non compare
    if (GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME) {
        if (gPiccole.size() > 256) std::erase_if(gPiccole, [](HWND x) { return !IsWindow(x); });
        gPiccole.insert(h);
    }
    // le app dello Store: la loro cornice la crea Windows a misura zero (136x39 con la barra) e la ingrandisce prima di
    // mostrarla. Scartata per la misura, la Calcolatrice si apriva senza animazione
    wchar_t c[64] = L"";
    return GetClassNameW(h, c, 64) && !wcscmp(c, L"ApplicationFrameWindow");
}

static void suCreata(HWND h) {
    if (gPausa || !gGenioOk || !gMovimento || !impostazioni::valori().apertura || !finestraApp(h)) return;
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) return;   // scheda staccata trascinando (browser): niente animazione
    if (gComparse.count(h) && IsWindowVisible(h)) { logf("finestra nata %p: gia' comparsa, si lascia com'e'", h); return; }
    if (aperturaComposta(h)) { preparaAperturaComposta(h); return; }
    // (layered di suo: alla creazione non si tocca, ci si pensa alla comparsa)
    if (gInAttesa.count(h) || GetPropW(h, PROP_NASCOSTA) || (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED)) return;
    if (!daNascondereAllaNascita(h)) {
        if (gLog) { wchar_t c[64] = L""; GetClassNameW(h, c, 64); logf("finestra nata %p (%ls): gioco, caricamento o servizio, non si tocca", h, c); }
        return;
    }
    spegniTransizioniNative(h);
    SetPropW(h, PROP_NASCOSTA, (HANDLE)1);   // prima del thread: se FluidWin si chiudesse male, il guardiano la rimette a posto
    gNascondendo++;
    // nel pool di thread (vedi pool.h): "lungo" perche' aspetta l'app, che puo' essere ancora occupata ad avviarsi
    if (!pool::lancia(nascondiNata, h, THREAD_PRIORITY_NORMAL, true)) {
        gNascondendo--; RemovePropW(h, PROP_NASCOSTA); riaccendiTransizioniNative(h); return;
    }
    Attesa& a = gInAttesa[h] = {ora()};
    // Foto dello sfondo subito, senza aspettare il thread (un'attesa di pochi ms ne dura 15: la risoluzione dei timer
    // di Windows, e intanto la finestra compariva). Se il thread finisce prima, la copertura non si disegna mai.
    // (anche se risulta gia' visibile: DWM la mostra solo a un fotogramma successivo, la foto ha ancora lo sfondo)
    // DWM sotto sforzo (un'app pesante che apre molte finestre insieme): la foto dello schermo aspetta e ferma il thread
    // principale, fino a 624 ms sul portatile dell'utente. Dopo una foto oltre i 100 ms, per 2 s le finestre nuove
    // nascono senza copertura (al peggio la finestra si vede un attimo prima della sua animazione) invece di fermare
    // FluidWin una dopo l'altra
    static double coperturaSospesaFino = 0;
    if (ora() < coperturaSospesaFino) {
        logf("finestra nata %p: copertura saltata (schermo lento)", h);
    } else if (GetWindowRect(h, &a.rc)) {
        const double t1 = ora();
        const bool visibile = IsWindowVisible(h);
        if (!fotoSchermo(a.rc, a.copertura)) a.copertura.libera();
        const double durata = ora() - t1;
        logf("finestra nata %p: copertura %s in %.1f ms%s", h, a.copertura.srv ? "pronta" : "non riuscita",
             durata * 1000, visibile ? " (gia' visibile)" : "");
        if (durata > 0.100) { coperturaSospesaFino = ora() + 2.0; logf("coperture sospese per 2 s (foto in %.0f ms)", durata * 1000); }
    }
}

// risposta del thread
static void nataNascosta(HWND h, bool ok) {
    auto it = gInAttesa.find(h);
    if (it != gInAttesa.end()) it->second.copertura.libera();   // (serve solo mentre il thread lavora)
    if (!ok) {   // non e' diventata trasparente (o non c'e' piu'): resta com'e'
        if (IsWindow(h)) RemovePropW(h, PROP_NASCOSTA);
        if (it != gInAttesa.end()) gInAttesa.erase(it);
        return;
    }
    // senza piu' il segno (tolto dopo che il thread l'ha controllato, e chi l'ha tolto l'ha rimessa visibile; oppure
    // HWND gia' di un'altra finestra): non si tocca, ci si dimentica dell'attesa (R20261113-011618-S1)
    if (!GetPropW(h, PROP_NASCOSTA)) {
        logf("finestra nata %p: senza segno al completamento, lasciata com'e'", h);
        if (it != gInAttesa.end()) gInAttesa.erase(it);
        return;
    }
    gNascoste.insert(h);
    segnaCambioStile(h);
    if (it == gInAttesa.end() || it->second.annulla) {   // nel frattempo si e' rinunciato all'animazione
        if (it != gInAttesa.end()) gInAttesa.erase(it);
        if (IsWindow(h) && !animDi(h) && !aperturaDi(h) && !gelatinaDi(h)) rendiVisibileFinestra(h);
        return;
    }
    if (aperturaDi(h)) gInAttesa.erase(it);   // gia' comparsa: ora e' dell'apertura
    else it->second.pronta = true;
}

static bool inCorsoDiNascondere(HWND h) { auto it = gInAttesa.find(h); return it != gInAttesa.end() && !it->second.pronta; }

// rimette visibile una finestra; se il thread la sta ancora rendendo trasparente, lo fara' la sua risposta
static void lasciaVedere(HWND h) {
    auto it = gInAttesa.find(h);
    if (it != gInAttesa.end() && !it->second.pronta) { it->second.annulla = true; return; }
    if (it != gInAttesa.end()) gInAttesa.erase(it);
    if (IsWindow(h)) rendiVisibileFinestra(h);
}

static void svuotaAperture() {
    for (auto& a : gAperture) { stampa::abbandona(a.lavoro); lasciaVedere(a.hwnd); }
    gAperture.clear();
    gApertureComposte.clear();
}

static void suNuovaFinestra(HWND h) {
    segnaAperturaComposta(h);
    const bool inAttesa = gInAttesa.count(h) > 0, inCorso = inCorsoDiNascondere(h);
    if (inAttesa && !inCorso) gInAttesa.erase(h);
    // senza animazione una finestra resa trasparente alla creazione torna subito com'era
    auto rinuncia = [&]() {
        if (inCorso) { gInAttesa[h].annulla = true; return; }
        if (inAttesa && IsWindow(h) && !animDi(h) && !gelatinaDi(h) && !aperturaDi(h)) rendiVisibileFinestra(h);
    };
    const auto& imp = impostazioni::valori();
    if (gPausa || !gGenioOk || !gMovimento || GetAncestor(h, GA_ROOT) != h || !finestraApp(h) || IsIconic(h)) return rinuncia();
    if (aperturaComposta(h)) {
        if (!gApertureComposte.count(h)) logf("apertura composta %p: comparsa senza sfondo", h);
        return;
    }
    if (animDi(h) || gelatinaDi(h) || aperturaDi(h) || (!inAttesa && GetPropW(h, PROP_NASCOSTA))) return;
    BOOL velata = FALSE; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &velata, sizeof(velata));
    if (velata) {
        if (gNateVelate.size() > 64) gNateVelate.clear();   // (finestre mai svelate: non si accumulano)
        gNateVelate[h] = ora();
        if (inAttesa && !inCorso) gInAttesa[h] = {ora(), true};   // resta trasparente fino allo svelamento
        return;
    }
    // (prima di aperturaDaDock: un lancio vale per una finestra sola, e la schermata di caricamento lo consumava. Quella
    // vera, che arriva dopo, non usciva piu' dall'icona)
    if (finestraDiGioco(h) || (!inAttesa && (senzaComandi(h) || !nascondibile(h)))) return rinuncia();
    RECT ic{};
    const bool dalDock = imp.genio && gDockOk && gDock.aperturaDaDock(h, ic);
    if (!dalDock && !imp.apertura) return rinuncia();
    if (!dalDock && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return rinuncia();   // scheda staccata trascinando
    if (!MonitorFromWindow(h, MONITOR_DEFAULTTONULL)) return rinuncia();   // fuori da tutti gli schermi: non si vedrebbe
    if (schermoInteroAttivo()) return rinuncia();
    // non resa trasparente alla creazione (non vista nascere, come Proprieta' aperta da Esplora file): alla comparsa
    // DWM ha gia' avviato la sua dissolvenza, che continua anche rendendola trasparente, e sotto la crescita si
    // vedevano due finestre sovrapposte. Si lascia la comparsa di Windows (dal dock invece vale l'animazione)
    if (!inAttesa && !dalDock) return rinuncia();
    // (in corso: trasparente la rende il thread; l'apertura aspetta la sua risposta)
    if (!inCorso) {
        spegniTransizioniNative(h);   // niente comparsa nativa: la anima FluidWin
        if (!rendiLayered(h, 0)) { riaccendiTransizioniNative(h); return rinuncia(); }
    }
    gAperture.push_back({h, ic, ora(), dalDock});
    logf("apertura %s %p%s", dalDock ? "dal dock" : "fuori dal dock", h, inCorso ? " (si sta rendendo trasparente)" : inAttesa ? " (trasparente dalla creazione)" : "");
}

static void suSvelata(HWND h) {
    auto it = gNateVelate.find(h);
    if (it == gNateVelate.end()) return;
    const double quando = it->second;
    gNateVelate.erase(it);
    if (ora() - quando < 10) suNuovaFinestra(h);
}

// ogni fotogramma: appena la finestra ha un contenuto (foto in un thread) parte l'animazione
static void passoAperture(double t) {
    for (auto it = gAperture.begin(); it != gAperture.end();) {
        Apertura& ap = *it;
        const HWND h = ap.hwnd;
        const double e = ora() - ap.t0;
        InfoFinestra* i = IsWindow(h) && !IsIconic(h) ? traccia(h) : nullptr;
        if (!i || !leggiRettangoli(h, *i)) {
            stampa::abbandona(ap.lavoro);
            lasciaVedere(h);
            it = gAperture.erase(it); continue;
        }
        if (e < 0.06) { ++it; continue; }   // lascia il tempo all'app di disegnare il primo fotogramma
        if (!inCorsoDiNascondere(h) && !GetPropW(h, PROP_NASCOSTA)) {   // il thread non e' riuscito a renderla trasparente
            logf("apertura %p: non resa trasparente, niente animazione", h);
            stampa::abbandona(ap.lavoro);
            it = gAperture.erase(it); continue;
        }
        if (stampa::pronta(ap.lavoro)) {
            std::vector<UINT> px;
            RECT wr{}; GetWindowRect(h, &wr);
            // (la finestra si e' spostata o ridimensionata durante la foto: se ne fa un'altra)
            const bool presa = stampa::prendi(ap.lavoro, px) && EqualRect(&wr, &ap.wr);
            ap.lavoro = nullptr;
            liberaFoto(h);
            // ritaglio della foto: di solito la parte visibile (senza i bordi invisibili). Ma alcune finestre (i
            // dialoghi a misura fissa, come Proprieta') nella foto vengono disegnate con una cornice nera piu' larga dei
            // loro bordi veri: la cornice va tolta, altrimenti nell'animazione la finestra ha attorno una fascia nera
            RECT taglio = i->visibile;
            if (presa) {
                const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
                auto nero = [&](int x, int y) { return (px[(size_t)y * ww + x] & 0xFFFFFF) == 0; };
                int sx = 0, dx = 0, su = 0, giu = 0;
                while (sx < 24 && sx < ww / 2 && nero(sx, wh / 2)) sx++;
                while (dx < 24 && dx < ww / 2 && nero(ww - 1 - dx, wh / 2)) dx++;
                while (su < 24 && su < wh / 2 && nero(ww / 2, su)) su++;
                while (giu < 24 && giu < wh / 2 && nero(ww / 2, wh - 1 - giu)) giu++;
                // (sotto i 24 pixel: oltre e' contenuto scuro dell'app, non cornice; il pixel del bordo DWM resta)
                if (sx < 24) taglio.left = std::max(taglio.left, wr.left + std::max(0, sx - 1));
                if (dx < 24) taglio.right = std::min(taglio.right, wr.right - std::max(0, dx - 1));
                if (su < 24) taglio.top = std::max(taglio.top, wr.top + std::max(0, su - 1));
                if (giu < 24) taglio.bottom = std::min(taglio.bottom, wr.bottom - std::max(0, giu - 1));
                if (!EqualRect(&taglio, &i->visibile))
                    logf("apertura %p: foto con cornice nera (%d %d %d %d), ritagliata", h, sx, su, dx, giu);
            }
            if (presa && gGenio.carica(h, taglio, wr, px.data(), gFoto[h])) {
                Anim n;
                n.hwnd = h; n.tipo = Tipo::Ripristina; n.genio = true;
                n.da = i->visibile; n.t0 = n.tFase = t;
                if (ap.dalDock) { n.a = ap.icona; n.pGenio = 1.0; }
                else { n.a = i->visibile; n.pGenio = 0; n.cresce = true; }
                gAnim.push_back(n);
                logf("apertura %s %p: animazione dopo %.0f ms", ap.dalDock ? "dal dock" : "fuori dal dock", h, e * 1000);
                it = gAperture.erase(it);
                continue;
            }
            liberaFoto(h);   // ancora nera: l'app non ha disegnato
        }
        // l'app non disegna ancora (o non risponde): si mostra com'e', senza animazione. Dal dock si aspetta di piu'
        // (il genio dall'icona vale l'attesa); aperta in altri modi al massimo 0,35 s di finestra invisibile
        if (e > (ap.dalDock ? 0.8 : 0.35)) {
            logf("apertura %p: foto non riuscita, niente animazione", h);
            stampa::abbandona(ap.lavoro);
            lasciaVedere(h);
            it = gAperture.erase(it);
            continue;
        }
        // una foto ogni 40 ms al massimo (ognuna e' un PrintWindow di tutta la finestra, che l'app deve disegnare)
        if (!ap.lavoro && !inCorsoDiNascondere(h) && ora() - ap.prova >= 0.04 && GetWindowRect(h, &ap.wr)) {
            ap.prova = ora();
            ap.lavoro = stampa::avvia(h, ap.wr.right - ap.wr.left, ap.wr.bottom - ap.wr.top);
        }
        ++it;
    }
}

// ---------------------------------------------------------------------------------------------
// Un passo di tutte le animazioni per l'istante t (quando il fotogramma sara' visibile)

// Curva del tempo del genio: parte e arriva morbida, come su macOS
static double curvaGenio(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x < 0.5 ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3) / 2;
}

static double inversaCurvaGenio(double p) {
    p = std::clamp(p, 0.0, 1.0);
    return p < 0.5 ? std::cbrt(p / 4) : 1 - std::cbrt(2 * (1 - p)) / 2;
}

// ---- tempi della "caduta nel dock" (1.3.0) ----
// L'avanzamento p e' anche il punto del percorso, uguale nei due versi (cosi' un'inversione a meta' riparte dallo
// stesso disegno, R20261120-132320-S1): da 0 a 0,5 il ritiro (finestra -> quadratino al punto intermedio), da 0,5 a 1
// il volo (punto intermedio -> icona). Il tempo invece segue il modello dell'utente: riducendo il ritiro occupa il primo
// 28% e accelera fino alla giunzione, il volo parte lanciato e frena; ripristinando il volo (all'indietro) occupa il
// primo 28% accelerando, poi la crescita frena fino alla finestra. Le inverse servono alle inversioni (t0 da p)
static double bezier(double x1, double y1, double x2, double y2, double x) {   // come cubic-bezier del CSS
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    const double cx = 3 * x1, bx = 3 * (x2 - x1) - cx, ax = 1 - cx - bx, cy = 3 * y1, by = 3 * (y2 - y1) - cy, ay = 1 - cy - by;
    auto sx = [&](double t) { return ((ax * t + bx) * t + cx) * t; };
    double t = x;
    for (int i = 0; i < 8; i++) {   // Newton, poi bisezione se non converge
        const double err = sx(t) - x, d = (3 * ax * t + 2 * bx) * t + cx;
        if (std::abs(err) < 1e-7) return ((ay * t + by) * t + cy) * t;
        if (std::abs(d) < 1e-7) break;
        t -= err / d;
    }
    double lo = 0, hi = 1; t = x;
    for (int i = 0; i < 60; i++) { const double v = sx(t); if (std::abs(v - x) < 1e-7) break; if (v < x) lo = t; else hi = t; t = (lo + hi) / 2; }
    return ((ay * t + by) * t + cy) * t;
}
static double caduta1(double u) { return bezier(0.4, 0.0, 1.0, 1.0, u); }    // accelera fino alla giunzione
static double caduta2(double u) { return bezier(0.16, 1.0, 0.3, 1.0, u); }   // riparte lanciato e frena a lungo
static const double CADUTA_GIUNZIONE = 0.28;
static bool riduzioneCaduta() { return impostazioni::valori().riduzione == 1; }
static double cadutaChiude(double x) {   // riduzione: tempo lineare -> p (crescente)
    const double A = CADUTA_GIUNZIONE;
    x = std::clamp(x, 0.0, 1.0);
    return x <= A ? 0.5 * caduta1(x / A) : 0.5 + 0.5 * caduta2((x - A) / (1 - A));
}
static double cadutaApre(double x) {     // ripristino: tempo lineare -> p (decrescente)
    const double A = CADUTA_GIUNZIONE;
    x = std::clamp(x, 0.0, 1.0);
    return x <= A ? 1.0 - 0.5 * caduta1(x / A) : 0.5 - 0.5 * caduta2((x - A) / (1 - A));
}
template <class F> static double invertiTempo(F f, double p, bool cresce) {   // f monotona su [0,1]: x con f(x) = p
    double lo = 0, hi = 1;
    for (int i = 0; i < 40; i++) {
        const double m = (lo + hi) / 2;
        if ((f(m) < p) == cresce) lo = m; else hi = m;
    }
    return (lo + hi) / 2;
}
// Curve della riduzione e del ripristino secondo lo stile scelto (il genio come sempre, oppure la caduta)
static double curvaRiduzione(double x) { return riduzioneCaduta() ? cadutaChiude(x) : curvaGenio(x); }
static double inversaRiduzione(double p) { return riduzioneCaduta() ? invertiTempo(cadutaChiude, p, true) : inversaCurvaGenio(p); }
static double curvaRipristino(double x) { return riduzioneCaduta() ? cadutaApre(x) : std::pow(1.0 - std::clamp(x, 0.0, 1.0), 3); }
static double inversaRipristino(double p) { return riduzioneCaduta() ? invertiTempo(cadutaApre, p, false) : 1.0 - std::cbrt(std::clamp(p, 0.0, 1.0)); }

// Chiusura: la finestra si rimpicciolisce un poco sul posto e svanisce. La foto si fa quando si chiede di chiuderla
// (pulsante chiudi dell'app o della capsula, Alt+F4); l'animazione parte solo quando la finestra sparisce davvero:
// se l'app chiede "salvare?" e resta aperta, dopo qualche secondo la foto si butta e non succede niente.
// raggio: angoli in pixel della foto, alla scala dello schermo dove sta (con il raggio di riserva, alla scala del
// principale, su un secondo schermo con un'altra scala gli angoli della chiusura non erano quelli della finestra,
// audit 1.5.0 G-02). Si calcola dal rettangolo e non dalla finestra, che alla chiusura puo' essere gia' distrutta;
// non segue il rimpicciolimento: la foto si rimpicciolisce insieme ai suoi angoli
struct Chiusura { HWND h = nullptr; genio::Immagine foto; RECT da{}; double tIntento = 0, t0 = -1, raggio = -1; };
static std::vector<Chiusura> gChiusure;
static const double DURATA_CHIUSURA = 0.30;
static double raggioChiusura(const RECT& r) { return gRaggioBase * scala::dpiSchermo(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST)) / 96.0; }

static bool chiusureAttive() { for (const auto& c : gChiusure) if (c.t0 >= 0) return true; return false; }

static bool preparaChiusura(HWND h) {
    if (gPausa || !gGenioOk || !gMovimento || !impostazioni::valori().chiusura || !h || IsIconic(h) || !finestraApp(h) || schermoInteroAttivo()) return false;
    for (auto& c : gChiusure) if (c.h == h) { c.tIntento = ora(); return true; }
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) return false;
    Chiusura c; c.h = h; c.da = i->visibile; c.tIntento = ora(); c.raggio = raggioChiusura(c.da);
    gGenio.fotoDaSchermo = false;
    if (!gGenio.cattura(h, c.da, c.foto, true)) { logf("chiusura: foto non riuscita %p", h); return false; }
    spegniTransizioniNative(h);   // la dissolvenza di Windows non si somma alla nostra
    gChiusure.push_back(c);
    logf("chiusura preparata %p schermo=%d", h, (int)gGenio.fotoDaSchermo);
    return true;
}

struct Anim;
static Anim* animDi(HWND h);
static genio::Immagine fotoPerChiusura(HWND h, RECT& da);

// la finestra e' sparita (nascosta, nascosta da DWM o distrutta): parte l'animazione
static void avviaChiusura(HWND h) {
    bool c0 = false;
    for (auto& c : gChiusure) if (c.h == h) { c0 = true; if (c.t0 < 0) { c.t0 = ora(); logf("chiusura animata %p", h); PostMessageW(gMessaggi, WM_NULL, 0, 0); } }
    if (c0 || gPausa || !gGenioOk || !gMovimento || !impostazioni::valori().chiusura || schermoInteroAttivo()) return;
    // Nessuna chiusura preparata, ma c'e' la foto fatta alla pressione nella zona dei tasti disegnati dall'app (Discord,
    // VS Code, l'app di Claude: il loro hit test dice "zona normale" e non si sa se sara' riduci, ingrandisci o chiudi):
    // era una chiusura. Prima quella foto si buttava ("nascosta, ridotta o chiusa") e la finestra spariva di colpo
    Chiusura c; c.h = h;
    c.foto = fotoPerChiusura(h, c.da);
    if (!c.foto.srv) return;
    c.raggio = raggioChiusura(c.da);
    c.tIntento = c.t0 = ora();
    gChiusure.push_back(c);
    logf("chiusura animata %p dalla foto della pressione", h);
    PostMessageW(gMessaggi, WM_NULL, 0, 0);
}

// foto di chiusure mai avvenute (l'app e' rimasta aperta): via dopo 4 s
static void pulisciChiusure() {
    const double t = ora();
    for (auto it = gChiusure.begin(); it != gChiusure.end();) {
        if (it->t0 < 0 && t - it->tIntento > 4.0) { if (IsWindow(it->h)) riaccendiTransizioniNative(it->h); it->foto.libera(); it = gChiusure.erase(it); }
        else ++it;
    }
}

static void passoChiusure(double t, std::vector<genio::Elemento>& elementi) {
    for (auto it = gChiusure.begin(); it != gChiusure.end();) {
        if (it->t0 < 0) { ++it; continue; }
        // prima si gonfia appena (il rimbalzo), poi si rimpicciolisce e svanisce, sempre centrata dov'era
        const double k = std::clamp((t - it->t0) / DURATA_CHIUSURA, 0.0, 1.0);
        double s, e;
        if (k < 0.25) { s = 1 + 0.03 * std::sin(k / 0.25 * 1.5707963); e = 0; }
        else { const double u = (k - 0.25) / 0.75; e = 1 - std::pow(1 - u, 3); s = 1.03 - 0.17 * e; }
        const double cx = (it->da.left + it->da.right) / 2.0, cy = (it->da.top + it->da.bottom) / 2.0;
        const double w = (it->da.right - it->da.left) * s / 2, hh = (it->da.bottom - it->da.top) * s / 2;
        const RECT q = {(LONG)std::lround(cx - w), (LONG)std::lround(cy - hh), (LONG)std::lround(cx + w), (LONG)std::lround(cy + hh)};
        if (k < 1) { genio::Elemento el{&it->foto, q, q, 0.0, 1.0 - e}; el.raggio = it->raggio; elementi.push_back(el); }
        if (k >= 1) { it->foto.libera(); it = gChiusure.erase(it); } else ++it;
    }
}

// ---- Cambio di desktop virtuale con Ctrl+Win+Sinistra/Destra: dissolvenza di FluidWin ----
// Le transizioni di Windows sono spente sulle finestre che FluidWin segue (per non sommarle alle sue), quindi la
// dissolvenza di Windows al cambio di desktop non si vedeva quasi mai. Il gancio trattiene la freccia, qui si
// fotografa lo schermo (il desktop di prima), poi la freccia va a Windows, che cambia desktop sotto la foto; la foto
// resta un attimo e sfuma. Solo da tastiera: col gesto del touchpad o dalla Visualizzazione attivita' non c'e' un
// "prima" da fotografare (FluidWin lo sa solo a cambio avvenuto) e resta come prima
struct FotoDesktop { genio::Immagine foto; RECT rc{}; };
static std::vector<FotoDesktop> gFotoDesktop;
static double gDesktopT0 = -1;
static const double DESKTOP_FERMO = 0.06, DESKTOP_SFUMA = 0.22;   // s: il tempo a Windows di cambiare, poi la sfumatura
static bool cambioDesktopAttivo() { return gDesktopT0 >= 0; }

static BOOL CALLBACK monitorPerFoto(HMONITOR, HDC, LPRECT r, LPARAM l) { ((std::vector<RECT>*)l)->push_back(*r); return TRUE; }

static void passo(double t);

// (thread principale) la freccia trattenuta dal gancio: foto se le animazioni sono accese, poi la freccia a Windows
static SRWLOCK gWinOrdine = SRWLOCK_INIT;   // (vedi winPerInvio)
static bool winPerInvio();
static void cambioDesktop(UINT vk) {
    for (auto& f : gFotoDesktop) f.foto.libera();
    gFotoDesktop.clear(); gDesktopT0 = -1;
    // La foto dello schermo aspetta DWM sul thread principale (fino a 624 ms sul portatile dell'utente, vedi suCreata) e
    // la freccia resta trattenuta finche' non e' finita: con una foto lenta si smette (niente foto degli altri schermi,
    // la freccia parte subito) e per 10 s il cambio di desktop va senza dissolvenza (release audit 1.5.0, R1)
    static double fotoSospeseFino = 0;
    if (!gPausa && gGenioOk && gMovimento && !schermoInteroAttivo() && ora() >= fotoSospeseFino) {
        std::vector<RECT> schermi; EnumDisplayMonitors(nullptr, nullptr, monitorPerFoto, (LPARAM)&schermi);
        for (const RECT& r : schermi) {
            const double t0 = ora();
            FotoDesktop f; f.rc = r;
            if (fotoSchermo(r, f.foto)) gFotoDesktop.push_back(f);
#ifdef FLUIDWIN_PROVE
            { wchar_t p[8] = L""; if (GetEnvironmentVariableW(L"FLUIDWIN_PROVA_FOTO_LENTA", p, 8)) Sleep(150); }   // (solo build di debug)
#endif
            if (const double d = ora() - t0; d > 0.100) {
                fotoSospeseFino = ora() + 10.0;
                logf("cambio di desktop: foto dello schermo lenta (%.0f ms), dissolvenza sospesa per 10 s", d * 1000);
                for (auto& x : gFotoDesktop) x.foto.libera();
                gFotoDesktop.clear();
                break;
            }
        }
    }
    // la foto va a schermo prima che Windows cambi desktop (come in preparaCopia): prima la freccia partiva subito e la
    // foto arrivava al fotogramma dopo, e con la superficie del genio ridotta a riposo (ResizeBuffers grande quanto lo
    // schermo al primo fotogramma) poteva vedersi il desktop nuovo, poi quello vecchio, poi la sfumatura
    if (!gFotoDesktop.empty()) {
        gDesktopT0 = ora();
        passo(tempoProssimoFotogramma());
        if (!gGenio.visibile || gGenio.perso || FAILED(DwmFlush())) {
            for (auto& f : gFotoDesktop) f.foto.libera();
            gFotoDesktop.clear(); gDesktopT0 = -1;
        }
    }
    // la stessa freccia, iniettata (il gancio lascia passare i tasti iniettati). Ctrl e Win possono essere gia' stati
    // lasciati se le foto hanno tardato (PC lento, schermo intero sotto sforzo): una freccia da sola andrebbe all'app in
    // primo piano e il desktop non cambierebbe, quindi i modificatori lasciati si rimandano intorno alla freccia (con la
    // maschera 0xE8 prima del rilascio di Win, che altrimenti aprirebbe lo Start)
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    AcquireSRWLockExclusive(&gWinOrdine);
    const bool win = winPerInvio();
    INPUT in[8]{};
    UINT n = 0;
    auto tasto = [&](WORD v, DWORD fl) {
        INPUT& i = in[n++]; i.type = INPUT_KEYBOARD; i.ki.wVk = v; i.ki.dwFlags = fl;
        if (v != 0xE8) i.ki.wScan = (WORD)MapVirtualKeyW(v, MAPVK_VK_TO_VSC);
    };
    if (!win) tasto(VK_LWIN, KEYEVENTF_EXTENDEDKEY);
    if (!ctrl) tasto(VK_LCONTROL, 0);
    tasto((WORD)vk, KEYEVENTF_EXTENDEDKEY);
    tasto((WORD)vk, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP);
    if (!ctrl) tasto(VK_LCONTROL, KEYEVENTF_KEYUP);
    if (!win) { tasto(0xE8, 0); tasto(0xE8, KEYEVENTF_KEYUP); tasto(VK_LWIN, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP); }
    invio::manda(in, (int)n);
    ReleaseSRWLockExclusive(&gWinOrdine);
    if (!gFotoDesktop.empty()) PostMessageW(gMessaggi, WM_NULL, 0, 0);
    logf("cambio di desktop (%s): %zu foto%s%s", vk == VK_RIGHT ? "destra" : "sinistra", gFotoDesktop.size(),
         ctrl ? "" : ", Ctrl rimandato", win ? "" : ", Win rimandato");
}

static void elementiCambioDesktop(double t, std::vector<genio::Elemento>& el) {
    if (gDesktopT0 < 0) return;
    const double x = (t - gDesktopT0 - DESKTOP_FERMO) / DESKTOP_SFUMA;
    if (x >= 1) { for (auto& f : gFotoDesktop) f.foto.libera(); gFotoDesktop.clear(); gDesktopT0 = -1; return; }   // (prima di aggiungerle)
    const double alfa = 1.0 - morbido(x);
    for (auto& f : gFotoDesktop) { genio::Elemento e{&f.foto, f.rc, f.rc, 0.0, alfa}; e.raggio = 0; el.push_back(e); }
}

static void elementiZoom(Anim& a, double pv, double pl, double alfa, std::vector<genio::Elemento>& el, double contrazione = 0);
static void avviaZoom(HWND h, InfoFinestra& i);

// Pochi pixel campione (una griglia 48 x 27 della parte visibile) per capire se due foto sono uguali
static std::vector<UINT> firmaDi(const std::vector<UINT>& px, const RECT& wr, const RECT& v) {
    std::vector<UINT> f;
    const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    const int x0 = std::max(0, (int)(v.left - wr.left)), y0 = std::max(0, (int)(v.top - wr.top));
    const int vw = std::min((int)(v.right - v.left), ww - x0), vh = std::min((int)(v.bottom - v.top), wh - y0);
    if (vw <= 0 || vh <= 0 || px.size() != (size_t)ww * wh) return f;
    for (int j = 0; j < 27; j++) for (int i = 0; i < 48; i++)
        f.push_back(px[(size_t)(y0 + (vh - 1) * j / 26) * ww + x0 + (vw - 1) * i / 47] & 0xFFFFFF);
    return f;
}
static bool firmeUguali(const std::vector<UINT>& a, const std::vector<UINT>& b) {
    if (a.empty() || a.size() != b.size()) return false;
    size_t diversi = 0;
    for (size_t i = 0; i < a.size(); i++)
        for (int k = 0; k < 24; k += 8) if (std::abs((int)((a[i] >> k) & 255) - (int)((b[i] >> k) & 255)) > 24) { diversi++; break; }
    return diversi * 50 <= a.size();   // al massimo il 2% (un cursore che lampeggia, un'animazione piccola)
}

// Campioni lungo il bordo destro (posti pari) e quello basso (dispari) della finestra, dentro le barre di scorrimento e
// sopra la barra di stato: di che colore finisce
static std::vector<UINT> bordoDi(const std::vector<UINT>& px, const RECT& wr, const RECT& v) {
    std::vector<UINT> b;
    const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    const int x0 = std::max(0, (int)(v.left - wr.left)), y0 = std::max(0, (int)(v.top - wr.top));
    const int vw = std::min((int)(v.right - v.left), ww - x0), vh = std::min((int)(v.bottom - v.top), wh - y0);
    if (vw < 160 || vh < 160 || px.size() != (size_t)ww * wh) return b;
    for (int k = 0; k < 32; k++) {
        b.push_back(px[(size_t)(y0 + 60 + (vh - 100) * k / 32) * ww + x0 + vw - 40] & 0xFFFFFF);
        b.push_back(px[(size_t)(y0 + vh - 64) * ww + x0 + 20 + (vw - 60) * k / 32] & 0xFFFFFF);
    }
    return b;
}
static bool vicini(UINT p, UINT q) {
    for (int k = 0; k < 24; k += 8) if (std::abs((int)((p >> k) & 255) - (int)((q >> k) & 255)) > 8) return false;
    return true;
}
// Griglia di campioni sul contenuto della finestra, sotto la barra del titolo
static const int DENTRO = 20;
static POINT puntoDentro(int i, int j, int w, int h) { return {20 + (w - 80) * i / DENTRO, 60 + (h - 100) * j / DENTRO}; }
static std::vector<UINT> dentroDi(const std::vector<UINT>& px, const RECT& wr, const RECT& v) {
    std::vector<UINT> b;
    const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    const int x0 = std::max(0, (int)(v.left - wr.left)), y0 = std::max(0, (int)(v.top - wr.top));
    const int vw = std::min((int)(v.right - v.left), ww - x0), vh = std::min((int)(v.bottom - v.top), wh - y0);
    if (vw < 160 || vh < 160 || px.size() != (size_t)ww * wh) return b;
    for (int j = 0; j < DENTRO; j++) for (int i = 0; i < DENTRO; i++) {
        const POINT q = puntoDentro(i, j, vw, vh);
        b.push_back(px[(size_t)(y0 + q.y) * ww + x0 + q.x] & 0xFFFFFF);
    }
    return b;
}
// Il contenuto di prima e' ancora li', non reimpaginato? (spostato al massimo del bordo, che ingrandita la finestra non ha)
static bool dentroUguale(const Anim& a, const std::vector<UINT>& px, int ww, int wh, int x0, int y0) {
    if (a.dentroPrima.size() != (size_t)DENTRO * DENTRO) return false;
    const int dw = a.da.right - a.da.left, dh = a.da.bottom - a.da.top, LIM = DENTRO * DENTRO / 25;
    for (int dy = -16; dy <= 16; dy++) for (int dx = -12; dx <= 12; dx++) {
        int diversi = 0;
        for (int k = 0; k < DENTRO * DENTRO && diversi <= LIM; k++) {
            const POINT q = puntoDentro(k % DENTRO, k / DENTRO, dw, dh);
            const int x = x0 + q.x + dx, y = y0 + q.y + dy;
            if (x < 0 || y < 0 || x >= ww || y >= wh || !vicini(px[(size_t)y * ww + x] & 0xFFFFFF, a.dentroPrima[k])) diversi++;
        }
        if (diversi <= LIM) return true;
    }
    return false;
}

// Foto presa prima che l'app disegnasse alla misura nuova: il contenuto e' ancora largo e alto com'era e la parte in piu'
// e' vuota (visto con Edge su una Vega 11: pagina vecchia nell'angolo, il resto scuro). Vuota vuol dire poche tinte piatte,
// non una sola: con una sola, sulla Vega 4 foto vecchie su 30 passavano per buone. Se la parte nuova e' vuota quasi
// tutta ma il contenuto di prima e' identico, e' vecchia lo stesso. Se pero' la finestra finiva gia' in quei colori (un
// foglio bianco) la foto puo' essere buona: Incerta, cioe' si ricontrolla invece di rifarla
enum class Fascia { Piena, Incerta, Vecchia };
static Fascia fasciaNuova(const Anim& a, const std::vector<UINT>& px) {
    const RECT &wr = a.wrRilettura, &v = a.a;
    const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    const int x0 = std::max(0, (int)(v.left - wr.left)), y0 = std::max(0, (int)(v.top - wr.top));
    const int vw = std::min((int)(v.right - v.left), ww - x0), vh = std::min((int)(v.bottom - v.top), wh - y0);
    const int dw = a.da.right - a.da.left, dh = a.da.bottom - a.da.top;
    if (px.size() != (size_t)ww * wh) return Fascia::Piena;
    const bool destra = vw > dw + dw / 8 && vw > dw + 120, basso = vh > dh + dh / 8 && vh > dh + 120;
    if (!destra && !basso) return Fascia::Piena;
    // (dai margini: ombra del bordo e barre di scorrimento gia' alla misura nuova non contano. 24 pixel dal contenuto di
    // prima: ingrandita, la pagina puo' stare spostata del bordo che la finestra non ha piu')
    std::vector<UINT> c;
    for (int j = 0; j < 24; j++) for (int i = 0; i < 24; i++) {
        if (destra) c.push_back(px[(size_t)(y0 + 60 + (vh - 100) * j / 24) * ww + x0 + dw + 24 + (vw - dw - 72) * i / 24] & 0xFFFFFF);
        if (basso) c.push_back(px[(size_t)(y0 + dh + 24 + (vh - dh - 64) * j / 24) * ww + x0 + 12 + (vw - 60) * i / 24] & 0xFFFFFF);
    }
    // le tre tinte piu' estese: prima la piu' comune (di solito quella del campione in mezzo), poi sul resto
    size_t uguali[2] = {0, 0}, coperti = 0;
    UINT tinte[3] = {}; size_t parti[3] = {};
    std::vector<UINT> resto = c;
    for (int k = 0; k < 3 && !resto.empty(); k++) {
        for (size_t i = 0; i < resto.size(); i += std::max<size_t>(1, resto.size() / 32)) {
            const size_t n = (size_t)std::count_if(resto.begin(), resto.end(), [&](UINT p) { return vicini(p, resto[i]); });
            if (n > parti[k]) { parti[k] = n; tinte[k] = resto[i]; }
        }
        coperti += parti[k];
        resto.erase(std::remove_if(resto.begin(), resto.end(), [&](UINT p) { return vicini(p, tinte[k]); }), resto.end());
        // ogni lato cresciuto si confronta con il suo: un'app puo' finire in basso in quel colore e a destra no
        if (parti[k] * 20 >= c.size()) for (size_t i = 0; i < a.bordoPrima.size(); i++) uguali[i & 1] += vicini(a.bordoPrima[i], tinte[k]);
    }
    const bool vuota = coperti * 100 >= c.size() * 96, quasi = coperti * 100 >= c.size() * 80;
    const bool uguale = quasi && dentroUguale(a, px, ww, wh, x0, y0);
    const size_t soglia = a.bordoPrima.size() / 6;   // (un terzo di un lato)
    const bool diversa = (destra && uguali[0] < soglia) || (basso && uguali[1] < soglia);
    // Tutto di un colore solo, prima e adesso: vecchia o nuova, la foto e' la stessa, e ricontrollarla costa due o tre
    // fotogrammi su una scheda lenta (Vega 11: 102 -> 78 al secondo). Il bordo da solo non basta: una pagina bianca con del
    // testo finisce anche lei in bianco, ma reimpaginata e' un'altra
    const bool piatta = uguale && !diversa && parti[0] * 100 >= c.size() * 98 &&
                        (size_t)std::count_if(a.dentroPrima.begin(), a.dentroPrima.end(), [&](UINT q) { return vicini(q, tinte[0]); }) * 100 >= a.dentroPrima.size() * 99;
    const Fascia f = !a.bordoPrima.empty() && diversa && (vuota || uguale) ? Fascia::Vecchia : uguale && !piatta ? Fascia::Incerta : Fascia::Piena;
    logf("ingrandimento: parte nuova%s%s, tinte %06x %.0f%% %06x %.0f%% %06x %.0f%%, bordo di prima uguale %d e %d su %d, contenuto di prima %s: %s", destra ? " a destra" : "", basso ? " in basso" : "",
         tinte[0], 100.0 * parti[0] / c.size(), tinte[1], 100.0 * parti[1] / c.size(), tinte[2], 100.0 * parti[2] / c.size(),
         (int)uguali[0], (int)uguali[1], (int)a.bordoPrima.size() / 2, piatta ? "tutto di un colore" : uguale ? "identico" : quasi ? "cambiato" : "non guardato", f == Fascia::Vecchia ? "vecchia" : f == Fascia::Incerta ? "incerta" : "piena");
    return f;
}

// La prima foto alla misura nuova, in sottofondo. Prima il thread principale la aspettava con l'immagine ferma subito dopo
// il clic: 100 ms sullo schermo di una Vega 11, 35 su una RX 7700 XT (l'app si ridisegna alla misura nuova). Ora
// l'animazione parte subito con la foto di prima. false: non riuscita, o non arrivata entro 0,3 s
static bool gProvaZoomSenzaFoto = false;   // --prova-zoom-senza-foto (solo con --log): vedi primaFotoZoom
static bool primaFotoZoom(Anim& a, double t) {
    // Prova: la finestra non si fotografa affatto alla misura nuova, si ingrandisce la foto di prima. Se i fotogrammi in
    // ritardo restano, non vengono dalla foto ma dall'app che si ridisegna e da DWM
    if (gProvaZoomSenzaFoto) { a.fotoZ = a.fotoPrima.condivisa(); a.tFotoZ = t; a.riletture = 99; return true; }
    if (a.carico) {
        if (!genio::Motore::caricoPronto(a.carico)) return t - a.tFase < 0.3;
        const double ms = a.carico->ms;
        const bool ok = gGenio.prendiCarico(a.carico, a.fotoZ);
        a.carico = nullptr;
        logf("ingrandimento: foto %s dopo %.1f ms (caricata in un altro thread in %.1f ms)", ok ? "pronta" : "non riuscita", (ora() - a.tFase) * 1000, ms);
        if (ok) a.tFotoZ = t;
        return ok;
    }
    if (a.rilettura) {
        if (!stampa::pronta(a.rilettura)) return t - a.tFase < 0.3;
        std::vector<UINT> px;
        const bool presa = stampa::prendi(a.rilettura, px);
        a.rilettura = nullptr;
        const Fascia fascia = presa ? fasciaNuova(a, px) : Fascia::Piena;
        if (fascia == Fascia::Vecchia && t - a.tFase < 0.2) {
            logf("ingrandimento: foto a %.1f ms con la pagina ancora alla misura di prima, si rifa'", (ora() - a.tFase) * 1000);
            a.tRiprova = t + 0.025;
            return true;
        }
        if (presa) {
            std::vector<UINT> firma = firmaDi(px, a.wrRilettura, a.a);
            a.carico = gGenio.avviaCarico(a.a, a.wrRilettura, px);
            if (a.carico) { a.firmaZ = std::move(firma); a.incerta = fascia != Fascia::Piena; return true; }
        }
        const double t1 = ora();
        const bool ok = presa && gGenio.carica(a.hwnd, a.a, a.wrRilettura, px.data(), a.fotoZ);
        logf("ingrandimento: foto %s dopo %.1f ms (caricata in %.1f ms)", ok ? "fatta" : "non riuscita", (t1 - a.tFase) * 1000, (ora() - t1) * 1000);
        // (tPasso: il fotogramma allungato dal caricamento e' colpa nostra, non conta fra i lenti. Contava, e su ogni
        // scheda annullava le riletture: se la prima foto aveva la pagina vecchia, restava fino all'arrivo)
        a.tPasso = 0;
        a.incerta = fascia != Fascia::Piena;
        if (ok) { a.tFotoZ = t; a.firmaZ = firmaDi(px, a.wrRilettura, a.a); }
        return ok;
    }
    if (++a.fotogrammiGenio < 2 || t < a.tRiprova) return true;   // (un fotogramma perche' l'app riceva la misura nuova)
    RECT wr;
    if (!GetWindowRect(a.hwnd, &wr)) return false;
    a.wrRilettura = wr;
    a.rilettura = stampa::avvia(a.hwnd, wr.right - wr.left, wr.bottom - wr.top, THREAD_PRIORITY_ABOVE_NORMAL);
    return a.rilettura || t - a.tFase < 0.3;
}

// una rilettura diversa prende il posto della foto nuova, che le sfuma sopra
static void cambiaFotoZoom(Anim& a, const genio::Immagine& nuova, double t) {
    a.fotoZVecchia.libera();   // (se ne stava ancora sfumando una: non serve piu')
    a.fotoZVecchia = a.fotoZ; a.fotoZ = nuova;
    a.tCambioZ = t; a.alfaVecchia = 1;
    // deve finire prima dell'arrivo: a finestra ferma la pagina di prima si vedeva ancora per un attimo e
    // spariva di colpo. A meno di 20 ms dall'arrivo si cambia subito, col movimento che copre
    const double fine = a.zoomMolla ? durataZoomMolla(!a.zoomAllaPressione) : DURATA_INGRANDIMENTO;
    a.sfumaVecchia = std::clamp(fine - (t - a.t0) - 0.02, 0.0, 0.12);
    if (a.sfumaVecchia <= 0) { a.fotoZVecchia.libera(); a.alfaVecchia = 0; }
}

// Ingrandimento/ripristino: la foto alla misura nuova si rifa' in sottofondo 60 e 130 ms dopo la prima (vedi
// Anim::rilettura); se e' cambiata prende il posto di quella di prima, che sfuma sopra di lei in 120 ms. Solo se lo schermo
// tiene il passo: ogni rilettura fa ridisegnare l'app a tutto schermo, e su una scheda lenta toglie fotogrammi al volo
// (Vega 11, parte finale: 78 -> 119 fotogrammi al secondo senza). Non si riconosce il modello della scheda: basta un
// fotogramma in ritardo in questo volo. Ma una foto incerta (vedi fasciaNuova) si ricontrolla una volta comunque:
// sulla Vega i ritardi ci sono in ogni volo, e una pagina vecchia non riconosciuta restava fino all'arrivo. Alla fine c'e' comunque la finestra vera, su cui la foto sfuma
static void rileggiFotoZoom(Anim& a, double t) {
    static const double QUANDO[] = {0.06, 0.13};
    static const int RILETTURE = 2;
    if (a.fotoZVecchia.srv) {
        const double k = a.sfumaVecchia > 0 ? (t - a.tCambioZ) / a.sfumaVecchia : 1.0;
        a.alfaVecchia = 1.0 - morbido(k);
        if (k >= 1.0) { a.fotoZVecchia.libera(); a.alfaVecchia = 0; }
    }
    if (a.carico) {
        if (!genio::Motore::caricoPronto(a.carico)) return;
        const double ms = a.carico->ms;
        genio::Immagine nuova;
        const bool ok = gGenio.prendiCarico(a.carico, nuova);
        a.carico = nullptr;
        if (ok) cambiaFotoZoom(a, nuova, t);
        if (gLog) logf("ingrandimento: rilettura %d, foto nuova %s a %.0f ms (caricata in un altro thread in %.1f ms)", a.riletture, ok ? "pronta" : "non riuscita", (t - a.t0) * 1000, ms);
        return;
    }
    if (a.rilettura) {
        if (!stampa::pronta(a.rilettura)) return;
        std::vector<UINT> px;
        const bool ok = stampa::prendi(a.rilettura, px);
        a.rilettura = nullptr;
        const std::vector<UINT> firma = ok ? firmaDi(px, a.wrRilettura, a.a) : std::vector<UINT>{};
        const bool uguale = ok && firmeUguali(firma, a.firmaZ);
        if (ok) a.firmaZ = firma;
        bool caricata = false;
        const double t1 = ora();
        if (ok && !uguale) {   // pagina cambiata: la foto nuova al posto di quella di prima
            a.carico = gGenio.avviaCarico(a.a, a.wrRilettura, px);
            if (a.carico) {
                if (gLog) logf("ingrandimento: rilettura %d a %.0f ms: cambiata, si carica in un altro thread", a.riletture, (t - a.t0) * 1000);
                return;
            }
            genio::Immagine nuova;
            caricata = gGenio.carica(a.hwnd, a.a, a.wrRilettura, px.data(), nuova);
            a.tPasso = 0;
            if (caricata) cambiaFotoZoom(a, nuova, t);
        }
        if (gLog) logf("ingrandimento: rilettura %d a %.0f ms: %s (%.1f ms)", a.riletture, (t - a.t0) * 1000,
                       !ok ? "non riuscita" : uguale ? "uguale" : caricata ? "cambiata, foto nuova" : "cambiata, non caricata", (ora() - t1) * 1000);
        return;
    }
    const bool ricontrolla = a.incerta && a.riletture == 0;
    if (a.riletture >= RILETTURE || (a.lenti && !ricontrolla) || t - a.tFotoZ < QUANDO[a.riletture]) return;
    RECT wr; if (!GetWindowRect(a.hwnd, &wr)) return;
    a.riletture++;
    a.wrRilettura = wr;
    a.rilettura = stampa::avvia(a.hwnd, wr.right - wr.left, wr.bottom - wr.top);
}

// a che punto del volo e' il genio del ripristino (0 partenza, 1 arrivo)
static double x0Genio(const Anim& a, double t) { return std::clamp((t - a.t0) / DURATA_GENIO_RIPRISTINA, 0.0, 1.0); }

// Riduzione e ripristino (1.3.0): lo stesso avanzamento p del genio (0 finestra, 1 dentro il dock), con i suoi tempi,
// interruzioni e inversioni; cambia solo il disegno. Genio: la finestra si deforma verso l'icona.
// "Caduta nel dock", sul modello che l'utente ha dato (un suo progetto precedente, finestre che rientrano nelle icone):
//  - due tratti senza pausa in mezzo. Riduzione: nel primo (28% del tempo) la finestra si ritira di colpo in un
//    quadratino e intanto sale/scende a un punto intermedio sopra il dock (stessa x), accelerando fino alla fine del
//    tratto (cubic-bezier 0.4,0,1,1); nel secondo il quadratino, gia' piccolo, vola al centro dell'icona partendo
//    lanciato e frenando a lungo (cubic-bezier 0.16,1,0.3,1). Ripristino: dall'icona al punto intermedio da piccolo
//    (accelerando), poi si allarga fino alla finestra frenando;
//  - il quadratino e' un "chip": tinta piena con un bordo sottile, che prende il posto della foto mentre questa sfuma
//    (nel primo tratto riducendo, nel secondo ripristinando), cosi' da piccolo resta leggibile;
//  - a fine corsa e' grande meta' icona e centrato su di lei: "dentro" l'icona. L'overlay sta sopra il dock, quindi la
//    parte sotto il bordo alto delle icone non si disegna (solo quando e' piccolo: da grande la finestra puo' coprire
//    il dock senza perdere il fondo, R20261120-030534-S1); al contatto le icone fanno un piccolo sobbalzo.
// Il disegno dipende solo da p (0..0,5 ritiro, 0,5..1 volo), uguale nei due versi; i tempi li danno cadutaChiude e
// cadutaApre (curvaRiduzione, curvaRipristino), cosi' un'inversione a meta' riparte dallo stesso disegno
static genio::Immagine gChipTinta, gChipBordo;   // tinte del chip (si rifanno se cambia il tema)
static int gChipTema = -1;
// lato del dock verso cui va (o da cui esce) l'animazione: quello del dock se il bersaglio e' una sua icona, altrimenti
// 0 (la barra di Windows, in basso). Genio e caduta si calcolano con il dock in basso e si girano (genio::canonico)
static int latoBersaglio(const RECT& ic) { return gDockOk ? gDock.latoPer(ic) : 0; }
static void elementoRiduzione(Anim& a, const genio::Immagine* img, double p, double alfa, std::vector<genio::Elemento>& el) {
    const int ld = latoBersaglio(a.a);
    if (impostazioni::valori().riduzione != 1 || a.a.right <= a.a.left || p <= 0.0) {
        genio::Elemento e{img, a.da, a.a, p, alfa};
        e.lato = ld;
        el.push_back(e);
        return;
    }
    const bool riduce = a.tipo == Tipo::Riduci;
    if (!riduce) a.sobbalzo = false;   // (ripristino: se torna a ridursi, sobbalza di nuovo)
    // (nel sistema canonico: il dock in basso, vedi genio::canonico)
    const RECT da = genio::rettCanonico(ld, a.da), aa = genio::rettCanonico(ld, a.a);
    const double fw = std::max(1L, da.right - da.left), fh = std::max(1L, da.bottom - da.top);
    const double fcx = (da.left + da.right) / 2.0, fcy = (da.top + da.bottom) / 2.0;
    const double iw = aa.right - aa.left, ih = aa.bottom - aa.top;
    const double icx = (aa.left + aa.right) / 2.0, icy = (aa.top + aa.bottom) / 2.0;
    // a fine corsa: meta' icona (come nel modello, con icone da 72 px), ma almeno 30 px: con le icone del dock da 42 px
    // meta' era un puntino di 21 px. Centrato sull'icona resta comunque sotto la linea del taglio
    const double lato = std::min(std::max(0.5 * std::min(iw, ih), 30.0 * scalaFinestra(a.hwnd)), 0.7 * std::min(iw, ih));
    const double myy = aa.top - 4.0 * ih;                 // punto intermedio: sopra il dock, alla x della finestra
    // il disegno dipende solo da p (vedi cadutaChiude/cadutaApre): uguale nei due versi
    double cx, cy, w, h, contenuto;
    bool piccolo;   // in volo da quadratino: si taglia dietro le icone
    const double q = std::clamp(p, 0.0, 1.0);
    if (q <= 0.5) {   // ritiro: dalla finestra al quadratino nel punto intermedio; la foto lascia il posto al chip
        const double e = q * 2;
        cx = fcx; cy = fcy + (myy - fcy) * e;
        w = fw + (lato - fw) * e; h = fh + (lato - fh) * e;
        contenuto = 1.0 - e; piccolo = false;
    } else {          // volo: dal punto intermedio all'icona, da quadratino
        const double e = q * 2 - 1;
        cx = fcx + (icx - fcx) * e; cy = myy + (icy - myy) * e;
        w = h = lato; contenuto = 0; piccolo = true;
    }
    const double x = q;   // (per il registro)
    const double l = cx - w / 2, t = cy - h / 2, r = cx + w / 2, b = cy + h / 2;
    const double taglio = aa.top + ih * 0.15;    // poco sotto il bordo alto delle icone (dove sono gia' piene)
    if (piccolo && t >= taglio) return;          // tutto dietro le icone
    if (piccolo && riduce && !a.sobbalzo && b > taglio) {
        a.sobbalzo = true;
        if (gDockOk) gDock.sobbalza(a.hwnd);
        logf("caduta nel dock %p: tocca le icone (x=%.2f)", a.hwnd, x);
    }
    // chip: tinta e bordo secondo il tema (come il vetro di FluidWin)
    const bool scuro = vetro::temaScuro();
    if (gChipTema != (int)scuro || !gChipTinta.srv || !gChipBordo.srv) {
        if (scuro) { gGenio.tinta(0.17f, 0.17f, 0.20f, 1.0f, gChipTinta); gGenio.tinta(1, 1, 1, 0.42f, gChipBordo); }
        else       { gGenio.tinta(0.96f, 0.96f, 0.97f, 1.0f, gChipTinta); gGenio.tinta(0, 0, 0, 0.26f, gChipBordo); }
        gChipTema = (int)scuro;
    }
    // angoli: quelli della finestra da grande, il 22% del lato da piccola; bordo di 2 px veri a ogni misura
    const double sc = scalaFinestra(a.hwnd), rs = std::min((double)raggioDi(a.hwnd), 0.22 * std::min(w, h)), bw = 2.0 * sc;
    // un elemento (rettangolo L,T,R,B canonico) con la sua maglia 2x2, tagliato alla linea delle icone se piccolo. I
    // vertici tornano sullo schermo; u e v sono quelli della foto vera (intera) o, tagliato, quelli canonici: tagliato e'
    // solo il chip, di tinta unita, e la parte usata resta da 0 a v come col dock in basso
    auto aggiungi = [&](std::vector<genio::Vertice>& m, const genio::Immagine* im, double L, double T, double R, double B, double al, double raggio) {
        if (!im || !im->srv || al <= 0.002) return;
        double v = 1.0, Bv = B;
        if (piccolo && B > taglio) { v = std::clamp((taglio - T) / std::max(1.0, B - T), 0.0, 1.0); Bv = taglio; }
        if (Bv <= T) return;
        const double cxs[4] = {L, R, L, R}, cys[4] = {T, T, Bv, Bv};
        const float ca[4] = {0, 1, 0, 1}, cb[4] = {0, 0, (float)v, (float)v};
        m.resize(4);
        double sl = 1e9, st = 1e9, sr = -1e9, sb = -1e9;
        for (int k = 0; k < 4; k++) {
            const genio::P2 s = genio::dalCanonico(ld, cxs[k], cys[k]);
            float u = ca[k], vv = cb[k];
            if (v >= 1.0) genio::uvDalCanonico(ld, ca[k], cb[k], u, vv);
            m[k] = {(float)s.x, (float)s.y, u, vv};
            sl = std::min(sl, s.x); st = std::min(st, s.y); sr = std::max(sr, s.x); sb = std::max(sb, s.y);
        }
        const RECT rr = {(LONG)std::lround(sl), (LONG)std::lround(st), (LONG)std::lround(sr), (LONG)std::lround(sb)};
        genio::Elemento e{im, rr, rr, 0.0, al};
        e.maglia = m.data(); e.colonne = 2; e.righe = 2; e.finV = v;
        // (in pixel della texture; ai lati la larghezza della foto e' l'altezza canonica)
        const bool giro = ld >= 2;
        e.raggio = raggio * im->w / std::max(1.0, giro ? B - T : R - L);
        e.raggioY = raggio * im->h / std::max(1.0, giro ? R - L : B - T);
        el.push_back(e);
    };
    // Il bordo sfuma con il contenuto; la tinta invece resta piena sotto la foto finche' questa non e' piena: due strati
    // che sfumano insieme (foto a, tinta 1 - a) coprono solo 1 - a(1 - a), il 75% a meta', e la finestra grande
    // sembrava diventare semitrasparente per un istante (l'utente, crescendo fino a schermo intero)
    const double chip = 1.0 - contenuto;
    aggiungi(a.magliaB, &gChipBordo, l - bw, t - bw, r + bw, b + bw, chip, rs + bw);
    aggiungi(a.magliaT, &gChipTinta, l, t, r, b, contenuto < 0.999 ? 1.0 : 0.0, rs);
    aggiungi(a.magliaC, img, l, t, r, b, contenuto, rs);
}

// La cattura composita non chiede a Chromium (o ad altre app) di ridisegnare con PrintWindow.
static bool copiaFotoDelGenio(viva::Cattura& cattura, HWND h, const RECT& visibile, genio::Immagine& foto) {
    if (!cattura.attiva()) return false;
    const int w = visibile.right - visibile.left, hh = visibile.bottom - visibile.top;
    if (w <= 0 || hh <= 0) return false;
    RECT src{0, 0, w, hh};
    if (cattura.larghezza() != w || cattura.altezza() != hh) {
        RECT wr{};
        if (!GetWindowRect(h, &wr) || cattura.larghezza() != wr.right - wr.left || cattura.altezza() != wr.bottom - wr.top) return false;
        src = {visibile.left - wr.left, visibile.top - wr.top, visibile.right - wr.left, visibile.bottom - wr.top};
        if (src.left < 0 || src.top < 0 || src.right > cattura.larghezza() || src.bottom > cattura.altezza()) return false;
    }
    genio::Immagine nuova;
    const bool cambiaMisura = !foto.tex || foto.w != w || foto.h != hh;
    auto& destinazione = cambiaMisura ? nuova : foto;
    if (cambiaMisura && !gGenio.creaImmagine(w, hh, nuova)) return false;
    if (!cattura.copia(gGenio.contesto(), destinazione.tex, 0, 0, src, nullptr, nullptr, true)) { nuova.libera(); return false; }
    gGenio.rifaiMips(destinazione); destinazione.versione++;
    if (cambiaMisura) { foto.libera(); foto = nuova; }
    return true;
}

// --prova-present 7: senza il vetro del dock per il tempo del volo
static void provaVetroDock(bool nascondi) {
    if (genio::provaPresent != 7 || !gDockOk || !gDock.finestraVetro()) return;
    BOOL v = nascondi;
    DwmSetWindowAttribute(gDock.finestraVetro(), DWMWA_CLOAK, &v, sizeof(v));
}
static void chiudiGenio() {
    gGenio.mostra(false);
    gGenio.ordina(nullptr);
    if (gDockOk) { gDock.restaSotto(nullptr); gDock.finestraInVolo(false); }
    provaVetroDock(false);
}

static void passo(double t) {
    std::vector<genio::Elemento> elementi;
    elementiCoperture(elementi);   // sotto a tutto il resto: sono solo lo sfondo dietro finestre appena nate
    bool serveGenio = false;
    // Genio verso il dock o fuori dal dock in corso: il dock resta su finche' la finestra non e' entrata (o uscita), poi
    // scende. Prima saliva solo se gia' voleva nascondersi quando il genio chiedeva l'icona: riducendo una finestra con
    // dietro una ingrandita, il dock decideva di nascondersi un attimo dopo e scendeva mentre la finestra ci entrava
    if (gDockOk && std::any_of(gAnim.begin(), gAnim.end(), [](const Anim& a) { return a.genio && a.tipo != Tipo::Pronta; })) gDock.tieniPerGenio();
    HWND gelatinaOra = nullptr;   // la foto che la gelatina aspettava e' pronta (vedi fotoPerGelatina)
    for (auto it = gAnim.begin(); it != gAnim.end();) {
        Anim& a = *it;
        bool finita = !IsWindow(a.hwnd);
        const size_t primoElemento = elementi.size();   // (alla fine: gli angoli ai DPI di questa finestra)

        // la finestra vera puo' assestarsi: inseguiamo la sua posizione (aggiornata dagli eventi)
        if (auto fi = gInfo.find(a.hwnd); !finita && a.tipo != Tipo::Riduci && fi != gInfo.end()) {
            const InfoFinestra& i = fi->second;
            if (i.valida && a.genio) {
                a.da = i.visibile;
            } else if (i.valida && !EqualRect(&i.visibile, &a.a)) {
                a.a = i.visibile; a.sorgente = sorgenteDa(i);
                if (a.tipo == Tipo::Pronta) a.da = a.attuale = a.a;
            }
        }

        if (finita) {
        } else if (a.genio) {
            auto foto = gFoto.find(a.hwnd);
            if (foto == gFoto.end()) {
                finita = true;
            } else if (a.tipo == Tipo::Pronta) {
                // ripristino interrotto da un clic per ridurre: la foto resta ferma dov'era finche' arriva la riduzione
                elementoRiduzione(a, &foto->second, a.pGenio, 1.0 - morbido((a.pGenio - 0.92) / 0.08), elementi);
                if (a.fase == 1 && t - a.tFase > ANNULLA_DOPO) annullaPronta(a, t);
                else if (t - a.t0 > 5.0) annullaPronta(a, t);
            } else if (a.tipo == Tipo::Riduci) {
                const double x = (t - a.t0) / DURATA_GENIO_RIDUCI, p = curvaRiduzione(x);
                a.pGenio = p;
                elementoRiduzione(a, &foto->second, p, 1.0 - morbido((p - 0.85) / 0.15), elementi);
                if (++a.fotogrammiGenio > 3) chiudiMiniatura(a);
                if (x >= 1.0) finita = true;
            } else if (a.cresce && a.fase == 0) {
                // aperta fuori dal dock: la foto cresce dal centro della finestra fino alla sua misura, apparendo
                // molla: parte veloce, supera di poco la misura (~3%) e ci torna, senza altre oscillazioni visibili
                const double x = std::clamp((t - a.t0) / DURATA_CRESCITA, 0.0, 1.0);
                elementi.push_back(elementoCrescita(foto->second, a.hwnd, a.da, x));
                if (gLog && ++a.fotogrammiGenio <= 4) logf("crescita: fotogramma per t=%.3f", t);
                if (x >= 1.0) { a.fase = 1; a.tFase = t; }
            } else if (a.fase == 0) {
                // Si parte dalla foto della riduzione e si aggiorna durante il volo quando DWM consegna una copia.
                // Ogni immagine e' una copia a grandezza intera piu' tutte le mipmap: con una scheda in ritardo, e un'app che si
                // muove, erano fotogrammi tolti al volo. Dal terzo ritardo se ne prende una ogni tanto
                if (a.perZ <= 0) a.perZ = std::max(ritmo::periodo(MonitorFromRect(&a.a, MONITOR_DEFAULTTONEAREST)), ritmo::periodoDwm());
                if (a.tPasso > 0 && a.perZ > 0 && t - a.tPasso > 1.8 * a.perZ) a.lenti++;
                a.tPasso = t;
                if (a.catturaGenio && (a.lenti < 3 || t - a.tFotoZ >= 0.05) && copiaFotoDelGenio(*a.catturaGenio, a.hwnd, a.da, foto->second)) {
                    a.tFotoZ = t; a.riletture++;
                    if (!a.fotoGenioAggiornata) logf("ripristino genio %p: foto aggiornata da cattura diretta", a.hwnd);
                    a.fotoGenioAggiornata = true;
                }
                // al ripristino parte subito veloce e frena all'arrivo: cosi' risponde al clic senza attese
                const double x = x0Genio(a, t);
                const double p = curvaRipristino(x);
                a.pGenio = p;
                elementoRiduzione(a, &foto->second, p, 1.0 - morbido((p - 0.92) / 0.08), elementi);
                if (gLog && ++a.fotogrammiGenio <= 6) logf("genio ripristino: fotogramma per t=%.3f p=%.3f", t, p);
                if (x >= 1.0) {
                    if (gLog) logf("ripristino genio %p: %d immagini dal vivo, fotogrammi in ritardo %d", a.hwnd, a.riletture, a.lenti);
                    a.catturaGenio.reset(); a.fase = 1; a.tFase = t;
                }
            } else if (a.fase == 1 || a.fase == 2) {
                // la finestra vera, con la sua ombra, ricompare sotto la foto in 150 ms (ombra morbida, non uno scatto);
                // solo quando e' opaca la foto sfuma (in 120 ms). Prima la foto cominciava a sfumare a meta' rampa: per
                // un paio di fotogrammi foto e finestra erano entrambe parziali e dietro si vedeva lo sfondo (lampo
                // semitrasparente ~0,47 s dopo il clic, misurato su Edge e segnalato su Brave, genio e caduta)
                a.pGenio = 0;
                const double e = t - a.tFase;
                const double k = morbido(e / RAMPA_FINESTRA);
                const double kf = morbido((e - RAMPA_FINESTRA - MARGINE_OPACA) / SFUMA_FOTO);
                if (a.fase == 1) alfaFinestra(a.hwnd, (BYTE)std::max<long>(ALFA_INVISIBILE, std::lround(k * 255)));
                if (k >= 1.0) a.fase = 2;   // (finestra vera piena)
                elementi.push_back({&foto->second, a.da, a.a, 0.0, 1.0 - kf});
                if (kf >= 1.0) { a.fase = 3; a.tFase = t; }
            } else if (t - a.tFase >= ATTESA_STILE) {
                finita = true;
            }
        } else if (a.tipo == Tipo::Pronta) {
            if (gFoto.count(a.hwnd)) serveGenio = true;   // l'overlay del genio resta pronto, vuoto
            // pulsante premuto: copia identica sopra la finestra, l'ombra vera sfuma sotto di lei
            impostaMiniatura(a, a.a, 255);
            alfaFinestra(a.hwnd, (BYTE)std::lround((1.0 - morbido((t - a.t0) / SFUMA_OMBRA)) * 255));
            if (a.fase == 1 && t - a.tFase > ANNULLA_DOPO) annullaPronta(a, t);
            else if (t - a.t0 > 5.0) annullaPronta(a, t);   // sicurezza: pressione troppo lunga
        } else if (a.zoomAtteso) {
            // Ingrandimento preparato (vedi preparaZoom). La misura della finestra si guarda qui a ogni fotogramma:
            // GetWindowRect cambia appena l'app chiama SetWindowPos, mentre l'evento arriva solo dopo il suo WM_SIZE
            RECT wr{};
            const bool viva = GetWindowRect(a.hwnd, &wr) && IsWindowVisible(a.hwnd) && !IsIconic(a.hwnd);
            const bool mossa = viva && !EqualRect(&wr, &a.fin);
            auto annulla = [&](const char* perche) {
                logf("ingrandimento preparato annullato %p: %s", a.hwnd, perche);
                if (a.attesa == 3) rendiVisibileFinestra(a.hwnd);   // opaca subito: la foto sparisce al passo dopo
                a.chiudi = true;
                liberaTrattenuti(a);
                daiComando(a);   // (Win+frecce: il comando arriva comunque, senza animazione)
                if (gDoppioH == a.hwnd) { gDoppioH = nullptr; disarmaDoppioClic(); }
            };
            if (a.chiudi) {
                finita = true;
            } else if (!viva && a.attesa == 3 && IsWindow(a.hwnd) && IsIconic(a.hwnd) &&
                       (a.fase == 0 ? t - a.tCoperta < 5.0 : t - std::max(a.tFase, a.tCoperta) < 0.5)) {
                // (il mezzo secondo conta dal rilascio: la copertura e' alla pressione, e chi tiene premuto il tasto lo
                // faceva scadere prima della riduzione)
                // coperta e gia' ridotta: l'avviso della riduzione (suRiduci, che fa partire il genio da questa foto) arriva
                // un attimo dopo. Prima si annullava qui e la finestra spariva di colpo, senza genio (misurato su Discord)
                elementiZoom(a, 0, 0, 1.0, elementi);
            } else if (!viva) {
                annulla("nascosta, ridotta o chiusa"); finita = true;   // (niente foto ferma al posto di una finestra sparita)
            } else if (a.attesa == 3) {
                if (mossa && ((IsZoomed(a.hwnd) != FALSE) != a.zoomAllaPressione || (a.comando == COMANDO_POSIZIONA && a.comandoDato))) {
                    // si sta ingrandendo (o ripristinando) sotto la foto: si parte adesso, senza aspettare l'evento
                    if (InfoFinestra* fi = traccia(a.hwnd); fi && leggiRettangoli(a.hwnd, *fi)) avviaZoom(a.hwnd, *fi);
                    elementiZoom(a, 0, 0, 1.0, elementi);
                } else if (mossa) {
                    annulla("mossa senza ingrandirsi");
                    elementiZoom(a, 0, 0, 1.0, elementi);
                } else {
                    elementiZoom(a, 0, 0, 1.0, elementi);
                    // rilasciato e niente cambio entro 0,3 s (tasto lasciato fuori, zona dei tasti su riduci o chiudi che
                    // non fanno niente, doppio clic senza effetto), o pressione oltre 5 s
                    if (a.fase == 1 && t - std::max(a.tFase, a.tCoperta) > 0.3) annulla("nessun cambio dopo il rilascio");
                    else if (t - a.t0 > 5.0) annulla("pressione troppo lunga");
                }
            } else if (mossa && !fotoPerGelatina(&a)) {
                annulla("cambiata prima della copertura"); finita = true;
            } else if (a.attesa == 0) {
                if (stampa::pronta(a.rilettura)) {
                    std::vector<UINT> px;
                    const bool presa = stampa::prendi(a.rilettura, px);
                    a.rilettura = nullptr;
                    InfoFinestra* fi = presa ? traccia(a.hwnd) : nullptr;
                    if (fi && gGenio.carica(a.hwnd, a.da, a.wrRilettura, px.data(), a.fotoPrima)) {
                        a.bordoPrima = bordoDi(px, a.wrRilettura, a.da); a.dentroPrima = dentroDi(px, a.wrRilettura, a.da);
                        a.attesa = 1;
                        if (a.hwnd == gGelatinaRiprova && a.hwnd == gInSpostamento) gelatinaOra = a.hwnd;
                        if (gLog) logf("ingrandimento preparato %p: foto pronta in %.0f ms", a.hwnd, (ora() - a.t0) * 1000);
                    } else { annulla("foto non riuscita"); finita = true; }
                } else if (t - a.t0 > 0.5) { annulla("foto troppo lenta (app che non risponde?)"); finita = true; }
            } else if (a.attesa == 1) {
                if (a.coprire) { a.attesa = 2; a.fotogrammiGenio = 0; elementiZoom(a, 0, 0, 1.0, elementi); }
                else if (t > a.tLimite) {   // primo clic sulla barra senza il secondo: non si e' mai visto niente
                    finita = true;
                    if (gDoppioH == a.hwnd) { gDoppioH = nullptr; disarmaDoppioClic(); }
                }
            } else {   // attesa 2: la foto e' a schermo; dopo due fotogrammi la finestra sparisce sotto di lei
                elementiZoom(a, 0, 0, 1.0, elementi);
                if (++a.fotogrammiGenio >= 2) {
                    if (rendiLayered(a.hwnd, 255)) {
                        alfaFinestra(a.hwnd, ALFA_INVISIBILE);
                        a.attesa = 3; a.tCoperta = t;
                        logf("ingrandimento preparato %p: coperta dopo %.0f ms", a.hwnd, (ora() - a.t0) * 1000);
                        liberaTrattenuti(a);
                        if (a.comando) { daiComando(a); a.fase = 1; a.tFase = t; }   // (come un tasto rilasciato adesso)
                    } else { annulla("trasparenza rifiutata"); }
                }
            }
        } else if (a.zoom && a.fase == 0 && a.passiZ == 0 && !a.vetrina) {
            // si parte subito: la foto nuova arriva durante il movimento (vedi primaFotoZoom)
            elementiZoom(a, 0, 0, 1.0, elementi);
            a.passiZ = 3; a.t0 = a.tFase = t; a.dtZ = 0;
        } else if (a.zoom && a.fase == 0 && a.passiZ == 0) {
            // la finestrella ferma alla vecchia misura (angoli tondi di DWM, stabili) copre l'attesa della foto nuova
            if (++a.fotogrammiGenio >= 2) {
                const double t1 = ora();
                const bool ok = gGenio.cattura(a.hwnd, a.a, a.fotoZ);
                logf("ingrandimento: foto %s in %.1f ms", ok ? "fatta" : "non riuscita", (ora() - t1) * 1000);
                if (!ok) finita = true;   // senza foto: la finestra compare subito al nuovo posto
                else { a.passiZ = 1; a.tFotoZ = t; }
            }
        } else if (a.zoom && a.fase == 0 && a.passiZ < 3) {
            // la foto ferma alla vecchia misura, sotto la finestrella, per un paio di fotogrammi: poi la finestrella
            // sparisce e si parte senza stacchi
            elementiZoom(a, 0, 0, 1.0, elementi);
            if (++a.passiZ == 3) { chiudiMiniatura(a); a.t0 = t; }
        } else if (a.zoom && a.fase == 0) {
            if (a.passiZ == 3 && a.zoomMolla) {
                // Il tempo speso nella cattura precedente non deve accorciare la contrazione.
                a.t0 = t;
                a.passiZ = 4;
            }
            if (a.tPasso > 0 && a.perZ > 0 && t - a.tPasso > 2.2 * a.perZ) { a.lenti++; logf("ingrandimento: fotogramma in ritardo a %.0f ms (%.1f ms)", (t - a.t0) * 1000, (t - a.tPasso) * 1000); }
            a.tPasso = t;
            if (a.fotoZ.srv) rileggiFotoZoom(a, t);
            else if (a.tFotoZ == -1 && !primaFotoZoom(a, t)) a.tFotoZ = -2;   // (non arriva piu': non si richiede)
            // tutta la foto con la stessa curva (vedi curvaIngrandimento)
            double dt = std::max(0.0, t - a.t0);
            const auto passoA = [&a](double x) { return a.zoomMolla ? passoZoomMolla(x, !a.zoomAllaPressione) : PassoZoom{curvaIngrandimento(x), 0.0}; };
            PassoZoom passo = passoA(dt);
            if (!a.fotoZ.srv) {
                // Senza la foto nuova si va avanti finche' quella di prima copre il rettangolo (la contrazione, 110 ms; tutto il
                // ritorno a una misura piu' piccola): oltre si vedrebbe un vuoto, e la curva aspetta li'
                const double dw = a.da.right - a.da.left, dh = a.da.bottom - a.da.top;
                const double w = (dw + (a.a.right - a.a.left - dw) * passo.viaggio) * (1.0 - passo.contrazione);
                const double h = (dh + (a.a.bottom - a.a.top - dh) * passo.viaggio) * (1.0 - passo.contrazione);
                if (w > dw + 1 || h > dh + 1) {
                    if (a.tFotoZ == -2) finita = true;   // senza foto: la finestra compare subito al nuovo posto
                    dt = a.dtZ; a.t0 = t - dt; passo = passoA(dt);
                }
            }
            a.dtZ = dt;
            // La foto di prima sfuma durante la crescita e all'arrivo non c'e' piu'. Prima restava finche' la pagina non era
            // assestata, e per un attimo a finestra ferma si vedevano le due pagine una sull'altra (Edge, 8-10 volte su 10)
            if (a.fotoZ.srv && a.tSfuma < 0 && (!a.zoomMolla || a.zoomAllaPressione || dt >= PREPARAZIONE_ZOOM)) a.tSfuma = t;
            if (a.tSfuma >= 0) a.alfaPrima = 1.0 - morbido((t - a.tSfuma) / (a.zoomMolla ? 0.09 : 0.15));
            const double p = passo.viaggio;
            a.attuale = interpola(a.da, a.a, p);
            const LONG dx = std::lround((a.attuale.right - a.attuale.left) * passo.contrazione * 0.5);
            const LONG dy = std::lround((a.attuale.bottom - a.attuale.top) * passo.contrazione * 0.5);
            InflateRect(&a.attuale, -dx, -dy);
            const bool ferma = dt >= (a.zoomMolla ? durataZoomMolla(!a.zoomAllaPressione) : DURATA_INGRANDIMENTO);
            elementiZoom(a, p, p, 1.0, elementi, passo.contrazione);
            if (ferma) {
                // arrivata: la finestra vera torna subito normale (non layered: angoli suoi) sotto la foto, che sfuma
                rendiVisibileFinestra(a.hwnd);
                a.fase = 2; a.tFase = t;
                // (da qui sotto c'e' la finestra vera: niente piu' riletture)
                lasciaFotoInCorso(a);
                a.fotoZVecchia.libera(); a.alfaVecchia = 0;
                a.alfaFine = a.alfaPrima;   // (la foto di prima, se c'e' ancora, sfuma con l'altra: prima spariva di colpo)
                logf("ingrandimento fermo dopo %.0f ms (fotogrammi in ritardo: %d, riletture %d)", dt * 1000, a.lenti, a.riletture);
            }
        } else if (a.zoom && a.fase == 2) {
            // la foto resta piena ancora un attimo: la finestra era ad alfa 0 e DWM puo' mostrarla per un paio di
            // fotogrammi con il contenuto di prima
            const double k = morbido(std::max(0.0, t - a.tFase - 0.025) / (DISSOLVENZA_MINI * 2));
            a.alfaPrima = a.alfaFine * (1.0 - k);
            elementiZoom(a, 1.0, 1.0, 1.0 - k, elementi);   // (arrivata: sfuma ferma sopra la finestra vera)
            if (k >= 1.0) {
                a.fase = 3; a.tFase = t;
            }
        } else if (a.fase == 0) {
            const double dt = std::max(0.0, t - a.t0);
            const double p = a.molla.valore(dt);
            a.attuale = interpola(a.da, a.a, p);
            if (a.tipo == Tipo::Riduci) {
                const double op = p < 0.5 ? 1.0 : std::max(0.0, 1.0 - (p - 0.5) / 0.42);
                if (!impostaMiniatura(a, a.attuale, (BYTE)std::lround(op * 255)) || op <= 0.0 || dt > 1.5) finita = true;
            } else {
                const double op = 0.35 + 0.65 * std::min(1.0, p / 0.25);
                // ferma solo quando la miniatura e' gia' esattamente sulla finestra: cosi' alla fine non c'e' nessuno scatto
                const bool ferma = (EqualRect(&a.attuale, &a.a) && a.molla.residuo(dt) * a.ampiezza < 1.5) || dt > 1.5;
                if (ferma) { impostaMiniatura(a, a.a, 255); a.fase = 1; a.tFase = t; logf("molla ferma dopo %.0f ms", dt * 1000); }
                else if (!impostaMiniatura(a, a.attuale, (BYTE)std::lround(op * 255))) finita = true;
            }
        } else if (a.fase == 1) {
            // la finestra vera, con la sua ombra, ricompare sotto la miniatura identica
            const double k = morbido((t - a.tFase) / RAMPA_FINESTRA);
            impostaMiniatura(a, a.a, 255);
            alfaFinestra(a.hwnd, (BYTE)std::lround(k * 255));
            if (k >= 1.0) { a.fase = 2; a.tFase = t; }
        } else if (a.fase == 2) {
            // la miniatura sfuma: copre le piccole differenze di bordo tra copia e originale
            const double k = morbido((t - a.tFase) / DISSOLVENZA_MINI);
            impostaMiniatura(a, a.a, (BYTE)std::lround((1.0 - k) * 255));
            if (k >= 1.0) {
                chiudiMiniatura(a); a.fase = 3; a.tFase = t;
            }
        } else if (t - a.tFase >= ATTESA_STILE) {
            finita = true;
        }
        for (size_t k = primoElemento; k < elementi.size(); k++) if (elementi[k].raggio < 0) elementi[k].raggio = raggioDi(a.hwnd);

        if (finita) {
            // gli elementi aggiunti in questo passo puntano a foto e griglie di questa animazione, che qui sotto si
            // liberano: si tolgono prima. Prima restavano e gGenio.disegna li usava dopo la liberazione (vista di una
            // texture gia' rilasciata passata alla GPU, griglie in memoria restituita): succedeva quando un
            // ingrandimento preparato scadeva (tasto lasciato fuori, pressione oltre 5 s) o non riusciva la foto
            // nuova (R20261114-011820-S1)
            elementi.resize(primoElemento);
            if (gLog) logf("animazione finita %p (tipo %d%s%s)", a.hwnd, (int)a.tipo, a.genio ? ", genio" : "", a.zoom ? ", ingrandimento" : "");
            if (a.tipo != Tipo::Riduci && !(a.zoomAtteso && a.attesa < 3)) rendiVisibileFinestra(a.hwnd);
            if (a.genio && a.tipo == Tipo::Ripristina) { tieniFotoPremuta(a.hwnd, a.da); liberaFoto(a.hwnd); }
            chiudiMiniatura(a);
            liberaFotoZoom(a);
            it = gAnim.erase(it);
        } else ++it;
    }
    if (gDockOk) gDock.finestraInVolo(std::any_of(gAnim.begin(), gAnim.end(), [](const Anim& a) {
        return a.zoom && !a.zoomAtteso && a.fase == 0 && MonitorFromRect(&a.a, MONITOR_DEFAULTTONEAREST) == gDock.monitorAttuale(); }));
    // (dopo il giro: la gelatina aspettava questa foto. Prima di passoGelatine, cosi' e' a schermo da questo fotogramma)
    if (gelatinaOra && !gelatinaDi(gelatinaOra)) suInizioSpostamento(gelatinaOra);
    // (sicurezza: lo scudo non resta mai senza la sua animazione, o prenderebbe i clic per niente)
    if (gScudoDi && (!animDi(gScudoDi) || IsIconic(gScudoDi))) { const HWND h = gScudoDi; lasciaVolo(h); togliScudo(h); }
    passoGelatine(t, elementi);
    passoAperture(t);
    passoApertureComposte(t, elementi);
    passoChiusure(t, elementi);
    elementiCambioDesktop(t, elementi);   // (per ultimo: la foto del desktop di prima copre tutto, sotto il dock)
    bool miniature = false;
    for (auto& a : gAnim) if (a.thumb && !a.vetrina) miniature = true;   // quelle con la finestrella sua non usano l'overlay
    mostraOverlay(miniature);
    if (gGenioOk) {
        if (!elementi.empty() || serveGenio) {
            const double t1 = ora();
            // Verso e dal dock si vola sopra di lui, tranne dove c'e' il suo vetro (vedi genio::Motore::sopraDi); tutto il
            // resto (ingrandimenti, cambio di desktop, che copre lo schermo intero) resta sotto
            HWND sopra = nullptr;
            if (gDockOk && genio::provaPresent != 6 && genio::provaPresent != 7 && !cambioDesktopAttivo() &&
                std::any_of(gAnim.begin(), gAnim.end(), [](const Anim& a) { return a.genio; }) &&
                gDock.vetroDaScansare(gGenio.ritaglio, gGenio.raggioRitaglio)) sopra = gDock.finestraIcone();
            if (!gGenio.visibile) { gGenio.sotto = gDockOk ? gDock.finestraPiuBassa() : nullptr; provaVetroDock(true); }
            gGenio.ordina(sopra);
            if (gDockOk) gDock.restaSotto(sopra ? gGenio.finestraPer(gGenio.ritaglio) : nullptr);
            gGenio.mostra(true); gGenio.disegna(elementi);
            // (oltre un fotogramma a 60 Hz: il disegno comprende l'attesa del vblank, e a 12 ms ogni fotogramma normale
            // di un portatile a 60 Hz finiva nel registro, 179 righe su 4000)
            if (gLog && ora() - t1 > 0.020) logf("disegno lento: %.1f ms (%.1f nel Present)", (ora() - t1) * 1000, gGenio.tempoPresent() * 1000);
        }
        // finite le animazioni l'overlay va sempre svuotato e nascosto, anche se in questo passo ha appena disegnato
        // (anche le coperture delle finestre nuove ancora da rendere trasparenti tengono l'overlay: prima venivano
        // svuotate nello stesso fotogramma in cui erano disegnate, R20261121-001054-S16)
        if (gGenio.visibile && ((gAnim.empty() && gGelatine.empty() && !chiusureAttive() && !copertureAttive() && !apertureComposteAttive() && !cambioDesktopAttivo()) || (elementi.empty() && !serveGenio))) { gGenio.svuota(); chiudiGenio(); }
    }
}

// ---------------------------------------------------------------------------------------------
// Eventi

// La parte visibile di h si vede intera sullo schermo: dentro un solo monitor, opaca e senza altre finestre sopra
// (la capsula e gli angoli di FluidWin si', sono gia' quello che si vede). Allora la sua foto si prende dallo schermo
static bool scopertaSulloSchermo(HWND h, const RECT& v) {
    auto no = [h](const char* perche) { logf("foto %p non dallo schermo: %s", h, perche); return false; };
    if (!IsWindowVisible(h) || IsIconic(h) || GetPropW(h, PROP_NASCOSTA)) return no("nascosta o trasparente");
    // esclusa dalla cattura (password manager, app con "sicurezza schermo"): dallo schermo si prenderebbe quello che c'e'
    // dietro, e il genio animerebbe il desktop al suo posto (la gelatina gia' la rispettava)
    if (DWORD aff = WDA_NONE; GetWindowDisplayAffinity(h, &aff) && aff != WDA_NONE) return no("protetta dalla cattura");
    if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) {
        BYTE alfa = 255; DWORD fl = 0;
        if (!GetLayeredWindowAttributes(h, nullptr, &alfa, &fl) || ((fl & LWA_ALPHA) && alfa < 255)) return no("layered");
    }
    // Tutta dentro gli schermi, anche a cavallo di due (lo schermo intero del desktop li contiene tutti): le parti che
    // cadono sui monitor, che non si sovrappongono, sommate devono fare tutto il rettangolo. Prima si chiedeva un solo
    // monitor e una finestra fra due schermi affiancati perdeva la foto di ripiego (R20261121-121040-S1)
    if (IsRectEmpty(&v)) return no("vuota");
    struct Somma { RECT v; long long area = 0; } sm{v};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM p) -> BOOL {
        Somma* s = (Somma*)p; RECT y;
        if (IntersectRect(&y, &s->v, r)) s->area += (long long)(y.right - y.left) * (y.bottom - y.top);
        return TRUE;
    }, (LPARAM)&sm);
    if (sm.area != (long long)(v.right - v.left) * (v.bottom - v.top)) return no("in parte fuori dagli schermi");
    RECT x;
    for (HWND w = GetWindow(h, GW_HWNDPREV); w; w = GetWindow(w, GW_HWNDPREV)) {
        if (!IsWindowVisible(w)) continue;
        BOOL nascosta = FALSE; DwmGetWindowAttribute(w, DWMWA_CLOAKED, &nascosta, sizeof(nascosta));
        RECT r; if (nascosta || !GetWindowRect(w, &r)) continue;
        // finestre con una regione (il dock: larga quanto lo schermo, ma si vede solo dove sono dock e isola, e da
        // nascosto la regione e' vuota): conta solo la regione
        RECT rg; const int tipo = GetWindowRgnBox(w, &rg);
        if (tipo == NULLREGION) continue;
        if (tipo == SIMPLEREGION || tipo == COMPLEXREGION) { OffsetRect(&rg, r.left, r.top); r = rg; }
        if (!IntersectRect(&x, &r, &v)) continue;
        wchar_t k[64] = L""; GetClassNameW(w, k, 64);
        if (!wcscmp(k, L"FluidWin.Capsula") || !wcscmp(k, L"FluidWin.Angolo")) continue;
        // sovrapposizioni che non coprono: del tutto trasparenti (alfa 0), e quelle di NVIDIA Overlay (CEF-OSC-WIDGET,
        // layered + WS_EX_TRANSPARENT, grandi quanto lo schermo sopra tutto): ogni foto passava da PrintWindow, 20-40 ms
        // per finestra sul thread principale, e Win+D scattava. Solo quella classe: le altre attraversabili (bordo di
        // PowerToys o di Teams, l'overlay del genio di FluidWin) disegnano davvero e finirebbero nella foto
        if (const LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE); ex & WS_EX_LAYERED) {
            BYTE a = 255; DWORD fl = 0;
            if (GetLayeredWindowAttributes(w, nullptr, &a, &fl) && (fl & LWA_ALPHA) && a == 0) continue;
            if ((ex & WS_EX_TRANSPARENT) && !wcscmp(k, L"CEF-OSC-WIDGET")) continue;
        }
        if (gLog) { char b[120]; snprintf(b, 120, "coperta da %ls", k); return no(b); }
        return false;
    }
    return true;
}

// Copia identica sopra la finestra e finestra resa trasparente sotto di lei: la riduzione che segue sara' col genio
static bool preparaCopia(HWND h, InfoFinestra& i) {
    if (schermoInteroAttivo()) return false;
    // finestra appena trascinata (la gelatina sta ancora finendo): la sua foto, gia' con la capsula, serve al genio.
    // Rifarla adesso non si puo': la finestra e' ancora trasparente, o lo e' appena stata (la foto verrebbe nera)
    bool daGelatina = false;
    for (auto it = gGelatine.begin(); it != gGelatine.end(); ++it) {
        if (it->hwnd != h) continue;
        if (it->fase < 2) return false;   // ancora trascinata
        liberaFoto(h);
        // con il contenuto vivo, l'ultima immagine (com'e' la finestra adesso) invece della foto di inizio trascinamento
        genio::Immagine& usata = it->vivaPronta ? it->viva : it->foto;
        genio::Immagine& altra = it->vivaPronta ? it->foto : it->viva;
        altra.libera();
        if (it->nascosta) {
            // il contenuto vivo non ha mipmap (vedi aggiornaViva): il genio lo rimpicciolisce, se ne fa una copia con le
            // mipmap, una volta sola. Non riuscita: va lo stesso, solo meno morbida mentre rimpicciolisce
            genio::Immagine m;
            if (it->vivaPronta && gGenio.copiaLivello0(usata, m, true)) { usata.libera(); gFoto[h] = m; }
            else gFoto[h] = usata;
            alfaFinestra(h, 255); daGelatina = true;
        }
        else usata.libera();
        gGelatine.erase(it);
        logf("genio: foto presa dalla gelatina %p", h);
        break;
    }
    RECT ic;
    if (!daGelatina) {
        if (!nascondibile(h)) return false;   // non potremmo renderla trasparente
        if (GetPropW(h, PROP_NASCOSTA)) return false;   // gia' in mano a un'altra animazione
        // foto per l'effetto genio (pochi millisecondi), se la barra e' in basso. Va fatta PRIMA di rendere
        // la finestra layered: subito dopo la sua superficie viene ricreata e la foto verrebbe nera.
        gGenio.fotoDaSchermo = false;
        if (gGenioOk && iconaBarra(h, ic) && !gGenio.cattura(h, i.visibile, gFoto[h], true)) liberaFoto(h);
    }
    const bool conFoto = gFoto.count(h) != 0;
    Anim* a = nuovaAnim(h, Tipo::Pronta, i.visibile, i.visibile, i, 255, !conFoto);
    if (!a) { liberaFoto(h); return false; }
    GetWindowRect(h, &a->fin);
    if (conFoto) {
        // Presenta la stessa foto che andra' verso il dock prima che WS_EX_LAYERED cambi la superficie reale.
        // Una miniatura viva poteva perdere la superficie nello stesso fotogramma in cui la finestra cambiava stile.
        a->genio = true;
        passo(tempoProssimoFotogramma());
        if (!gGenio.visibile || gGenio.perso || FAILED(DwmFlush()) || !animDi(h)) {
            annullaAnimDi(h); liberaFoto(h); return false;
        }
        logf("pronta %p: foto composta prima della trasparenza", h);
    }
    spegniTransizioniNative(h);     // la riduzione sara' istantanea, sotto la copia gia' pronta
    if (!rendiLayered(h, 255)) { annullaAnimDi(h); riaccendiTransizioniNative(h); liberaFoto(h); return false; }
    logf("pronta %p genio=%d schermo=%d", h, (int)gFoto.count(h), (int)gGenio.fotoDaSchermo);
    return true;
}

// Clic per ridurre mentre la finestra sta ancora ricomparendo col genio: invece di lasciare la riduzione
// a Windows (senza animazione) la foto si ferma e poi torna indietro da dove e' arrivata
static bool invertiRipristino(HWND h) {
    Anim* a = animDi(h);
    // (una finestra che sta crescendo non ha un'icona da cui e' uscita: si riduce come vuole Windows)
    if (!a || a->tipo != Tipo::Ripristina || !a->genio || a->cresce || !gFoto.count(h)) return false;
    a->catturaGenio.reset();
    a->tipo = Tipo::Pronta; a->fase = 0; a->t0 = a->tFase = ora();
    alfaFinestra(h, 0);
    logf("ripristino invertito %p a p=%.2f", h, a->pGenio);
    return true;
}

// App con i tasti della barra del titolo disegnati da loro dentro la finestra (Discord e altre app Electron senza
// cornice): il loro hit test dice "zona normale" anche sul tasto "riduci", e la riduzione non si poteva prevedere
// (niente genio: la finestra spariva di colpo). A un clic nell'angolo in alto a destra di queste finestre si fa solo
// la foto (pochi ms, nient'altro cambia); se entro 2 s la finestra si riduce, il genio parte da quella foto
struct FotoDelClic { HWND h = nullptr; genio::Immagine foto; RECT vis{}; double t = 0; };
static FotoDelClic gFotoClic;

static void liberaFotoClic() { gFotoClic.foto.libera(); gFotoClic.h = nullptr; }

// Premuta nella zona dei tasti mentre stava ancora tornando dal dock: la preparazione rinuncia (c'e' un'altra animazione), e se
// era "riduci" la finestra spariva di colpo (3 volte su 10 sul PC AMD, cliccando negli ultimi 0,1 s del ripristino).
// Se il ripristino finisce prima che la finestra si riduca, la foto del volo resta come foto del clic
static HWND gPremutaInVolo = nullptr;
static double gTPremutaInVolo = -1e9;
// (solo la zona dei tasti: premendo la barra e trascinando, la foto restava con la posizione di prima)
static void segnaPremutaInVolo(HWND h) {
    if (const Anim* v = animDi(h); v && v->genio && v->tipo == Tipo::Ripristina) { gPremutaInVolo = h; gTPremutaInVolo = ora(); }
}
static void tieniFotoPremuta(HWND h, const RECT& vis) {
    if (h != gPremutaInVolo) return;
    gPremutaInVolo = nullptr;
    const auto f = gFoto.find(h);
    if (ora() - gTPremutaInVolo > 1.0 || f == gFoto.end() || !f->second.srv) return;
    liberaFotoClic();
    gFotoClic.foto = f->second; f->second = {};
    gFotoClic.h = h; gFotoClic.vis = vis; gFotoClic.t = ora();
    logf("premuta durante il ripristino %p: la foto resta per la riduzione", h);
}

static void fotoDelClic(HWND h, const InfoFinestra& i, POINT pt) {
    const double sc = scalaFinestra(h);
    if (pt.x < i.visibile.right - (LONG)(240 * sc) || pt.y > i.visibile.top + (LONG)(56 * sc)) return;
    RECT ic;
    if (!gGenioOk || !nascondibile(h) || GetPropW(h, PROP_NASCOSTA) || schermoInteroAttivo() || !iconaBarra(h, ic)) return;
    liberaFotoClic();
    const double t0 = ora();
    if (!gGenio.cattura(h, i.visibile, gFotoClic.foto, true)) { gFotoClic.foto.libera(); return; }
    gFotoClic.h = h; gFotoClic.vis = i.visibile; gFotoClic.t = ora();
    logf("foto del clic %p (tasti disegnati dall'app) in %.1f ms", h, (ora() - t0) * 1000);
}

// Foto per una chiusura non preparata (vedi avviaChiusura): quella della preparazione dell'ingrandimento fatta alla
// pressione nella zona dei tasti disegnati dall'app (che si annulla: la finestra torna come prima, se ricompare), o
// quella del clic. Vuota se non ce n'e'
static genio::Immagine fotoPerChiusura(HWND h, RECT& da) {
    genio::Immagine f;
    if (Anim* a = animDi(h); a && a->zoomAtteso && a->fotoPrima.srv && !a->chiudi) {
        f = a->fotoPrima; a->fotoPrima = {}; da = a->da;
        annullaAnimDi(h);
    } else if (gFotoClic.h == h && gFotoClic.foto.srv && ora() - gFotoClic.t <= 2.0) {
        f = gFotoClic.foto; gFotoClic.foto = {}; gFotoClic.h = nullptr; da = gFotoClic.vis;
    }
    return f;
}

// riduzione non prevista subito dopo un clic in alto a destra: genio dalla foto del clic
static bool riduciDallaFotoDelClic(HWND h) {
    if (gFotoClic.h != h || !gFotoClic.foto.srv || ora() - gFotoClic.t > 2.0) return false;
    if (gPausa || !gMovimento || !impostazioni::valori().genio || schermoInteroAttivo()) { liberaFotoClic(); return false; }
    InfoFinestra* i = traccia(h);
    RECT ic;
    if (!i || !iconaBarra(h, ic)) { liberaFotoClic(); return false; }
    spegniTransizioniNative(h);
    if (!rendiLayered(h, 0)) { riaccendiTransizioniNative(h); liberaFotoClic(); return false; }   // trasparente per il ripristino
    // senza miniatura DWM: il genio disegna dalla foto del clic. Prima se ne registrava una invisibile e si mostrava
    // l'overlay per niente, e se la registrazione falliva il genio saltava pur con la foto pronta (revisione G-04)
    Anim* a = nuovaAnim(h, Tipo::Riduci, gFotoClic.vis, ic, *i, 0, false);
    if (!a) { rendiVisibileFinestra(h); liberaFotoClic(); return false; }
    liberaFoto(h);
    gFoto[h] = gFotoClic.foto; gFotoClic.foto = {}; gFotoClic.h = nullptr;   // (la foto passa al genio)
    a->fase = 0; a->genio = true; a->fotogrammiGenio = 0; a->t0 = tempoProssimoFotogramma();
    logf("riduci %p genio dalla foto del clic, bersaglio %ld,%ld-%ld,%ld", h, ic.left, ic.top, ic.right, ic.bottom);
    if (gDockOk) SetTimer(gMessaggi, 2, 80, nullptr);
    return true;
}

// Ingrandimento e ripristino preparati prima che l'app cambi misura (vedi "Clic trattenuti" in cima): alla pressione
// su un tasto della barra (o al primo clic sulla barra, per il doppio clic) parte la foto della finestra in un thread
// (stampa::avvia: PrintWindow con limite, il thread principale non aspetta). Quando c'e' (e, per il doppio clic, solo
// alla seconda pressione) la foto va a schermo sopra la finestra; dopo due fotogrammi a schermo la finestra diventa
// layered ad alfa 1: invisibile sotto la foto ma ancora cliccabile (ad alfa 0 il clic passerebbe alla finestra sotto:
// misurato con WindowFromPoint; le Impostazioni non catturano il mouse). Solo allora ripartono i clic trattenuti e
// l'app si ingrandisce: sullo schermo c'e' gia' la foto ferma alla misura di prima. Se la finestra cambia misura prima
// della copertura (l'app ha fatto da sola, il gancio ha rimandato per scadenza) non si anima: la misura nuova si e' gia'
// vista e un'animazione dalla vecchia sarebbe lo sfarfallio. Ordine misurato: prima la foto a schermo, poi lo stile
// layered (cambiarlo su una finestra ingrandita la fa sparire per un fotogramma)

// stesso livello di integrita' di FluidWin o piu' basso: i clic rimandati con SendInput le arrivano (UIPI li scarta
// in silenzio verso una finestra elevata, e il clic andrebbe perso). Nel dubbio no
static bool livelloRaggiungibile(HWND h) {
    auto livello = [](HANDLE p) -> DWORD {
        HANDLE t = nullptr; DWORD rid = MAXDWORD;
        if (!OpenProcessToken(p, TOKEN_QUERY, &t)) return MAXDWORD;
        BYTE buf[64]; DWORD n = 0;
        if (GetTokenInformation(t, TokenIntegrityLevel, buf, sizeof(buf), &n)) {
            PSID sid = ((TOKEN_MANDATORY_LABEL*)buf)->Label.Sid;
            rid = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
        }
        CloseHandle(t);
        return rid;
    };
    static const DWORD mio = livello(GetCurrentProcess());
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return false;
    const DWORD suo = livello(p);
    CloseHandle(p);
    return mio != MAXDWORD && suo != MAXDWORD && suo <= mio;
}

// La barra ha tasti che l'hit test riconosce (HTMINBUTTON/HTMAXBUTTON/HTCLOSE: DWM, Chromium, Electron con
// titleBarOverlay, WinUI, Impostazioni)? Si chiede una volta per finestra, lungo la fascia in alto a destra. Se no
// (Discord, Epic Games Launcher: HTCLIENT anche sui tasti) la pressione nella zona dei tasti si prepara comunque
static std::unordered_map<HWND, bool> gTastiHT;
static bool tastiDaHitTest(HWND h, const RECT& v, double sc) {
    if (auto it = gTastiHT.find(h); it != gTastiHT.end()) return it->second;
    bool si = false;
    for (int k = 1; k <= 16 && !si; k++) {
        const POINT p = {v.right - (LONG)(k * 12 * sc), v.top + (LONG)(12 * sc)};
        DWORD_PTR c = 0;
        if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &c)) return false;   // (non si ricorda)
        // (anche la finestra figlia sotto il punto: la barra di Esplora file e' una figlia)
        if (c == HTCLIENT) if (HWND f = WindowFromPoint(p); f && f != h && GetAncestor(f, GA_ROOT) == h) SendMessageTimeoutW(f, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &c);
        si = c == HTMINBUTTON || c == HTMAXBUTTON || c == HTCLOSE;
    }
    gTastiHT[h] = si;
    logf("barra di %p: tasti %s", h, si ? "riconosciuti dall'hit test" : "disegnati dall'app (zona dei tasti)");
    return si;
}

// coprire: subito (tasto) o solo alla seconda pressione (primo clic sulla barra)
static bool preparaZoom(HWND h, const InfoFinestra& i, bool coprire, const char* perche) {
    if (!zoomAnimato() || invio::bloccato()) return false;   // (senza invii il rilascio trattenuto non tornerebbe)
    // Un ingrandimento ancora in corso o una gelatina che si assesta (lasciata) non fanno piu' rinunciare: finiscono
    // adesso (la finestra torna opaca alla sua misura vera) e si prepara da li'. Prima si rinunciava e l'ingrandimento
    // partiva senza animazione (registro: 3 casi su 4 erano questi). Solo con 'coprire': la foto del primo clic sulla
    // barra non deve fermare una gelatina (il clic che la fa partire)
    // Non si chiude e si ricomincia (la finestra tornerebbe opaca e lo stile layered dovrebbe essere tolto prima di
    // poterla ricoprire: "stile layered ancora da togliere", misurato): si EREDITANO la copertura e l'immagine che e'
    // a schermo adesso. La finestra resta invisibile sotto, senza un fotogramma scoperto
    if (coprire && h != gInSpostamento && h != gDaIngrandita) {
        genio::Immagine eredita; const char* daChi = nullptr;
        // (solo se la finestra e' davvero ancora nascosta e lo stile layered non si sta togliendo: nelle fasi finali
        // dell'ingrandimento la finestra vera e' gia' tornata, e una copertura "ereditata" non coprirebbe niente:
        // R20261116-010212-S4)
        const bool coperta = GetPropW(h, PROP_NASCOSTA) && !GetPropW(h, PROP_STILE);
        if (Anim* p = animDi(h); coperta && p && p->zoom && !p->zoomAtteso && !p->chiudi) {
            genio::Immagine& u = p->fotoZ.srv ? p->fotoZ : p->fotoPrima;   // la foto alla misura nuova, se c'e' gia'
            eredita = u; u = {};
            chiudiMiniatura(*p); liberaFotoZoom(*p);
            for (auto it = gAnim.begin(); it != gAnim.end(); ++it) if (&*it == p) { gAnim.erase(it); break; }
            daChi = "dell'ingrandimento in corso";
        } else if (Gelatina* g = gelatinaDi(h); coperta && g && g->lasciata && g->nascosta) {
            genio::Immagine& u = g->vivaPronta ? g->viva : g->foto;          // com'e' la finestra adesso
            genio::Immagine& altra = g->vivaPronta ? g->foto : g->viva;
            eredita = u; u = {}; altra.libera(); fermaViva(*g);
            for (auto it = gGelatine.begin(); it != gGelatine.end(); ++it) if (&*it == g) { gGelatine.erase(it); break; }
            daChi = "della gelatina";
        }
        if (daChi) {
            RECT wr{};
            if (!eredita.srv || !GetWindowRect(h, &wr)) {   // (senza immagine: torna com'era, e niente animazione)
                eredita.libera(); rendiVisibileFinestra(h);
                logf("ingrandimento non preparato %p (%s): preso il posto %s senza immagine", h, perche, daChi);
                return false;
            }
            Anim n;
            n.hwnd = h; n.tipo = Tipo::Ripristina; n.zoom = true; n.zoomAtteso = true; n.coprire = true;
            n.da = n.attuale = n.a = i.visibile; n.fin = wr; n.zoomAllaPressione = IsZoomed(h) != FALSE;
            n.t0 = n.tFase = n.tCoperta = ora(); n.tLimite = n.t0 + GetDoubleClickTime() / 1000.0;
            n.sorgente = sorgenteDa(i); n.wrRilettura = wr;
            n.fotoPrima = eredita;
            n.passati = passatiFinora();
            n.attesa = 3;   // gia' coperta
            alfaFinestra(h, ALFA_INVISIBILE);
            gAnim.push_back(n);
            // (gia' coperta: niente da trattenere. Prima qui si armava l'attesa del rilascio, che nessuno sbloccava
            // piu' fino alla scadenza del gancio: R20261116-010212-S2)
            rimandaTrattenuti(h);
            PostMessageW(gMessaggi, WM_NULL, 0, 0);
            logf("ingrandimento preparato %p (%s): preso il posto %s, copertura ereditata", h, perche, daChi);
            return true;
        }
    }
    // (ogni rinuncia nel registro: per capire le finestre che non si animano)
    const char* no = animDi(h) ? "un'altra animazione in corso" : gelatinaDi(h) ? "gelatina in corso" : aperturaDi(h) ? "appena aperta" :
                     (h == gDaIngrandita || h == gInSpostamento) ? "in trascinamento" : !IsWindowVisible(h) ? "non visibile" :
                     !nascondibile(h) ? "trasparente per conto suo" : GetPropW(h, PROP_NASCOSTA) ? "gia' nascosta" :
                     GetPropW(h, PROP_STILE) ? "stile layered ancora da togliere" : nullptr;
    if (no) { logf("ingrandimento non preparato %p (%s): %s", h, perche, no); return false; }
    if (!livelloRaggiungibile(h)) { logf("ingrandimento non preparato %p: finestra di un altro livello (elevata?)", h); return false; }
    RECT wr; if (!GetWindowRect(h, &wr) || wr.right <= wr.left || wr.bottom <= wr.top) return false;
    Anim n;
    n.hwnd = h; n.tipo = Tipo::Ripristina; n.zoom = true; n.zoomAtteso = true; n.coprire = coprire;
    n.da = n.attuale = n.a = i.visibile; n.fin = wr; n.zoomAllaPressione = IsZoomed(h) != FALSE;
    n.t0 = n.tFase = ora(); n.tLimite = n.t0 + GetDoubleClickTime() / 1000.0;
    n.sorgente = sorgenteDa(i);
    n.passati = passatiFinora();
    n.wrRilettura = wr;
    n.rilettura = stampa::avvia(h, wr.right - wr.left, wr.bottom - wr.top, THREAD_PRIORITY_ABOVE_NORMAL);
    if (!n.rilettura) { logf("ingrandimento non preparato %p (%s): foto non avviata (%s)", h, perche, IsHungAppWindow(h) ? "app che non risponde" : "un'altra foto della finestra in corso"); return false; }
    gAnim.push_back(n);
    if (coprire) attendiRilascio(h);   // un rilascio veloce aspetta la copertura
    PostMessageW(gMessaggi, WM_NULL, 0, 0);
    logf("ingrandimento preparato %p (%s)", h, perche);
    return true;
}

// stato della finestra in primo piano per Win+frecce (vedi gFgZoom)
static void aggiornaFgZoom() {
    HWND f = GetForegroundWindow();
    // Alt+F4 lo lascia a Windows sulle finestre che FluidWin non raggiunge (elevate: il SC_CLOSE postato non arriva, e
    // il tasto vero era gia' stato inghiottito, R20261121-001054-S12). Il gancio legge solo questo valore
    const HWND r = f ? GetAncestor(f, GA_ROOT) : nullptr;
    const bool raggiungibile = r && livelloRaggiungibile(r);   // (una volta sola: apre il processo dell'app)
    gFgNonRaggiungibile = (r && !raggiungibile) ? r : nullptr;
    int st = 0;
    if (f && zoomAnimato() && finestraApp(f) && !IsIconic(f) && IsWindowVisible(f)) {
        if (IsZoomed(f)) st = 2;
        else if (GetWindowLongPtrW(f, GWL_STYLE) & WS_MAXIMIZEBOX) {
            // agganciata (Snap) se la misura non e' quella "normale" ricordata da Windows: li' Win+Su fa altro
            WINDOWPLACEMENT wp{}; wp.length = sizeof(wp); RECT wr;
            if (GetWindowPlacement(f, &wp) && GetWindowRect(f, &wr) && wp.showCmd == SW_SHOWNORMAL &&
                wr.right - wr.left == wp.rcNormalPosition.right - wp.rcNormalPosition.left &&
                wr.bottom - wr.top == wp.rcNormalPosition.bottom - wp.rcNormalPosition.top) st = 1;
        }
        if (st && !raggiungibile) st = 0;   // (WM_SYSCOMMAND verso una finestra elevata non arriva)
    }
    gFgStato = st; gFgZoom = st ? f : nullptr;
    gFgAff = (gAffAttivo && f && finestraApp(f) && !IsIconic(f) && IsWindowVisible(f) && (GetWindowLongPtrW(f, GWL_STYLE) & WS_THICKFRAME) && raggiungibile) ? f : nullptr;
    if (gDoppioH && f != gDoppioH) { if (Anim* v = animDi(gDoppioH); v && v->zoomAtteso && !v->coprire) annullaAnimDi(gDoppioH); gDoppioH = nullptr; disarmaDoppioClic(); }
}

// Win+Su / Win+Giu trattenuti dal gancio (wParam: comando, lParam: finestra)
static void suZoomTasto(UINT comando, HWND h) {
    smettiProposte(); lasciaArrivo(h);
    if (!IsWindow(h)) return;
    InfoFinestra* i = traccia(h);
    if (i && leggiRettangoli(h, *i) && !animDi(h) && preparaZoom(h, *i, true, comando == SC_MAXIMIZE ? "Win+Su" : "Win+Giu")) {
        if (Anim* a = animDi(h)) { comandoPreparato(*a, comando, RECT{}); return; }
    }
    // non preparata: il comando subito, come avrebbe fatto Windows
    PostMessageW(h, WM_SYSCOMMAND, comando, 0);
    logf("Win+freccia su %p senza preparazione: comando dato subito", h);
}

// Pressione e rilascio del tasto sinistro (dal gancio): pressione nella fascia della barra di una finestra d'app ->
// tasto ingrandisci (hit test o rettangolo di DWM), zona dei tasti delle barre disegnate dall'app, o barra (primo clic
// di un possibile doppio clic)
static HWND gUltimaPressione = nullptr;
// Tasto riduci premuto: la copia per il genio si prepara alla pressione. Prima la preparava solo suCattura, quando
// l'app cattura il mouse sul tasto: Impostazioni e le altre app di Windows (ApplicationFrameWindow) non lo catturano,
// e si riducevano con l'animazione di Windows (disegnata da DWM sopra tutto, anche sopra il notch: segnalato
// dall'utente, misurato "riduzione nativa" dopo una pressione con hit test 8). Le app che catturano il mouse non
// cambiano: suCattura trova la copia gia' pronta. Se la riduzione non arriva, la copia si smonta dopo il rilascio
// (vedi sotto, come fa suFineCattura per le altre)
static void preparaRiduzioneAllaPressione(HWND h, InfoFinestra& i) {
    if (!impostazioni::valori().genio || !gMovimento) return;
    const Anim* in = animDi(h);
    if (in && in->zoomAtteso && !in->coprire) { annullaAnimDi(h); in = nullptr; }   // (solo la foto di un doppio clic)
    if (in && !(in->tipo == Tipo::Ripristina && in->genio)) return;
    if (in) invertiRipristino(h); else preparaCopia(h, i);
}

static void suSinistro(WPARAM w, POINT pt) {
    if (w & 16) { logf("clic trattenuti: un invio a Windows non torna, non si trattiene piu' niente finche' non si sblocca"); return; }
    if (w & 4) { logf("clic trattenuti rimandati dal gancio (scaduti)"); return; }
    if (w & 8) { logf("clic trattenuti: SendInput ne ha messi solo %d", (int)(LPARAM)pt.x); return; }
    const bool giu = (w & 1) != 0, trattenuto = (w & 2) != 0;
    if (giu) { gPremuto = pt; gPremutoT = ora(); gPremutoH = nullptr; }
    if (trattenuto) logf("clic trattenuti: %s in %ld,%ld%s", giu ? "pressione" : "rilascio", pt.x, pt.y, (w & 64) ? " (il cursore era rimasto indietro)" : "");
    if (!giu) {
        // rilascio: da qui la preparazione aspetta il cambio di misura per poco (vedi il passo)
        if (Anim* a = gUltimaPressione ? animDi(gUltimaPressione) : nullptr; a && a->zoomAtteso && a->coprire && a->fase == 0) { a->fase = 1; a->tFase = ora(); }
        // copia del tasto riduci preparata alla pressione: senza riduzione entro ANNULLA_DOPO dal rilascio si smonta
        // (le app che non catturano il mouse non danno la fine della cattura; vedi preparaRiduzioneAllaPressione)
        if (Anim* a = gUltimaPressione ? animDi(gUltimaPressione) : nullptr; a && a->tipo == Tipo::Pronta && a->fase == 0) { a->fase = 1; a->tFase = ora(); }
        return;
    }
    // Una pressione dietro a un rilascio trattenuto: aspetta con lui, non lo fa ripartire. Prima il via libera arrivava
    // subito, la finestra cambiava misura scoperta (niente animazione) e il rilascio di questa pressione restava indietro
    if (trattenuto && !(w & 32)) return;
    if (trattenuto) {
        // seconda pressione sulla barra, trattenuta dal gancio: ora si copre, poi riparte
        Anim* a = gDoppioH ? animDi(gDoppioH) : nullptr;
        gUltimaPressione = gDoppioH; gDoppioH = nullptr;
        if (a && a->zoomAtteso && !a->coprire && a->attesa < 3 && !a->chiudi) {
            a->coprire = true; a->fase = 0; attendiRilascio(a->hwnd); logf("doppio clic sulla barra di %p: si copre", a->hwnd);
            // con lo Snap di Windows spento il doppio clic sulla barra di un'ingrandita non la ripristina piu' (provato:
            // SPI_SETWINARRANGING a 0 resta ingrandita, a 1 si ripristina): il comando lo da' FluidWin, a copertura
            // pronta. (Se l'app la ripristina da se', SC_RESTORE su una finestra normale non fa niente)
            // La seconda pressione trattenuta allora non si rimanda: il ripristino lo fa il comando, e rimandata
            // cadrebbe su quello che sta sotto la finestra gia' tornata piccola (vedi scartaTrattenuti)
            if (gAffAttivo && IsZoomed(a->hwnd)) { a->scartaClic = true; comandoPreparato(*a, SC_RESTORE, RECT{}); }
        }
        else rimandaTrattenuti(nullptr);
        PostMessageW(gMessaggi, WM_NULL, 0, 0);
        return;
    }
    gUltimaPressione = nullptr;
    staccaForse(pt);   // (anche con le animazioni spente: e' un comportamento, non un effetto)
    if (gPausa || !zoomAnimato()) return;
    HWND h = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    if (!h || IsIconic(h) || !finestraApp(h)) return;
    if (gDoppioH && gDoppioH != h) { if (Anim* v = animDi(gDoppioH); v && v->zoomAtteso && !v->coprire) annullaAnimDi(gDoppioH); gDoppioH = nullptr; disarmaDoppioClic(); }
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) return;
    const double sc = scalaFinestra(h);
    // (fuori dal rettangolo visibile: il bordo per ridimensionare. Lo si segna, se no affiancaInizio rifarebbe l'hit test
    // li' con la finestra gia' allargata, e un ridimensionamento veloce passerebbe per uno spostamento; N4)
    if (!PtInRect(&i->visibile, pt)) { gPremutoH = h; gPremutoColpo = HTBORDER; return; }
    if (pt.y > i->visibile.top + (LONG)(56 * sc)) return;
    gUltimaPressione = h;
    if (Anim* a = animDi(h); a && a->zoomAtteso) {
        if (a->coprire || a->chiudi) return;
        annullaAnimDi(h);   // primo clic gia' preparato e non seguito in tempo: si riparte da questo
    }
    DWORD_PTR colpo = 0;
    if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo)) { logf("pressione sulla barra di %p: hit test senza risposta", h); return; }
    // barra fatta da una finestra figlia (Esplora file di Windows 11: TITLE_BAR_SCAFFOLDING_WINDOW_CLASS; la radice dice
    // HTCLIENT ovunque): risponde lei. Si prendono solo le sue risposte da barra del titolo
    if (colpo == HTCLIENT) {
        if (HWND f = WindowFromPoint(pt); f && f != h && GetAncestor(f, GA_ROOT) == h) {
            DWORD_PTR cf = 0;
            if (SendMessageTimeoutW(f, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &cf) &&
                (cf == HTMAXBUTTON || cf == HTMINBUTTON || cf == HTCLOSE || cf == HTCAPTION)) colpo = cf;
        }
    }
    if (gLog) logf("pressione sulla barra di %p a %ld,%ld: hit test %d", h, pt.x, pt.y, (int)colpo);
    gPremutoH = h; gPremutoColpo = colpo;
    bool ingrandisci = colpo == HTMAXBUTTON;
    if (!ingrandisci && colpo != HTCLIENT) {
        // barre classiche: il rettangolo del tasto disegnato da DWM. Il loro hit test sui tasti di Windows 11 risponde
        // spesso HTCAPTION (geometria vecchia): misurato, il clic sul tasto finiva tra i "clic sulla barra"
        TITLEBARINFOEX tb{}; tb.cbSize = sizeof(tb);
        DWORD_PTR ok = 0;
        const bool letta = SendMessageTimeoutW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb, SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &ok) != 0;
        auto sul = [&](int k) { return letta && tb.rgrect[k].right > tb.rgrect[k].left && PtInRect(&tb.rgrect[k], pt) && !(tb.rgstate[k] & STATE_SYSTEM_INVISIBLE); };
        ingrandisci = sul(3);
        // riduci (2) e chiudi (5): mai presi per la barra (la foto del possibile doppio clic bloccava la preparazione del
        // genio, misurato su Free Download Manager: riduzione senza genio). Si preparano qui, alla pressione
        if (!ingrandisci && sul(5)) { preparaChiusura(h); return; }   // (vedi sotto)
        if (!ingrandisci && sul(2)) { preparaRiduzioneAllaPressione(h, *i); return; }
    }
    // chiudi: la foto per l'animazione si fa qui, alla pressione. Prima la faceva solo suCattura, e le app che non
    // catturano il mouse sul tasto (Impostazioni e le altre app di Windows) si chiudevano senza animazione
    // (se il rettangolo di DWM dice "ingrandisci", vale lui: sulle finestre classiche ingrandite l'hit test di Windows
    // 11 risponde HTMINBUTTON anche sul tasto ripristina, misurato: hit test 8 a 1729,11. Con il controllo dell'hit test
    // prima, il ripristino col tasto non si animava mai)
    if (!ingrandisci && colpo == HTCLOSE) { preparaChiusura(h); return; }
    if (!ingrandisci && colpo == HTMINBUTTON) { preparaRiduzioneAllaPressione(h, *i); return; }
    if (ingrandisci) { preparaZoom(h, *i, true, "tasto ingrandisci"); return; }
    // tasti disegnati dall'app (HTCLIENT): angolo in alto a destra, 170 x 48 punti. Puo' essere riduci, ingrandisci o
    // chiudi: si prepara lo stesso, e decide quello che succede (vedi suRiduci; chiusa o nascosta: si annulla)
    if (colpo == HTCLIENT && pt.x >= i->visibile.right - (LONG)(170 * sc) && pt.y <= i->visibile.top + (LONG)(48 * sc) && !tastiDaHitTest(h, i->visibile, sc)) {
        segnaPremutaInVolo(h);
        preparaZoom(h, *i, true, "zona dei tasti disegnati dall'app");
        return;
    }
    // barra (o, nelle barre disegnate dall'app come quella di Epic, la fascia alta "client"): solo la foto, per un
    // possibile doppio clic
    const bool barra = colpo == HTCAPTION || (colpo == HTCLIENT && pt.y <= i->visibile.top + (LONG)(36 * sc) && !tastiDaHitTest(h, i->visibile, sc));
    if (barra && preparaZoom(h, *i, false, "clic sulla barra: doppio clic possibile")) {
        gDoppioH = h;
        RECT fascia = i->visibile; fascia.bottom = std::min(fascia.bottom, fascia.top + (LONG)(56 * sc));
        armaDoppioClic(h, fascia, pt, GetDoubleClickTime());
    }
}

static void suCattura(HWND figlia) {
    if (gPausa) return;
    HWND h = GetAncestor(figlia, GA_ROOT);
    if (!h || IsIconic(h)) return;
    // Quasi ogni clic in qualsiasi app inizia una cattura del mouse: all'app si chiede qualcosa (messaggi che possono
    // aspettarla fino a 40 ms ciascuno) solo se il clic e' nella fascia della barra del titolo, dove stanno i tasti
    InfoFinestra* i = traccia(h);
    if (!i || !leggiRettangoli(h, *i)) return;
    POINT pt; GetCursorPos(&pt);
    if (!PtInRect(&i->visibile, pt) || pt.y > i->visibile.top + 120 * scalaFinestra(h)) return;
    // pulsante chiudi dell'app: foto per l'animazione di chiusura (parte solo se la finestra si chiude davvero)
    {
        DWORD_PTR colpo = 0;
        if (SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo) && colpo == HTCLOSE) { preparaChiusura(h); return; }
        // (il tasto ingrandisci lo prepara suSinistro, dal gancio del mouse: le Impostazioni non catturano il mouse)
    }
    if (!impostazioni::valori().genio || !gMovimento) return;
    // (una preparazione dell'ingrandimento con la sola foto, per un possibile doppio clic, non e' un'animazione: lascia
    // il posto al genio, ma solo se il clic e' davvero sul tasto riduci. Annullata a ogni clic sulla barra spegneva il
    // doppio clic che aveva appena armato: il primo clic sulla barra cattura il mouse anche lui)
    const Anim* in = animDi(h);
    const bool soloFoto = in && in->zoomAtteso && !in->coprire;
    if (soloFoto) in = nullptr;
    if (in && !(in->tipo == Tipo::Ripristina && in->genio)) return;
    // Barre del titolo classiche: il rettangolo dei pulsanti disegnati da DWM lo da' WM_GETTITLEBARINFOEX
    // (l'hit test classico usa una geometria diversa e sbaglia ai bordi). Barre disegnate dall'app
    // (Chromium, app moderne): rettangolo vuoto, ma il loro hit test risponde HTMINBUTTON in modo preciso.
    TITLEBARINFOEX tb{}; tb.cbSize = sizeof(tb);
    DWORD_PTR ok = 0;
    const bool classica = SendMessageTimeoutW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb, SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &ok) &&
                          tb.rgrect[2].right > tb.rgrect[2].left;
    if (classica) {
        if (!PtInRect(&tb.rgrect[2], pt)) return;
    } else {
        DWORD_PTR colpo = 0;
        if (!SendMessageTimeoutW(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 40, &colpo)) return;
        if (colpo == HTCLIENT && !in && !soloFoto) { fotoDelClic(h, *i, pt); return; }   // forse un tasto "riduci" disegnato dall'app
        if (colpo != HTMINBUTTON) return;
    }
    if (soloFoto) { logf("tasto riduci di %p: tolta la foto del doppio clic", h); annullaAnimDi(h); }
    if (in) invertiRipristino(h); else preparaCopia(h, *i);
}

// Riduzione chiesta dal dock (clic sull'icona dell'app gia' in primo piano): stessa copia del pulsante "_",
// poi la riduzione la chiediamo noi. false = non possibile, il dock usa la riduzione normale.
static bool riduciDalDock(HWND h) {
    if (gPausa || !gMovimento || !impostazioni::valori().genio || !h || IsIconic(h)) { logf("dock: riduzione nativa %p (pausa o genio spento)", h); return false; }
    if (animDi(h)) {
        if (!invertiRipristino(h)) { logf("dock: riduzione nativa %p (gia' in animazione)", h); return false; }
    } else {
        InfoFinestra* i = traccia(h);
        if (!i || !leggiRettangoli(h, *i) || !preparaCopia(h, *i)) { logf("dock: riduzione nativa %p (copia non pronta)", h); return false; }
    }
    // nessun pulsante premuto: se la riduzione non arriva entro ~0,4 s la copia si smonta da sola
    if (Anim* a = animDi(h)) { a->fase = 1; a->tFase = ora() + 0.25; }
    PostMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    PostMessageW(gMessaggi, WM_NULL, 0, 0);
    logf("riduzione dal dock %p", h);
    return true;
}

static void suFineCattura(HWND figlia) {
    HWND h = GetAncestor(figlia, GA_ROOT);
    if (const Gelatina* g = gelatinaDi(h); g && g->nascosta && g->fase == 0) alfaFinestra(h, ALFA_INVISIBILE);   // (senza cattura l'hit test torna a contare)
    Anim* a = animDi(h);
    if (a && a->tipo == Tipo::Pronta && a->fase == 0) {
        a->fase = 1; a->tFase = ora();
        logf("fine cattura %p", h);
    }
}

// Finestre ridotte senza passare da noi (tasti Win, menu della finestra, app che si riduce da sola): la riduzione
// resta quella di Windows, ma a riduzione finita la finestra si prepara come le nostre, cosi' ricompare col genio
static std::unordered_set<HWND> gDaAdottare;

static void adotta(HWND h) {
    if (gPausa || !gMovimento || !impostazioni::valori().genio || !IsWindow(h) || !IsIconic(h) || animDi(h) || !finestraApp(h)) return;
    if (!nascondibile(h)) return;   // layered per conto suo in un modo che non si puo' ripristinare
    spegniTransizioniNative(h);
    if (!rendiLayered(h, 0)) { riaccendiTransizioniNative(h); return; }
    logf("adottata %p", h);
}

static void suRiduci(HWND h) {
    Anim* a = animDi(h);
    // preparata e coperta da una pressione nella zona dei tasti disegnati dall'app, e invece era "riduci": la foto della
    // preparazione diventa quella del clic e il genio parte da li'. La finestra resta layered (non ricompare)
    if (a && a->zoomAtteso && a->attesa == 3 && a->fotoPrima.srv && !a->chiudi) {
        liberaFotoClic();
        gFotoClic.foto = a->fotoPrima; a->fotoPrima = {};
        gGenio.dalleMip(gFotoClic.foto);
        gFotoClic.h = h; gFotoClic.vis = a->da; gFotoClic.t = ora();
        liberaTrattenuti(*a);
        if (gDoppioH == h) { gDoppioH = nullptr; disarmaDoppioClic(); }
        for (auto it = gAnim.begin(); it != gAnim.end(); ++it) if (&*it == a) { liberaFotoZoom(*it); chiudiMiniatura(*it); gAnim.erase(it); break; }
        a = nullptr;
        if (riduciDallaFotoDelClic(h)) return;
    }
    if (!a && riduciDallaFotoDelClic(h)) return;   // tasto "riduci" disegnato dall'app (Discord)
    // ridotta dall'app mentre sta ancora tornando dal dock: il volo si inverte, come col tasto "riduci" di Windows
    if (a && !gPausa && gMovimento) invertiRipristino(h);
    if (!a || a->tipo == Tipo::Ripristina) {        // riduzione non anticipata: resta l'animazione nativa
        if (a) annullaAnimDi(h);
        if (!gPausa && finestraApp(h)) { gDaAdottare.insert(h); SetTimer(gMessaggi, 3, 450, nullptr); }
        logf("riduzione nativa %p", h);
        return;
    }
    if (a->tipo != Tipo::Pronta) return;
    if (a->genio) {
        // ripristino invertito: la foto riparte verso l'icona dal punto in cui era
        a->tipo = Tipo::Riduci; a->fase = 0; a->fotogrammiGenio = 0;
        a->t0 = tempoProssimoFotogramma() - inversaRiduzione(a->pGenio) * DURATA_GENIO_RIDUCI;
        RECT ic; if (iconaBarra(h, ic)) a->a = ic;
        alfaFinestra(h, 0);
        logf("riduci %p genio invertito da p=%.2f", h, a->pGenio);
        if (gDockOk) SetTimer(gMessaggi, 2, 80, nullptr);
        return;
    }
    // la copia e' gia' sopra la finestra: da qui va verso la barra
    a->tipo = Tipo::Riduci; a->fase = 0;
    a->da = a->attuale = a->a;
    a->t0 = tempoProssimoFotogramma();
    RECT ic;
    if (gGenioOk && gFoto.count(h) && iconaBarra(h, ic)) {
        a->genio = true; a->a = ic; a->fotogrammiGenio = 0;
    } else {
        liberaFoto(h);
        a->a = puntoBarra(h);
        a->ampiezza = (double)distanzaMassima(a->da, a->a);
        a->molla = MOLLA_RIDUCI;
    }
    alfaFinestra(h, 0);   // resta trasparente anche da ridotta, pronta per il ripristino
    logf("riduci %p genio=%d bersaglio %ld,%ld-%ld,%ld", h, (int)a->genio, a->a.left, a->a.top, a->a.right, a->a.bottom);
    if (gDockOk) SetTimer(gMessaggi, 2, 80, nullptr);   // poco dopo: se il focus e' finito alla barra di Windows, attiva la finestra successiva
}

static void suRipristina(HWND h) {
    const bool nostra = GetPropW(h, PROP_NASCOSTA) != nullptr;
    gDaAdottare.erase(h);
    // stava ancora entrando nel dock col genio: torna indietro dal punto in cui era, senza ripartire dall'icona
    double pDa = 1.0;
    if (const Anim* a = animDi(h); a && a->tipo == Tipo::Riduci && a->genio) pDa = a->pGenio;
    annullaAnimDi(h);
    if (!nostra) { logf("ripristino nativo %p", h); liberaFoto(h); return; }   // ridotta con l'animazione nativa
    // raffica di ripristini (tutte insieme, come quando Win+D era di Windows): dalla terza in poi niente animazione.
    // Quelle della cascata del dock arrivano una ogni 45 ms e hanno tutte il genio: prima dalla terza tornavano di colpo
    static double ultimoRipristino = 0; static int raffica = 0;
    const double adesso = ora();
    raffica = adesso - ultimoRipristino < 0.25 ? raffica + 1 : 0; ultimoRipristino = adesso;
    if (gDockOk && gDock.rimessaDalDesktop(h)) raffica = 0;
    InfoFinestra* i = traccia(h);
    if (gPausa || !gMovimento || !i || raffica >= 2 || schermoInteroAttivo() || !leggiRettangoli(h, *i)) {
        logf("ripristino senza animazione %p (pausa=%d info=%d raffica=%d)", h, (int)gPausa, (int)(i != nullptr), raffica);
        liberaFoto(h); rendiVisibileFinestra(h); return;
    }
    RECT ic;
    // ridotta da Windows (adottata): la foto per il genio si fa adesso, mentre la finestra e' ancora trasparente
    if (gGenioOk && !gFoto.count(h) && iconaBarra(h, ic)) {
        const double t1 = ora();
        if (gGenio.cattura(h, i->visibile, gFoto[h])) logf("foto al ripristino %p in %.1f ms", h, (ora() - t1) * 1000);
        else { liberaFoto(h); logf("foto al ripristino non riuscita %p", h); }
    }
    if (gGenioOk && gFoto.count(h) && iconaBarra(h, ic)) {
        Anim n;
        n.hwnd = h; n.tipo = Tipo::Ripristina; n.genio = true;
        n.da = i->visibile; n.a = ic; n.pGenio = pDa;
        n.t0 = n.tFase = tempoProssimoFotogramma() - inversaRipristino(pDa) * DURATA_GENIO_RIPRISTINA;
        // (la foto si aggiorna in volo dalla cattura solo con "Finestre dal vivo": ogni cattura costa memoria, B2)
        // Al massimo 3 catture insieme: la cascata di Win+D rimette tutte le finestre col genio (una ogni 45 ms), e con
        // 15-20 finestre ne partivano una decina, troppe per una scheda piccola; le altre volano con la foto ferma
        const auto inCattura = std::count_if(gAnim.begin(), gAnim.end(), [](const Anim& x) { return x.catturaGenio != nullptr; });
        if (impostazioni::valori().diretta && inCattura < 3) {
            n.catturaGenio = std::make_shared<viva::Cattura>();
            viva::avviaInSottofondo(n.catturaGenio, gGenio.dispositivo(), h);
        }
        gAnim.push_back(n);
        invisibileInVolo(h);   // (al suo posto: i clic li riceve lei, vedi lo scudo)
        logf("ripristino genio %p da p=%.2f", h, pDa);
        return;
    }
    liberaFoto(h);
    if (!nuovaAnim(h, Tipo::Ripristina, puntoBarra(h), i->visibile, *i, 89)) rendiVisibileFinestra(h);
}

// Un fotogramma dell'ingrandimento disegnato dalla GPU. Ogni punto della foto va dal vecchio rettangolo al nuovo
// mescolando le due molle secondo la distanza dall'angolo in alto a destra: l'angolo segue la molla veloce, quello
// opposto la gelatinosa, e in mezzo i bordi si curvano. pv/pl = molla veloce/lenta (0 partenza, 1 arrivo)
static const int ZOOM_C = 12, ZOOM_R = 9;
static void elementiZoom(Anim& a, double pv, double pl, double alfa, std::vector<genio::Elemento>& el, double contrazione) {
    const double dw = a.da.right - a.da.left, dh = a.da.bottom - a.da.top, aw = a.a.right - a.a.left, ah = a.a.bottom - a.a.top;
    a.magliaZ.resize(ZOOM_C * ZOOM_R);
    for (int r = 0; r < ZOOM_R; r++) for (int c = 0; c < ZOOM_C; c++) {
        const double u = (double)c / (ZOOM_C - 1), v = (double)r / (ZOOM_R - 1);
        // in orizzontale conta soprattutto quanto si e' lontani dal bordo destro, in verticale dal bordo alto: le
        // righe restano quasi dritte (contenuto non storto); la piccola parte incrociata da' l'arco della gelatina
        const double wx = std::min(1.0, (1.0 - u) * 0.88 + v * 0.12), wy = std::min(1.0, v * 0.88 + (1.0 - u) * 0.12);
        const double qx = pv + (pl - pv) * wx, qy = pv + (pl - pv) * wy;
        const double x0 = a.da.left + u * dw, y0 = a.da.top + v * dh, x1 = a.a.left + u * aw, y1 = a.a.top + v * ah;
        const double x = x0 + (x1 - x0) * qx + (0.5 - u) * (dw + (aw - dw) * qx) * contrazione;
        const double y = y0 + (y1 - y0) * qy + (0.5 - v) * (dh + (ah - dh) * qy) * contrazione;
        a.magliaZ[r * ZOOM_C + c] = {(float)x, (float)y, (float)u, (float)v};
    }
    // ombra: un anello attorno alla griglia, come per la gelatina
    const int OC = ZOOM_C + 2, OR = ZOOM_R + 2;
    const genio::Immagine& base = a.fotoZ.srv ? a.fotoZ : a.fotoPrima;   // la nuova puo' non esserci ancora
    // Le foto non si stirano: stirata sull'intera griglia, la foto di una finestra 800x500 che diventa 900x1440 si
    // allungava di quasi tre volte in verticale (testo e icone deformati per tutto il tragitto). Ogni foto si disegna
    // in scala uniforme, ancorata in alto a sinistra come fa una finestra vera quando cambia misura: quello che esce
    // dal rettangolo si taglia. Se il rettangolo e' piu' grande della foto, la foto di sotto (la nuova) si ingrandisce
    // solo quanto basta a coprirlo, uguale nei due versi; quelle che sfumano sopra restano alla loro misura e fuori
    // non c'e' niente (si vede la nuova): ingrandita per coprire, la foto di una meta' schermo che diventa intera
    // raddoppiava (scritte enormi a inizio ingrandimento, provato).
    const double pm = (pv + pl) / 2, larg = std::max(1.0, (dw + (aw - dw) * pm) * (1.0 - contrazione)), alt = std::max(1.0, (dh + (ah - dh) * pm) * (1.0 - contrazione));
    const double R = raggioDi(a.hwnd);
    // nw x nh: misura a schermo della foto quando e' al naturale (la finestra da cui e' presa)
    auto elementoFoto = [&](const genio::Immagine& img, double nw, double nh, double alfaFoto, bool copre,
                            std::vector<genio::Vertice>& maglia) {
        nw = std::max(1.0, nw); nh = std::max(1.0, nh);
        const double s = copre ? std::max({1.0, larg / nw, alt / nh}) : 1.0;
        const double usaU = larg / (nw * s), usaV = alt / (nh * s);   // (oltre 1 solo per quelle di sopra)
        maglia = a.magliaZ;
        for (genio::Vertice& m : maglia) { m.u = (float)(m.u * usaU); m.v = (float)(m.v * usaV); }
        genio::Elemento e{&img, a.a, a.a, 0, alfaFoto};
        e.maglia = maglia.data(); e.colonne = ZOOM_C; e.righe = ZOOM_R;
        e.finU = std::min(1.0, usaU); e.finV = std::min(1.0, usaV);
        if (!copre) {
            // dove finisce prima del rettangolo il bordo sfuma (64 px a schermo), e la foto si fa piu' leggera quanto
            // meno del rettangolo copre: senza, a meta' ingrandimento si vedeva un taglio netto sulla foto nuova
            // la fascia cresce con quanto il rettangolo supera la foto, fino a 64 px: tutta subito appena la superava,
            // un punto 16 px dentro il bordo passava in un fotogramma da opaco a un quarto (R20261116-105638-S1)
            const double k = scala::dpiSchermo(MonitorFromWindow(a.hwnd, MONITOR_DEFAULTTONEAREST)) / 96.0 * 64.0;
            if (usaU > 1) e.sfumaX = std::min(k, larg - nw) * std::max(1, img.w) / nw;
            if (usaV > 1) e.sfumaY = std::min(k, alt - nh) * std::max(1, img.h) / nh;
            e.alfa *= std::min(1.0, 1.0 / std::max(1.0, usaU * usaV));
        }
        // angoli: sempre del raggio delle finestre a schermo, riportati ai pixel della foto
        e.raggio = R * std::max(1, img.w) / (nw * s); e.raggioY = R * std::max(1, img.h) / (nh * s);
        el.push_back(e);
    };
    // ombra in pixel dello schermo (rettangolo larg x alt), non della foto che c'e' sotto: prima all'arrivo della foto
    // nuova l'ombra si stringeva di colpo a un terzo (fattore 1,00 -> 0,35 misurato su 886x593 -> 2560x1440, G-01).
    // Anello 80 px fuori, scalato come quello della gelatina
    const double M = 80 * scalaFinestra(a.hwnd);
    a.ombraZ.resize(OC * OR);
    for (int r = 0; r < OR; r++) for (int c = 0; c < OC; c++) {
        const int ci = std::clamp(c - 1, 0, ZOOM_C - 1), ri = std::clamp(r - 1, 0, ZOOM_R - 1);
        const genio::Vertice& b = a.magliaZ[ri * ZOOM_C + ci];
        const double sx = c == 0 ? -1 : (c == OC - 1 ? 1 : 0), sy = r == 0 ? -1 : (r == OR - 1 ? 1 : 0);
        a.ombraZ[r * OC + c] = {(float)(b.x + sx * M), (float)(b.y + sy * M), (float)(b.u + sx * M / larg), (float)(b.v + sy * M / alt)};
    }
    // (arrivata, la foto sfuma sulla finestra vera che ha gia' la sua ombra: la nostra se ne va prima, o traspare dalla foto
    // e scurisce tutta la pagina per qualche fotogramma)
    const size_t primo = el.size();
    genio::Elemento o{&base, a.a, a.a, 0, std::max(0.0, 1.0 - 4.0 * (1.0 - alfa))};
    o.maglia = a.ombraZ.data(); o.colonne = OC; o.righe = OR; o.ombra = true; o.raggio = R;
    o.ombraW = larg; o.ombraH = alt;
    el.push_back(o);
    elementoFoto(a.fotoZ, aw, ah, alfa, true, a.magliaNuova);
    // la foto sostituita da una rilettura sfuma sopra la nuova (vedi rileggiFotoZoom)
    if (a.fotoZVecchia.srv && a.alfaVecchia > 0)
        elementoFoto(a.fotoZVecchia, aw, ah, alfa * a.alfaVecchia, false, a.magliaVecchia);
    // lo stato di prima sopra, che sfuma nel nuovo (niente impaginazione "sfasata"); resta finche' la pagina nuova
    // non si e' assestata (vedi rileggiFotoZoom)
    if (a.fotoPrima.srv && a.alfaPrima > 0) elementoFoto(a.fotoPrima, dw, dh, alfa * a.alfaPrima, false, a.magliaPrima);
    // Da ingrandita o verso ingrandita sullo stesso schermo: il volo resta li'. L'ombra (80 px) finiva sullo schermo accanto,
    // e con due schede ogni fotogramma aspettava anche l'altra: 55 invece di 165 al secondo (voce 293). Se la finestra
    // normale sta cosi' vicina al bordo che la sua ombra si vede anche di la', si disegna di la' come prima
    if (gGenio.piuSchede()) {
        const HMONITOR m = MonitorFromRect(&a.a, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        const auto dentro = [&](RECT r) {
            if (r.left <= mi.rcMonitor.left + 2 && r.right >= mi.rcMonitor.right - 2) return true;   // (ingrandita)
            InflateRect(&r, (int)std::ceil(M), (int)std::ceil(M));
            return gGenio.suUnaScheda(r);
        };
        if (m == MonitorFromRect(&a.da, MONITOR_DEFAULTTONEAREST) && GetMonitorInfoW(m, &mi) && dentro(a.da) && dentro(a.a))
            for (size_t i = primo; i < el.size(); i++) el[i].solo = mi.rcMonitor;
    }
}

// Ingrandita o ripristinata (le animazioni native sono spente: e' gia' al nuovo posto). Si anima solo se era
// preparata e coperta (vedi preparaZoom): la finestra ingrandita non si e' mai vista, e la foto va con le molle dal
// rettangolo della pressione al nuovo
static void avviaZoom(HWND h, InfoFinestra& i) {
    if (Anim* p = animDi(h); p && p->zoomAtteso) {
        if (p->attesa < 3) {
            // cambiata prima che la foto la coprisse: la misura nuova si e' gia' vista, si lascia cosi'
            logf("ingrandimento senza animazione %p: non coperta in tempo (preparazione a %d)", h, p->attesa);
            annullaAnimDi(h);
            return;
        }
        invisibileInVolo(h, p->passati);
        p->perZ = ritmo::periodo(MonitorFromRect(&i.visibile, MONITOR_DEFAULTTONEAREST));
        p->zoomAtteso = false; p->fase = 0; p->passiZ = 0; p->fotogrammiGenio = 0;
        p->a = i.visibile;   // (p->da e' il rettangolo alla pressione)
        p->zoomMolla = p->zoomAllaPressione != i.zoom;
        p->t0 = p->tFase = tempoProssimoFotogramma();
        p->ampiezza = (double)distanzaMassima(p->da, i.visibile);
        logf("ingrandimento animato %p (%s, preparato)", h, i.zoom ? "ingrandita" : "ripristinata");
        return;
    }
    // Non preparato (Win+frecce lasciati a Windows, l'app che si ingrandisce da sola, scorciatoie dell'app): l'evento
    // arriva dopo il WM_SIZE dell'app, quando la finestra si e' gia' vista alla misura nuova (misurato), e partire
    // dalla misura vecchia era lo sfarfallio. Si lascia com'e'
    logf("ingrandimento senza animazione %p: non preparato, la misura nuova si e' gia' vista", h);
}

static void gestisciEvento(DWORD ev, HWND h);

static double gEvSomma = 0, gEvMax = 0; static int gEvN = 0, gEvPos = 0, gEvGiro = 0;   // (solo con --log: riga "ciclo:")
// Finestra trascinata con la gelatina: Windows manda un evento per ogni spostamento (600 al secondo con un mouse da 1000
// movimenti) e li consegna tutti dentro una sola PeekMessage, senza guardare il limite di 3 ms del ciclo principale.
// Gestirli uno per uno prendeva al thread principale 160 ms ogni secondo con quel mouse e 350 a 2000 movimenti (RTX 5080),
// con raffiche fino a 60 eventi e 45 ms all'inizio. La gelatina legge da se' dove sta la finestra a ogni fotogramma:
// basta gestirne uno per fotogramma, l'ultimo (gestisciMossa, da unFotogramma)
static HWND gMossa = nullptr;
static void gestisciMossa() {
    if (!gMossa) return;
    const HWND h = gMossa; gMossa = nullptr;
    const double t = ora();
    if (IsWindow(h)) gestisciEvento(EVENT_OBJECT_LOCATIONCHANGE, h);
    if (gLog) { const double d = ora() - t; gEvSomma += d; gEvMax = std::max(gEvMax, d); }
}
static void CALLBACK suEvento(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG figlio, DWORD, DWORD) {
    if (!h || obj != OBJID_WINDOW || figlio != CHILDID_SELF) return;
    if (ev == EVENT_OBJECT_LOCATIONCHANGE && (h == gInSpostamento || h == gTrascinoApp) && gelatinaDi(h)) {
        if (gMossa != h) gestisciMossa();
        gMossa = h;
        if (gLog) { gEvN++; gEvGiro++; gEvPos++; }
        return;   // (con una gelatina il ciclo principale sta gia' disegnando: non va svegliato)
    }
    const double t = ora();
    if (gMossa == h) { if (ev == EVENT_OBJECT_DESTROY) gMossa = nullptr; else gestisciMossa(); }   // (gli eventi della stessa finestra restano in ordine)
    gestisciEvento(ev, h);
    // gli eventi vengono gestiti dentro GetMessage, che pero' non ritorna finche' non arriva un messaggio vero:
    // se e' partita un'animazione, svegliamo subito il ciclo principale (altrimenti aspetterebbe il timer)
    // (anche con l'overlay ancora a schermo: un'animazione annullata qui lo lascia da svuotare)
    if (!gAnim.empty() || !gGelatine.empty() || !gAperture.empty() || apertureComposteAttive() || chiusureAttive() || copertureAttive() || (gGenioOk && gGenio.visibile)) PostMessageW(gMessaggi, WM_NULL, 0, 0);
    if (gLog) { const double d = ora() - t; gEvN++; gEvGiro++; gEvPos += ev == EVENT_OBJECT_LOCATIONCHANGE; gEvSomma += d; gEvMax = std::max(gEvMax, d); }
    if (gLog && ora() - t > 0.010) logf("evento lento 0x%lx su %p: %.1f ms", ev, h, (ora() - t) * 1000);
}

static void panoramicaVelata(HWND h, bool nascosta);   // (piu' sotto, con gPanoramica)
static void gestisciEvento(DWORD ev, HWND h) {
    if (ev == EVENT_OBJECT_CLOAKED || ev == EVENT_OBJECT_UNCLOAKED) panoramicaVelata(h, ev == EVENT_OBJECT_CLOAKED);
    switch (ev) {
        case EVENT_SYSTEM_MOVESIZESTART:
            suInizioSpostamento(h); affiancaInizio(h); break;
        case EVENT_SYSTEM_MOVESIZEEND:
        {
            // (lasciata in una casella: la finestra deve ancora andarci, il dock si ricontrolla quando arriva)
            const bool casella = h == gAffH && (gAffZona != affianca::NESSUNA || gAffSuCasella);
            suFineSpostamento(h); affiancaFine(h);   // (dopo: gelatina lasciata, preparaZoom ne prende il posto)
            if (gDockOk && !casella) gDock.controllaFinestre();   // (fermo durante il trascinamento)
            break;
        }
        case EVENT_SYSTEM_CAPTURESTART:  suCattura(h); break;
        case EVENT_SYSTEM_CAPTUREEND:    suFineCattura(h); break;
        case EVENT_SYSTEM_MINIMIZESTART:
            if (classeRichiesta(h)) { SetTimer(gMessaggi, TIMER_RICHIESTA, 500, nullptr); if (gDockOk) gDock.segnaCambiamento(); break; }
            suRiduci(h); break;
        case EVENT_SYSTEM_MINIMIZEEND:
            logf("ripristina %p", h); suRipristina(h);
            break;
        case EVENT_OBJECT_SHOW: {
            // ricomparsa senza passare dal ripristino (per esempio un'app riaperta dall'area di notifica): mai trasparente
            if (gNascoste.count(h) && !animDi(h) && !aperturaDi(h) && !gelatinaDi(h) && !IsIconic(h) && !gInAttesa.count(h)) { logf("ricomparsa %p", h); rendiVisibileFinestra(h); }
            if (classeRichiesta(h)) SetTimer(gMessaggi, TIMER_RICHIESTA, 500, nullptr);
            segnaComparsa(h); gPiccole.erase(h);
            suNuovaFinestra(h);   // finestra che si apre: esce dall'icona del dock o cresce dal centro
            // la barra di Windows prova a ricomparire (Explorer riavviato, pannelli di sistema): resta nascosta
            wchar_t c[32] = L""; GetClassNameW(h, c, 32);
            if (gDockOk && (!wcscmp(c, L"Shell_TrayWnd") || !wcscmp(c, L"Shell_SecondaryTrayWnd"))) {
                // (succede a ogni riduzione e ripristino: Windows la rimette per 7-8 ms, in posizione "a scomparsa", cioe'
                // 2 px in fondo allo schermo per un fotogramma; misurato con barra.ps1. Impedirlo vorrebbe dire cambiare
                // stile o trasparenza alla barra di Explorer da fuori: non vale il rischio. Nel registro un riepilogo)
                ShowWindowAsync(h, SW_HIDE);
                static int volte = 0; static double ultimo = -1e9; volte++;
                if (ora() - ultimo > 30) { logf("barra di Windows ricomparsa e rinascosta (%d volte)", volte); ultimo = ora(); volte = 0; }
                break;
            }
            [[fallthrough]];
        }
        case EVENT_SYSTEM_FOREGROUND:
            // Riducendo l'ultima finestra di uno schermo il primo piano va alla barra di Windows di quello schermo, che si
            // mostra senza l'evento di comparsa: restava visibile fino al controllo da mezzo secondo (203 ms sul PC AMD con
            // due schermi, uno sfarfallio a ogni riduzione). Si nasconde subito e si riguarda dopo 40 ms, se compare dopo
            if (gDockOk && ev == EVENT_SYSTEM_FOREGROUND) {
                wchar_t c[32] = L""; GetClassNameW(h, c, 32);
                if (!wcscmp(c, L"Shell_TrayWnd") || !wcscmp(c, L"Shell_SecondaryTrayWnd")) { rinascondiBarreWindows(); SetTimer(gMessaggi, TIMER_BARRA, 40, nullptr); }
            }
            segnaAperturaComposta(h);
            traccia(h);
            aggiornaFgZoom();
            if (gDockOk && GetAncestor(h, GA_ROOT) == h) { gDock.segnaCambiamento(); gDock.controllaFinestre(); }
            break;
        case EVENT_OBJECT_HIDE:
            gComparse.erase(h);
            [[fallthrough]];
        case EVENT_OBJECT_CLOAKED:   // (le app di Windows chiuse spariscono cosi', prima di essere distrutte)
            if (GetAncestor(h, GA_ROOT) == h) avviaChiusura(h);
            break;
        case EVENT_OBJECT_UNCLOAKED:
            suSvelata(h);
            break;
        case EVENT_OBJECT_CREATE:
            suCreata(h);
            break;
        case EVENT_OBJECT_DESTROY:
            avviaChiusura(h);
            gApertureComposte.erase(h); gComparse.erase(h); gPiccole.erase(h);
            lasciaVolo(h); togliScudo(h);
            annullaAnimDi(h); gInfo.erase(h); gNascoste.erase(h); gDaAdottare.erase(h); liberaFoto(h); gUltimoPosto.erase(h); gNateVelate.erase(h);
            if (auto at = gInAttesa.find(h); at != gInAttesa.end()) { at->second.copertura.libera(); gInAttesa.erase(at); }
            if (h == gTrascinoApp) gTrascinoApp = nullptr;
            if (h == gGelatinaRiprova) gGelatinaRiprova = nullptr;
            if (h == gUltimaPressione) gUltimaPressione = nullptr;
            if (h == gDoppioH) { gDoppioH = nullptr; disarmaDoppioClic(); }
            gTastiHT.erase(h);
            if (h == gInSpostamento) gInSpostamento = nullptr;
            if (h == gStaccata) gStaccata = nullptr;
            if (h == gStaccaH) staccaDisarma();
            // tutte le risorse, come a fine gelatina: prima si liberava solo la foto, la texture della copia viva restava
            // fino all'uscita (audit FW-AUDIT-003). Non liberaGelatina: durante la distruzione IsWindow puo' essere
            // ancora vero, e rimettere visibile una finestra che muore lancerebbe il thread di togliStile per niente
            for (auto it = gGelatine.begin(); it != gGelatine.end();)
                if (it->hwnd == h) { fermaViva(*it); it->viva.libera(); it->foto.libera(); it = gGelatine.erase(it); } else ++it;
            if (gDockOk && GetAncestor(h, GA_ROOT) == h) gDock.segnaCambiamento();
            break;
        case EVENT_OBJECT_LOCATIONCHANGE: {
            if (!gPiccole.empty() && gPiccole.count(h) && !piccolaAllaNascita(h)) { gPiccole.erase(h); suCreata(h); }
            if (gDockOk && h == GetForegroundWindow()) gDock.controllaFinestre();   // ingrandita o rimpicciolita
            if (h == GetForegroundWindow()) aggiornaFgZoom();
            if (h == gDaIngrandita && !IsZoomed(h)) {
                // staccata dallo schermo intero: 150 ms perche' l'app si ridisegni alla nuova misura e DWM aggiorni i bordi,
                // poi tasti e gelatina (prima la foto avrebbe ancora il contenuto impaginato da ingrandita, spostato)
                if (gSganciata == 0) gSganciata = ora();
                else if (ora() - gSganciata > 0.15) {
                    suInizioSpostamento(h);
                    if (gelatinaDi(h) || ora() - gSganciata > 1.0) { logf("staccata da ingrandita %p gelatina=%d", h, (int)(gelatinaDi(h) != nullptr)); gDaIngrandita = nullptr; }
                }
            }
            // gelatina rinviata: stesso trascinamento ancora in corso, si riprova
            if (h == gGelatinaRiprova && h == gInSpostamento && !gelatinaDi(h)) suInizioSpostamento(h);
            if (GetAncestor(h, GA_ROOT) == h) {   // trascinamento fatto dall'app (vedi gTrascinoApp)
                RECT w; GetWindowRect(h, &w);
                auto up = gUltimoPosto.find(h);
                if (up != gUltimoPosto.end() && !gInSpostamento && !gTrascinoApp && gMovimento && impostazioni::valori().gelatina) {
                    const RECT& p0 = up->second;
                    const bool spostata = (w.left != p0.left || w.top != p0.top) && w.right - w.left == p0.right - p0.left && w.bottom - w.top == p0.bottom - p0.top;
                    if (spostata && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) && h == GetForegroundWindow() && !gelatinaDi(h) && !animDi(h) &&
                        !IsZoomed(h) && !IsIconic(h) && w.left > -30000 && finestraApp(h)) {
                        logf("trascinamento fatto dall'app %p", h);
                        gTrascinoApp = h;
                        suInizioSpostamento(h);
                        if (!gelatinaDi(h)) { gTrascinoApp = nullptr; gInSpostamento = nullptr; }
                    }
                }
                gUltimoPosto[h] = w;
            }
            auto it = gInfo.find(h);
            if (it == gInfo.end()) break;
            if (gLog && animDi(h)) {
                RECT w; GetWindowRect(h, &w);
                logf("posizione %p %ld,%ld-%ld,%ld ridotta=%d", h, w.left, w.top, w.right, w.bottom, (int)IsIconic(h));
            }
            const bool zoomPrima = it->second.zoom, validaPrima = it->second.valida;
            if (!leggiRettangoli(h, it->second)) break;
            if (validaPrima && zoomPrima != it->second.zoom) {
                Anim* z = animDi(h);
                if (!z || z->zoomAtteso) avviaZoom(h, it->second);
                else if (z->zoom) {
                    // cambiata di nuovo mentre si anima (ingrandita e subito ripristinata dall'app): per ripartire servirebbe
                    // una foto presa prima di questo cambio. Torna la finestra vera, alla misura che ha
                    logf("ingrandimento interrotto %p: cambiata di nuovo durante l'animazione", h);
                    annullaAnimDi(h);
                }
            }
            // la finestra si muove mentre il pulsante e' premuto (es. trascinata): la copia non deve restare indietro
            Anim* a = animDi(h);
            // (si guarda GetWindowRect: quello "visibile" di DWM salta di qualche pixel quando cambia lo stile layered)
            RECT wr; GetWindowRect(h, &wr);
            // ingrandimento preparato ma la finestra si e' mossa in un altro modo (Snap Layouts, trascinata): torna visibile
            if (a && a->zoomAtteso && !EqualRect(&wr, &a->fin) && !fotoPerGelatina(a)) {
                // ...tranne l'affiancamento di FluidWin: lo spostamento e' il suo comando (l'evento puo' arrivare prima del
                // passo dei fotogrammi, misurato: prima qui si annullava e la meta' destra compariva senza animazione)
                if (a->comando == COMANDO_POSIZIONA && a->comandoDato && a->attesa == 3) { avviaZoom(h, it->second); break; }
                logf("ingrandimento preparato annullato %p (mossa senza ingrandirsi)", h); annullaAnimDi(h); break;
            }
            if (a && a->tipo == Tipo::Pronta && a->fase < 2 && (!a->genio || a->pGenio == 0.0) && !EqualRect(&wr, &a->fin)) annullaPronta(*a, ora());
            break;
        }
    }
}

// Rete di sicurezza: nessuna finestra deve restare invisibile per errore
// Una finestra ripristinata resta trasparente per i pochi millisecondi prima che arrivi il suo evento:
// si interviene solo se la situazione dura da piu' di un secondo.
static std::unordered_map<HWND, ULONGLONG> gSospette;

static void controlloSicurezza() {
    if (gDockOk && gAnim.empty()) gDock.finestraInVolo(false);
    const ULONGLONG adesso = GetTickCount64();
    std::vector<HWND> daMostrare;
    // rese trasparenti alla creazione: si aspetta che compaiano, ma non per sempre (finestre mai mostrate)
    // (quelle col thread ancora in corso restano: la risposta arriva comunque)
    // (gia' visibile per Windows da oltre 1 s: la comparsa e' passata senza vederla, non c'e' niente da aspettare)
    for (auto it = gInAttesa.begin(); it != gInAttesa.end();) {
        const double da = ora() - it->second.t;
        bool basta = it->second.pronta && (da > 5.0 || !IsWindow(it->first));
        if (!basta && it->second.pronta && da > 1.0 && IsWindowVisible(it->first)) {
            BOOL velata = FALSE; DwmGetWindowAttribute(it->first, DWMWA_CLOAKED, &velata, sizeof(velata));
            basta = !velata;
        }
        it = basta ? gInAttesa.erase(it) : std::next(it);
    }
    for (HWND h : gNascoste) {
        if (!IsWindow(h)) { daMostrare.push_back(h); continue; }
        if (gInAttesa.count(h)) { gSospette.erase(h); continue; }
        if (animDi(h) || gelatinaDi(h) || aperturaDi(h) || IsIconic(h)) { gSospette.erase(h); continue; }
        auto [it, nuova] = gSospette.try_emplace(h, adesso);
        if (!nuova && adesso - it->second > 1000) daMostrare.push_back(h);   // visibile ma ancora trasparente: errore
    }
    for (auto it = gSospette.begin(); it != gSospette.end();)
        it = gNascoste.count(it->first) ? std::next(it) : gSospette.erase(it);
    for (HWND h : daMostrare) {
        // Due casi diversi: una finestra che si vede ed era rimasta trasparente (un errore) e una creata e mai mostrata (di
        // servizio, o velata da Windows), che torna solo opaca e nessuno se ne accorge
        if (gLog) {
            BOOL velata = FALSE; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &velata, sizeof(velata));
            wchar_t c[64] = L""; GetClassNameW(h, c, 64);
            if (!IsWindow(h)) logf("finestra %p chiusa: tolta dall'elenco", h);
            else if (!IsWindowVisible(h) || velata) logf("finestra %p (%ls) mai mostrata: torna opaca", h, c);
            else logf("sicurezza: rimostro %p (%ls)", h, c);
        }
        rendiVisibileFinestra(h);
    }
}

// ---------------------------------------------------------------------------------------------
// Icona nell'area di notifica

static NOTIFYICONDATAW gIcona;

static void aggiornaAffiancamento();
static void impostaPausa(bool p) {
    gPausa = p;
    aggiornaAffiancamento();   // in pausa torna lo Snap di Windows
    for (auto& a : gAnim) {
        if (a.tipo != Tipo::Riduci && !(a.zoomAtteso && a.attesa < 3)) rendiVisibileFinestra(a.hwnd);
        if (a.zoomAtteso && IsWindow(a.hwnd)) daiComando(a);   // (Win+frecce: il tasto non va perso)
        chiudiMiniatura(a); liberaFotoZoom(a);
    }
    rimandaTrattenuti(nullptr); gDoppioH = nullptr; disarmaDoppioClic();
    gAnim.clear(); mostraOverlay(false);
    for (auto& g : gGelatine) liberaGelatina(g);
    gGelatine.clear();
    svuotaAperture();
    // (quelle che il thread sta ancora rendendo trasparenti le rimostra la sua risposta)
    for (auto it = gInAttesa.begin(); it != gInAttesa.end();) {
        if (!it->second.pronta) { it->second.annulla = true; ++it; continue; }
        if (IsWindow(it->first)) rendiVisibileFinestra(it->first);
        it = gInAttesa.erase(it);
    }
    gNateVelate.clear();
    if (gGenioOk && gGenio.visibile) { gGenio.svuota(); chiudiGenio(); }
    if (p) {
        for (HWND h : std::vector<HWND>(gNascoste.begin(), gNascoste.end())) rendiVisibileFinestra(h);
        for (auto& [h, f] : gFoto) f.libera();
        gFoto.clear();
    }
    aggiornaTransizioni();
    // (lstrcpynW tronca e chiude sempre: szTip e' di 128 caratteri, e una traduzione futura piu' lunga lo sforava)
    lstrcpynW(gIcona.szTip, p ? testi::t(L"FluidWin (in pausa)", L"FluidWin (paused)") : L"FluidWin", ARRAYSIZE(gIcona.szTip));
    Shell_NotifyIconW(NIM_MODIFY, &gIcona);
}

// ---------------------------------------------------------------------------------------------
// Tasto Win da solo: apre il launcher di FluidWin invece dello Start. Hook di tastiera di basso livello su un
// thread a parte (deve rispondere subito), come fa PowerToys: guarda soltanto se il tasto premuto e' Win, non
// registra e non invia altro. Win insieme ad altri tasti (Win+E, Win+D...) resta quello di Windows.

static const UINT WM_APRI_LAUNCHER = WM_APP + 5;
static std::atomic<bool> gLauncherTasto{false};   // false con un gioco a schermo intero o senza dock: lo Start resta normale
static HHOOK gHookTasti = nullptr;
static DWORD gThreadTasti = 0;
// gWinGiu e gWinConAltro anche dal gancio del mouse (altro thread): Win tenuto con un clic o la rotella (Windhawk,
// AltDrag: finestre spostate e ridimensionate con Win + mouse) non e' un Win "da solo" e al rilascio non apre il
// launcher (PR #43 di CJKaufman). gWinConMouse: rilascio mascherato, cosi' non si apre neanche lo Start
static std::atomic<bool> gWinGiu{false}, gWinConAltro{false}, gWinConMouse{false};
static bool gWinMaschera = false, gAltMaschera = false, gF4Preso = false;
// Win davvero giu' per Windows (il gancio lascia sempre passare la pressione di Win, quindi lo stato di Windows c'e').
// gWinGiu torna falso solo quando il gancio vede il rilascio; con Win+L, o Ctrl+Alt+Canc, il rilascio avviene sul
// desktop protetto, dove i ganci di basso livello non vedono niente, e gWinGiu restava vero: niente menu destro di
// FluidWin, niente doppio clic animato, Tab da solo apriva la ricerca, il gancio non si rimetteva piu' (release audit
// 1.5.0, R2). Si controlla con lo stato di Windows
static bool winVero() { return ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0; }
static bool winTenuto() { return gWinGiu.load(std::memory_order_relaxed) && winVero(); }   // (dal gancio del mouse)
// Per rimandare un tasto con Win (thread principale): Win e' giu' e il suo rilascio non e' gia' in coda dietro al gancio. Lo
// stato di Windows da solo non basta: con un tocco veloce il rilascio e' trattenuto, Win risulta ancora giu' e il tasto
// arrivava dopo, da solo, all'app davanti (Win+D scriveva una 'd', 10 volte su 12). Letto e mandato tenendo gWinOrdine,
// che il gancio prende per mandare il rilascio: cosi' resta dietro
static bool winPerInvio() { return gWinGiu.load() && winVero(); }
static bool rilasciaWin(const INPUT* in, int n) {
    AcquireSRWLockExclusive(&gWinOrdine);
    const bool ok = invio::manda(in, n);
    ReleaseSRWLockExclusive(&gWinOrdine);
    return ok;
}
static const UINT WM_WIN_RIMASTO = WM_APP + 72;
// (thread del gancio di tastiera) Win risultava giu' ma per Windows non lo e': rilascio non visto, stato azzerato
static void controllaWinRimasto() {
    if (!gWinGiu || winVero()) return;
    gWinGiu = false; gWinConAltro = false; gWinConMouse = false; gWinMaschera = false;
    PostMessageW(gMessaggi, WM_WIN_RIMASTO, 0, 0);
}
static const ULONG_PTR FIRMA_PROVA_TASTI = 0x464C5054;   // "FLPT": tasti delle prove automatiche (solo con --log)
static DWORD gFrecciaPresa = 0;   // Win+Su/Giu trattenuto: ripetizioni e rilascio di quella freccia restano qui
static const UINT WM_VOLUME = WM_APP + 6, WM_PANORAMICA = WM_APP + 7, WM_RICERCA = WM_APP + 8, WM_IMPOSTAZIONI = WM_APP + 9, WM_PANNELLO = WM_APP + 10, WM_CHIUDI_FG = WM_APP + 11;
// scorciatoie di FluidWin (dalle impostazioni): tasti del volume, Alt+Tab (panoramica), Win+Tab (ricerca)
static std::atomic<bool> gTastiVolume{false}, gTastoPanoramica{false}, gTastoRicerca{false}, gTastoWin{true}, gTastoDesktop{false};

// Battito del thread principale: lo aggiornano il ciclo principale a ogni messaggio, un timer ogni 250 ms (anche nei
// cicli dei menu e dei dialoghi) e ogni fotogramma. Prima solo timer e fotogrammi: WM_TIMER ha la precedenza piu' bassa
// nella coda, e con il thread impegnato ma vivo (raffica di eventi) poteva arrivare tardi e il clic destro andava a
// Windows (causa possibile, non dimostrata, del menu di Windows "ogni tanto" sul portatile lento di un amico
// dell'utente). Se e' fermo da piu' di un secondo (FluidWin bloccato) l'hook non si tiene piu' i tasti: volume, Win,
// Alt+Tab e Alt+F4 tornano a Windows, invece di essere inghiottiti e non fare nulla
static std::atomic<ULONGLONG> gBattito{0};
static bool uiViva() { return GetTickCount64() - gBattito.load() < 1000; }

// ---- tasto destro sul desktop e in Esplora file: il menu di FluidWin (destro.h) ----
// Il gancio del mouse trattiene pressione e rilascio del tasto destro solo sopra quelle viste (non con Maiusc, non
// se FluidWin e' bloccato) e al rilascio chiede il menu al thread principale. I clic rimandati da FluidWin a Windows
// (SendInput) portano la firma FIRMA_DESTRO e il gancio li lascia passare. Gli altri clic "iniettati" si prendono:
// i programmi dei mouse (Logitech G HUB e simili) rimandano cosi' TUTTI i clic veri (visto sul PC dell'utente).
static const UINT WM_TASTO_DESTRO = WM_APP + 13;
static const UINT WM_DESTRO = WM_APP + 46;   // dal thread di un clic destro (destro::Avviso, lParam: la sua Presa)
static std::atomic<unsigned> gPressioni{0};   // tasti del mouse premuti, contati dal gancio
static std::atomic<ULONGLONG> gUltimaAzione{0};   // ultimo tasto premuto, del mouse o della tastiera (ganci)
static const UINT WM_ALT_TAB = WM_APP + 19;         // Tab con Alt premuto (wParam 1: con Maiusc; lParam 1: il primo)
// Alt+Tab come il selettore di Windows: la panoramica compare solo se Alt resta premuto un attimo (gAltTabAttesa);
// lasciandolo prima si va subito alla finestra. gAltTabPassi: i Tab premuti nell'attesa (Maiusc+Tab conta -1)
static bool gAltTabAttesa = false, gAltTabLasciato = false;
static int gAltTabPassi = 0;
static const UINT TIMER_ALT_TAB = 14, ATTESA_ALT_TAB_MS = 180;
static const UINT WM_ALT_LASCIATO = WM_APP + 18;
static void altTabVeloce();   // Alt lasciato dopo Alt+Tab (panoramica: si va sulla finestra scelta)
static const ULONG_PTR FIRMA_DESTRO = 0x464C5744;   // "FLWD": clic destro rimandato da FluidWin
static std::atomic<bool> gMenuDestro{false};
static bool gDestroPreso = false;
// (gHookMouse: dichiarato con lo scudo, in alto)

// Tasto sinistro: ogni pressione e rilascio va al thread principale (WM_SINISTRO: wParam bit 0 = pressione, bit 1 =
// trattenuto; lParam = punto), che decide se preparare un ingrandimento. Si trattengono solo i casi pubblicati dal
// thread principale (gTrAttesa, doppio clic armato) e, finche' ce n'e' uno trattenuto, quelli che lo seguono (l'ordine
// resta quello vero). Mai con i tasti scambiati (SendInput li rimanderebbe scambiati) ne' con FluidWin bloccato
static const UINT WM_SINISTRO = WM_APP + 40;
static const UINT WM_ZOOM_TASTO = WM_APP + 41;   // Win+Su/Giu trattenuto (wParam comando, lParam finestra)
static const UINT WM_DESKTOP_TASTO = WM_APP + 96; // Win+D trattenuto (#56)
static const UINT WM_DOCK_NUMERO = WM_APP + 74;  // Win+1..9/0 (wParam: 1..10), #50
static UINT_PTR gTimerTr = 0;   // (thread del gancio) scadenza dei trattenuti
// Destro, centrale e laterali rimandati durante il volo (il sinistro ha la sua coda). Il rilascio e le pressioni dopo si
// mettono in fila dietro: la prima versione rimandava solo la pressione, il rilascio la superava e per Windows il tasto
// restava premuto per sempre. Allora il mouse va tutto alla finestra in primo piano e il resto, dock compreso, e' sordo
static std::atomic<int> gAltriInCoda{0};
static void altroInviato(UINT, UINT) { gAltriInCoda--; }
// Rete di sicurezza, per un invio che Windows sblocca tardi: tasto di cui abbiamo trattenuto la pressione o il rilascio, visto
// rilasciare dal gancio e ancora giu' per Windows (anche il solo rilascio: buttato con gli invii bloccati, il tasto restava giu'). 0 sinistro, 1 destro, 2 centrale, 3 e 4 laterali
static std::atomic<ULONGLONG> gSuVisto[5]{};
static std::atomic<bool> gGiuRimandato[5]{};
static void controllaTastiMouse() {
    if (GetSystemMetrics(SM_SWAPBUTTON)) return;
    static const int VK[5] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    static const DWORD SU[5] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_XUP, MOUSEEVENTF_XUP};
    for (int i = 0; i < 5; i++) {
        const ULONGLONG su = gSuVisto[i].load();
        if (!gGiuRimandato[i].load() || !su || GetTickCount64() - su < 700) continue;
        if (GetAsyncKeyState(VK[i]) & 0x8000) {
            INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = SU[i]; in.mi.dwExtraInfo = i ? FIRMA_VOLO : FIRMA_SINISTRO;
            in.mi.mouseData = i == 3 ? XBUTTON1 : i == 4 ? XBUTTON2 : 0;
            if (!invio::manda(&in, 1)) continue;   // (invii ancora bloccati: si riprova al prossimo giro)
            logf("mouse: tasto %d rimasto premuto dopo un clic rimandato, rilasciato", i);
        }
        gGiuRimandato[i] = false;
    }
}
// (gancio, con gTrLock preso) in fila dietro agli altri; ritorna quante voci di in[] mandare subito. Coda piena: si rinuncia ad
// aspettare, tutto riparte adesso e questo per ultimo
static int accodaTr(const Trattenuto& e, ULONGLONG ora, INPUT* in) {
    if (gTrN > 0 && gTrN <= GTR_MAX && (e.flag & TR_ROTELLE) && gTrCoda[gTrN - 1].flag == e.flag) {   // scatti di seguito: uno solo, sommato
        gTrCoda[gTrN - 1].dati = gTrCoda[gTrN - 1].dati + e.dati;
        return 0;
    }
    if (gTrN < 0 || gTrN >= GTR_MAX) {
        gTrAttesa = nullptr; gTrFino = 0;
        int n = prendiCodaTr(in);
        const int k = altroRimandato(in + n, e, true);
        if (e.flag & (MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP)) { in[n + k - 1].mi.dwExtraInfo = FIRMA_SINISTRO; gTrInVolo++; }
        gTrArrivo = e.pt; segnaPunto(e.pt);
        return n + k;
    }
    if (gTrN == 0 && !gTrMossa) gTrDa = ora;
    gTrCoda[gTrN++] = e;
    // niente da aspettare (nessuna attesa, niente in volo): riparte subito, in ordine
    return !gTrAttesa && gTrInVolo == 0 && gTrInviando == 0 ? prendiCodaTr(in) : 0;
}
static LRESULT CALLBACK suMouse(int code, WPARAM w, LPARAM l) {
    bool inVolo = false;
    const ULONG_PTR firma = code == HC_ACTION ? ((const MSLLHOOKSTRUCT*)l)->dwExtraInfo : 0;
    const bool altroGiu = w == WM_RBUTTONDOWN || w == WM_MBUTTONDOWN || w == WM_XBUTTONDOWN, altroSu = w == WM_RBUTTONUP || w == WM_MBUTTONUP || w == WM_XBUTTONUP;
    const int tasto = w == WM_LBUTTONDOWN || w == WM_LBUTTONUP ? 0 : w == WM_RBUTTONDOWN || w == WM_RBUTTONUP ? 1 : w == WM_MBUTTONDOWN || w == WM_MBUTTONUP ? 2 :
                      !altroGiu && !altroSu ? -1 : code == HC_ACTION && HIWORD(((const MSLLHOOKSTRUCT*)l)->mouseData) == XBUTTON2 ? 4 : 3;
    if (code == HC_ACTION && tasto >= 0 && firma != FIRMA_SINISTRO && firma != FIRMA_VOLO) {
        const bool giuVero = altroGiu || w == WM_LBUTTONDOWN;
        if (giuVero) { gUltimaAzione = GetTickCount64(); gPressioni++; }
        gSuVisto[tasto] = giuVero ? 0 : GetTickCount64();
        if (giuVero) gGiuRimandato[tasto] = false;
    }
    // (anche i nostri rimandati: l'ultimo che passa e' quello che Windows vede)
    if (code == HC_ACTION && (tasto == 0 || tasto == 1)) presaMouse(altroGiu || w == WM_LBUTTONDOWN);
    static ULONGLONG rotellaFino = 0;   // (thread del gancio) la rotella si rimanda ancora, dietro a quella rimasta in coda
    if (code == HC_ACTION && (w == WM_LBUTTONDOWN || w == WM_RBUTTONDOWN || w == WM_MBUTTONDOWN || w == WM_XBUTTONDOWN || w == WM_MOUSEWHEEL || w == WM_MOUSEHWHEEL)) 
        inVolo = voloCliccabile(firma != FIRMA_VOLO && firma != FIRMA_SINISTRO) && firma != FIRMA_VOLO && firma != FIRMA_SINISTRO && !invio::bloccato() &&
                 !((w == WM_LBUTTONDOWN || w == WM_RBUTTONDOWN) && GetSystemMetrics(SM_SWAPBUTTON));   // (SendInput li rimanderebbe scambiati)
    if (code == HC_ACTION && winTenuto() &&
        (w == WM_LBUTTONDOWN || w == WM_RBUTTONDOWN || w == WM_MBUTTONDOWN || w == WM_XBUTTONDOWN || w == WM_MOUSEWHEEL || w == WM_MOUSEHWHEEL)) {
        gWinConAltro.store(true, std::memory_order_relaxed);
        gWinConMouse.store(true, std::memory_order_relaxed);
    }
    if (code == HC_ACTION && w == WM_MOUSEMOVE) {
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        if (m->dwExtraInfo != FIRMA_SINISTRO) {
            bool tieni = false;
            AcquireSRWLockExclusive(&gTrLock);
            if (!invio::bloccato() && (gTrN > 0 || gTrMossa || gTrInVolo > 0 || gTrInviando > 0)) {
                if (gTrN == 0 && !gTrMossa) gTrDa = GetTickCount64();
                muoviTrattenuto(*m); tieni = true;
            }
            ReleaseSRWLockExclusive(&gTrLock);
            if (tieni) { if (!gTimerTr) gTimerTr = SetTimer(nullptr, 0, 50, nullptr); return 1; }
        }
    }
    if (code == HC_ACTION && (w == WM_LBUTTONDOWN || w == WM_LBUTTONUP)) {
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        const bool giu = w == WM_LBUTTONDOWN;
        INPUT in[GTR_INPUT]; int n = 0;
        bool tieni = false, seconda = false;
        AcquireSRWLockExclusive(&gTrLock);
        const POINT pt = m->dwExtraInfo == FIRMA_SINISTRO ? m->pt : puntoVero(m->pt);
        if (m->dwExtraInfo == FIRMA_SINISTRO) {
            // uno dei nostri rimandati: passa. Quelli arrivati intanto ripartono quando l'invio e' finito (trInviato): mai
            // da qui, che siamo dentro a quell'invio
            if (gTrInVolo > 0) gTrInVolo--;
        } else if (!giu && gTrIngoiaSu) {
            // rilascio della seconda pressione scartata (vedi WM_TR_SCARTA): non passa, come la sua pressione
            gTrIngoiaSu = false;
            ReleaseSRWLockExclusive(&gTrLock);
            return 1;
        } else {
            if (giu) gTrIngoiaSu = false;   // (una pressione nuova: quel rilascio non puo' piu' arrivare)
            const ULONGLONG ora = GetTickCount64();
            // FluidWin bloccato o tasti scambiati: niente piu' attese del thread principale (l'ordine resta)
            const bool guasto = invio::bloccato();
            const bool vivo = !guasto && uiViva() && !GetSystemMetrics(SM_SWAPBUTTON);
            if (!vivo) { gTrAttesa = nullptr; gTrFino = 0; }
            // seconda pressione di un doppio clic: solo se sotto c'e' ancora la finestra del primo clic (non un'altra,
            // magari elevata, portata davanti nel frattempo: R20261114-022427-S6). Da qui aspetta la copertura
            // (non con Win tenuto: Win + doppio clic e' di chi usa Win + mouse, PR #43)
            const bool doppio = vivo && giu && !winTenuto() && ora < gTrFino && PtInRect(&gTrFascia, pt) &&
                                std::abs(pt.x - gTrPunto.x) <= GetSystemMetrics(SM_CXDOUBLECLK) && std::abs(pt.y - gTrPunto.y) <= GetSystemMetrics(SM_CYDOUBLECLK) &&
                                GetAncestor(WindowFromPoint(pt), GA_ROOT) == gTrDoppioH;
            seconda = doppio;
            if (doppio) { gTrAttesa = gTrDoppioH; gTrFino = 0; if (!inVolo) nonContare(); }
            // dietro a quelli trattenuti o in volo l'evento aspetta il suo turno (mai davanti: R20261114-022427-S2)
            // (invii bloccati: niente si potrebbe rimandare, quindi niente si trattiene)
            tieni = !guasto && (gTrN > 0 || gTrInVolo > 0 || gTrInviando > 0 || (!giu && gTrAttesa) || doppio || inVolo);
            if (tieni) {
                gGiuRimandato[0] = true;
                n = accodaTr({giu ? (DWORD)MOUSEEVENTF_LEFTDOWN : (DWORD)MOUSEEVENTF_LEFTUP, pt, m->time, inVolo, 0}, ora, in);
            }
        }
        ReleaseSRWLockExclusive(&gTrLock);
        mandaTr(in, n);
        if (m->dwExtraInfo != FIRMA_SINISTRO) {
            PostMessageW(gMessaggi, WM_SINISTRO, (giu ? 1 : 0) | (tieni ? 2 : 0) | (seconda ? 32 : 0) | (pt.x != m->pt.x || pt.y != m->pt.y ? 64 : 0), MAKELPARAM((short)pt.x, (short)pt.y));
            if (tieni && !gTimerTr) gTimerTr = SetTimer(nullptr, 0, 50, nullptr);
        }
        if (tieni) return 1;
    }
    if (code == HC_ACTION && (w == WM_RBUTTONDOWN || w == WM_RBUTTONUP)) {
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        if (m->dwExtraInfo != FIRMA_DESTRO && m->dwExtraInfo != FIRMA_VOLO) {
            if (w == WM_RBUTTONDOWN) {
                const bool vista = destro::vistaShell(m->pt);
                // (Win tenuto: Win + destro trascinato ridimensiona con Windhawk/AltDrag, il menu resta a Windows, PR #43)
                gDestroPreso = gMenuDestro && uiViva() && !winTenuto() && !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && vista;
                // (per il registro: perche' si' o perche' no, detto al thread principale)
                if (gLog) PostMessageW(gMessaggi, WM_APP + 14, (gMenuDestro ? 1 : 0) | (uiViva() ? 2 : 0) | (vista ? 4 : 0), MAKELPARAM((short)m->pt.x, (short)m->pt.y));
                if (gDestroPreso) return 1;
            } else if (gDestroPreso) {
                gDestroPreso = false;
                // (il conto dei tasti premuti com'e' al clic: quelli dopo lo superano, anche se il principale lo legge tardi)
                PostMessageW(gMessaggi, WM_TASTO_DESTRO, gPressioni.load(), MAKELPARAM((short)m->pt.x, (short)m->pt.y));
                return 1;
            }
        }
    }
    // Pressione degli altri tasti o rotella in volo: rimandata subito. I rilasci, e le pressioni dopo, solo se ce n'e' una
    // ancora in coda: dietro a lei, mai davanti
    const bool rotella = code == HC_ACTION && (w == WM_MOUSEWHEEL || w == WM_MOUSEHWHEEL) && firma != FIRMA_SINISTRO;
    const bool altroVero = code == HC_ACTION && (altroGiu || altroSu) && firma != FIRMA_VOLO;
    const DWORD flagAltro = w == WM_MOUSEWHEEL ? MOUSEEVENTF_WHEEL : w == WM_MOUSEHWHEEL ? MOUSEEVENTF_HWHEEL :
                            tasto == 1 ? (altroGiu ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) : tasto == 2 ? (altroGiu ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP) :
                            altroGiu ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
    const bool rotellaVolo = rotella && (inVolo || GetTickCount64() < rotellaFino);   // (la sua attesa e' piu' sotto)
    if ((altroVero || (rotella && !rotellaVolo)) && !invio::bloccato() && !GetSystemMetrics(SM_SWAPBUTTON)) {
        // Con un clic trattenuto, o non ancora passato, anche loro aspettano dietro: per l'app il tasto ingrandisci e' ancora
        // premuto e, finche' dura, Windows butta via la rotella (senza FluidWin 0 perse su 60, con la 1.6.2-j 30 su 40)
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        INPUT in[GTR_INPUT]; int n = 0;
        AcquireSRWLockExclusive(&gTrLock);
        const bool tieni = gTrN > 0 || gTrInVolo > 0 || gTrInviando > 0;
        if (tieni) {
            const DWORD dati = rotella ? (DWORD)(int)(short)HIWORD(m->mouseData) : tasto >= 3 ? (DWORD)HIWORD(m->mouseData) : 0;
            if (tasto >= 0) gGiuRimandato[tasto] = true;
            n = accodaTr({flagAltro, puntoVero(m->pt), m->time, inVolo, dati}, GetTickCount64(), in);
        }
        ReleaseSRWLockExclusive(&gTrLock);
        mandaTr(in, n);
        if (tieni) { if (!gTimerTr) gTimerTr = SetTimer(nullptr, 0, 50, nullptr); return 1; }
    }
    // (tasti scambiati: il destro non si rimanda mai, SendInput lo farebbe diventare un sinistro)
    const bool inFila = altroVero && gAltriInCoda.load() > 0 && !(tasto == 1 && GetSystemMetrics(SM_SWAPBUTTON));
    if (code == HC_ACTION && (altroGiu || altroSu) && firma != FIRMA_VOLO && (inVolo || inFila)) {
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        INPUT in[2]{};
        in[0].type = in[1].type = INPUT_MOUSE;
        in[0].mi.dx = normaX(m->pt.x); in[0].mi.dy = normaY(m->pt.y); in[0].mi.dwExtraInfo = FIRMA_SINISTRO;
        in[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
        in[1].mi.time = m->time; in[1].mi.dwExtraInfo = FIRMA_VOLO;
        in[1].mi.mouseData = tasto >= 3 ? (DWORD)HIWORD(m->mouseData) : 0;
        in[1].mi.dwFlags = flagAltro;
        gAltriInCoda++;
        if (invio::manda(in, 2, altroInviato)) { gGiuRimandato[tasto] = true; return 1; }
        gAltriInCoda--;
    }
    if (rotellaVolo) {
        const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        INPUT in[2]{};
        in[0].type = in[1].type = INPUT_MOUSE;
        in[0].mi.dx = normaX(m->pt.x); in[0].mi.dy = normaY(m->pt.y); in[0].mi.dwExtraInfo = FIRMA_SINISTRO;
        in[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
        in[1].mi.time = m->time; in[1].mi.dwExtraInfo = FIRMA_SINISTRO;
        in[1].mi.mouseData = (DWORD)(short)HIWORD(m->mouseData);
        in[1].mi.dwFlags = w == WM_MOUSEWHEEL ? MOUSEEVENTF_WHEEL : MOUSEEVENTF_HWHEEL;
        // rotella: rimandata subito si perde ancora, 15 ms dopo arriva sempre (180 Hz, 24 prove su 24). Sembra che la
        // destinazione segua la composizione di DWM: DwmFlush qui torna prima e non basta, e
        // 35 ms non bastavano con lo schermo su una Vega 11, che resta indietro fino a 40 ms (6 perse su 48). Gli scatti che
        // arrivano intanto si mettono dietro, senza altre attese
        static const DWORD ATTESA_ROTELLA_MS = 80;
        const bool prima = inVolo && GetTickCount64() >= rotellaFino;
        if (prima) rotellaFino = GetTickCount64() + ATTESA_ROTELLA_MS + 80;
        if (invio::manda(in, 2, nullptr, nullptr, prima ? ATTESA_ROTELLA_MS : 0)) return 1;
    }
    return CallNextHookEx(nullptr, code, w, l);
}

// (thread degli invii) un blocco di trattenuti e' passato: quelli arrivati intanto tocca al gancio
static void trInviato(UINT chiesti, UINT messi) {
    AcquireSRWLockExclusive(&gTrLock);
    if (gTrInviando > 0) gTrInviando--;
    ReleaseSRWLockExclusive(&gTrLock);
    if (gThreadMouse) PostThreadMessageW(gThreadMouse, WM_TR_RIMANDA, 0, 0);
    if (messi != chiesti) PostMessageW(gMessaggi, WM_SINISTRO, 8, (LPARAM)messi);
}

static DWORD WINAPI threadMouse(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    gHookMouse = SetWindowsHookExW(WH_MOUSE_LL, suMouse, GetModuleHandleW(nullptr), 0);
    if (gLog) PostMessageW(gMessaggi, WM_APP + 15, gHookMouse ? 1 : 0, GetLastError());
    const UINT_PTR timerGancio = SetTimer(nullptr, 0, 15000, nullptr);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_TR_SCARTA) {
            // doppio clic con il ripristino comandato da FluidWin: via l'attesa, via la seconda pressione (la prima
            // pressione in coda) e il primo rilascio dopo di lei; se il rilascio non e' ancora arrivato, il gancio
            // ingoia il prossimo rilascio vero. Il resto (clic fatti dopo, movimento) riparte in ordine
            INPUT in[GTR_INPUT]; int n = 0;
            AcquireSRWLockExclusive(&gTrLock);
            // solo se la coda e' ancora quella del doppio clic per cui e' chiesto lo scarto: scaduta (e gia' rimandata),
            // in coda ci possono essere i clic di un'altra finestra, che non vanno cancellati (R20261121-001054-S13)
            const bool mio = gTrAttesa && (!m.wParam || gTrAttesa == (HWND)m.wParam);
            if (mio) gTrAttesa = nullptr;
            int k = mio ? 0 : gTrN;
            while (k < gTrN && gTrCoda[k].flag != MOUSEEVENTF_LEFTDOWN) k++;
            if (k < gTrN) {
                for (int i = k; i + 1 < gTrN; i++) gTrCoda[i] = gTrCoda[i + 1];
                gTrN--;
                int s = k;
                while (s < gTrN && gTrCoda[s].flag != MOUSEEVENTF_LEFTUP) s++;
                if (s < gTrN) { for (int i = s; i + 1 < gTrN; i++) gTrCoda[i] = gTrCoda[i + 1]; gTrN--; }
                else gTrIngoiaSu = true;
            }
            if (!gTrAttesa && gTrInVolo == 0 && gTrInviando == 0 && (gTrN > 0 || gTrMossa)) n = prendiCodaTr(in);
            ReleaseSRWLockExclusive(&gTrLock);
            mandaTr(in, n);
            continue;
        }
        if (m.message == WM_TR_RIMANDA) {
            // il thread principale ha tolto l'attesa: quello che e' in coda riparte da qui (se niente e' in volo; se no
            // ripartira' quando i rimandati ripassano dal gancio)
            INPUT in[GTR_INPUT]; int n = 0;
            AcquireSRWLockExclusive(&gTrLock);
            if (!gTrAttesa && gTrInVolo == 0 && gTrInviando == 0 && (gTrN > 0 || gTrMossa)) n = prendiCodaTr(in);
            ReleaseSRWLockExclusive(&gTrLock);
            mandaTr(in, n);
            continue;
        }
        if (m.message == WM_TIMER && gTimerTr && m.wParam == gTimerTr) {
            // clic trattenuti: scaduti (FluidWin non li ha rimandati in tempo) ripartono da qui. Rimandati che non
            // ripassano dal gancio (input bloccato da UIPI verso una finestra elevata) non devono trattenere per
            // sempre i clic successivi
            INPUT in[GTR_INPUT]; int n = 0;
            const ULONGLONG ora = GetTickCount64();
            AcquireSRWLockExclusive(&gTrLock);
            const bool guasto = invio::bloccato() && (gTrN > 0 || gTrMossa || gTrInviando > 0 || gTrAttesa);
            if (guasto) {   // un invio non torna (vedi invio.h): via tutto, il mouse passa come se FluidWin non ci fosse
                gTrAttesa = nullptr; gTrFino = 0; gTrN = 0; gTrMossa = false; gTrInVolo = 0; gTrInviando = 0;
            }
            if (gTrInVolo > 0 && ora - gTrVoloDa > GTR_SCADENZA_MS) gTrInVolo = 0;
            if ((gTrN > 0 || gTrMossa) && ora - gTrDa > GTR_SCADENZA_MS) { gTrAttesa = nullptr; gTrFino = 0; gTrInVolo = 0; n = prendiCodaTr(in); }
            else if ((gTrN > 0 || gTrMossa) && !gTrAttesa && gTrInVolo == 0 && gTrInviando == 0) n = prendiCodaTr(in);   // (via libera persa)
            const bool fermo = gTrN == 0 && gTrInVolo == 0 && gTrInviando == 0 && !gTrMossa;
            ReleaseSRWLockExclusive(&gTrLock);
            if (n) { mandaTr(in, n); PostMessageW(gMessaggi, WM_SINISTRO, 4, 0); }
            if (guasto) PostMessageW(gMessaggi, WM_SINISTRO, 16, 0);
            if (fermo) { KillTimer(nullptr, gTimerTr); gTimerTr = 0; }
            continue;
        }
        // (come per la tastiera: ogni tanto il gancio si rimette, Windows toglie quelli che una volta sono stati lenti)
        if (m.message == WM_TIMER && m.wParam == timerGancio && !gDestroPreso && !gTimerTr) {
            if (gHookMouse) UnhookWindowsHookEx(gHookMouse);
            gHookMouse = SetWindowsHookExW(WH_MOUSE_LL, suMouse, GetModuleHandleW(nullptr), 0);
        }
    }
    // uscita: niente piu' attese, e quello che e' trattenuto riparte prima di togliere il gancio (un rilascio perso
    // lascerebbe l'app col tasto "premuto": R20261114-022427-S5)
    {
        INPUT in[GTR_INPUT]; int n = 0;
        AcquireSRWLockExclusive(&gTrLock);
        gTrAttesa = nullptr; gTrFino = 0;
        n = prendiCodaTr(in);
        ReleaseSRWLockExclusive(&gTrLock);
        mandaTr(in, n);
    }
    if (gHookMouse) UnhookWindowsHookEx(gHookMouse);
    return 0;
}

// il clic destro torna a Windows (il menu di FluidWin non si e' potuto mostrare)
// nel punto del clic, non dov'e' il mouse adesso: intanto puo' essersi spostato su un altro file. Poi il mouse torna li'
static void destroAWindows(POINT pt) {
    POINT ora{}; GetCursorPos(&ora);
    INPUT in[4]{}; for (auto& x : in) x.type = INPUT_MOUSE;
    const auto porta = [](INPUT& x, POINT p) {
        x.mi.dx = normaX(p.x); x.mi.dy = normaY(p.y); x.mi.dwExtraInfo = FIRMA_SINISTRO;
        x.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    };
    porta(in[0], pt); porta(in[3], ora);
    const bool scambiati = GetSystemMetrics(SM_SWAPBUTTON) != 0;   // (SendInput vuole il tasto fisico)
    in[1].mi.dwFlags = scambiati ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_RIGHTDOWN; in[2].mi.dwFlags = scambiati ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_RIGHTUP;
    in[1].mi.dwExtraInfo = in[2].mi.dwExtraInfo = FIRMA_DESTRO;   // (il gancio lo riconosce e lo lascia a Windows)
    invio::manda(in, 4);
}

// Dopo un clic destro si e' fatto altro? Un altro tasto del mouse: si'. Se e' passato piu' di un secondo anche un tasto
// della tastiera o un'altra app davanti (subito no: un Ctrl tenuto premuto si ripete, e il primo piano puo' ancora
// cambiare per il clic stesso). Lo chiede anche il thread del clic, prima di toccare la selezione
static bool destroSuperato(const destro::Sessione& s) {
    if (gPressioni != s.pressioni) return true;
    if (GetTickCount64() - s.da < 1000) return false;
    const HWND fg = GetForegroundWindow();
    return gUltimaAzione != s.azione || (fg && fg != s.davanti && fg != s.radice);
}

// Il menu di FluidWin non si puo' mostrare: il clic torna a Windows, se serve ancora e se li' c'e' sempre quella finestra
static void destroRimanda(const destro::Sessione& s) {
    const HWND r = GetAncestor(WindowFromPoint(s.pt), GA_ROOT);
    if (!destroSuperato(s) && menu::aperti == 0 && destro::vistaShell(s.pt) && (!s.radice || r == s.radice)) destroAWindows(s.pt);
    else logf("tasto destro: menu non riuscito dopo %llu ms, clic non rimandato (intanto si e' fatto altro)", (unsigned long long)(GetTickCount64() - s.da));
}

// Clic destro su una vista di file: il menu lo prepara un thread (destro.h), intanto FluidWin va avanti
static void destroComincia(POINT pt, unsigned pressioni) {
    const auto s = std::make_shared<destro::Sessione>();
    s->pt = pt; s->destinatario = gMessaggi; s->messaggio = WM_DESTRO;
    s->registro = [](const char* t) { logf("%s", t); };
    s->da = GetTickCount64(); s->azione = gUltimaAzione; s->pressioni = pressioni; s->davanti = GetForegroundWindow();
    s->superato = destroSuperato;
    if (!destro::comincia(s)) { logf("tasto destro: troppi in attesa o thread non partito, menu di Windows"); destroRimanda(*s); }
}

static void suDestro(destro::Avviso a, const destro::Presa& s) {
    if (a == destro::A_CONDIVIDI) {
        s->ordina(condividi::file(s->condivisi, s->pt, s->radice, s->registro) ? destro::O_CHIUDI : destro::O_SENZA_CONDIVIDI);
        return;
    }
    if (a == destro::A_FALLITO) { destroRimanda(*s); return; }
    if (destroSuperato(*s) || menu::aperti > 0) {
        logf("tasto destro: menu pronto dopo %llu ms ma non serve piu', non si apre", (unsigned long long)(GetTickCount64() - s->da));
        s->ordina(destro::O_CHIUDI);
        return;
    }
    SetForegroundWindow(gMessaggi);
    const UINT cmd = menu::mostra(s->voci, s->pt, gMessaggi, false, [s](HMENU m) { return s->riempi(m); });
    s->ordina(cmd ? destro::O_COMANDO : destro::O_CHIUDI, cmd);
}

static LRESULT CALLBACK suTasto(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        const KBDLLHOOKSTRUCT* k = (const KBDLLHOOKSTRUCT*)l;
        const bool win = k->vkCode == VK_LWIN || k->vkCode == VK_RWIN;
        const bool giu = w == WM_KEYDOWN || w == WM_SYSKEYDOWN;
        if (giu) gUltimaAzione = GetTickCount64();
        const bool viva = uiViva();
        // cifre giu' (riga dei numeri): una ripetizione automatica non e' una nuova pressione. Senza, la ripetizione
        // di un numero lasciato a Windows diventava Win+numero appena si liberava l'altro (R20261205-201314-S2)
        static unsigned cifreGiu = 0;   // (solo il thread del gancio)
        bool cifraRipetuta = false;
        if (k->vkCode >= '0' && k->vkCode <= '9') {
            const unsigned b = 1u << (k->vkCode - '0');
            cifraRipetuta = giu && (cifreGiu & b);
            if (giu) cifreGiu |= b; else cifreGiu &= ~b;
        }
        if (!win) controllaWinRimasto();   // (rilascio di Win non visto: vedi winVero)
        // (i tasti mandati da programmi non si toccano: anche quelli che FluidWin rimanda. Solo con --log le prove
        // automatiche di sviluppo\prove possono mandarne di "veri", con la firma FIRMA_PROVA_TASTI)
        if (!(k->flags & LLKHF_INJECTED) || (gLog && k->dwExtraInfo == FIRMA_PROVA_TASTI)) {
            // tasti del volume: li gestisce FluidWin (cambia il volume e mostra il suo indicatore); quello di Windows
            // non compare. Si trattengono anche i rilasci, cosi' Windows non vede niente
            if ((k->vkCode == VK_VOLUME_UP || k->vkCode == VK_VOLUME_DOWN || k->vkCode == VK_VOLUME_MUTE) && gTastiVolume && gLauncherTasto && viva) {
                if (giu) PostMessageW(gMessaggi, WM_VOLUME, k->vkCode == VK_VOLUME_UP ? 1 : k->vkCode == VK_VOLUME_DOWN ? 2 : 0, 0);
                return 1;
            }
            // Win+Tab: la ricerca di FluidWin. Al rilascio di Win serve la "maschera" (sotto), altrimenti Windows vedrebbe
            // Win premuto e rilasciato da solo e aprirebbe lo Start. (Win+S e Win+Maiusc+S restano di Windows)
            if (gWinGiu && gLauncherTasto && k->vkCode == VK_TAB && gTastoRicerca && viva) {
                if (giu) PostMessageW(gMessaggi, WM_RICERCA, 0, 0);
                gWinConAltro = true; gWinMaschera = true;
                return 1;
            }
            // Alt+Tab: la panoramica di FluidWin al posto del selettore di Windows, e si usa come lui: aperta con la
            // finestra di prima gia' scelta, ogni altro Tab (con Alt sempre premuto) va avanti, Maiusc+Tab indietro,
            // lasciando Alt si va sulla finestra scelta. Al rilascio di Alt va anche la maschera: Alt premuto e
            // rilasciato da solo aprirebbe i menu delle app. Con un'app a schermo intero (un gioco) resta il selettore
            // di Windows. (Con Ctrl+Alt+Tab lo stesso: ha Alt premuto)
            if (!gWinGiu && gTastoPanoramica && k->vkCode == VK_TAB && (gAltMaschera || (viva && gLauncherTasto)) && ((k->flags & LLKHF_ALTDOWN) || gAltMaschera)) {
                // (ogni Tab va al thread principale: la panoramica puo' non essere ancora aperta)
                if (giu) PostMessageW(gMessaggi, WM_ALT_TAB, (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 1 : 0, gAltMaschera ? 0 : 1);
                gAltMaschera = true;
                return 1;
            }
            // Alt+F4 su una finestra d'app: lo fa FluidWin (foto per l'animazione, poi la stessa chiusura di Windows)
            if (k->vkCode == VK_F4 && (gF4Preso || ((k->flags & LLKHF_ALTDOWN) && giu && !gWinGiu && gLauncherTasto && viva))) {
                if (giu && !gF4Preso) {
                    HWND fg = GetAncestor(GetForegroundWindow(), GA_ROOT);
                    if (!fg || !finestraApp(fg) || fg == gFgNonRaggiungibile.load()) return CallNextHookEx(nullptr, code, w, l);   // desktop, elevate e altro: Alt+F4 di Windows
                    PostMessageW(gMessaggi, WM_CHIUDI_FG, (WPARAM)fg, 0);
                    gF4Preso = true; gAltMaschera = true;
                } else if (!giu) gF4Preso = false;
                return 1;
            }
            if (gAltMaschera && !giu && (k->vkCode == VK_LMENU || k->vkCode == VK_RMENU || k->vkCode == VK_MENU)) {
                gAltMaschera = false;
                // panoramica aperta con Alt+Tab: lasciando Alt si va sulla finestra scelta (come il selettore di Windows).
                // Lo decide il thread principale: con un Alt+Tab veloce la panoramica puo' non essere ancora aperta
                PostMessageW(gMessaggi, WM_ALT_LASCIATO, 0, 0);
                INPUT in[3]{};
                for (auto& i : in) i.type = INPUT_KEYBOARD;
                in[0].ki.wVk = 0xE8; in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
                in[2].ki.wVk = (WORD)k->vkCode; in[2].ki.dwFlags = KEYEVENTF_KEYUP | (k->vkCode == VK_RMENU ? KEYEVENTF_EXTENDEDKEY : 0);
                if (!invio::manda(in, 3)) return CallNextHookEx(nullptr, code, w, l);   // (invii bloccati: meglio il rilascio vero che un Alt rimasto giu')
                return 1;
            }
            // Win+Su su una finestra normale, Win+Giu su una ingrandita: lo fa FluidWin (copertura, poi lo stesso comando
            // di Windows; vedi suZoomTasto). Il tasto non arriva a Windows; al rilascio di Win va la maschera, come per
            // Win+Tab, altrimenti Windows vedrebbe Win da solo e aprirebbe lo Start
            if (gFrecciaPresa && k->vkCode == gFrecciaPresa) {
                if (!giu) gFrecciaPresa = 0;
                return 1;
            }
            if (gWinGiu && giu && (k->vkCode == VK_UP || k->vkCode == VK_DOWN) && viva && gLauncherTasto &&
                !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                const HWND f = gFgZoom.load();
                const int st = gFgStato.load();
                if (f && f == GetForegroundWindow() && ((k->vkCode == VK_UP && st == 1) || (k->vkCode == VK_DOWN && st == 2))) {
                    gFgStato = 0;   // (fino al prossimo aggiornamento: una ripetizione non da' un secondo comando)
                    gFrecciaPresa = k->vkCode;
                    gWinConAltro = true; gWinMaschera = true;
                    PostMessageW(gMessaggi, WM_ZOOM_TASTO, k->vkCode == VK_UP ? SC_MAXIMIZE : SC_RESTORE, (LPARAM)f);
                    return 1;
                }
            }
            // Win+Z (riquadro dei layout) con l'affiancamento di FluidWin: lo fa lui, Windows non lo vede
            if (gWinGiu && giu && k->vkCode == 'Z' && viva && !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                const HWND f = gFgAff.load();
                if (f && f == GetForegroundWindow()) {
                    gFrecciaPresa = k->vkCode;
                    gWinConAltro = true; gWinMaschera = true;
                    PostMessageW(gMessaggi, WM_AFFIANCA_TASTO, 2, (LPARAM)f);
                    return 1;
                }
            }
            // Win+1..9 e Win+0: le app del dock (#50). Con la barra di Windows nascosta Explorer non fa niente, quindi li
            // fa il dock; il numero non arriva a Windows e al rilascio di Win va la maschera. (Con Maiusc, Ctrl o Alt
            // restano a Windows; senza dock o con un gioco a schermo intero la barra e' di Windows: gLauncherTasto)
            // (solo se nessun altro tasto e' gia' trattenuto: gFrecciaPresa ne tiene uno, e un secondo numero premuto
            // insieme al primo ne avrebbe perso il rilascio, R20261205-200918-S1; quel secondo numero va a Windows)
            if (gWinGiu && giu && !cifraRipetuta && !gFrecciaPresa && k->vkCode >= '0' && k->vkCode <= '9' && viva && gLauncherTasto &&
                !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                gFrecciaPresa = k->vkCode;   // (ripetizioni e rilascio del numero restano qui)
                gWinConAltro = true; gWinMaschera = true;
                PostMessageW(gMessaggi, WM_DOCK_NUMERO, k->vkCode == '0' ? 10 : k->vkCode - '0', 0);
                return 1;
            }
            // Win+D: lo fa il dock, con la stessa cascata di "Mostra il desktop" e il genio (#56: FluidWin spegne le
            // animazioni di Windows sulle finestre che segue, e con Win+D sparivano di colpo). Se il thread principale
            // non puo' farlo (vedi desktopDaTasto) il tasto torna a Windows. Finestra elevata davanti: a Windows subito,
            // perche' un SendInput verso di lei e' scartato (UIPI)
            if (gWinGiu && giu && !gFrecciaPresa && k->vkCode == 'D' && gTastoDesktop && viva && gLauncherTasto && gDockOk &&
                !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                const HWND su = gFgNonRaggiungibile.load();
                if (su && GetAncestor(GetForegroundWindow(), GA_ROOT) == su) return CallNextHookEx(nullptr, code, w, l);
                gFrecciaPresa = k->vkCode;   // (ripetizioni e rilascio restano qui)
                gWinConAltro = true; gWinMaschera = true;
                PostMessageW(gMessaggi, WM_DESKTOP_TASTO, 0, 0);
                return 1;
            }
            // Ctrl+Win+Sinistra/Destra (cambio di desktop virtuale): la freccia si trattiene finche' FluidWin ha
            // fotografato il desktop di prima, poi la rimanda lui (vedi cambioDesktop). Ripetizioni e rilascio della
            // freccia li prende gFrecciaPresa, qui sopra; Win e Ctrl passano come sempre
            if (gWinGiu && giu && (k->vkCode == VK_LEFT || k->vkCode == VK_RIGHT) && viva && gLauncherTasto &&
                (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                // finestra elevata in primo piano: SendInput verso di lei e' scartato (UIPI), il tasto resta a Windows
                if (GetAncestor(GetForegroundWindow(), GA_ROOT) == gFgNonRaggiungibile.load()) return CallNextHookEx(nullptr, code, w, l);
                gFrecciaPresa = k->vkCode;
                gWinConAltro = true; gWinMaschera = true;   // (Win lasciato prima della freccia rimandata: niente Start)
                PostMessageW(gMessaggi, WM_CAMBIO_DESKTOP, k->vkCode, 0);
                return 1;
            }
            // Win+Sinistra/Destra con l'affiancamento di FluidWin: li fa lui (vedi suAffiancaTasto), Windows non li vede
            if (gWinGiu && giu && (k->vkCode == VK_LEFT || k->vkCode == VK_RIGHT) && viva &&
                !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
                const HWND f = gFgAff.load();
                if (f && f == GetForegroundWindow()) {
                    gFrecciaPresa = k->vkCode;
                    gWinConAltro = true; gWinMaschera = true;
                    PostMessageW(gMessaggi, WM_AFFIANCA_TASTO, k->vkCode == VK_RIGHT, (LPARAM)f);
                    return 1;
                }
            }
            if (win && giu) { if (!gWinGiu) { gWinConAltro = false; gWinConMouse = false; gWinMaschera = false; gWinGiu = true; } }
            else if (win) {
                const bool solo = gWinGiu && !gWinConAltro;
                const bool conMouse = gWinConMouse.exchange(false, std::memory_order_relaxed);
                gWinGiu = false;
                if (gWinMaschera || (conMouse && gTastoWin && viva)) {
                    gWinMaschera = false;
                    INPUT in[3]{};
                    for (auto& i : in) i.type = INPUT_KEYBOARD;
                    in[0].ki.wVk = 0xE8; in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
                    in[2].ki.wVk = (WORD)k->vkCode; in[2].ki.dwFlags = KEYEVENTF_KEYUP | KEYEVENTF_EXTENDEDKEY;
                    if (!rilasciaWin(in, 3)) return CallNextHookEx(nullptr, code, w, l);
                    return 1;
                }
                // (anche con un gioco o un video a tutto schermo: Win apre il launcher di FluidWin, non lo Start)
                if (solo && gTastoWin && gDockOk && viva) {
                    // Windows apre lo Start al rilascio di Win se nel frattempo non e' stato premuto altro: prima del
                    // rilascio (trattenuto qui e reinviato) si inserisce un tasto "maschera" che non fa nulla (0xE8)
                    INPUT in[3]{};
                    for (auto& i : in) i.type = INPUT_KEYBOARD;
                    in[0].ki.wVk = 0xE8; in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
                    in[2].ki.wVk = (WORD)k->vkCode; in[2].ki.dwFlags = KEYEVENTF_KEYUP | KEYEVENTF_EXTENDEDKEY;
                    if (!rilasciaWin(in, 3)) return CallNextHookEx(nullptr, code, w, l);
                    PostMessageW(gMessaggi, WM_APRI_LAUNCHER, 0, 0);
                    return 1;
                }
            } else if (gWinGiu) gWinConAltro = true;
        } else if (gWinGiu) {
            // tasto iniettato da un altro programma con Win tenuto: un gancio che arriva prima del nostro (mod di
            // Windhawk) puo' sostituire il rilascio vero di Win con uno suo iniettato; senza, gWinGiu restava vero e
            // il prossimo Win da solo non apriva il launcher (PR #43). Si lascia passare com'e'
            if (win && !giu) { gWinGiu = false; gWinConAltro = false; gWinConMouse = false; gWinMaschera = false; }
            else if (!win) gWinConAltro = true;
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

// Windows stacca in silenzio un hook di basso livello che una volta risponde troppo tardi (PC sotto sforzo), e da
// li' in poi Win, Alt+Tab e i tasti del volume tornerebbero a Windows fino al riavvio di FluidWin. Per questo il
// thread ha priorita' alta e ogni 15 s, se in quel momento non c'e' nessun tasto in mano a FluidWin, rimette l'hook.
static DWORD WINAPI threadTasti(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    gHookTasti = SetWindowsHookExW(WH_KEYBOARD_LL, suTasto, GetModuleHandleW(nullptr), 0);
    SetTimer(nullptr, 0, 15000, nullptr);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        // (anche Win+freccia trattenuto: rimettendo l'hook in mezzo, il rilascio della freccia andava a Windows,
        // gFrecciaPresa restava e la prossima pressione di quella freccia veniva inghiottita. Audit 1.5.0 B-11)
        if (m.message == WM_TIMER) controllaWinRimasto();   // (senza, con un rilascio di Win non visto non si rimetteva piu')
        if (m.message == WM_TIMER && !gWinGiu && !gAltMaschera && !gF4Preso && !gWinMaschera && !gFrecciaPresa) {
            if (gHookTasti) UnhookWindowsHookEx(gHookTasti);
            gHookTasti = SetWindowsHookExW(WH_KEYBOARD_LL, suTasto, GetModuleHandleW(nullptr), 0);
        }
    }
    if (gHookTasti) UnhookWindowsHookEx(gHookTasti);
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Indicatore del volume, panoramica, ricerca, banner delle notifiche e impostazioni

static osd::Indicatore gOsd;
static bool gOsdOk = false;
static panoramica::Panoramica gPanoramica;
static void panoramicaVelata(HWND h, bool nascosta) { gPanoramica.velata(h, nascosta); }

// Alt+Tab veloce (Alt lasciato prima che compaia la panoramica): subito alla finestra
static void altTabVeloce() {
    const HWND h = gPanoramica.vaiDiretta(gAltTabPassi);
    wchar_t c[64] = L""; if (h) GetClassNameW(h, c, 64);
    logf("alt+tab veloce (%d): %p %ls", gAltTabPassi, h, c);
}
static ricerca::Ricerca gRicerca;
static banner::Banner gBanner;
static impostazioni::Finestra gImpostazioni;

// ---------------------------------------------------------------------------------------------
// Diagnostica da copiare (Impostazioni > Generale): quello che serve per capire un problema su un altro PC, senza dati
// personali: versioni, schermi (risoluzione, scala, frequenza, posizione), scheda video, batteria, impostazioni.
static std::wstring diagnostica() {
    std::wstring t;
    wchar_t b[512];
    auto riga = [&](const wchar_t* fmt, ...) { va_list a; va_start(a, fmt); vswprintf(b, 512, fmt, a); va_end(a); t += b; t += L"\r\n"; };
    // FluidWin
    const std::wstring& ver = impostazioni::Finestra::versione();
    riga(L"FluidWin %ls", ver.empty() ? L"?" : ver.c_str());
    // Windows
    {
        auto leggi = [](const wchar_t* nome) { wchar_t s[128] = L""; DWORD n = sizeof(s);
            RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", nome, RRF_RT_REG_SZ, nullptr, s, &n); return std::wstring(s); };
        DWORD ubr = 0, n = sizeof(ubr);
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", RRF_RT_REG_DWORD, nullptr, &ubr, &n);
        riga(L"Windows: %ls %ls, build %ls.%lu", leggi(L"EditionID").c_str(), leggi(L"DisplayVersion").c_str(), leggi(L"CurrentBuildNumber").c_str(), ubr);
        riga(L"Lingua di Windows: 0x%04x, di FluidWin: %ls", GetUserDefaultUILanguage(), testi::nome(testi::attuale()));
    }
    // schermi
    struct Ctx { std::wstring* t; } c{&t};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL {
        MONITORINFOEXW mi{}; mi.cbSize = sizeof(mi); GetMonitorInfoW(m, &mi);
        DEVMODEW dm{}; dm.dmSize = sizeof(dm); EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm);
        wchar_t s[256];
        swprintf(s, 256, L"Schermo%ls: %ld x %ld a %ld,%ld, scala %.0f%%, %lu Hz, area di lavoro %ld,%ld-%ld,%ld\r\n",
                 (mi.dwFlags & MONITORINFOF_PRIMARY) ? L" principale" : L"", mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 mi.rcMonitor.left, mi.rcMonitor.top, vetro::dpiMonitor(m) * 100, dm.dmDisplayFrequency,
                 mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom);
        *((Ctx*)l)->t += s;
        return TRUE;
    }, (LPARAM)&c);
    { const RECT& d = vetro::schermoDock(); riga(L"Dock su: %ld,%ld-%ld,%ld", d.left, d.top, d.right, d.bottom); }
    // scheda video
    {
        IDXGIFactory1* f = nullptr;
        if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f)) && f) {
            IDXGIAdapter1* a = nullptr;
            std::vector<std::wstring> viste;   // (la stessa scheda puo' comparire due volte)
            for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; i++) {
                DXGI_ADAPTER_DESC1 dd{}; a->GetDesc1(&dd); a->Release();
                if (std::find(viste.begin(), viste.end(), std::wstring(dd.Description)) != viste.end()) continue;
                viste.push_back(dd.Description);
                if (!(dd.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) riga(L"Scheda video: %ls (%llu MB)", dd.Description, (unsigned long long)(dd.DedicatedVideoMemory / (1024 * 1024)));
            }
            f->Release();
        }
    }
    // stato
    const sensori::Sensori& se = sensori::Sensori::io();
    if (se.batteria >= 0) riga(L"Batteria: %d%%%ls", se.batteria, se.inCarica ? L", in carica" : L""); else riga(L"Batteria: nessuna (PC fisso)");
    riga(L"Dock: %d, genio: %d, effetti di animazione di Windows: %d, tema scuro: %d", (int)gDockOk, (int)gGenioOk, (int)gMovimento, (int)vetro::temaScuro());
    riga(L"Angoli: impostazione %d (0 tondi, 1 poco, 2 squadrati), Windhawk %d px", raggio::stile(), raggio::windhawk());
    riga(L"Giochi riconosciuti: %zu", giochiNoti().size());
    const impostazioni::Valori& v = impostazioni::valori();
    riga(L"Finestre dal vivo (Windows.Graphics.Capture): %d", v.diretta);
    riga(L"Impostazioni: gelatina %d, genio %d, apertura %d, chiusura %d, onda %d, notifiche %d, volume %d, tasto Win %d, Alt+Tab (panoramica) %d, Win+Tab (ricerca) %d, angolo %d, tasto destro %d, notch %d (dimensione %d: 0 piccolo, 1 normale, 2 grande), ora nel dock %d, ora a 12 ore %d",
         v.gelatina, v.genio, v.apertura, v.chiusura, v.onda, v.banner, v.volume, v.tastoWin, v.winTab, v.winS, v.angolo, v.menuDestro, v.notch, v.notchDimensione, v.oraDock, (int)v.ora12);
    riga(L"Dock: a scomparsa %d, opacità %d%%, finestre ingrandite sopra %d, icone %d px, distanza %d px, colore %06lx%ls, altri schermi %d, lato %d (0 basso, 1 alto, 2 sinistra, 3 destra), giochi %d", v.dockAuto, v.dockOpacita, v.dockSpazio,
         v.dockIcone, v.dockDistanza,(unsigned long)(v.dockColore & 0xFFFFFF), (v.dockColore & impostazioni::COLORE_SCELTO) ? L"" : L" (automatico)", v.dockSchermi, v.dockLato, (int)v.dockGiochi);
    riga(L"Materiale dock: %ls, sfocatura %d px, saturazione %d%%, luce bordo %d%%",
         gDock.filtraSfondoDock() ? L"composizione" : L"acrilico di sistema", v.dockSfocatura, v.dockSaturazione, v.dockBordo);
    // icone fissate del dock (solo conteggi, niente nomi di app): per le segnalazioni di icone doppie, vuote o mancanti
    if (gDockOk) { const auto& f = gDock.diagFissate;
        riga(L"Dock, app fissate: lista di Windows %ls, collegamenti %d, app di pacchetto %d, Squirrel di versioni cancellate %d, senza destinazione %d, file dell'icona mancante %d, doppie %d, scartate %d",
             f.lista ? L"letta" : L"non letta (solo la cartella)", f.collegamenti, f.pacchetto, f.squirrel, f.morte, f.iconeRotte, f.doppie, f.scartate); }
    riga(L"Registro: %ls", gLog ?L"acceso (%TEMP%\\fluidwin.log)" : L"spento (avvio con --log per averlo)");
    return t;
}

// negli appunti (e in %TEMP%\FluidWin-diagnostica.txt)
static bool copiaDiagnostica() {
    const std::wstring t = diagnostica();
    bool ok = false;
    if (OpenClipboard(gMessaggi)) {
        EmptyClipboard();
        if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t))) {
            if (void* d = GlobalLock(g)) {   // (lock fallito: niente memcpy su null)
                memcpy(d, t.c_str(), (t.size() + 1) * sizeof(wchar_t)); GlobalUnlock(g);
                ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
            }
            if (!ok) GlobalFree(g);
        }
        CloseClipboard();
    }
    const std::wstring tmp = cartellaTemp(), p = tmp + L"FluidWin-diagnostica.txt";
    if (FILE* f = tmp.empty() ? nullptr : _wfopen(p.c_str(), L"wb")) { fwrite("\xEF\xBB\xBF", 1, 3, f); const std::string u8 = [&] { int n = WideCharToMultiByte(CP_UTF8, 0, t.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string s(n > 0 ? n - 1 : 0, '\0'); WideCharToMultiByte(CP_UTF8, 0, t.c_str(), -1, s.data(), n, nullptr, nullptr); return s; }(); fwrite(u8.data(), 1, u8.size(), f); fclose(f); }
    logf("diagnostica copiata negli appunti: %s", ok ? "si'" : "no");
    return ok;
}

// come pagina del centro di controllo, uguali a quelle aperte dalla sua piastrella; senza il dock una finestra a parte.
// dalMouse: aperte da un menu (crescono dal punto del clic); senza, dal centro dello schermo (ricerca)
static void apriImpostazioni(bool dalMouse = false) {
    if (gDockOk && gDock.apriImpostazioniDaFuori()) return;
    gImpostazioni.apri(nullptr, dalMouse);
}

// applica le impostazioni (all'avvio e a ogni cambio dalla finestra)
static bool gRtlAvvio = false;   // lingua da destra a sinistra all'avvio (vedi applicaImpostazioni)
static void applicaCursoriDock() {
    if (!gDockOk) return;
    const auto& v = impostazioni::valori();
    gDock.impostaMateriale(v.dockSfocatura, v.dockOpacita, v.dockSaturazione, v.dockBordo);
    gDock.impostaLatoIcone(v.dockIcone);
    gDock.impostaDistanzaIcone(v.dockDistanza);
}

static void applicaImpostazioni() {
    const impostazioni::Valori& v = impostazioni::valori();
    gTastiVolume = v.volume && gOsdOk;
    gTastoPanoramica = v.winTab;
    gTastoRicerca = v.winS;
    gTastoWin = v.tastoWin;
    gTastoDesktop = v.genio;   // (senza genio Win+D resta di Windows)
    gBanner.accendi(v.banner);
    gMenuDestro = v.menuDestro;
    menu::stile = v.stileMenu;   // (vale dal prossimo menu che si apre)
    anteprime::stile = v.stileAnteprime;   // (vale dalle prossime anteprime)
    testi::dodici().store(v.ora12, std::memory_order_relaxed);   // (il dock rifa' l'ora al prossimo giro del timer)
    if (gDockOk) { gDock.impostaNotch(v.notch); gDock.impostaDimensioneNotch(v.notchDimensione); gDock.impostaOraNelDock(v.oraDock); gDock.impostaLato(v.dockLato); }
    // angoli di FluidWin (raggio.h): le finestre di vetro aperte cambiano subito, le altre nascono gia' cosi'
    if (raggio::stile() != v.angoli) {
        raggio::stile() = v.angoli;
        raggio::riapplica();
        if (gDockOk) gDock.impostaAngoli();
        logf("angoli: %s", v.angoli == 0 ? "arrotondati" : v.angoli == 1 ? "poco arrotondati" : "squadrati");
    }
    if (gDockOk) { gDock.impostaAutoNascondi(v.dockAuto); gDock.impostaSpazio(v.dockSpazio); gDock.impostaAltriSchermi(v.dockSchermi); gDock.impostaAnteprime(v.dockAnteprime);
                   gDock.impostaGiochi(v.dockGiochi); applicaCursoriDock(); gDock.impostaColore(v.dockColore); }
    // Arabo acceso o spento: i formati di testo prendono la direzione (da destra a sinistra) quando nascono, e molti
    // vivono quanto FluidWin. Riavviare e' il modo sicuro di rifarli tutti

    if (testi::rtl() != gRtlAvvio) riavvia("lingua da destra a sinistra cambiata");
    aggiornaTransizioni();
    aggiornaAffiancamento();   // affiancamento di FluidWin acceso: Snap di Windows spento (e viceversa)
    // cursori di FluidWin (cursori.h): il pacchetto scelto, o quelli di Windows
    cursori::applicaSeCambiato(v.cursore);
    // lingua cambiata: i testi si leggono al momento di disegnare, basta ridisegnare (date e nomi del dock si rifanno)
    static int linguaPrima = -1;
    if (v.lingua != linguaPrima) {
        if (linguaPrima >= 0 && gDockOk) gDock.linguaCambiata();
        linguaPrima = v.lingua;
        lstrcpynW(gIcona.szTip, gPausa ? testi::t(L"FluidWin (in pausa)", L"FluidWin (paused)") : L"FluidWin", ARRAYSIZE(gIcona.szTip));
        if (gIcona.hWnd) Shell_NotifyIconW(NIM_MODIFY, &gIcona);
    }
    logf("impostazioni: gelatina=%d genio=%d volume=%d angolo=%d wintab=%d wins=%d banner=%d lingua=%d",
         v.gelatina, v.genio, v.volume, v.angolo, v.winTab, v.winS, v.banner, v.lingua);
}

// ---- Win+D (#56) ----
// Una finestra che il dock non potrebbe ridurre (elevata, o che non conosce: Gestione attivita'...) resterebbe sul
// desktop: in quel caso tutto Win+D resta a Windows, che le riduce tutte (senza genio)
static HWND finestraFuoriDalDock(const std::vector<HWND>& delDock) {
    for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        const LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        const bool conosciuta = std::find(delDock.begin(), delDock.end(), h) != delDock.end();
        if (!conosciuta) {
            if (!(st & WS_MINIMIZEBOX) || (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || GetWindow(h, GW_OWNER)) continue;
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            if (pid == GetCurrentProcessId()) continue;
            DWORD cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl));
            if (cl) continue;
            return h;
        }
        if (!livelloRaggiungibile(h) || (st & WS_DISABLED)) return h;   // (con un dialogo aperto non si riduce: SC_MINIMIZE ignorato)
    }
    return nullptr;
}

// (thread principale) Win+D trattenuto dal gancio
static void desktopDaTasto() {
    const char* perche = gPausa ? "in pausa" : !gMovimento ? "animazioni spente" : !gDockOk ? "senza dock" : nullptr;
    HWND fuori = nullptr;
    if (!perche) {
        if (gDock.desktopDaTastiera([&fuori](const std::vector<HWND>& f) { fuori = finestraFuoriDalDock(f); return fuori != nullptr; })) { logf("Win+D: lo fa il dock"); return; }
        perche = fuori ? "una finestra che il dock non puo' ridurre" : "niente da ridurre ne' da rimettere";
    }
    // torna a Windows: lo stesso tasto, iniettato. Win puo' essere gia' stato lasciato: si rimanda intorno al tasto (con
    // la maschera 0xE8, altrimenti si aprirebbe lo Start), come in cambioDesktop
    AcquireSRWLockExclusive(&gWinOrdine);
    const bool win = winPerInvio();
    INPUT in[6]{};
    UINT n = 0;
    auto tasto = [&](WORD v, DWORD fl) {
        INPUT& i = in[n++]; i.type = INPUT_KEYBOARD; i.ki.wVk = v; i.ki.dwFlags = fl;
        if (v != 0xE8) i.ki.wScan = (WORD)MapVirtualKeyW(v, MAPVK_VK_TO_VSC);
    };
    if (!win) tasto(VK_LWIN, KEYEVENTF_EXTENDEDKEY);
    tasto('D', 0); tasto('D', KEYEVENTF_KEYUP);
    if (!win) { tasto(0xE8, 0); tasto(0xE8, KEYEVENTF_KEYUP); tasto(VK_LWIN, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP); }
    invio::manda(in, (int)n);
    ReleaseSRWLockExclusive(&gWinOrdine);
    // (quale finestra: senza, dal registro non si capiva perche' sul PC dell'utente Win+D andava a Windows)
    wchar_t cl[64] = L"";
    if (fuori) GetClassNameW(fuori, cl, 64);
    logf("Win+D: lo fa Windows (%s%s) %p %ls%s", perche, win ? "" : ", Win rimandato", (void*)fuori, cl,
         fuori && !livelloRaggiungibile(fuori) ? " elevata" : "");
}

// Angolo in alto a sinistra dello schermo principale: col mouse fermo li' (e nessun tasto premuto) si apre la
// panoramica. Si riarma quando il mouse se ne va.
static bool nellAngolo(POINT pt) {
    const RECT s = vetro::areaPrimaria();
    return pt.x <= s.left + 1 && pt.y <= s.top + 1 && pt.x >= s.left - 1 && pt.y >= s.top - 1;
}
static void controllaAngolo() {
    static int fermo = 0; bool& armato = gAngoloArmato;
    if (!impostazioni::valori().angolo || !gLauncherTasto || gPanoramica.aperta()) { fermo = 0; return; }
    // Con la richiesta di amministratore (UAC) o lo schermo bloccato lo schermo e' di un altro desktop: GetCursorPos
    // risponde "accesso negato" e non scrive il punto. Prima si usava lo stesso, e un punto rimasto a 0,0 era proprio
    // l'angolo: risposto alla richiesta si apriva la panoramica (issue #65). Dopo si riarma solo col mouse visto altrove
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        if (armato) logf("angolo: mouse non leggibile (altro desktop, errore %lu), disarmato", GetLastError());
        fermo = 0; armato = false; return;
    }
    if (!nellAngolo(pt)) { fermo = 0; armato = true; return; }
    // arrivato nell'angolo trascinando: lasciato il tasto il mouse e' ancora li', ma non e' una richiesta. La panoramica
    // copriva le finestre proposte dopo un affiancamento nel quarto in alto a sinistra (PC AMD, 5 volte su 5)
    if ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) { fermo = 0; armato = false; return; }
    if (!armato) return;
    if (++fermo >= 2) { fermo = 0; armato = false; PostMessageW(gMessaggi, WM_PANORAMICA, 0, 0); }
}

static int gTickBarra = 0;   // controlli consecutivi (500 ms) con il fuoco sulla barra di Windows

static bool fuocoSullaBarra() {
    wchar_t c[64] = L""; GetClassNameW(GetForegroundWindow(), c, 64);
    return !wcscmp(c, L"Shell_TrayWnd");
}

static void attivaFinestraInCima() {
    for (HWND f = GetTopWindow(nullptr); f; f = GetWindow(f, GW_HWNDNEXT)) {
        DWORD cl = 0; DwmGetWindowAttribute(f, DWMWA_CLOAKED, &cl, sizeof(cl));
        if (finestraApp(f) && IsWindowVisible(f) && !IsIconic(f) && !cl) { SwitchToThisWindow(f, TRUE); break; }
    }
}

// ---- aggiornamenti (aggiorna.h): controllo 15 s dopo l'avvio, scaricamento solo col clic su "Scarica" ----
// I thread lavorano su copie e consegnano con PostMessage (WM_AGGIORNA, wParam: 1 versione nuova, 2 avanzamento in
// millesimi nel lParam, 3 installata, 4 errore); i dati passano da gAggLock
static const UINT WM_AGGIORNA = WM_APP + 70;
static std::mutex gAggLock;
static aggiorna::Versione gAggNuova;   // l'ultima trovata
static std::wstring gAggErrore;
static std::wstring gAggVersione;      // questa (o quella finta, per le prove: --versione-finta con --log)
static bool gAggProva = false;         // versione finta: si scarica e si controlla tutto, ma l'exe in uso non si cambia
static std::atomic<bool> gAggInCorso{false};
static HANDLE gAggThread = nullptr;     // il thread in corso (o finito), per aspettarlo all'uscita (R20261116-000127-S2)
static bool avviaThreadAgg(LPTHREAD_START_ROUTINE f) {
    if (gAggThread) { CloseHandle(gAggThread); gAggThread = nullptr; }   // (gAggInCorso: il precedente e' gia' finito)
    gAggThread = CreateThread(nullptr, 0, f, nullptr, 0, nullptr);
    return gAggThread != nullptr;
}
static aggiorna::Avviso gAggAvviso;
static aggiorna::Avviso gAvvisoPermessi;  // richiesta di amministratore in attesa (vedi controllaRichiesta)
// Richiesta di amministratore che Windows ha lasciato ridotta a icona (vedi richiestaInAttesa, altrui.h): senza la barra di Windows
// non la vedeva nessuno, e l'installazione sembrava non partire. Un avviso con "Mostra"; non si apre da sola, perche' Windows
// la tiene indietro apposta quando la chiede un programma che non e' in primo piano. Il primo controllo dopo mezzo secondo
// (una richiesta normale passa di qui per un attimo), poi uno al secondo finche' la richiesta c'e'
static HWND gRichiesta = nullptr;            // quella dell'avviso
static std::set<HWND> gRichiesteIgnorate;
static void controllaRichiesta() {
    HWND trovata = nullptr; bool ancora = false;
    if (gDockOk)   // (altrimenti la barra di Windows si vede; in pausa invece resta nascosta)
        for (HWND f = nullptr; (f = FindWindowExW(nullptr, f, CLASSE_RICHIESTA, nullptr)) != nullptr;) {
            if (!richiestaInAttesa(f)) continue;
            ancora = true;
            if (!gRichiesteIgnorate.count(f) && (!trovata || f == gRichiesta)) trovata = f;
        }
    for (auto it = gRichiesteIgnorate.begin(); it != gRichiesteIgnorate.end();) if (!IsWindow(*it)) it = gRichiesteIgnorate.erase(it); else ++it;
    if (trovata != gRichiesta) {
        gRichiesta = trovata;
        logf(trovata ? "richiesta di amministratore in attesa: avviso" : "richiesta di amministratore: non piu' in attesa");
        if (!trovata) gAvvisoPermessi.nascondi();
        else {
            gAvvisoPermessi.mettiSotto(gAggAvviso);
            gAvvisoPermessi.chiuso = [] { if (gRichiesta) gRichiesteIgnorate.insert(gRichiesta); gRichiesta = nullptr; };
            gAvvisoPermessi.riavvia = [] {
                const HWND r = gRichiesta; if (!r) return;
                gRichiesteIgnorate.insert(r); gRichiesta = nullptr;   // (l'icona nel dock resta finche' la richiesta c'e')
                logf("richiesta di amministratore: aperta dall'avviso");
                if (richiestaInAttesa(r)) SwitchToThisWindow(r, TRUE);
            };
            gAvvisoPermessi.mostraPermessi();
        }
    }
    if (ancora) SetTimer(gMessaggi, TIMER_RICHIESTA, 1000, nullptr); else KillTimer(gMessaggi, TIMER_RICHIESTA);
}

static void controllaAggiornamenti() {
    if (gAggInCorso.exchange(true)) return;
    LPTHREAD_START_ROUTINE lavoro = [](LPVOID) -> DWORD {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        aggiorna::Versione v;
        if (aggiorna::ultima(v) && aggiorna::dettagli::piuNuova(v.testo, gAggVersione)) {
            { std::lock_guard<std::mutex> g(gAggLock); gAggNuova = std::move(v); }
            PostMessageW(gMessaggi, WM_AGGIORNA, 1, 0);
        } else logf("aggiornamenti: nessuna versione piu' nuova della %ls", gAggVersione.c_str());
        gAggInCorso = false;
        CoUninitialize();
        return 0;
    };
    if (!avviaThreadAgg(lavoro)) { logf("aggiornamenti: thread del controllo non avviato (%lu)", GetLastError()); gAggInCorso = false; }
}

static void scaricaAggiornamento() {
    // (gia' in corso un controllo o uno scaricamento: l'avviso lo dice invece di restare fermo)
    if (gAggInCorso.exchange(true)) { gAggAvviso.errore(testi::t(L"Un controllo \u00e8 gi\u00e0 in corso, riprova tra poco", L"A check is already running, try again shortly")); return; }
    LPTHREAD_START_ROUTINE lavoro = [](LPVOID) -> DWORD {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        aggiorna::Versione v; { std::lock_guard<std::mutex> g(gAggLock); v = gAggNuova; }
        std::wstring perche; int ultimo = -1;
        const bool ok = aggiorna::installa(v, perche, [&](double x) {
            const int m = (int)(x * 1000); if (m / 10 != ultimo / 10) { ultimo = m; PostMessageW(gMessaggi, WM_AGGIORNA, 2, m); } }, gAggProva);
        if (!ok) { std::lock_guard<std::mutex> g(gAggLock); gAggErrore = perche; }
        PostMessageW(gMessaggi, WM_AGGIORNA, ok ? 3 : 4, 0);
        gAggInCorso = false;
        CoUninitialize();
        return 0;
    };
    // (prima, se il thread non partiva, l'avviso restava fermo su "Scaricamento 0%" senza tasti: R20261116-000127-S3)
    if (!avviaThreadAgg(lavoro)) {
        logf("aggiornamenti: thread dello scaricamento non avviato (%lu)", GetLastError());
        gAggInCorso = false;
        gAggAvviso.errore(testi::t(L"Impossibile avviare lo scaricamento", L"Couldn't start the download"));
    }
}

static void suAggiorna(WPARAM w, LPARAM l) {
    if (w == 1) {
        aggiorna::Versione v; { std::lock_guard<std::mutex> g(gAggLock); v = gAggNuova; }
        logf("aggiornamenti: avviso per la %ls (questa %ls)", v.testo.c_str(), gAggVersione.c_str());
        gAggAvviso.mettiSotto(gAvvisoPermessi);
        gAggAvviso.mostra(v, gAggVersione);
    } else if (w == 2) gAggAvviso.avanzamento(l / 1000.0);
    // installata: l'avviso offre "Riavvia ora" (gAggAvviso.riavvia). Prima FluidWin si riavviava da solo dopo 0,9 s, e
    // scaricare, sostituire e avviare un exe nuovo tutto di fila e' cio' che Bitdefender ha bloccato (issue #63)
    else if (w == 3) gAggAvviso.fatto();
    else if (w == 4) { std::wstring e; { std::lock_guard<std::mutex> g(gAggLock); e = gAggErrore; } gAggAvviso.errore(e); }
}

static void controllaGuardiano();   // (piu' sotto, con il guardiano)
static LRESULT CALLBACK procMessaggi(HWND h, UINT m, WPARAM w, LPARAM l) {
    // Explorer riavviato (o andato in crash): la sua area di notifica e' nuova e vuota, l'icona di FluidWin va rimessa
    static const UINT WM_BARRA_CREATA = RegisterWindowMessageW(L"TaskbarCreated");
    if (m == WM_BARRA_CREATA && WM_BARRA_CREATA) {
        Shell_NotifyIconW(NIM_ADD, &gIcona);
        logf("Explorer riavviato: icona di FluidWin rimessa");
        if (gDockOk) gDock.explorerRiavviato();   // (spazio riservato al dock: l'Explorer nuovo non lo conosce)
        return 0;
    }
    // prova del riavvio (solo con --log): come se la GPU fosse stata persa
    if (m == WM_APP + 60 && gLog) { if (w == 1) gGenio.perso = true; else gDock.perso = true; PostMessageW(h, WM_NULL, 0, 0); return 0; }
    if (m == WM_NATA_NASCOSTA) { nataNascosta((HWND)w, l != 0); return 0; }
    if (m == WM_STILE_TOLTO) { stileTolto((HWND)w, l != 0); return 0; }
    if (m == WM_SINISTRO) { suSinistro(w, POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0; }
    if (m == WM_ZOOM_TASTO) { suZoomTasto((UINT)w, (HWND)l); return 0; }
    if (m == WM_DOCK_NUMERO) {
        const bool ok = gDockOk && gDock.apriNumero((int)w);
        logf("Win+%d: app %d del dock %s", (int)w % 10, (int)w, ok ? "aperta" : "assente");
        return 0;
    }
    if (m == WM_DESKTOP_TASTO) { desktopDaTasto(); return 0; }
    if (m == WM_AFFIANCA_TASTO) { if (w == 2) riquadroDaTastiera((HWND)l); else suAffiancaTasto(w != 0, (HWND)l); return 0; }
    if (m == WM_CAMBIO_DESKTOP) { cambioDesktop((UINT)w); return 0; }
    if (m == WM_AGGIORNA) { suAggiorna(w, l); return 0; }
    switch (m) {
        case WM_TRAY:
            if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_LBUTTONUP) {
                POINT pt; GetCursorPos(&pt);
                SetForegroundWindow(h);   // cosi' la tastiera (Esc, frecce) arriva al menu
                const int scelta = (int)menu::mostra({menu::titolo(L"FluidWin"), menu::separatore(),
                                                      menu::voce(testi::t(L"Impostazioni…", L"Settings…"), 3),
                                                      menu::voce(gPausa ? testi::t(L"Riprendi animazioni", L"Resume animations")
                                                                        : testi::t(L"Metti in pausa", L"Pause"), 1),
                                                      menu::separatore(),
                                                      menu::voce(testi::t(L"Esci", L"Exit"), 2)}, pt, h, true);
                if (GetForegroundWindow() == h) attivaFinestraInCima();   // il fuoco non resta alla nostra finestra invisibile
                if (scelta == 1) impostaPausa(!gPausa);
                else if (scelta == 2) PostQuitMessage(0);
                else if (scelta == 3) apriImpostazioni(true);
            }
            return 0;
        case WM_DISPLAYCHANGE:
            smettiProposte(); KillTimer(gMessaggi, 27); gPropArrivo.h = nullptr;   // (caselle di schermi che possono non esserci piu')
            aggiornaOrigine(); if (gGenioOk) gGenio.aggiornaSchermo();
            ritmo::rileggi();   // (frequenze e uscite degli schermi: ne e' arrivato o andato uno, o e' cambiata una frequenza)
            SetTimer(h, 12, 800, nullptr);   // la scala nuova si legge quando Windows ha finito di cambiarla
            return 0;
        // un programma chiede a FluidWin di chiudersi (per esempio taskkill senza /F): uscita pulita, come da "Esci"
        case WM_CLOSE: logf("chiusura chiesta da fuori"); PostQuitMessage(0); return 0;
        case WM_SETTINGCHANGE:
            if (l && !wcscmp((const wchar_t*)l, L"ImmersiveColorSet") && gDockOk) gDock.aggiornaTemaVetri();   // tema chiaro/scuro
            SetTimer(h, 12, 800, nullptr);   // (cambiando la scala da Impostazioni arriva anche questo)
            {   // effetti di animazione di Windows accesi o spenti
                const bool prima = gMovimento;
                leggiMovimento();
                if (prima != gMovimento) { logf("effetti di animazione di Windows: %s", gMovimento ? "accesi" : "spenti"); aggiornaTransizioni(); }
            }
            return 0;
        // (un menu nostro aperto si chiude, come con lo Start di Windows: il suo ciclo si prende tutti i tasti, e nell'elenco
        // delle app, davanti e col fuoco, non si riusciva a scrivere. Lo stesso per la ricerca e Alt+Tab)
        case WM_APRI_LAUNCHER: menu::chiudi(); if (gDockOk) gDock.apriLauncher(); return 0;
        case WM_HOTKEY: if (w == TASTO_PRIMO_PIANO) primoPiano(); return 0;
        case WM_CLIPBOARDUPDATE: appunti::Cronologia::io().cambiato(); return 0;   // cronologia degli appunti
        case WM_APP + 14: {
            const POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; HWND h = WindowFromPoint(pt);
            wchar_t c[64] = L"", p[64] = L"", r[64] = L"";
            if (h) { GetClassNameW(h, c, 64); GetClassNameW(GetParent(h), p, 64); GetClassNameW(GetAncestor(h, GA_ROOT), r, 64); }
            logf("tasto destro giu' %ld,%ld: opzione %d, viva %d, vista %d (%ls in %ls, finestra %ls)", pt.x, pt.y, (int)(w & 1), (int)((w >> 1) & 1), (int)((w >> 2) & 1), c, p, r);
            return 0;
        }
        // (prove, solo col registro acceso: timer di w ms che finisce senza suono)
        case WM_APP + 17: if (gLog) { comodita::avviaTimer(w); comodita::stato().senzaSuono = true; logf("prova: timer di %llu ms", (unsigned long long)w); } return 0;
        // (prove, solo col registro: notch acceso o spento senza salvarlo; non disturbare e tieni sveglio, w e l 0/1)
        case WM_APP + 62: if (gLog && gDockOk) { gDock.impostaNotch(w != 0); logf("prova: notch %s", w ? "acceso" : "spento"); } return 0;
        case WM_APP + 64: if (gLog && gDockOk) { const std::wstring a = gDock.ilNotch().musicaOra().aumid; logf("prova: clic sulla musica (%ls)", a.c_str()); gDock.apriAppMusica(a); } return 0;
        case WM_APP + 63: if (gLog) { comodita::nonDisturbare(w ? comodita::SEMPRE : 0); comodita::tieniSveglio(l ? comodita::SEMPRE : 0); logf("prova: non disturbare %d, tieni sveglio %d", (int)(w != 0), (int)(l != 0)); } return 0;
        case WM_APP + 75: if (gLog && gDockOk) gDock.scriviIcone(); return 0;   // prova: dove sono le icone del dock
        case WM_APP + 77: if (gLog && gDockOk) { logf("prova: piastrella delle impostazioni"); gDock.provaPiastrellaImpostazioni(); } return 0;
        // prova degli stili dei menu (solo col registro): un menu finto con tutte le parti (pulsanti, simboli, sottomenu,
        // titolo, spunta, voce spenta, voci extra) in (x, y) di lParam; w = stile + 1 (0: quello delle impostazioni)
        case WM_APP + 78:
            if (gLog && menu::aperti == 0) {
                const int prima = menu::stile;
                if (w >= 1 && w <= 4) menu::stile = (int)w - 1;
                HMENU sm = CreatePopupMenu();
                if (sm) { AppendMenuW(sm, MF_STRING, 101, L"Blocco note"); AppendMenuW(sm, MF_STRING, 102, L"Paint"); AppendMenuW(sm, MF_STRING, 103, L"Visualizzatore"); }
                std::vector<menu::Voce> vv;
                const int icone[5] = {menu::I_TAGLIA, menu::I_COPIA, menu::I_INCOLLA, menu::I_RINOMINA, menu::I_ELIMINA};
                const wchar_t* nomi[5] = {L"Taglia", L"Copia", L"Incolla", L"Rinomina", L"Elimina"};
                for (int i = 0; i < 5; i++) { menu::Voce x = menu::voce(nomi[i], (UINT)(1 + i)); x.pulsante = icone[i]; vv.push_back(x); }
                { menu::Voce x = menu::voce(L"Apri", 10); x.simbolo = menu::I_APRI; vv.push_back(x); }
                { menu::Voce x = menu::voce(L"Apri con", 11); x.simbolo = menu::I_APRI_CON; x.sotto = sm; vv.push_back(x); }
                { menu::Voce x = menu::voce(L"Condividi", 12); x.simbolo = menu::I_CONDIVIDI; vv.push_back(x); }
                vv.push_back(menu::separatore());
                vv.push_back(menu::titolo(L"Prova"));
                { menu::Voce x = menu::voce(L"Voce spuntata", 13); x.spuntata = true; vv.push_back(x); }
                { menu::Voce x = menu::voce(L"Voce spenta", 14); x.disattivata = true; vv.push_back(x); }
                vv.push_back(menu::separatore());
                { menu::Voce x = menu::voce(L"Proprieta'", 15); x.simbolo = menu::I_PROPRIETA; vv.push_back(x); }
                for (int i = 0; i < 3; i++) { menu::Voce x = menu::voce(i == 1 ? L"" : L"Altra voce", (UINT)(20 + i)); x.extra = true; if (i == 1) x.separatore = true; vv.push_back(x); }
                const UINT s = menu::mostra(vv, {GET_X_LPARAM(l), GET_Y_LPARAM(l)}, h);
                if (sm) DestroyMenu(sm);
                menu::stile = prima;
                logf("prova: menu di prova nello stile %d, scelta %u", w >= 1 && w <= 4 ? (int)w - 1 : prima, s);
            }
            return 0;
        // prova degli stili delle anteprime (solo col registro): w = stile 0..3 fino alla prossima applicazione delle impostazioni
        case WM_APP + 79: if (gLog && w <= 3) { anteprime::stile = (int)w; logf("prova: stile delle anteprime %d", (int)w); } return 0;
        case WM_APP + 80:   // prova della chiusura di un'app in background: w = atomo globale con il percorso dell'exe, l = 1 forzata
            if (gLog && gDockOk && w) {
                wchar_t b[MAX_PATH] = L""; GlobalGetAtomNameW((ATOM)w, b, MAX_PATH); GlobalDeleteAtom((ATOM)w);
                logf("prova: chiusura %s di %ls", l ? "forzata" : "gentile", b);
                gDock.provaChiudiSfondo(b, l != 0);
            }
            return 0;
        case WM_APP + 81:   // prova della cronologia appunti: w = 0 rimette negli appunti la seconda voce, w = 1 scrive lo stato
            if (gLog) {
                auto& c = appunti::Cronologia::io();
                if (w == 0 && c.voci.size() >= 2) { const UINT id = c.voci[1].id; logf("prova appunti: ricopia la voce %u: %d", id, (int)c.ricopia(id)); }
                logf("prova appunti: voci %zu, in cima %u, versione %u", c.voci.size(), c.voci.empty() ? 0u : c.voci[0].id, (unsigned)c.versione);
            }
            return 0;
        case WM_APP + 83:   // prova della #61: aggiunge al dock "ProvaArke" verso l'exe di scena.exe delle prove
            if (gLog) {
                wchar_t e[MAX_PATH]; GetModuleFileNameW(nullptr, e, MAX_PATH);
                std::wstring s = e; s = s.substr(0, s.find_last_of(L'\\')) + L"\\sviluppo\\prove\\scena.exe";
                gDock.provaAggiungi(L"ProvaArke", s);
            }
            return 0;
        case WM_APP + 84:   // prova di cicloDialogo: apre il dialogo della chiave SteamGridDB (animazioni ed "Esci" col dialogo aperto)
            if (gLog) gDock.provaDialogo();
            return 0;
        case WM_APP + 82:   // prova del render target perso (G-02): w = 1 il prossimo EndDraw delle finestre di vetro fallisce
            if (gLog) {
                if (w == 1) vetro::provaPerdita() = true;
                logf("prova vetro: disegni finiti %u, perdita simulata in attesa %d", vetro::disegniFiniti(), (int)vetro::provaPerdita());
            }
            return 0;
        case WM_APP + 76:   // prova del clic su una notifica (#54): w = atomo globale con "aumid|nome dell'app"
            if (gLog && gDockOk && w) {
                wchar_t b[256] = L""; GlobalGetAtomNameW((ATOM)w, b, 256); GlobalDeleteAtom((ATOM)w);
                const std::wstring s = b; const size_t p = s.find(L'|');
                const bool ok = gDock.apriAppNotifica(s.substr(0, p), p == std::wstring::npos ? L"" : s.substr(p + 1));
                logf("prova: clic su una notifica di %ls: %d", b, (int)ok);
            }
            return 0;
#ifdef FLUIDWIN_D3D_DEBUG
        // (solo build di debug) oggetti vivi della device D3D11 condivisa: riassunto nel registro, elenco in %TEMP%\fluidwin_d3d_<w>.txt
        case WM_APP + 71: {
            wchar_t f[MAX_PATH]; GetTempPathW(MAX_PATH, f);
            wchar_t nome[40]; swprintf(nome, 40, L"fluidwin_d3d_%u.txt", (unsigned)w); wcscat_s(f, nome);
            logf("d3d vivi %u: %s", (unsigned)w, gpu::oggettiVivi(f).c_str());
            return 0;
        }
#endif
#ifdef FLUIDWIN_PROVE
        // (solo build di debug: rilascio di Win non visto, come dopo Win+L)
        case WM_APP + 73: gWinGiu = true; logf("prova: Win segnato giu' senza esserlo"); return 0;
#endif
        case WM_WIN_RIMASTO: logf("gancio: Win risultava tenuto ma per Windows non lo e' (rilascio non visto, per esempio dopo Win+L): stato azzerato"); return 0;
        case WM_APP + 15: logf("gancio del mouse: %s (errore %lu)", w ? "messo" : "NON messo", (unsigned long)l); return 0;
        case WM_TASTO_DESTRO: {
            // un menu e' gia' aperto (questo clic arriva dal suo ciclo dei messaggi): si chiude, e il clic si rimanda a
            // dopo, quando sara' chiuso. Prima si apriva un secondo menu sopra il primo, e poi un terzo...
            if (menu::aperti > 0) { menu::chiudi(); PostMessageW(h, WM_TASTO_DESTRO, w, l); return 0; }
            destroComincia({GET_X_LPARAM(l), GET_Y_LPARAM(l)}, (unsigned)w);
            return 0;
        }
        case WM_DESTRO: {
            if (!consegna::riprendi(h, m, (const void*)l)) return 0;
            const std::unique_ptr<destro::Presa> s((destro::Presa*)l);
            suDestro((destro::Avviso)w, *s);
            return 0;
        }
        // prova del tasto destro: shell piu' lenta di w ms; con l = 1 attesa prima della selezione, solo per il prossimo clic
        case WM_APP + 106: if (gLog) { (l == 1 ? destro::provaPrima : destro::provaLenta) = (int)std::min<WPARAM>(w, 60000); logf("prova: shell piu' lenta di %d ms (%d)", (int)w, (int)l); } return 0;
        case WM_VOLUME:
            if (gDockOk) {
                float liv = 0; bool muto = false;
                gDock.volumeTasto(w == 1 ? 1 : w == 2 ? -1 : 0, liv, muto);
                // nel notch; se non si vede (gioco a schermo intero) l'indicatore di vetro
                const bool nelNotch = gDock.ilNotch().volume(liv, muto);
                if (gLog) logf("volume %.2f%s: %s", liv, muto ? " muto" : "", nelNotch ? "notch" : "indicatore di vetro");
                if (!nelNotch && gOsdOk) gOsd.mostra(liv, muto);
            }
            return 0;
        // (arriva anche mentre la panoramica e' aperta: il suo ciclo dei messaggi lo consegna qui)
        case WM_ALT_TAB:
            if (gPanoramica.attiva()) {   // gia' aperta: Tab va avanti, Maiusc+Tab indietro
                if (HWND p = FindWindowW(L"FluidWin.Panoramica", nullptr)) PostMessageW(p, WM_KEYDOWN, VK_TAB, w ? 1 : 0);
                return 0;
            }
            if (!gAltTabAttesa) {
                if (!l) return 0;   // (un Tab rimasto da un Alt+Tab gia' finito)
                if (gRicerca.aperta()) gRicerca.chiudi(false);
                menu::chiudi();
                gAltTabAttesa = true; gAltTabLasciato = false; gAltTabPassi = 0;
                SetTimer(h, TIMER_ALT_TAB, ATTESA_ALT_TAB_MS, nullptr);
            }
            gAltTabPassi += w ? -1 : 1;
            return 0;
        case WM_ALT_LASCIATO:
            if (gAltTabAttesa) {   // Alt+Tab veloce: subito alla finestra (o appena finisce di chiudersi la panoramica di prima)
                gAltTabLasciato = true;
                if (!gPanoramica.aperta()) {
                    KillTimer(h, TIMER_ALT_TAB); gAltTabAttesa = false;
                    altTabVeloce();
                }
            } else if (gPanoramica.aperta()) gPanoramica.scegliSelezionata();
            return 0;
        case WM_PANORAMICA:
            if (gRicerca.aperta()) gRicerca.chiudi(false);
            logf("panoramica");
            gPanoramica.apri(w == 1);   // ha un suo ciclo dei messaggi finche' resta aperta (w = 1: da Alt+Tab)
            logf("panoramica chiusa:%ls", gPanoramica.diag.c_str());
            return 0;
        case WM_RICERCA: logf("ricerca"); menu::chiudi(); gRicerca.apri(); return 0;
        case WM_IMPOSTAZIONI: apriImpostazioni(w == 1); return 0;   // (w = 1: come da un menu, dal punto del mouse)
        case WM_PANNELLO: if (gDockOk) gDock.apriPannelloIsola((int)w); return 0;
        case WM_CHIUDI_FG:   // Alt+F4: foto, poi la chiusura normale (quella che farebbe Windows)
            if (IsWindow((HWND)w)) { preparaChiusura((HWND)w); PostMessageW((HWND)w, WM_SYSCOMMAND, SC_CLOSE, 0); }
            return 0;
        case WM_TIMER:
            if (w == 13) { gBattito = GetTickCount64(); return 0; }   // battito per l'hook della tastiera (uiViva)
            if (w == TIMER_RICHIESTA) { controllaRichiesta(); return 0; }
            if (w == TIMER_BARRA) { KillTimer(gMessaggi, TIMER_BARRA); if (gDockOk) rinascondiBarreWindows(); return 0; }
            if (w == 24) { affiancaPasso(); return 0; }   // trascinamento: casella sotto il mouse e anteprima
            if (w == 26) { proponiPasso(); return 0; }    // finestre per lo spazio rimasto dopo un affiancamento
            if (w == 27) { controllaArrivo(); return 0; }
            if (w == 25) { staccaPasso(); return 0; }     // stacco dall'ingrandita trascinata dalla barra
            if (w == 21) { KillTimer(h, 21); if (impostazioni::valori().aggiornamenti) controllaAggiornamenti(); return 0; }
            if (w == 23) { KillTimer(h, 23); if (gAggProva) logf("aggiornamenti: prova, niente riavvio"); else riavvia("aggiornamento installato"); return 0; }
            if (w == TIMER_ALT_TAB) {
                // Alt ancora premuto: compare la panoramica. Se quella di prima si sta ancora chiudendo, si riprova tra poco
                if (gPanoramica.aperta()) { SetTimer(h, TIMER_ALT_TAB, 30, nullptr); return 0; }
                KillTimer(h, TIMER_ALT_TAB);
                if (!gAltTabAttesa) return 0;
                gAltTabAttesa = false;
                if (gAltTabLasciato) { altTabVeloce(); return 0; }
                logf("panoramica (alt+tab)");
                gPanoramica.apri(true, gAltTabPassi);   // ha un suo ciclo dei messaggi finche' resta aperta
                { wchar_t c[48] = L""; GetClassNameW(GetForegroundWindow(), c, 48); logf("panoramica (alt+tab) chiusa: %ls; in primo piano %ls", gPanoramica.diag.c_str(), c); }
                return 0;
            }
            if (w == 12) {
                // Scala dello schermo principale cambiata (Impostazioni > Schermo, o un portatile attaccato a un monitor
                // con un'altra scala): dock, pannelli, launcher e capsule hanno misure calcolate alla scala di prima.
                // Come per la GPU persa, FluidWin si riavvia e ricrea tutto alla scala nuova
                KillTimer(h, 12);
                const UINT d = dpiPrincipale();
                if (d != gDpiAvvio) { logf("scala cambiata: %u -> %u dpi", gDpiAvvio, d); riavvia("la scala dello schermo e' cambiata"); }
                else if (gDockOk && gDock.scalaCambiata()) riavvia("la scala dello schermo del dock e' cambiata");   // (dock su un altro schermo)
                else if (gpu::schedaCambiata()) riavvia("schermo del portatile acceso: si disegna con la sua scheda");
                return 0;
            }
            if (w == 7) {
                controllaTastoIngrandisci();   // mouse fermo sul tasto ingrandisci: riquadro dei layout
                if (gFotoClic.foto.srv && ora() - gFotoClic.t > 2.5) liberaFotoClic();   // nessuna riduzione dopo il clic
                controllaAngolo();
                if (!gChiusure.empty()) pulisciChiusure();
                // fine di un trascinamento fatto dall'app: tasto sinistro rilasciato
                if (gTrascinoApp && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) { HWND f = gTrascinoApp; gTrascinoApp = nullptr; suFineSpostamento(f); if (gDockOk) gDock.controllaFinestre(); }
                // fine del trascinamento di Windows mai arrivata (finestra chiusa, evento perso): dopo 2 s col tasto su si dimentica
                static int suSenzaFine = 0;
                suSenzaFine = gInSpostamento && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? suSenzaFine + 1 : 0;
                if (suSenzaFine > 33) { gInSpostamento = nullptr; suSenzaFine = 0; }
                return 0;
            }
            if (w == 2) {
                // come su macOS: ridotta una finestra si attiva quella successiva. Se il focus restasse alla barra
                // di Windows (nascosta automaticamente) la barra comparirebbe sopra il dock.
                KillTimer(h, 2);
                if (fuocoSullaBarra()) attivaFinestraInCima();
                return 0;
            }
            if (w == 3) {
                KillTimer(h, 3);
                for (HWND f : gDaAdottare) adotta(f);
                gDaAdottare.clear();
                return 0;
            }
            // il fuoco resta sulla barra di Windows (per esempio chiuso il pannello delle icone nascoste con Esc):
            // finche' ce l'ha, la barra non si nasconde e copre il dock. Dopo ~1 s, col mouse altrove, si torna all'app.
            if (gDockOk) {
                // (la barra si cerca solo se ha il fuoco: prima FindWindow a ogni giro)
                bool fuoriBarra = false;
                if (fuocoSullaBarra()) { POINT pt; GetCursorPos(&pt); RECT rb{}; GetWindowRect(FindWindowW(L"Shell_TrayWnd", nullptr), &rb); fuoriBarra = !PtInRect(&rb, pt); }
                gTickBarra = fuoriBarra ? gTickBarra + 1 : 0;
                if (gTickBarra >= 3) { logf("fuoco rimasto sulla barra di Windows: torno all'app"); attivaFinestraInCima(); gTickBarra = 0; }
            }
            if (gLog) {
                static bool prima = false; const bool si = schermoInteroAttivo();
                if (si != prima) {
                    prima = si; wchar_t k[64] = L""; GetClassNameW(GetForegroundWindow(), k, 64);
                    logf("schermo intero %s (primo piano %ls)%s%s", si ? "si'" : "finito", k, si ? ": " : "", si ? gPercheSchermoIntero : "");
                }
            }
            // GPU persa anche senza niente da disegnare (si scopre al primo Present, ma si controlla anche qui)
            if ((gGenioOk && gGenio.gpuPersa()) || (gDockOk && gDock.gpuPersa())) riavvia("la GPU e' stata persa");
            cursori::controlla();    // Windows ha ricaricato i suoi cursori: si rimettono quelli di FluidWin
            comodita::controlla();   // tieni sveglio, non disturbare e timer scaduti
            sensori::Sensori::io().controlla();   // microfono, webcam, batteria, cuffie
            if (gLog) {
                static std::vector<std::wstring> micPrima, camPrima;
                const sensori::Sensori& se = sensori::Sensori::io();
                if (se.micApp != micPrima || se.camApp != camPrima) {
                    micPrima = se.micApp; camPrima = se.camApp;
                    std::wstring m, c; for (auto& x : micPrima) m += x + L" "; for (auto& x : camPrima) c += x + L" ";
                    logf("microfono in uso: [%ls] webcam: [%ls]", m.c_str(), c.c_str());
                }
            }
            controlloSicurezza();
            if (gLog && gBanner.attivo) {   // diagnosi: notifiche ferme (banner bloccato in uno stato, lettura morta)
                static ULONGLONG tStato = 0, tAvviso = 0; static int statoPrima = 0;
                const ULONGLONG ora = GetTickCount64(); const int st = gBanner.statoOra();
                if (st != statoPrima || st == 0) { statoPrima = st; tStato = ora; }
                const ULONGLONG lett = gBanner.ultimaLettura();
                if (ora - tAvviso > 30000 && ((st != 0 && ora - tStato > 30000) || (lett && ora - lett > 15000))) {
                    tAvviso = ora;
                    logf("notifiche ferme? stato %d da %llu s, in coda %zu, ultima lettura %llu s fa", st, (ora - tStato) / 1000, gBanner.inCoda(), lett ? (ora - lett) / 1000 : 0);
                }
            }
            controllaPrimoPiano();
            controllaTastiMouse();
            controllaGuardiano();
            rimettiFinestreRidotte();
            std::erase_if(gApertureComposte, [](const auto& p) { return p.second.apparsa < 0 && ora() - p.second.sfondo->t > 3.0; });
            if (gDockOk) {
                rinascondiBarreWindows();
                const bool si = schermoInteroAttivo(); gLauncherTasto = !si;
                const int tipo = si ? (giocoASchermoIntero() ? 2 : 1) : 0;
                static int tipoPrima = 0;
                if (gLog && tipo != tipoPrima) logf("notch: %s", tipo == 2 ? "gioco a schermo intero, nascosto" : tipo == 1 ? "app a schermo intero (video), nascosto" : "normale");
                tipoPrima = tipo;
                gDock.schermoIntero(tipo); gDock.controllaFinestre(); gDock.timer(); if (gLog) logf("dock: mosse=%ld fotogrammi=%ld lente=%.2f", gDock.diagMosse, gDock.diagFotogrammi, gDock.diagLente()); } return 0;
        // spegnimento o disconnessione: Windows chiude il processo appena si torna da qui, e chiude anche il guardiano,
        // quindi i banner di Windows vanno rimessi adesso (senza, restavano spenti finche' FluidWin non veniva
        // riavviato e chiuso normalmente)
        case WM_ENDSESSION: if (w) { impostaPausa(true); ripristinaTutte(); } return 0;   // (i banner di Windows restano spenti: vedi banner.h)
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------------------------------------
// Guardiano: processo separato che rimette a posto le finestre se FluidWin termina in modo anomalo

// Il guardiano riceve due maniglie ereditate (non nomi ne' PID da riaprire): il processo di FluidWin da aspettare e un
// evento "fermati" senza nome, che FluidWin accende in un riavvio voluto perche' il guardiano finisca senza rimettere
// a posto (altrimenti, finito il FluidWin vecchio, rimetterebbe in vista la barra mentre il nuovo la nasconde).
// Ereditate dalla nascita, valgono anche se FluidWin e' gia' finito quando il guardiano parte (intermedio lento) e non
// si confondono con un altro FluidWin che riceva lo stesso PID; nessun altro processo puo' aprire l'evento per nome.
// Prima: PID riaperto con OpenProcess ed evento con nome dal PID (R20261113-115217-S1, R20261113-120006-S1).
// Il PID resta sulla riga di comando solo come ripiego, se le maniglie non fossero valide.
// Uscita d'emergenza (issue #16: "un modo rapido per tornare allo stato di prima"): Ctrl+Alt+Maiusc+F12, registrata dal
// guardiano e non da FluidWin, cosi' funziona anche con FluidWin bloccato. FluidWin che risponde: gli si chiede di
// uscire (WM_CLOSE alla finestra dei messaggi, l'uscita normale che rimette a posto tutto) e lo si aspetta fino a 8 s;
// bloccato o troppo lento: lo si termina, e il ripristino lo fa il guardiano come dopo un crash.
// Il PID si riapre solo mentre la maniglia ereditata dice che il processo e' vivo: finche' una maniglia e' aperta il PID
// non puo' passare a un altro processo
static constexpr int TASTO_EMERGENZA = 0x4657;   // ("FW")
static void uscitaEmergenza(DWORD pid, HANDLE proc) {
    if (!proc || WaitForSingleObject(proc, 0) != WAIT_TIMEOUT) return;
    HWND m = nullptr;
    while ((m = FindWindowExW(nullptr, m, L"FluidWin.Messaggi", nullptr)) != nullptr) {
        DWORD p = 0; GetWindowThreadProcessId(m, &p);
        if (p == pid) break;
    }
    DWORD_PTR rr = 0;
    if (m && SendMessageTimeoutW(m, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &rr)) {
        PostMessageW(m, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(proc, 8000) == WAIT_OBJECT_0) return;
    }
    if (WaitForSingleObject(proc, 0) != WAIT_TIMEOUT) return;
    if (HANDLE t = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) { TerminateProcess(t, 3); CloseHandle(t); }
}

// Il thread principale di FluidWin (il primo nato nel processo), se la sua maniglia non e' arrivata da FluidWin: cercarlo
// qui non basta, perche' gia' finito non si trova piu' e si aspetterebbe un altro thread, magari quello che non finisce mai. Serve oltre al processo: un thread fermo dentro il
// kernel (SendInput che non torna, vedi invio.h) tiene in vita il processo anche dopo la chiusura forzata, e il guardiano
// che aspettava solo quello non rimetteva mai a posto la barra di Windows
static HANDLE threadPrincipaleDi(DWORD pid) {
    const HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (s == INVALID_HANDLE_VALUE) return nullptr;
    HANDLE primo = nullptr; ULONGLONG nato = ~0ull;
    THREADENTRY32 e{}; e.dwSize = sizeof(e);
    for (BOOL ok = Thread32First(s, &e); ok; ok = Thread32Next(s, &e)) {
        if (e.th32OwnerProcessID != pid) continue;
        const HANDLE t = OpenThread(SYNCHRONIZE | THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
        FILETIME c, x, k, u;
        if (!t) continue;
        const ULONGLONG q = GetThreadTimes(t, &c, &x, &k, &u) ? ((ULONGLONG)c.dwHighDateTime << 32 | c.dwLowDateTime) : ~0ull;
        if (q < nato) { if (primo) CloseHandle(primo); primo = t; nato = q; } else CloseHandle(t);
    }
    CloseHandle(s);
    return primo;
}

static int guardiano(DWORD pid, HANDLE proc, HANDLE ferma, HANDLE thread) {
    // il mutex dell'istanza resta aperto anche qui: finito il FluidWin, il guardiano lo prende prima di ripristinare, e
    // un FluidWin nuovo aspetta che lo lasci (vedi wWinMain, R20261121-001054-S14)
    const HANDLE istanza = CreateMutexW(nullptr, FALSE, NOME_ISTANZA);
    // maniglie non valide: come prima, il processo dal PID (e il segnale solo se valido). Prima di attendere, cosi'
    // l'attesa e la scorciatoia sono le stesse anche nel ripiego (R20261120-020556-S1)
    auto valida = [](HANDLE x) { return x && WaitForSingleObject(x, 0) != WAIT_FAILED; };
    HANDLE p = proc, propria = nullptr;
    if (!valida(p)) p = propria = OpenProcess(SYNCHRONIZE, FALSE, pid);
    const HANDLE f = valida(ferma) ? ferma : nullptr;
    bool riavvioVoluto;
    if (!p) riavvioVoluto = f && WaitForSingleObject(f, 0) == WAIT_OBJECT_0;   // (processo gia' finito e non riapribile)
    else {
        HANDLE h[3]; DWORD n = 0;
        if (f) h[n++] = f;   // il segnale per primo: se arrivano insieme (riavvio) vince lui
        h[n++] = p;
        // (preso solo a processo vivo: con la maniglia aperta il PID e' ancora suo)
        const HANDLE principale = WaitForSingleObject(p, 0) != WAIT_TIMEOUT ? nullptr : valida(thread) ? thread : threadPrincipaleDi(pid);
        if (principale) h[n++] = principale;
        // scorciatoia d'emergenza su questo thread (WM_HOTKEY nella sua coda). Gia' presa: per esempio dal guardiano del
        // FluidWin di prima, in un riavvio, che finisce un attimo dopo; si riprova ogni 2 s per mezzo minuto
        bool tasto = RegisterHotKey(nullptr, TASTO_EMERGENZA, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12) != FALSE;
        int tentativi = 15;
        DWORD r;
        for (;;) {
            // dopo il primo mezzo minuto si continua a riprovare, ogni 30 s: la combinazione puo' liberarsi piu' tardi, e
            // prima da li' in poi la scorciatoia restava persa per tutta la sessione (R20261121-001054-S10)
            r = MsgWaitForMultipleObjects(n, h, FALSE, tasto ? INFINITE : tentativi > 0 ? 2000 : 30000, QS_HOTKEY);
            if (r < WAIT_OBJECT_0 + n) break;
            if (r == WAIT_FAILED) { r = WaitForMultipleObjects(n, h, FALSE, INFINITE); break; }   // (senza scorciatoia)
            if (r == WAIT_TIMEOUT) {
                if (tentativi > 0) tentativi--;
                tasto = RegisterHotKey(nullptr, TASTO_EMERGENZA, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12) != FALSE;
                continue;
            }
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                if (msg.message == WM_HOTKEY && msg.wParam == TASTO_EMERGENZA) uscitaEmergenza(pid, p);
        }
        if (tasto) UnregisterHotKey(nullptr, TASTO_EMERGENZA);
        // finito il thread principale ma non ancora il processo: di norma e' questione di un attimo. Dopo 5 s e' uno che
        // non sparira' (vedi threadPrincipaleDi) e Windows si rimette a posto lo stesso
        if (principale && r == WAIT_OBJECT_0 + n - 1) WaitForSingleObject(p, 5000);
        if (principale) CloseHandle(principale);
        riavvioVoluto = f && (r == WAIT_OBJECT_0 || WaitForSingleObject(f, 0) == WAIT_OBJECT_0);
    }
    if (propria) CloseHandle(propria);
    if (riavvioVoluto) ExitProcess(0);   // riavvio voluto: ci pensa il FluidWin nuovo
    // aggiornamento interrotto fra le due rinomine (crash, chiusura da Gestione attivita'): senza FluidWin.exe nessuno
    // lo potrebbe piu' avviare; il guardiano (che gira dalla stessa cartella) lo rimette (R20261116-000127-S1)
    aggiorna::recupera(aggiorna::dettagli::exeInUso());
    // Il mutex: se lo ha gia' un FluidWin nuovo (partito appena finito questo), quello ha gia' fatto il suo ripristino
    // all'avvio e sta lavorando: rimettere in vista la barra e le finestre adesso lo disferebbe. Nessuno lo ha (o lo ha
    // lasciato un FluidWin caduto): si ripristina tenendolo, e il FluidWin nuovo aspetta
    // Chi tiene il mutex senza il segnale "pronto" (NOME_PRONTO, creato subito dopo il ripristino iniziale e prima di
    // toccare barra e dock) e' un FluidWin nuovo ancora nel suo ripristino: si aspetta che finisca invece di rinunciare
    // dopo 10 s, perche' se resta appeso dentro un'app le finestre successive resterebbero trasparenti senza nessuno a
    // rimetterle (R20261121-115445-S1). Prima il segno era la finestra dei messaggi, che nasce dopo il dock: scaduta
    // l'attesa il guardiano poteva disfare la barra appena nascosta (R20261121-122837-S1). Si ripristina solo tenendo il
    // mutex (preso, o lasciato da un FluidWin caduto): prima dopo un minuto si ripristinava comunque, e se il FluidWin
    // nuovo finiva proprio allora il suo ripristino la barra tornava in vista sopra il dock (R20261121-140048-S1). Il
    // ripristino iniziale non puo' restare appeso dentro un'app: anche lui ha il limite di 3 s per finestra (wWinMain).
    // Resta un tetto di 5 minuti per un FluidWin nuovo fermo prima del "pronto" fuori dalle finestre (registro su un
    // disco bloccato, chiamate di sistema appese: R20261121-141020-S2): a quel punto e' appeso davvero e Windows va
    // rimesso a posto comunque
    if (istanza) {
        for (int ms = 0; ms < 300000; ms += 500) {
            const DWORD r = WaitForSingleObject(istanza, 500);
            if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED) { spegniPronto(); break; }
            if (r == WAIT_FAILED || prontoAltrui()) ExitProcess(0);
        }
    }
    ripristinaTutte(true);   // (i banner di Windows restano spenti finche' l'opzione e' accesa: vedi banner.h)
    // (un thread di ripristino rimasto appeso dentro un'altra app non deve tenere vivo il guardiano: ExitProcess lo
    // chiude senza aspettarlo; il ritorno normale passerebbe dai distruttori statici con quel thread ancora attivo)
    ExitProcess(0);
    return 0;
}

static HANDLE gFermaGuardiano = nullptr;   // l'evento qui sopra (ereditabile, senza nome)
static HANDLE gIoPerGuardiano = nullptr;   // questo processo, ereditabile, solo SYNCHRONIZE
static HANDLE gThreadPerGuardiano = nullptr;   // il thread principale, idem

// Avvia FluidWin.exe <argomento> <pid> <processo> <evento> <thread> lasciandogli ereditare solo quelle tre maniglie
static bool avviaConManiglie(const wchar_t* argomento, DWORD pid, HANDLE proc, HANDLE ferma, HANDLE thread, PROCESS_INFORMATION& pi) {
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    // sulla riga di comando solo le maniglie che il figlio eredita davvero (0 le altre): un valore non ereditato nel
    // figlio non e' quell'oggetto, e potrebbe essere un altro (R20261113-120814-S1)
    HANDLE eredita[3]; DWORD quante = 0;
    if (proc) eredita[quante++] = proc;
    if (ferma) eredita[quante++] = ferma;
    if (thread) eredita[quante++] = thread;
    wchar_t cmd[MAX_PATH + 160];
    swprintf(cmd, MAX_PATH + 160, L"\"%ls\" %ls %lu %llu %llu %llu", exe, argomento, pid, (unsigned long long)(UINT_PTR)proc, (unsigned long long)(UINT_PTR)ferma, (unsigned long long)(UINT_PTR)thread);
    if (!quante) {   // nessuna maniglia: niente da ereditare, il guardiano usera' il PID
        STARTUPINFOW s{}; s.cb = sizeof(s);
        return CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &pi);
    }
    SIZE_T n = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &n);
    std::vector<char> spazio(n);
    auto lista = (LPPROC_THREAD_ATTRIBUTE_LIST)spazio.data();
    if (!InitializeProcThreadAttributeList(lista, 1, 0, &n)) return false;
    bool ok = UpdateProcThreadAttribute(lista, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, eredita, quante * sizeof(HANDLE), nullptr, nullptr);
    STARTUPINFOEXW si{}; si.StartupInfo.cb = sizeof(si); si.lpAttributeList = lista;
    ok = ok && CreateProcessW(nullptr, cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(lista);
    return ok;
}

// Il guardiano non e' figlio di FluidWin: "Termina albero processi" (e "Termina attivita'" sul gruppo FluidWin) di
// Gestione attivita' chiude il processo e i suoi figli, e con il guardiano chiuso insieme barra di Windows e finestre
// restavano com'erano fino al prossimo avvio (provato con taskkill /T). Lo avvia un processo intermedio
// (--lancia-guardiano) che finisce subito: il guardiano resta senza genitore vivo, fuori dall'albero. L'intermedio
// eredita le due maniglie e le passa al guardiano; esce con 1 se lo ha creato, 0 se non c'e' riuscito
// Esce col PID del guardiano (i PID sono multipli di 4: mai 0 ne' 1), cosi' FluidWin lo puo' tenere d'occhio (vedi
// controllaGuardiano); 0 se non l'ha creato
static int lanciaGuardiano(DWORD pid, HANDLE proc, HANDLE ferma, HANDLE thread) {   // il processo intermedio
    PROCESS_INFORMATION pi;
#ifdef FLUIDWIN_PROVE
    // (solo build di debug: FLUIDWIN_PROVA_GUARDIANO=lento, intermedio che ci mette 7 s; =nessuno, nessun guardiano)
    { wchar_t p[16] = L""; GetEnvironmentVariableW(L"FLUIDWIN_PROVA_GUARDIANO", p, 16);
      if (!wcscmp(p, L"lento")) Sleep(7000);
      if (!wcscmp(p, L"nessuno")) ExitProcess(0); }
#endif
    if (!avviaConManiglie(L"--guardiano", pid, proc, ferma, thread, pi)) ExitProcess(0);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    ExitProcess(pi.dwProcessId > 1 ? pi.dwProcessId : 1);
    return 0;
}

// il guardiano in vita (solo SYNCHRONIZE): se finisce mentre FluidWin lavora, se ne avvia un altro (controllaGuardiano)
static HANDLE gGuardiano = nullptr;
static HANDLE gIntermedio = nullptr;    // intermedio ancora in corso dopo 5 s: esito da leggere (vedi avviaGuardiano)
static bool gGuardianoManca = false;    // nessun guardiano accertato: controllaGuardiano riprova

// Esito dell'intermedio (`--lancia-guardiano`): 0 guardiano non creato; 1 creato, PID non detto (non si puo' tenere
// d'occhio); altrimenti il suo PID, aperto subito mentre aspetta FluidWin (non puo' essere gia' passato a un altro
// processo; se non si apre, il guardiano e' gia' finito). Codici di un intermedio caduto (eccezioni, bit alto acceso):
// esito incerto, non se ne avvia un altro
static void esitoIntermedio(DWORD esito) {
    gGuardianoManca = esito == 0;
    if (esito > 1 && esito < 0x80000000u) {
        gGuardiano = OpenProcess(SYNCHRONIZE, FALSE, esito);
        if (!gGuardiano) gGuardianoManca = true;
    }
}

// Ripiego: guardiano figlio diretto, come prima (meglio un guardiano nell'albero che nessuno). Anche quando un
// intermedio letto dopo (gIntermedio) dice 0. Non riuscito: il controllo riprova (prima un primo avvio non riuscito
// non si ritentava mai, R20261204-220029-S1)
static void guardianoFiglio() {
    logf("guardiano: processo intermedio non riuscito, avviato come figlio");
#ifdef FLUIDWIN_PROVE
    // (solo build di debug: con =nessuno fallisce anche il ripiego, la prima volta: primo avvio senza guardiano)
    static int provaRipiego = 0;
    { wchar_t p[16] = L""; GetEnvironmentVariableW(L"FLUIDWIN_PROVA_GUARDIANO", p, 16);
      if (!wcscmp(p, L"nessuno") && provaRipiego++ == 0) { gGuardianoManca = true; logf("guardiano: non avviato (prova)"); return; } }
#endif
    PROCESS_INFORMATION pi;
    gGuardianoManca = false;
    if (avviaConManiglie(L"--guardiano", GetCurrentProcessId(), gIoPerGuardiano, gFermaGuardiano, gThreadPerGuardiano, pi)) { CloseHandle(pi.hThread); gGuardiano = pi.hProcess; }
    else { gGuardianoManca = true; logf("guardiano: non avviato (%lu)", GetLastError()); }
}

static void avviaGuardiano(DWORD attesa = 5000) {   // attesa: quanto aspettare l'intermedio (0 alla rinascita: non si ferma il thread principale)
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};   // ereditabile
    // (una volta sola: un guardiano avviato di nuovo riceve le stesse maniglie, e il segnale di un riavvio voluto, che
    // resta acceso, li ferma tutti)
    if (!gFermaGuardiano) gFermaGuardiano = CreateEventW(&sa, TRUE, FALSE, nullptr);   // (manuale: resta acceso per tutti i guardiani)
    if (!gIoPerGuardiano && !DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &gIoPerGuardiano, SYNCHRONIZE, TRUE, 0)) gIoPerGuardiano = nullptr;
    // (sempre dal thread principale: avvio e controllaGuardiano)
    if (!gThreadPerGuardiano && !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &gThreadPerGuardiano, SYNCHRONIZE, TRUE, 0)) gThreadPerGuardiano = nullptr;
    if (!gFermaGuardiano || !gIoPerGuardiano) logf("guardiano: maniglie non create (%lu), ripiego sul PID", GetLastError());
    gGuardianoManca = false;
    PROCESS_INFORMATION pi;
    if (gFermaGuardiano && gIoPerGuardiano && avviaConManiglie(L"--lancia-guardiano", GetCurrentProcessId(), gIoPerGuardiano, gFermaGuardiano, gThreadPerGuardiano, pi)) {
        CloseHandle(pi.hThread);
        // Intermedio lento (oltre 5 s): il guardiano puo' ancora nascere. La sua maniglia resta (gIntermedio) e il
        // controllo ne legge l'esito quando finisce; intanto non se ne avvia un altro (due guardiani insieme
        // rimetterebbero a posto le stesse finestre; prima la maniglia si chiudeva e 10 s dopo ne partiva un secondo,
        // R20261204-220029-S2). Il segnale, ereditato, ferma comunque in un riavvio anche uno che parte in ritardo
        if (WaitForSingleObject(pi.hProcess, attesa) != WAIT_OBJECT_0) {
            gIntermedio = pi.hProcess;
            logf("guardiano: processo intermedio non concluso dopo %lu ms, se ne guarda l'esito dopo", attesa);
            return;
        }
        DWORD esito = 0;
        GetExitCodeProcess(pi.hProcess, &esito);
        CloseHandle(pi.hProcess);
        if (esito >= 1) {
            esitoIntermedio(esito);
            logf("guardiano avviato fuori dall'albero dei processi (pid %lu%s)", esito > 1 ? esito : 0, gGuardiano ? ", tenuto d'occhio" : "");
            return;
        }
        // (0: l'intermedio dice di non averlo creato: il ripiego qui sotto)
    }
    guardianoFiglio();
}

// Riavvio di FluidWin (la GPU e' stata persa: dock e genio non si possono piu' disegnare). Parte un FluidWin nuovo,
// che aspetta la fine di questo; questo si chiude normalmente, rimettendo tutto a posto. Il guardiano si ferma prima:
// altrimenti, finito questo, rimetterebbe in vista la barra di Windows proprio mentre il nuovo la nasconde
static bool gRiavvio = false;
static ULONGLONG gRiavvioDopo = 0;   // riavvio non riuscito: il prossimo tentativo non prima di questo momento
static void riavvia(const char* perche) {
    if (gRiavvio || GetTickCount64() < gRiavvioDopo) return;
    gRiavvio = true;
    logf("riavvio: %s", perche);
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    wchar_t cmd[MAX_PATH + 96]; swprintf(cmd, MAX_PATH + 96, L"\"%ls\" --dopo %lu%ls", exe, GetCurrentProcessId(), gLog ? L" --log" : L"");
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi;
    // non riuscito: si riprova fra 10 s (non a ogni fotogramma). Prima gRiavvio restava acceso e FluidWin rimaneva per
    // sempre senza dock ne' genio anche quando la causa passava (R20261121-001054-S11)
    if (!CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        logf("riavvio non riuscito (%lu), si riprova fra 10 s", GetLastError());
        gRiavvio = false; gRiavvioDopo = GetTickCount64() + 10000;
        return;
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    // (il segnale ai guardiani parte alla fine dell'uscita, a Windows rimesso a posto: vedi wWinMain)
    PostQuitMessage(0);
}

// Guardiano finito mentre FluidWin lavora (ucciso da Gestione attivita', da un antivirus...): senza, un FluidWin
// terminato di colpo dopo restava senza nessuno che rimettesse a posto barra, finestre e Snap (stress test della 1.5.0:
// guardiano ucciso, 0 guardiani dopo 15 s). Se ne avvia un altro, al massimo uno ogni 10 s. Non in un riavvio voluto
// (il guardiano finisce apposta, col segnale) ne' mentre Windows si spegne o chiude la sessione (li chiude tutti)
static void controllaGuardiano() {
    if (gRiavvio || GetSystemMetrics(SM_SHUTTINGDOWN)) return;
    if (gIntermedio) {   // intermedio lento: finche' non finisce, nessun guardiano nuovo
        if (WaitForSingleObject(gIntermedio, 0) != WAIT_OBJECT_0) return;
        DWORD esito = 0; GetExitCodeProcess(gIntermedio, &esito);
        CloseHandle(gIntermedio); gIntermedio = nullptr;
        esitoIntermedio(esito);
        logf("guardiano: l'intermedio lento ha finito (codice %lu)%s", esito, gGuardiano ? ", guardiano tenuto d'occhio" : (gGuardianoManca ? ", guardiano assente" : ""));
        if (esito == 0) guardianoFiglio();   // (non l'ha creato: il ripiego subito, come nell'avvio)
    }
    if (gGuardiano) {
        if (WaitForSingleObject(gGuardiano, 0) != WAIT_OBJECT_0) return;
        DWORD codice = 0; GetExitCodeProcess(gGuardiano, &codice);
        CloseHandle(gGuardiano); gGuardiano = nullptr;
        logf("guardiano finito (codice %lu) mentre FluidWin lavora: se ne avvia un altro", codice);
        gGuardianoManca = true;
    }
    if (!gGuardianoManca) return;
    static ULONGLONG prossimo = 0;
    const ULONGLONG t = GetTickCount64();
    if (t < prossimo) return;
    prossimo = t + 10000;
    avviaGuardiano(0);
    if (gGuardianoManca) logf("guardiano non rimesso: si riprova fra 10 s");
}

static LONG WINAPI suCrash(EXCEPTION_POINTERS*) { ripristinaTutte(); return EXCEPTION_CONTINUE_SEARCH; }

// ---------------------------------------------------------------------------------------------
// Un fotogramma: animazioni e dock

// L'overlay del genio ancora a schermo senza piu' animazioni (l'ultima annullata da un evento, fuori dal passo dei
// fotogrammi): serve un altro passo, che lo svuota e lo nasconde. Prima restava l'ultima foto ferma nell'overlay
// fino all'animazione successiva (R20261114-011820-S7)
static bool overlayDaSvuotare() { return gGenioOk && gGenio.visibile; }
static bool daDisegnare() { return !gAnim.empty() || !gGelatine.empty() || !gAperture.empty() || apertureComposteAttive() || chiusureAttive() || copertureAttive() || cambioDesktopAttivo() || overlayDaSvuotare() || (gDockOk && gDock.serveFotogramma()); }

// DwmFlush aspetta la prossima composizione solo se DWM ha qualcosa da comporre: con l'overlay nascosto e niente che
// cambia a schermo (il secondo finale della gelatina, fase 4, in cui la finestra resta pronta per una nuova presa) torna
// subito, e il ciclo girava a vuoto con un core al 100% (misurato: ~1 s di CPU a ogni trascinamento, qui e sul
// portatile di un amico). Tornato in meno di 1 ms, si aspetta col timer il prossimo vblank previsto
static void aspettaComposizione() {
    static HANDLE timer = [] {
        HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        return t ? t : CreateWaitableTimerW(nullptr, FALSE, nullptr);   // Windows vecchio: timer normale
    }();
    static double ultimoVuoto = -1;
    // la scadenza e' il primo vblank dopo l'inizio della chiamata, calcolata prima: se DwmFlush ha davvero aspettato
    // una composizione, anche breve (iniziata mezzo millisecondo prima), la scadenza e' gia' passata e non si aspetta
    // il vblank dopo, che farebbe saltare un fotogramma (R20261205-194511-S1)
    const double t0 = ora();
    double scadenza = t0 + 1.0 / 60;
    DWM_TIMING_INFO ti{}; ti.cbSize = sizeof(ti);
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod) {
        const double periodo = ti.qpcRefreshPeriod / gFreq;
        double vb = ti.qpcVBlank / gFreq;
        while (vb <= t0) vb += periodo;
        scadenza = vb;
    }
    if (SUCCEEDED(DwmFlush()) && ora() - t0 > 0.001) return;
    const double attesa = std::min(scadenza - ora(), 0.05);
    if (attesa <= 0.0005) return;
    if (t0 - ultimoVuoto > 1.0) logf("fotogramma senza composizione: attesa a tempo (%.1f ms)", attesa * 1000);   // (una riga per gruppo)
    ultimoVuoto = t0;
    LARGE_INTEGER scad; scad.QuadPart = -(LONGLONG)(attesa * 1e7);
    if (timer && SetWaitableTimer(timer, &scad, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
    else Sleep((DWORD)(attesa * 1000) + 1);
}

// Lo schermo dove si anima adesso: la finestra della prima animazione (genio), altrimenti quella di una chiusura, di
// un'apertura o di una gelatina, altrimenti il dock, altrimenti il mouse. Prima chiusure, aperture e gelatine non
// contavano: una chiusura sul principale a 165 Hz mentre il mouse o il dock erano sul secondario a 75 Hz andava al
// ritmo del secondario (Codex R20261211-215626-S1)
static bool rettDiAltreAnimazioni(RECT& r) {
    for (const auto& c : gChiusure) if (c.t0 >= 0) { r = c.da; return true; }
    for (const auto& [h, a] : gApertureComposte) if (a.apparsa >= 0) { r = a.finestra; return true; }
    for (const auto& a : gAperture) if (IsWindow(a.hwnd) && GetWindowRect(a.hwnd, &r)) return true;
    for (const auto& g : gGelatine) if (IsWindow(g.hwnd) && GetWindowRect(g.hwnd, &r)) return true;
    return false;
}
static HMONITOR monitorDelRitmo() {
    // (col genio 'attuale' non si aggiorna e al ripristino restava vuoto: si guardano partenza e arrivo)
    if (!gAnim.empty()) {
        const Anim& a = gAnim.front();
        const HMONITOR md = MonitorFromRect(&a.da, MONITOR_DEFAULTTONEAREST), ma = MonitorFromRect(&a.a, MONITOR_DEFAULTTONEAREST);
        if (md == ma) return md;
        if (a.tipo == Tipo::Riduci || a.tipo == Tipo::Ripristina) {
            // Genio fra due schermi (finestra sul portatile, dock sul Philips): il ritmo e' quello dello schermo dove il
            // genio sta in quel momento. Prima l'unione dei due rettangoli dava spesso lo schermo lento, e il genio sul
            // portatile a 165 Hz faceva passi da 13 ms (prova sul PC dell'amico). La finestra e' il rettangolo piu'
            // grande (l'altro e' l'icona del dock); pGenio va da 0 (finestra) a 1 (icona)
            const auto area = [](const RECT& r) { return (double)(r.right - r.left) * (r.bottom - r.top); };
            const bool daFinestra = area(a.da) >= area(a.a);
            return (a.pGenio > 0.75) == daFinestra ? ma : md;
        }
        RECT u{}; UnionRect(&u, &a.da, &a.a); return MonitorFromRect(&u, MONITOR_DEFAULTTONEAREST);
    }
    { RECT r{}; if (rettDiAltreAnimazioni(r)) return MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST); }
    if (gDockOk && gDock.serveFotogramma() && gDock.monitorAttuale()) return gDock.monitorAttuale();
    POINT p{}; GetCursorPos(&p);
    return MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
}

// Misura dei fotogrammi delle animazioni di finestre (solo con --log): una riga per ogni secondo di animazione con
// intervalli fra un fotogramma e l'altro, lavoro del passo e attese, e lo schermo che da' il ritmo. Serve a capire
// dai registri di chi ha due schermi (e due schede) dove va il tempo quando la gelatina o il genio scattano
struct MisuraFotogrammi {
    double t0 = -1, ultimo = -1, sDt = 0, mDt = 0, sPasso = 0, mPasso = 0, sAtt = 0, mAtt = 0;
    int n = 0, lunghi = 0, saltati = 0;
    HMONITOR m = nullptr; double per = 0; bool lento = false;
    void scrivi(double adesso) {
        if (n > 1) logf("misura: %d fotogrammi in %.2f s, schermo %p a %.1f Hz (%s); intervallo medio %.1f max %.1f ms, lunghi %d, saltati %d; "
                        "passo medio %.1f max %.1f ms; attese medio %.1f max %.1f ms; genio %d gelatine %d aperture %d chiusure %d; su piu' schede insieme %u",
                        n, adesso - t0, (void*)m, per > 0 ? 1.0 / per : 0.0, lento ? "vblank suo" : "orologio DWM",
                        sDt / (n - 1) * 1000, mDt * 1000, lunghi, saltati, sPasso / n * 1000, mPasso * 1000, sAtt / n * 1000, mAtt * 1000,
                        (int)gAnim.size(), (int)gGelatine.size(), (int)gAperture.size(), chiusureAttive() ? 1 : 0, gGenio.suPiuSchede);
        gGenio.suPiuSchede = 0;
        *this = MisuraFotogrammi{};
    }
};
static MisuraFotogrammi gMisura;
// Le righe "misura:" contano solo i fotogrammi disegnati: il tempo fra uno e l'altro passa anche nei messaggi e negli
// eventi delle finestre (una PeekMessage li consegna tutti insieme) e nelle attese dei fotogrammi saltati. Solo con --log
struct MisuraCiclo {
    int giri = 0, maxEventi = 0; double sMsg = 0, mMsg = 0, sSalto = 0, mSalto = 0;
    void scrivi() {
        if (giri) logf("ciclo: %d giri; messaggi ed eventi %.1f ms in tutto, giro piu' lungo %.1f; eventi %d (%d spostamenti) per %.1f ms, il piu' lento %.2f, al massimo %d in un giro; attese dei saltati %.1f ms, la piu' lunga %.1f",
                       giri, sMsg * 1000, mMsg * 1000, gEvN, gEvPos, gEvSomma * 1000, gEvMax * 1000, maxEventi, sSalto * 1000, mSalto * 1000);
        *this = MisuraCiclo{}; gEvN = gEvPos = 0; gEvSomma = gEvMax = 0;
    }
};
static MisuraCiclo gCiclo;

// Prove (solo con --log). --prova-dock-fermo: il dock non si ridisegna mentre una finestra va o torna dal dock.
// --prova-tempi: lavoro della scheda video e attese, a fine animazione (vedi genio::Motore::misuraTempi)
static bool gProvaDockFermo = false;
static struct { int n = 0; double somma = 0, massimo = 0; } gTempiDock;
static void unFotogramma() {
    gBattito = GetTickCount64();
    const double tInizio = ora();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    const bool animazioni = !gAnim.empty() || !gGelatine.empty() || !gAperture.empty() || apertureComposteAttive() || chiusureAttive() || copertureAttive() || cambioDesktopAttivo() || overlayDaSvuotare();
    // Schermo piu' lento dell'orologio di DWM (75 Hz col principale a 165 Hz): il ritmo lo da' il vblank di quello
    // schermo e si presenta senza aspettare DWM. Prima si disegnava a 165 fotogrammi al secondo anche li', e l'istante
    // di ogni fotogramma era quello del principale: movimento a strappi irregolari (audit sul doppio schermo, P1)
    const HMONITOR mr = monitorDelRitmo();
    double perLento = 0;
    // Anche uno schermo piu' veloce del principale (144 Hz col principale a 60) vuole il suo: vedi ritmo::ritmoProprio
    const bool suo = ritmo::ritmoProprio(mr, &perLento) || ((genio::provaPresent == 4 || genio::provaPresent == 5) && perLento > 0 && mr != MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
    const bool lento = suo && ritmo::aspettaVBlank(mr);
    static bool lentoPrima = false;
    if (lento != lentoPrima) { lentoPrima = lento; logf("ritmo: %s", lento ? "schermo con un ritmo suo, si aspetta il suo vblank" : "orologio di DWM"); if (lento) logf("ritmo: schermo a %.1f Hz, DWM a %.1f Hz", 1.0 / perLento, ritmo::periodoDwm() > 0 ? 1.0 / ritmo::periodoDwm() : 0.0); }
    gGenio.intervallo = lento ? 0 : 1; gGenio.ritmoSu = mr;
    if ((gDockOk && gDock.serveFotogramma()) || gAffAnteprima.inMoto) gGenio.disturboFino = ora() + 0.1;
    // istante del fotogramma: con lo schermo lento il suo prossimo vblank (appena passato quello atteso)
    double t = lento ? ora() + perLento : tempoProssimoFotogramma();
    // Lo stesso istante di quello appena disegnato (il ciclo e' tornato qui prima del vblank, perche' il Present(1) del
    // genio non aveva aspettato): quel fotogramma si salta, senza disegnare ne' presentare, e si aspetta solo il vblank,
    // dopo il quale l'istante e' quello nuovo. Prima si disegnava due volte lo stesso istante (P8 dell'audit, il genio
    // esitava); la prima correzione aspettava la composizione e poi disegnava e presentava, e il Present(1) poteva
    // aspettare ancora: passi da 12 ms sul portatile a 165 Hz dell'amico. (Idea della prova sul suo PC.) Solo con
    // animazioni di finestre: col solo dock il salto costava un fotogramma su cinque (portatile a 165 Hz: 132 fps invece
    // di 165, prova 3 dell'amico), e li' un istante ripetuto non si vede (il dock segue il mouse, non una curva nel tempo)
    static double ultimoT = -1;
    if (!lento && animazioni && t <= ultimoT + 0.0005) {
        const double ta = ora();
        aspettaComposizione();
        if (gLog && gMisura.n) { gMisura.saltati++; gCiclo.sSalto += ora() - ta; gCiclo.mSalto = std::max(gCiclo.mSalto, ora() - ta); }
        return;
    }
    ultimoT = t;
    const double tPasso = ora();
    gestisciMossa();
    if (animazioni) passo(t);
    const double tDopoPasso = ora();
    // il ritmo lo da' una sola attesa del vblank per fotogramma: lo schermo lento (gia' fatta), il genio se e' a
    // schermo, altrimenti il dock, altrimenti DwmFlush
    bool atteso = lento || (gGenio.visibile && !gGenio.perso);
    const bool dockFermo = gProvaDockFermo && atteso && std::any_of(gAnim.begin(), gAnim.end(), [](const Anim& a) { return a.genio; });
    if (gDockOk && !dockFermo && gDock.serveFotogramma()) {
        const double t0 = ora();
        gDock.disegna(t, !atteso); atteso = true;
        if (gGenio.misuraTempi && gGenio.visibile) { gTempiDock.n++; gTempiDock.somma += ora() - t0; gTempiDock.massimo = std::max(gTempiDock.massimo, ora() - t0); }
    }
    if (gTempiDock.n && !gGenio.visibile) {
        logf("tempi: dock ridisegnato %d volte durante l'animazione, media %.1f max %.1f ms", gTempiDock.n, gTempiDock.somma / gTempiDock.n * 1000, gTempiDock.massimo * 1000);
        gTempiDock = {};
    }
    if (!atteso) aspettaComposizione();
    if (gLog) {
        MisuraFotogrammi& mi = gMisura;
        if (!animazioni) { if (mi.n) mi.scrivi(tInizio); }
        else {
            if (mi.n == 0) { mi.t0 = tInizio; mi.m = mr; mi.lento = lento; mi.per = ritmo::periodo(mr); }
            else {
                const double dt = tInizio - mi.ultimo, rif = mi.per > 0 ? mi.per : ritmo::periodoDwm();
                mi.sDt += dt; mi.mDt = std::max(mi.mDt, dt);
                if (rif > 0 && dt > rif * 1.5) mi.lunghi++;
            }
            const double lavoro = tDopoPasso - tPasso, attese = (tPasso - tInizio) + (ora() - tDopoPasso);
            mi.sPasso += lavoro; mi.mPasso = std::max(mi.mPasso, lavoro);
            mi.sAtt += attese; mi.mAtt = std::max(mi.mAtt, attese);
            mi.ultimo = tInizio; mi.n++;
            if (mr != mi.m || lento != mi.lento || tInizio - mi.t0 >= 1.0) { mi.scrivi(ora()); gCiclo.scrivi(); }
        }
    }
    if (!daDisegnare()) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    // GPU persa (driver aggiornato o riavviato): dock e genio non si disegnano piu', FluidWin si riavvia
    if ((gGenioOk && gGenio.perso) || (gDockOk && gDock.perso)) riavvia("la GPU e' stata persa");
}

// ---------------------------------------------------------------------------------------------

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OleInitialize(nullptr);   // COM a thread singolo + trascinamento OLE (file sul cestino del dock, pila dei Download)   // icone e collegamenti del dock passano dalla shell
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); gFreq = (double)f.QuadPart;

    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool riavviato = false, vuoleLog = false;
    bool provaGpu = false, provaDockFermo = false, provaTempi = false, provaGelUno = false;
    bool gpuSchermo = false;
    HANDLE prima = nullptr;   // il FluidWin di prima in un riavvio (--dopo): finche' vive il suo "pronto" non conta
    std::wstring versioneFinta;   // --versione-finta x.y.z (solo con --log): per provare l'avviso degli aggiornamenti
    for (int i = 1; argv && i < argc; i++) {
        // --guardiano / --lancia-guardiano <pid> <processo> <evento> <thread> (maniglie ereditate: vedi guardiano)
        const bool g = !wcscmp(argv[i], L"--guardiano"), lg = !wcscmp(argv[i], L"--lancia-guardiano");
        if ((g || lg) && i + 1 < argc) {
            const DWORD pid = wcstoul(argv[i + 1], nullptr, 10);
            const HANDLE proc = i + 2 < argc ? (HANDLE)(UINT_PTR)wcstoull(argv[i + 2], nullptr, 10) : nullptr;
            const HANDLE ferma = i + 3 < argc ? (HANDLE)(UINT_PTR)wcstoull(argv[i + 3], nullptr, 10) : nullptr;
            const HANDLE thread = i + 4 < argc ? (HANDLE)(UINT_PTR)wcstoull(argv[i + 4], nullptr, 10) : nullptr;
            LocalFree(argv);
            if (prima) CloseHandle(prima);   // (solo con --dopo prima di --guardiano, che FluidWin non scrive mai)
            return g ? guardiano(pid, proc, ferma, thread) : lanciaGuardiano(pid, proc, ferma, thread);
        }
        // riavvio (vedi riavvia): prima si aspetta che il FluidWin di prima abbia finito di rimettere tutto a posto
        if (!wcscmp(argv[i], L"--dopo") && i + 1 < argc) {
            riavviato = true;
            if (!prima) prima = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(argv[i + 1], nullptr, 10));
            if (prima) WaitForSingleObject(prima, 15000);
        }
        if (!wcscmp(argv[i], L"--log")) vuoleLog = true;
        else if (!wcscmp(argv[i], L"--prova-permessi")) richiestaProva = vuoleLog;   // (solo dopo --log)
        if (!wcscmp(argv[i], L"--prova-invii") && i + 1 < argc) invio::io().provaFermo = _wtoi(argv[i + 1]);   // (solo con --log: vedi invio.h)
        if (!wcscmp(argv[i], L"--versione-finta") && i + 1 < argc) versioneFinta = argv[i + 1];
        if (!wcscmp(argv[i], L"--prova-gpu")) provaGpu = true;   // (solo con --log: vedi dock::Motore::provaGpu)
        if (!wcscmp(argv[i], L"--prova-invii-ms") && i + 1 < argc) invio::io().provaFermoMs = wcstoul(argv[i + 1], nullptr, 10);
        if (!wcscmp(argv[i], L"--prova-dock-fermo")) provaDockFermo = true;
        if (!wcscmp(argv[i], L"--prova-tempi")) provaTempi = true;
        if (!wcscmp(argv[i], L"--prova-gelatina-uno")) provaGelUno = true;
        if (!wcscmp(argv[i], L"--prova-carico-fermo")) genio::provaCaricoFermo = true;
        if (!wcscmp(argv[i], L"--prova-zoom-senza-foto")) gProvaZoomSenzaFoto = true;
        if (!wcscmp(argv[i], L"--prova-dock") && i + 1 < argc) gDock.rimediVetro = _wtoi(argv[i + 1]);   // (vedi dock::Motore::finestraInVolo)
        if (!wcscmp(argv[i], L"--prova-scheda")) genio::provaScheda = true;   // (solo con --log: vedi genio.h)
        if (!wcscmp(argv[i], L"--prova-superfici")) genio::provaSuperfici = true;   // (solo con --log: vedi genio.h)
        if (!wcscmp(argv[i], L"--gpu-predefinita")) gpu::predefinita = true;   // (la scheda che sceglie Windows, per confrontare: vedi gpu.h)
        if (!wcscmp(argv[i], L"--prova-present") && i + 1 < argc) genio::provaPresent = _wtoi(argv[i + 1]);   // (solo con --log: vedi genio.h)
        if (!wcscmp(argv[i], L"--genio-una-gpu")) gGenio.unaSola = true;   // (genio e gelatina su una scheda sola, per confrontare)
        if (!wcscmp(argv[i], L"--gpu-per-schermo")) gpuSchermo = true;   // (dock sulla scheda del suo schermo: vedi dock::Motore::gpuPerSchermo)
    }
    if (argv) LocalFree(argv);
    if (!vuoleLog) { gDock.rimediVetro = dock::Motore::RIMEDI; genio::provaPresent = 0; genio::provaSuperfici = genio::provaScheda = genio::provaCaricoFermo = gProvaZoomSenzaFoto = false; }
    gProvaGelUno = vuoleLog && provaGelUno;

    // Istanza unica. Il mutex lo tiene aperto anche il guardiano, che lo prende per ripristinare Windows quando questo
    // FluidWin finisce: esiste gia' ma nessuno lo possiede = un guardiano sta finendo (o ha finito) il suo ripristino,
    // si aspetta un poco che lo lasci. Prima il FluidWin nuovo poteva partire mentre il guardiano di quello vecchio
    // rimetteva in vista la barra e le finestre sopra di lui (R20261121-001054-S14)
    HANDLE mutex = CreateMutexW(nullptr, TRUE, NOME_ISTANZA);
    if (!mutex) return 0;
    // Un FluidWin acceso ha il segnale "pronto": allora si esce subito. Senza, il mutex lo tiene un guardiano che
    // ripristina (3 s per finestra appesa, in serie, senza un tetto sul numero) o un FluidWin ancora nel ripristino
    // iniziale: si aspetta, uscendo appena compare il segnale di un altro. Prima dopo 10 s, poi dopo 60 s si usciva, e
    // un ripristino lungo del guardiano faceva perdere un avvio voluto (R20261121-115445-S2 e conferma del giro 3).
    // Cinque minuti restano come limite per un FluidWin appeso nel suo ripristino
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Prima di tutto il mutex: se nessuno lo tiene, il segnale "pronto" e' di un FluidWin morto a meta' (vedi spegniPronto)
        const DWORD subito = WaitForSingleObject(mutex, 0);
        bool preso = subito == WAIT_OBJECT_0 || subito == WAIT_ABANDONED;
        // In un riavvio il segnale puo' essere ancora quello del FluidWin di prima che sta chiudendo: non conta finche'
        // quel processo vive. Prima valeva dopo 20 s fissi, e un FluidWin vecchio lento a chiudere (piu' di 35 s con
        // l'attesa di --dopo) faceva uscire quello nuovo: FluidWin restava chiuso (R20261121-140048-S7)
        auto primaViva = [&] { return prima && WaitForSingleObject(prima, 0) == WAIT_TIMEOUT; };
        for (int ms = 0; !preso && ms < 300000 && !(!primaViva() && prontoAltrui()); ms += 500) {
            const DWORD r = WaitForSingleObject(mutex, 500);
            if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED) { preso = true; break; }
            if (r == WAIT_FAILED) break;
        }
        if (!preso) { if (prima) CloseHandle(prima); return 0; }   // un altro FluidWin e' acceso davvero
    }
    spegniPronto();   // (da qui fino al ripristino iniziale fatto non si e' pronti)
    if (prima) CloseHandle(prima);
    // il registro si apre solo ora: una seconda copia avviata per sbaglio svuoterebbe quello della prima
    // (dopo un riavvio continua quello di prima)
    if (vuoleLog) { const std::wstring tmp = cartellaTemp(), p = tmp + L"fluidwin.log"; if (!tmp.empty()) gLog = _wfopen(p.c_str(), riavviato ? L"a" : L"w"); }
    if (riavviato) logf("FluidWin riavviato");

    // recupero da un'eventuale chiusura anomala precedente. Con il limite di 3 s per finestra, come nel guardiano: un
    // guardiano vecchio aspetta questo ripristino senza scadenza (vedi guardiano), quindi non deve poter restare appeso
    // dentro un'app bloccata (R20261121-140048-S1). Una finestra non ripristinata tiene i suoi segni per il prossimo giro
    ripristinaTutte(true);
    // da qui FluidWin cambia lo stato di Windows (barra, dock): un guardiano vecchio che aspetta non deve piu'
    // ripristinare, e una copia nuova deve uscire (vedi prontoAltrui). Resta aperto fino alla fine del processo
    static HANDLE pronto = CreateEventW(nullptr, TRUE, TRUE, NOME_PRONTO);
    if (pronto) SetEvent(pronto);   // (gia' esistente, se quello morto a meta' lo tiene aperto: allora e' spento)
    riprendiPrimoPiano();
    avviaGuardiano();
    SetUnhandledExceptionFilter(suCrash);
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);

    WNDCLASSW wc{}; wc.lpfnWndProc = procSenzaChiusura; wc.hInstance = inst; wc.lpszClassName = L"FluidWin.Overlay";
    RegisterClassW(&wc);
    gOverlay = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST |
                               WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                               wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    SetLayeredWindowAttributes(gOverlay, 0, 255, LWA_ALPHA);
    aggiornaOrigine();
    if (gLog) { gGenio.registro = [](const char* s) { logf("%s", s); }; gAffAnteprima.registro = gGenio.registro; }
    gGenioOk = gGenio.inizializza(inst);   // senza GPU disponibile resta l'animazione a molla
    if (gGenioOk) viva::proteggi(gGenio.contesto());   // la GPU del genio la usa anche la cattura del contenuto vivo
    logf("genio disponibile: %d", (int)gGenioOk);
    gDock.barraSalvata = salvaStatoBarra();   // prima che il dock nasconda la barra di Windows
    if (!gDock.barraSalvata) logf("stato della barra di Windows non salvato: resta com'e' (niente scomparsa)");
    gDock.riduci = riduciDalDock;
    gDock.salvaLato = [](int lato) {
        impostazioni::valori().dockLato = lato;
        impostazioni::scriviDword(L"DockLato", (DWORD)lato);
    };
    gDock.preparaChiusura = preparaChiusura;
    gDock.registro = [](const char* s) { logf("dock: %s", s); };
    // (col tasto del mouse giu': se Windows perde la fine del trascinamento il dock non resta nascosto)
    gDock.finestreInMoto = [] { return !gAnim.empty(); };
    gDock.finestraInMano = [] { return (gInSpostamento || gTrascinoApp) && ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000); };
    if (gLog) notch::Notch::registroScaffale = [](const char* fase, unsigned long esito) { logf("scaffale: %s [0x%lx]", fase, esito); };
    if (gLog) notch::Notch::registro = [](const char* s) { logf("%s", s); };
    cursori::registro = [](const char* s) { logf("%s", s); };
    cursori::pulisciAvanzi();   // installazioni di cursori interrotte: recupero (prima di leggere quale pacchetto e' scelto)
    impostazioni::carica();   // prima di tutto: la lingua dei testi (dock compreso)
    gRtlAvvio = testi::rtl();
    // testi senza traduzione nella lingua scelta: una riga per testo (solo con --log)
    if (gLog) testi::registro() = [](const wchar_t* en) { logf("testo senza traduzione: %ls", en); };
    gDock.altriSchermi = impostazioni::valori().dockSchermi;   // (spento: il dock nasce sul principale)
    gDock.impostaGiochi(impostazioni::valori().dockGiochi);
    gDock.impostaLato(impostazioni::valori().dockLato);   // (prima di inizializza: il dock nasce gia' sul suo lato)
    gProvaDockFermo = gLog && provaDockFermo; gGenio.misuraTempi = gLog && provaTempi;
    gDock.provaGpu = (gLog && provaGpu) ? 1 : gpuSchermo ? 2 : 0;
    gDockOk = gDock.inizializza(inst);
    if (!gDockOk) { gDock.chiudi(); ripristinaBarra(); }
    else { mostraBarreWindows(false); gDock.controllaFinestre(); }
    logf("dock disponibile: %d", (int)gDockOk);

    WNDCLASSW wm{}; wm.lpfnWndProc = procMessaggi; wm.hInstance = inst; wm.lpszClassName = L"FluidWin.Messaggi";
    RegisterClassW(&wm);
    gMessaggi = CreateWindowExW(0, wm.lpszClassName, L"FluidWin", 0, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    SetTimer(gMessaggi, 1, 500, nullptr);
    appunti::Cronologia::io().avvia(gMessaggi);   // cronologia degli appunti (solo in memoria)
    // Ctrl+Win+T: sempre in primo piano (se un altro programma la usa gia', resta a lui)
    if (!RegisterHotKey(gMessaggi, TASTO_PRIMO_PIANO, MOD_CONTROL | MOD_WIN | MOD_NOREPEAT, 'T'))
        logf("Ctrl+Win+T usata da un altro programma (errore %lu): niente sempre in primo piano", GetLastError());
    gBattito = GetTickCount64(); SetTimer(gMessaggi, 13, 250, nullptr);   // battito per l'hook della tastiera
    gDpiAvvio = dpiPrincipale();
    leggiMovimento();
    if (!gMovimento) logf("effetti di animazione di Windows spenti: niente movimenti delle finestre");
    logf("schermo principale: %d x %d, scala %u%%", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), gDpiAvvio * 100 / 96);

    gIcona = {};
    gIcona.cbSize = sizeof(gIcona); gIcona.hWnd = gMessaggi; gIcona.uID = 1;
    gIcona.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; gIcona.uCallbackMessage = WM_TRAY;
    gIcona.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    if (!gIcona.hIcon) gIcona.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy(gIcona.szTip, L"FluidWin");
    Shell_NotifyIconW(NIM_ADD, &gIcona);

    gGenio.scoperta = scopertaSulloSchermo;
    // gelatina e genio con gli angoli delle finestre: quelli della mod di Windhawk, se c'e', altrimenti quelli di Windows
    const int rw = raggio::windhawk(), ra = rw > 0 ? rw : RAGGIO_ANGOLI;
    gGenio.raggioAngoli = ra * GetDpiForSystem() / 96.0f;   // (riserva: ogni foto usa i DPI della sua finestra, raggioDi)
    gRaggioBase = ra;
    logf("raggio angoli %d (Windhawk %d)", ra, rw);

    // indicatore del volume, panoramica, ricerca, banner e impostazioni
    impostazioni::carica();
    gOsdOk = gOsd.inizializza();
    logf("indicatore del volume: %d (errore %lu), thread principale %lu", (int)gOsdOk, gOsdOk ? 0 : GetLastError(), GetCurrentThreadId());
    gPanoramica.idonea = finestraApp;
    gPanoramica.conRidotte = [] { return impostazioni::valori().ridotteAltTab; };
    gPanoramica.sorgenteIcona = [](HWND h) { return gDockOk ? gDock.iconaDiFinestra(h) : std::wstring(); };
    gPanoramica.leggiIcona = [](const std::wstring& s, std::vector<UINT>& px, int& w, int& hh) { return banner::iconaDa(s, px, w, hh); };   // (nel thread di lettura)
    gRicerca.elencoApp = []() { return gDockOk ? gDock.elencoApp() : std::vector<std::pair<std::wstring, std::wstring>>{}; };
    gRicerca.apriImpostazioni = [] { apriImpostazioni(false); };   // (dalla ricerca: crescono dal centro dello schermo)
    gRicerca.conOnda = []() { return gMovimento && impostazioni::valori().onda; };
    gRicerca.registro = [](const char* s) { logf("%s", s); };
    gDock.appRilette = [] { gRicerca.appNuove(gDock.elencoAppLetto()); };
    gBanner.isola = []() { return gDockOk ? gDock.rettIsolaSchermo() : vetro::areaPrincipale(true); };
    gBanner.silenzio = []() { return schermoInteroAttivo() || comodita::silenzio(); };   // anche con Non disturbare
    // le notifiche escono dal notch (se si vede; altrimenti il banner di vetro)
    gBanner.nelNotch = [](const notifiche::Notifica& n, const std::vector<UINT>& px, int w, int h) {
        return gDockOk && gDock.ilNotch().notifica(n.app, n.titolo, n.testo, px, w, h);
    };
    gDock.ilNotch().clicNotifica = []() { gBanner.apriAttuale(); };
    gDock.ilNotch().chiudiNotifica = []() { gBanner.togliAttuale(); };
    gDock.ilNotch().notificaFinita = []() { if (gLog) logf("notifica: il notch ha finito (stato %d)", gBanner.statoOra()); gBanner.notchFinito(); };
    gBanner.registro = [](const char* s) { if (gLog) logf("%s", s); };
    gBanner.notchOccupato = []() { return gDockOk && gDock.ilNotch().notificaInCorso(); };
    gBanner.exeApp = [](const std::wstring& a, const std::wstring& n) { return gDockOk ? gDock.exeDiApp(a, n) : std::wstring(); };
    gBanner.apriApp = [](const std::wstring& a, const std::wstring& n) {
        if (gDockOk) return gDock.apriAppNotifica(a, n);
        return !a.empty() && (INT_PTR)ShellExecuteW(nullptr, L"open", (L"shell:AppsFolder\\" + a).c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
    };
    gBanner.conteggi = [](const std::unordered_map<std::wstring, int>& c) { if (gDockOk) gDock.numeriNotificheNuovi(c); };
    giochiNoti();   // (nel registro: quanti giochi conosce)
    // batteria e cuffie Bluetooth: un avviso nel notch
    sensori::Sensori::io().avviso = [](const std::wstring& t, int s, int v, bool a) {
        logf("avviso: %ls", t.c_str());
        if (gDockOk) gDock.ilNotch().avviso(t, s, v, a);
    };
    gImpostazioni.cambiato = applicaImpostazioni;
    gImpostazioni.cursoreDockCambiato = applicaCursoriDock;
    gImpostazioni.copiaDiagnostica = copiaDiagnostica;
    gImpostazioni.registro = [](const char* s) { logf("%s", s); };
    // (senza rettangolo: dal menu del dock, crescono dal punto del clic)
    gDock.esci = [] { logf("esci dal menu del dock"); PostQuitMessage(0); };
    gImpostazioni.esci = [] { logf("esci dalle impostazioni"); PostQuitMessage(0); };
    gDock.impostazioni = [](const RECT* da) { gImpostazioni.apri(da, da == nullptr); };
    gDock.mostraPaginaImpostazioni = [](HWND h, LONG larghezza, LONG altezza) { gImpostazioni.apri(nullptr, false, h, larghezza, altezza); };
    gDock.adattaPaginaImpostazioni = [] { gImpostazioni.adattaAlDock(); };
    gDock.dipingiImpostazioni = [](ID2D1RenderTarget* rt, ID2D1SolidColorBrush* pen, bool scuro) {
        gImpostazioni.dipingiNelDock(rt,pen,scuro);
    };
    gDock.ingressoImpostazioni = [] { return gImpostazioni.ingressoDock(); };
    gImpostazioni.aggiornaDock = [] { gDock.aggiornaPaginaImpostazioni(); };
    gDock.staccaPaginaImpostazioni = [] { gImpostazioni.staccaDalDock(); };
    gImpostazioni.ritornoIntegrato = [] { gDock.tornaAiComandi(); };
    gImpostazioni.tornaAlCentro = [] { if (gDockOk) gDock.riapriControllo(); };
    gImpostazioni.dockSu = [](bool b) { if (gDockOk) gDock.tieniSu(b); };
    gImpostazioni.iconaCentro = [] { return gDockOk ? gDock.rettIsolaSchermo() : RECT{}; };
    gImpostazioni.elencoNascoste = [] { return gDockOk ? gDock.elencoNascoste() : std::vector<std::pair<std::wstring, std::wstring>>{}; };
    gImpostazioni.mostraNascosta = [](const std::wstring& c) { if (gDockOk) gDock.mostraAppNascosta(c); };
    affianca::registro() = [](const char* s) { logf("%s", s); };   // (prima di applicaImpostazioni, che spegne lo Snap)
    gAffRiquadro.scelto = [](HWND h, const RECT& z, HMONITOR m, const std::vector<RECT>& resto) {
        logf("affianca %p: casella dal riquadro dei layout", h);
        affiancaInRett(h, false, z, "riquadro dei layout"); proponiResto(h, resto, m);
    };
    gProposte.registro = [](const char* s) { logf("%s", s); };
    gProposte.scelta = propostaScelta;
    gProposte.chiuse = smettiProposte;
    gProposte.valida = disposizioneValida;
    // ultima foto delle finestre ridotte, per le anteprime del dock e le proposte (issue #79)
    anteprime::fotoRidotta() = [](HWND h, int lato, std::vector<UINT>& px, int& w, int& a) {
        const auto f = gFoto.find(h);
        return gGenioOk && f != gFoto.end() && gGenio.leggiPiccola(f->second, lato, px, w, a);
    };
    applicaImpostazioni();
    // banner di FluidWin spenti: quelli di Windows tornano com'erano anche se l'ultima chiusura e' stata brusca
    // (FluidWin e guardiano chiusi insieme, per esempio togliendo la corrente)
    if (!impostazioni::valori().banner) if (const int restano = banner::ripristinaBannerWindows()) logf("banner di Windows: %s %d", restano < 0 ? "chiave delle copie non apribile, niente ripristinato" : "copie non ripristinate (restano):", restano);   // opzione spenta: banner di Windows come prima
    SetTimer(gMessaggi, 7, 60, nullptr);   // angolo della panoramica
    // aggiornamenti: via il FluidWin.exe di prima (se si viene da un aggiornamento), controllo tra 15 s (non rallenta
    // l'avvio; con l'opzione spenta non si va in rete)
    aggiorna::dettagli::registro() = [](const char* s) { logf("%s", s); };
    aggiorna::pulisci();
    gAggProva = gLog && !versioneFinta.empty();
    gAggVersione = gAggProva ? versioneFinta : impostazioni::Finestra::versione();   // (letta adesso, prima di ogni aggiornamento)
    gAggAvviso.scarica = scaricaAggiornamento;
    gAggAvviso.riavvia = [] { SetTimer(gMessaggi, 23, 260, nullptr); };   // (l'avviso esce animato, poi il riavvio)
    SetTimer(gMessaggi, TIMER_RICHIESTA, 1500, nullptr);   // (una richiesta gia' in attesa prima di FluidWin; senza, si spegne da solo)
    SetTimer(gMessaggi, 21, 15000, nullptr);

    if (gDockOk) {
        gLauncherTasto = !schermoInteroAttivo();
        CloseHandle(CreateThread(nullptr, 0, threadTasti, nullptr, 0, &gThreadTasti));
    }
    if (!gLog) invio::io().provaFermo = 0;
    if (!invio::avvia()) logf("thread degli invii non partito");
    gThreadMouseH = CreateThread(nullptr, 0, threadMouse, nullptr, 0, &gThreadMouse);   // tasto destro (menu di FluidWin)

    // finestre gia' aperte; quelle gia' ridotte a icona (prima dell'avvio, o rimesse a posto da ripristinaTutte)
    // si preparano subito come le nostre: anche il loro primo ripristino sara' col genio
    EnumWindows([](HWND h, LPARAM) -> BOOL {
        if (!IsWindowVisible(h)) return TRUE;
        traccia(h);
        if (IsIconic(h)) adotta(h);
        return TRUE;
    }, 0);

    const DWORD fl = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    HWINEVENTHOOK hooks[] = {
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, suEvento, 0, 0, fl),
        SetWinEventHook(EVENT_SYSTEM_CAPTURESTART, EVENT_SYSTEM_CAPTUREEND, nullptr, suEvento, 0, 0, fl),
        SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, suEvento, 0, 0, fl),
        SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, suEvento, 0, 0, fl),
        // CREATE: comparsa nativa spenta in tempo; HIDE: chiusure animate
        SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, nullptr, suEvento, 0, 0, fl),
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, suEvento, 0, 0, fl),
        SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, suEvento, 0, 0, fl),   // aperture e chiusure delle app di Windows
    };

    // i menu e la panoramica hanno un loro ciclo dei messaggi: mentre sono aperti fanno avanzare loro le animazioni
    menu::animazioniInCorso = daDisegnare;
    menu::passoAnimazioni = unFotogramma;
    dock::animazioniDialogo = daDisegnare;   // (dialoghi dei giochi: stesso schema)
    dock::passoDialogo = unFotogramma;
    if (gLog) menu::registro = [](const char* s) { logf("%s", s); };
    if (gLog) ritmo::registro = [](const char* s) { logf("%s", s); };
    ritmo::rileggi();   // (schermi, frequenze e schede: una riga per schermo nel registro)
    // la scheda su cui disegna FluidWin (con due schede, uno schermo collegato all'altra riceve copie: audit, P3 e P11)
    if (gLog && gpu::condivisa().dev) {
        IDXGIDevice* dd = nullptr; IDXGIAdapter* ad = nullptr; DXGI_ADAPTER_DESC ds{};
        if (SUCCEEDED(gpu::condivisa().dev->QueryInterface(IID_PPV_ARGS(&dd))) && SUCCEEDED(dd->GetAdapter(&ad)) && SUCCEEDED(ad->GetDesc(&ds)))
            logf("ritmo: FluidWin disegna con %ls%s", ds.Description, gpu::predefinita ? " (predefinita, --gpu-predefinita)" : "");
        if (ad) ad->Release();
        if (dd) dd->Release();
    }
    menu::fasciaDock = [](HMONITOR m) { return gDockOk ? gDock.fasciaSu(m) : RECT{}; };   // (i menu lunghi restano fuori dal dock, su ogni lato)

    // ciclo principale: messaggi quando non c'e' niente da animare, un passo per fotogramma del compositore quando si anima
    MSG msg;
    bool attivo = true;
    while (attivo) {
        if (!daDisegnare()) {
            gestisciMossa();   // (gelatina tolta nel frattempo, per esempio in pausa)
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
            TranslateMessage(&msg); DispatchMessageW(&msg);
            gBattito = GetTickCount64();   // (vivo: ha appena finito un messaggio, vedi uiViva)
        }
        // durante le animazioni al massimo 3 ms di eventi per fotogramma: una raffica di eventi
        // (per esempio al ripristino di una finestra) non deve ritardare il disegno
        const double inizioEventi = ora();
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { attivo = false; break; }
            const double tm = ora();
            TranslateMessage(&msg); DispatchMessageW(&msg);
            gBattito = GetTickCount64();
            if (gLog && ora() - tm > 0.015) {
                wchar_t k[64] = L""; if (msg.hwnd) GetClassNameW(msg.hwnd, k, 64);
                logf("messaggio lento 0x%x (%ls, %llu): %.1f ms", msg.message, k, (unsigned long long)msg.wParam, (ora() - tm) * 1000);
            }
            if (daDisegnare() && ora() - inizioEventi > 0.003) break;
        }
        if (gLog && gMisura.n) {
            const double d = ora() - inizioEventi;
            gCiclo.giri++; gCiclo.sMsg += d; gCiclo.mMsg = std::max(gCiclo.mMsg, d); gCiclo.maxEventi = std::max(gCiclo.maxEventi, gEvGiro);
        }
        gEvGiro = 0;
        if (attivo && daDisegnare()) unFotogramma();
    }

    for (auto h : hooks) if (h) UnhookWinEvent(h);
    if (gThreadTasti) PostThreadMessageW(gThreadTasti, WM_QUIT, 0, 0);
    if (gThreadMouse) PostThreadMessageW(gThreadMouse, WM_QUIT, 0, 0);
    // (rimanda i clic trattenuti e toglie il gancio prima che il processo finisca: al massimo mezzo secondo)
    if (gThreadMouseH) { WaitForSingleObject(gThreadMouseH, 500); CloseHandle(gThreadMouseH); gThreadMouseH = nullptr; }
    invio::svuota(300);
    impostaPausa(true);
    condividi::ferma();   // annulla la preparazione dei file senza aspettare prima di ripristinare Windows
    cursori::togli();   // di nuovo i cursori di Windows
    if (gDockOk) gDock.chiudi();
    gBanner.chiudiLettore();
    togliPrimoPiano();
    appunti::Cronologia::io().ferma();
    if (gOsdOk) gOsd.chiudi();
    // finestre appena create che un thread sta rendendo trasparenti: si aspetta che finisca (poco: con un'app
    // bloccata il thread non cambia niente finche' non risponde), poi le rimette a posto ripristinaTutte
    // Lo stesso per quelli che tolgono il nostro stile layered (togliStile); poi smettono di riprovare e quelle rimaste
    // (app bloccate) le prende ripristinaTutte, che ne lascia il segno per il prossimo giro se ancora non rispondono
    for (int i = 0; i < 50 && (gNascondendo > 0 || gTogliendo > 0); i++) Sleep(10);
    gFineStile = true;
    ripristinaTutte();
    Shell_NotifyIconW(NIM_DELETE, &gIcona);
    for (int i = 0; i < 400 && (destro::comandi > 0 || pool::avvii > 0); i++) Sleep(10);   // (un comando del tasto destro o l'avvio di un'app non si tagliano a meta')
    // thread degli aggiornamenti: la richiesta in corso si interrompe e lo si aspetta (al massimo 5 s) prima di chiudere
    // il registro e i dati che usa. Se non finisce (rete appesa), il processo si chiude senza passare dai distruttori
    // statici con il thread ancora vivo: Windows e' gia' rimesso a posto (R20261116-000127-S2)
    aggiorna::ferma();
    if (!condividi::ferma(5000)) {
        logf("condividi: il provider non finisce, chiusura dopo il ripristino di Windows");
        lasciaIstanza(mutex);
        if (gRiavvio && gFermaGuardiano) SetEvent(gFermaGuardiano);   // (Windows gia' rimesso a posto)
        TerminateProcess(GetCurrentProcess(), 0);
    }
    // thread del widget (meteo, notizie, ricerca della citta') e delle jump list: stessa regola, i loro dati stanno in gDock
    if (!gDock.fermaWidget(3000)) {
        logf("widget o jump list: un thread non finisce, chiusura senza aspettarlo");
        lasciaIstanza(mutex);
        if (gRiavvio && gFermaGuardiano) SetEvent(gFermaGuardiano);   // (Windows gia' rimesso a posto)
        TerminateProcess(GetCurrentProcess(), 0);
    }
    // Wi-Fi, Bluetooth e luminosita': non tocca lo stato di Windows ne' i dati di gDock dopo ExitProcess, quindi se non
    // finisce in tempo si esce lo stesso (B-06)
    if (!gDock.fermaSistema(2000)) logf("sistema: il thread di Wi-Fi/Bluetooth/luminosita' non finisce, chiusura senza aspettarlo");
    if (gAggThread && WaitForSingleObject(gAggThread, 5000) != WAIT_OBJECT_0) {
        logf("aggiornamenti: il thread non finisce, chiusura senza aspettarlo");
        lasciaIstanza(mutex);
        if (gRiavvio && gFermaGuardiano) SetEvent(gFermaGuardiano);   // (Windows gia' rimesso a posto)
        TerminateProcess(GetCurrentProcess(), 0);
    }
    if (destro::vive > 0 || pool::avvii > 0) {   // (un clic destro fermo in Explorer o un avvio non finito: usano il registro e COM)
        logf("uscita: %d clic destri e %d avvii non finiti, chiusura senza aspettarli", destro::vive.load(), pool::avvii.load());
        lasciaIstanza(mutex);
        if (gRiavvio && gFermaGuardiano) SetEvent(gFermaGuardiano);   // (Windows gia' rimesso a posto)
        TerminateProcess(GetCurrentProcess(), 0);
    }
    if (gLog) fclose(gLog);
    gLog = nullptr;
    lasciaIstanza(mutex);
    // Riavvio: solo adesso, a Windows gia' rimesso a posto, i guardiani di questo FluidWin finiscono senza ripristinare.
    // Prima il segnale partiva subito: un FluidWin bloccato in chiusura restava senza guardiano (R20261121-001054-S2)
    if (gRiavvio && gFermaGuardiano) SetEvent(gFermaGuardiano);
    // Windows e' gia' rimesso a posto: si esce senza i distruttori statici, che potrebbero girare mentre un thread di
    // lavoro rimasto dentro un provider della shell (ricerca, icone) usa ancora quei dati (R20261121-002818-S6, S7)
    ExitProcess(0);
    return 0;
}
