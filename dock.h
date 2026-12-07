// Dock in stile macOS per Windows: vetro Liquid Glass o acrilico sotto, icone disegnate con Direct2D sopra
// (DirectComposition). Mostra le app aggiunte alla barra delle applicazioni e quelle aperte; ingrandimento "a lente"
// al passaggio del mouse, etichetta col nome, lineette sotto le app aperte, rimbalzo all'avvio. Puo' riservare lo
// spazio sul bordo come barra delle applicazioni (appbar), cosi' le finestre ingrandite non ci finiscono sotto.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <windowsx.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <appmodel.h>   // pacchetti delle app dello Store (aumidDalManifesto)
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <dwmapi.h>
#include "raggio.h"
#include "sistema.h"
#include "vetro.h"
#include "vetro_dock.h"
#include "superficie_dock.h"
#include "gpu.h"
#include "pool.h"
#include "altrui.h"
#include "widget.h"
#include "jumplist.h"
#include "anteprime.h"
#include "calendario.h"
#include "wifi.h"
#include "bluetooth.h"
#include "indice.h"
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <initializer_list>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <utility>
#include <unordered_set>
#include <deque>
#include <functional>
#include <memory>
#include <tlhelp32.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <knownfolders.h>
#include <powrprof.h>
#include "notifiche.h"
#include "menu.h"
#include "suggerimento.h"
#include "notch.h"
#include "comodita.h"
#include "mixer.h"
#include "pila.h"
#include "appunti.h"
#include "ai.h"
#include "widget_plugin.h"
#include <ole2.h>
#include <knownfolders.h>
#include "testi.h"

#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace dock {

static const UINT WM_APPBAR = WM_APP + 20;

// Spazio riservato al dock (impostazione): il dock si registra come "appbar", come la barra di Windows, e le finestre
// ingrandite si fermano sopra. Il suo HWND sta nel registro finche' la prenotazione c'e': se FluidWin termina in modo
// anomalo, il guardiano (o il prossimo avvio, con ripristinaTutte) la toglie, altrimenti resterebbe un vuoto in basso
static const wchar_t* const CHIAVE_APPBAR = L"Software\\FluidWin";
static void togliAppbarRimasta() {
    DWORD h = 0, n = sizeof(h);
    if (RegGetValueW(HKEY_CURRENT_USER, CHIAVE_APPBAR, L"Appbar", RRF_RT_REG_DWORD, nullptr, &h, &n) != ERROR_SUCCESS) return;
    APPBARDATA ab{}; ab.cbSize = sizeof(ab); ab.hWnd = (HWND)(ULONG_PTR)h;
    // solo se quell'HWND non c'e' piu' o e' ancora il dock: un numero riusato da un'altra finestra (magari la barra di
    // un altro programma) non va toccato
    wchar_t c[64] = L"";
    if (!IsWindow(ab.hWnd) || (GetClassNameW(ab.hWnd, c, 64) && !wcscmp(c, L"FluidWin.DockIcone"))) SHAppBarMessage(ABM_REMOVE, &ab);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CHIAVE_APPBAR, L"Appbar");
}
static const UINT_PTR TIMER_INVIO = 7;   // "icone nascoste": Invio poco dopo Win+B
static const UINT_PTR TIMER_BORDO = 8;   // dock nascosto: controlla se il mouse arriva sul bordo in basso
static const UINT_PTR TIMER_DOPO = 9;    // launcher o centro di controllo da aprire quando l'altro ha finito di chiudersi
static const UINT_PTR TIMER_CITTA = 10;  // (finestra del pannello) ricerca della citta' del meteo: attesa dopo l'ultimo tasto e risultati
static const UINT_PTR TIMER_FILE_L = 11; // (finestra del launcher) file e cartelle: la ricerca parte 0,2 s dopo l'ultimo tasto
static const UINT_PTR TIMER_SUGG_L = 15; // (finestra del launcher) suggerimento col nome intero dopo un passaggio fermo
static const UINT_PTR TIMER_DESKTOP = 12; // "Mostra il desktop" / "Ripristina le finestre": una finestra ogni 45 ms
static const UINT_PTR TIMER_ANTEPRIME = 13; // anteprime delle finestre: quando aprirle e chiuderle (ogni 80 ms, solo col mouse sul dock o aperte)
static const UINT_PTR TIMER_TESTA = 14;     // testa del dock (musica e timer): ridisegno a ~16 fotogrammi al secondo, solo mentre c'e'
static const wchar_t* const AVVIO_LAUNCHER = L"*launcher";   // la voce "App" del dock
static const wchar_t* const AVVIO_CONTROLLO = L"*controllo";   // l'ultima voce: il centro di controllo
static const wchar_t* const AVVIO_PILA = L"*pila";             // pila della cartella Download (prima del cestino)
static const wchar_t* const AVVIO_CESTINO = L"*cestino";       // cestino (prima del centro di controllo)
static const wchar_t* const AVVIO_AI = L"*ai";                 // monitor AI (tra cestino e centro di controllo)
static const wchar_t* const AVVIO_WPLUGIN_PREF = L"*wplugin:";
static bool eWPlugin(const std::wstring& a) { return a.rfind(AVVIO_WPLUGIN_PREF, 0) == 0; }
static std::wstring idWPlugin(const std::wstring& a) { return eWPlugin(a) ? a.substr(wcslen(AVVIO_WPLUGIN_PREF)) : std::wstring(); }
static bool eWidgetDock(const std::wstring& a) { return a == AVVIO_AI || eWPlugin(a); }
// voci di fondo, sempre in quest'ordine dopo le app aperte, con un separatore prima
static bool voceDiFondo(const std::wstring& a) { return a == AVVIO_PILA || a == AVVIO_CESTINO || a == AVVIO_AI || eWPlugin(a) || a == AVVIO_CONTROLLO; }

static std::wstring cartellaDownload() {
    PWSTR p = nullptr; std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p)) && p) r = p;
    CoTaskMemFree(p);
    return r;
}

struct Voce {
    std::wstring nome;
    std::wstring exe;          // percorso dell'eseguibile, minuscolo (per riconoscere le finestre)
    std::wstring aumid;        // AppUserModelID, se c'e'
    std::wstring avvio;        // cosa aprire al clic (collegamento .lnk o shell:AppsFolder\...)
    // app installate con Squirrel (Discord, Slack...): il collegamento apre "<cartella>\Update.exe --processStart X.exe"
    // o il lanciatore "<cartella>\X.exe", ma le finestre sono di "<cartella>\app-<versione>\X.exe". Qui "<cartella>\app-" e "\X.exe" (minuscoli), vuoti
    // per le altre app (vedi exeSquirrel)
    std::wstring sqPrima, sqDopo;
    // app di pacchetto (Teams...) fissata: "shell:AppsFolder\<AUMID>", per aprirla e per l'icona. Il collegamento
    // punta all'exe di una versione precisa (WindowsApps\<nome>_<versione>_...), che sparisce a ogni aggiornamento
    std::wstring pacchetto;
    // collegamento di Squirrel a una versione cancellata (vedi squirrelVersione): l'exe della versione di adesso, da
    // aprire e da cui prendere l'icona al posto del collegamento
    std::wstring ripiego;
    std::wstring argomenti;    // del collegamento: per riconoscere i doppi veri e per aprire il ripiego (R20261121-230321-S1, S3)
    // il collegamento indica come icona un file che non c'e' piu' (Chromium e Brave usano un .ico del profilo, che
    // sparisce cambiando o togliendo il profilo): la shell dava l'icona generica di Windows. L'icona si prende dall'exe
    bool iconaRotta = false;
    bool fissata = false;      // aggiunta alla barra
    ID2D1Bitmap1* icona = nullptr;
    std::vector<HWND> finestre;
    double rimbalzoT0 = -1;    // istante di inizio del rimbalzo (avvio), -1 = fermo
    double sobbalzoT0 = -1;    // piccolo sobbalzo (una finestra caduta nel dock la' sopra, 1.3.0), -1 = fermo
    double sobbalzoDopo = -1;  // ... chiesto: parte al prossimo fotogramma del dock, dopo questi secondi (-1 = niente)
    float sobbalzoAmp = 0;     // ... quanto (1 l'icona dell'app, meno le vicine)
    double scala = 1;          // 0..1: le icone nuove crescono, quelle delle app chiuse si restringono (niente scatti)
    bool uscente = false;      // app chiusa: si restringe e poi sparisce
    D2D1_RECT_F rett{};        // ultima posizione disegnata (coordinate della finestra delle icone)
    double dx = 0;             // scostamento orizzontale che torna a 0: l'icona scivola al suo posto nuovo (riordino)
};

static std::wstring minuscolo(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

// Il percorso con le maiuscole che ha sul disco (un FindFirstFileW per ogni parte, senza seguire i collegamenti come
// farebbe GetFinalPathNameByHandle). Serve per le app aperte da FluidWin: G-Helper (#39) mostra la sua finestra
// all'avvio solo se la cartella di lavoro e' uguale a quella del suo exe, maiuscole comprese, e i percorsi del dock e
// di "In background" sono in minuscolo. Solo dischi locali: su un'unita' di rete FindFirstFileW puo' aspettare secondi.
// Tutto o niente: una parte che non si trova (o con caratteri jolly) restituisce il percorso com'era, e cosi' un
// risultato che arriverebbe a MAX_PATH (un nome 8.3 si allunga nel suo nome vero: prima di questo controllo poteva
// diventare una cartella di lavoro inutilizzabile, R20261128-173928-S2). Davanti a un collegamento simbolico o una
// giunzione ci si ferma e il resto resta com'era: dietro puo' esserci una condivisione di rete (R20261128-173928-S1)
static std::wstring percorsoVero(const std::wstring& p) {
    if (p.size() < 4 || p.size() >= MAX_PATH || p[1] != L':' || p[2] != L'\\' || p.find_first_of(L"*?") != std::wstring::npos) return p;
    const wchar_t radice[4] = {(wchar_t)towupper(p[0]), L':', L'\\', 0};
    const UINT tipo = GetDriveTypeW(radice);
    if (tipo != DRIVE_FIXED && tipo != DRIVE_REMOVABLE && tipo != DRIVE_RAMDISK) return p;
    std::wstring r(radice, 2);
    for (size_t i = 3; i < p.size();) {
        size_t j = p.find(L'\\', i);
        if (j == std::wstring::npos) j = p.size();
        const std::wstring parte = p.substr(i, j - i);
        std::wstring cerca = r; cerca += L'\\'; cerca += parte;
        WIN32_FIND_DATAW fd;
        HANDLE h = parte.empty() || parte == L"." || parte == L".." ? INVALID_HANDLE_VALUE : FindFirstFileW(cerca.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return p;
        FindClose(h);
        r += L'\\'; r += fd.cFileName;
        if (r.size() >= MAX_PATH) return p;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && j < p.size()) {
            r += p.substr(j);
            return r.size() < MAX_PATH ? r : p;
        }
        i = j + 1;
    }
    return r;
}

// la cartella di un file ("C:\x.exe" -> "C:\", non "C:", che per Windows e' la cartella corrente di quel disco)
static std::wstring cartellaDi(const std::wstring& file) {
    const size_t k = file.find_last_of(L'\\');
    if (k == std::wstring::npos || file.rfind(L"shell:", 0) == 0) return L"";
    return file.substr(0, k == 2 && file[1] == L':' ? 3 : k);
}

// Collegamento di Squirrel: prima = "<cartella>\app-", dopo = "\x.exe". Due forme:
//  - "<cartella>\update.exe" con argomenti "--processStart X.exe" (installazioni piu' vecchie);
//  - "<cartella>\X.exe", un piccolo lanciatore accanto a update.exe che avvia app-<versione>\X.exe (Discord oggi; il
//    collegamento passa da una forma all'altra con gli aggiornamenti).
// exe e' gia' minuscolo. false se non e' un collegamento di Squirrel
static bool exeSquirrel(const std::wstring& exe, const std::wstring& argomenti, std::wstring& prima, std::wstring& dopo) {
    const size_t barra = exe.find_last_of(L'\\');
    if (barra == std::wstring::npos) return false;
    if (exe.compare(barra + 1, std::wstring::npos, L"update.exe")) {
        // lanciatore: c'e' update.exe nella stessa cartella
        if (GetFileAttributesW((exe.substr(0, barra + 1) + L"update.exe").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
        prima = exe.substr(0, barra + 1) + L"app-";
        dopo = exe.substr(barra);
        return true;
    }
    const std::wstring a = minuscolo(argomenti);
    size_t i = a.find(L"--processstart");
    if (i == std::wstring::npos) return false;
    i += 14;
    while (i < a.size() && (a[i] == L' ' || a[i] == L'=')) i++;
    std::wstring nome;
    if (i < a.size() && a[i] == L'"') { const size_t f = a.find(L'"', i + 1); nome = a.substr(i + 1, f == std::wstring::npos ? f : f - i - 1); }
    else nome = a.substr(i, a.find(L' ', i) == std::wstring::npos ? std::wstring::npos : a.find(L' ', i) - i);
    if (nome.empty() || nome.find_first_of(L"\\/") != std::wstring::npos) return false;
    prima = exe.substr(0, barra + 1) + L"app-";
    dopo = L"\\" + nome;
    return true;
}

// Collegamento di Squirrel che punta direttamente a una versione: "<cartella>\app-1.0.9187\discord.exe". Succede
// fissando l'app mentre e' aperta; al primo aggiornamento Squirrel cancella quella cartella e il collegamento resta
// senza destinazione (icona vuota, il clic non apre nulla, le finestre della versione nuova facevano un'icona a
// parte). exe e' gia' minuscolo. Se e' cosi': prima/dopo come exeSquirrel e in 'attuale' l'exe della versione
// installata adesso (la cartella app-* con la versione piu' alta che lo contiene, confrontata per numeri: prima la
// data di modifica, che puo' preferire una versione vecchia rimasta, R20261121-230321-S2); false altrimenti
// "1.0.9269" -> {1, 0, 9269}; 'suffisso' se dopo i numeri c'e' altro ("1.0.0-beta": versione preliminare, che a pari
// numeri vale meno della definitiva, R20261121-230855-S1)
static std::vector<unsigned long> numeriVersione(const wchar_t* s, bool& suffisso) {
    std::vector<unsigned long> n;
    while (*s) {
        if (!iswdigit(*s)) { if (*s != L'.') break; s++; continue; }
        wchar_t* fine = nullptr; n.push_back(wcstoul(s, &fine, 10)); s = fine;
    }
    suffisso = *s != 0;
    return n;
}
static bool squirrelVersione(const std::wstring& exe, std::wstring& prima, std::wstring& dopo, std::wstring& attuale) {
    const size_t barra = exe.find_last_of(L'\\');
    if (barra == std::wstring::npos || barra < 6) return false;
    const size_t cart = exe.find_last_of(L'\\', barra - 1);   // inizio di "\app-<versione>"
    if (cart == std::wstring::npos || exe.compare(cart + 1, 4, L"app-")) return false;
    const std::wstring base = exe.substr(0, cart + 1);
    if (GetFileAttributesW((base + L"update.exe").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    prima = base + L"app-"; dopo = exe.substr(barra);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((base + L"app-*").c_str(), &fd);
    std::vector<unsigned long> vMax; bool sMax = false;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            bool suff = false;
            const std::vector<unsigned long> ver = numeriVersione(fd.cFileName + 4, suff);   // (dopo "app-")
            if (ver.empty()) continue;
            std::wstring c = base; c += fd.cFileName; c += dopo; c = minuscolo(c);
            const bool meglio = attuale.empty() || ver > vMax || (ver == vMax && sMax && !suff);
            if (meglio && GetFileAttributesW(c.c_str()) != INVALID_FILE_ATTRIBUTES) { vMax = ver; sMax = suff; attuale = c; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return true;
}

// Le app fissate alla barra di Windows, nel suo ordine. La lista vera e' in HKCU\...\Explorer\Taskband, valore
// Favorites: una sequenza di {1 byte, lunghezza a 4 byte, PIDL}, chiusa da 0xFF (misurato su Windows 11 25H2,
// FavoritesVersion 3). Ogni PIDL si fa leggere alla shell: un collegamento della cartella User Pinned\TaskBar
// (percorso) oppure un'app di pacchetto (il suo AUMID). Le app di pacchetto fissate (WhatsApp, Store, Outlook...)
// stanno solo qui, senza collegamento: prima il dock leggeva solo la cartella e non le mostrava. Sola lettura.
// false se il valore manca o ha una forma diversa (allora vale solo la cartella, come prima)
struct FissataWindows { std::wstring lnk, aumid, nome; };
static bool fissateWindows(std::vector<FissataWindows>& out) {
    out.clear();
    static const wchar_t* chiave = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Taskband";
    DWORD n = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, chiave, L"Favorites", RRF_RT_REG_BINARY, nullptr, nullptr, &n) != ERROR_SUCCESS || n < 1 || n > 1024 * 1024) return false;
    std::vector<BYTE> b(n);
    if (RegGetValueW(HKEY_CURRENT_USER, chiave, L"Favorites", RRF_RT_REG_BINARY, nullptr, b.data(), &n) != ERROR_SUCCESS) return false;
    b.resize(n);
    size_t i = 0;
    while (i < b.size()) {
        if (b[i] == 0xFF) return true;   // fine della lista
        if (i + 5 > b.size()) return false;
        DWORD cb = 0; memcpy(&cb, &b[i + 1], 4);
        const size_t o = i + 5;
        if (cb < 2 || cb > b.size() - o) return false;
        // il PIDL deve stare tutto dentro i suoi cb byte e finire con il terminatore (la shell lo legge fino a quello)
        size_t j = o; bool chiuso = false;
        while (j + 2 <= o + cb) {
            USHORT l = 0; memcpy(&l, &b[j], 2);
            if (l == 0) { chiuso = true; break; }
            if (l < 3 || j + l > o + cb) break;
            j += l;
        }
        if (!chiuso) return false;
        PIDLIST_ABSOLUTE pidl = (PIDLIST_ABSOLUTE)CoTaskMemAlloc(cb);
        if (!pidl) return false;
        memcpy(pidl, &b[o], cb);
        IShellItem* si = nullptr;
        if (SUCCEEDED(SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&si))) && si) {
            FissataWindows f;
            wchar_t* s = nullptr;
            if (SUCCEEDED(si->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &s)) && s) {
                std::wstring p = s; CoTaskMemFree(s); s = nullptr;
                if (p.rfind(L"shell:AppsFolder\\", 0) == 0) p = p.substr(17);
                if (p.size() > 4 && minuscolo(p.substr(p.size() - 4)) == L".lnk") f.lnk = p;
                else if (p.find(L'!') != std::wstring::npos && p.find(L'\\') == std::wstring::npos) f.aumid = p;
            }
            if (SUCCEEDED(si->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s) { f.nome = s; CoTaskMemFree(s); }
            si->Release();
            if (!f.lnk.empty() || !f.aumid.empty()) out.push_back(std::move(f));
        }
        CoTaskMemFree(pidl);
        i = o + cb;
    }
    return true;   // (finita senza 0xFF: si tiene quello che c'era)
}

// exe di un'app di pacchetto senza la versione: "...\windowsapps\msteams_26276.513_x64__8wekyb3d8bbwe\ms-teams.exe"
// -> "...\windowsapps\msteams__8wekyb3d8bbwe\ms-teams.exe" (nome e editore restano). Le altre restano come sono
static std::wstring senzaVersione(const std::wstring& exe) {
    const size_t p = exe.find(L"\\windowsapps\\");
    if (p == std::wstring::npos) return exe;
    const size_t a = p + 13, b = exe.find(L'\\', a);
    if (b == std::wstring::npos) return exe;
    const size_t u = exe.find(L'_', a), e = exe.rfind(L"__", b);
    if (u == std::wstring::npos || e == std::wstring::npos || u >= e || e < a) return exe;
    return exe.substr(0, u) + exe.substr(e);
}

// la finestra con questo eseguibile e' dell'app 'voce' (stesso exe, anche di un'altra versione se e' un'app di
// pacchetto, o la versione di Squirrel che il collegamento apre)
static bool stessoExe(const std::wstring& voce, const std::wstring& prima, const std::wstring& dopo, const std::wstring& exe) {
    if (!voce.empty() && voce == exe) return true;
    if (!voce.empty() && voce.find(L"\\windowsapps\\") != std::wstring::npos && senzaVersione(voce) == senzaVersione(exe)) return true;
    if (prima.empty() || exe.size() <= prima.size() + dopo.size()) return false;
    if (exe.compare(0, prima.size(), prima) || exe.compare(exe.size() - dopo.size(), dopo.size(), dopo)) return false;
    // in mezzo solo la versione, senza altre cartelle
    return exe.find(L'\\', prima.size()) == exe.size() - dopo.size();
}

// AppUserModelID di una finestra (come la raggruppa la barra di Windows)
static std::wstring aumidFinestra(HWND h) {
    std::wstring r;
    IPropertyStore* ps = nullptr;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(h, IID_PPV_ARGS(&ps)))) {
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(PKEY_AppUserModel_ID, &v)) && v.vt == VT_LPWSTR && v.pwszVal) r = v.pwszVal;
        PropVariantClear(&v); ps->Release();
    }
    return r;
}

// AppUserModelID del processo ospitato da ApplicationFrameHost (finestre UWP)
static std::wstring aumidAppFrame(HWND h) {
    struct Ctx { DWORD pid; std::wstring id; } ctx{};
    GetWindowThreadProcessId(h, &ctx.pid);
    EnumChildWindows(h, [](HWND c, LPARAM l) -> BOOL {
        auto* q = (Ctx*)l;
        DWORD p = 0; GetWindowThreadProcessId(c, &p);
        if (!p || p == q->pid) return TRUE;
        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p);
        if (!hp) return TRUE;
        UINT32 n = 0;
        if (GetApplicationUserModelId(hp, &n, nullptr) == ERROR_INSUFFICIENT_BUFFER && n > 1) {
            std::wstring s(n, L'\0');
            if (GetApplicationUserModelId(hp, &n, s.data()) == ERROR_SUCCESS) {
                s.resize(wcslen(s.c_str()));
                q->id = std::move(s);
            }
        }
        CloseHandle(hp);
        return q->id.empty() ? TRUE : FALSE;
    }, (LPARAM)&ctx);
    return ctx.id;
}

static std::wstring exeProcesso(HWND h) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return L"";
    // (percorsi lunghi: si riprova con un buffer piu' grande fino a 32K caratteri; prima oltre MAX_PATH la finestra
    // restava senza exe e spariva dal dock, R20261121-001416-S13)
    std::wstring r;
    // (260, 1040, 4160, 16640, poi 32768 esatti: prima il passo per quattro saltava l'ultimo, R20261121-115814 su S13)
    for (DWORD cap = MAX_PATH;; cap = std::min<DWORD>(cap * 4, 32768)) {
        std::wstring buf(cap, L'\0'); DWORD n = cap;
        if (QueryFullProcessImageNameW(p, 0, buf.data(), &n)) { buf.resize(n); r = std::move(buf); break; }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || cap >= 32768) break;
    }
    CloseHandle(p);
    return minuscolo(r);
}

// Nome leggibile di un eseguibile (descrizione del file), altrimenti il nome del file
static std::wstring nomeExe(const std::wstring& exe) {
    DWORD z = 0, sz = GetFileVersionInfoSizeW(exe.c_str(), &z);
    if (sz) {
        std::vector<BYTE> buf(sz);
        if (GetFileVersionInfoW(exe.c_str(), 0, sz, buf.data())) {
            struct Lingua { WORD l, c; } *lg = nullptr; UINT n = 0;
            if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&lg, &n) && n >= sizeof(Lingua)) {
                wchar_t q[64]; swprintf(q, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", lg->l, lg->c);
                wchar_t* d = nullptr; UINT dl = 0;
                if (VerQueryValueW(buf.data(), q, (void**)&d, &dl) && dl > 1 && d[0]) return d;
            }
        }
    }
    std::wstring f = exe.substr(exe.find_last_of(L"\\/") + 1);
    const size_t p = f.rfind(L'.'); if (p != std::wstring::npos) f = f.substr(0, p);
    if (!f.empty()) f[0] = (wchar_t)towupper(f[0]);
    return f;
}

static std::wstring nomePacchetto(const std::wstring& avvio) {
    IShellItem* si = nullptr;
    if (FAILED(SHCreateItemFromParsingName(avvio.c_str(), nullptr, IID_PPV_ARGS(&si))) || !si) return L"";
    std::wstring r; wchar_t* s = nullptr;
    if (SUCCEEDED(si->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s) { r = s; CoTaskMemFree(s); }
    si->Release();
    return r;
}

// Scorciatoia Win+tasto: apre i pannelli di sistema (widget, impostazioni rapide, notifiche) come le icone della barra
static void tastiWin(WORD vk) {
    INPUT in[4]{};
    for (auto& i : in) i.type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_LWIN; in[1].ki.wVk = vk;
    in[2].ki.wVk = vk; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].ki.wVk = VK_LWIN; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
}

class Motore {
public:
    ~Motore() { ripristinaCLIAINascoste(); aiMon.ferma(); wplugMon.ferma(); }
    HWND icone = nullptr, vetro = nullptr, vetroStato = nullptr, vetroOra = nullptr;   // vetroOra: la capsula di data e ora
    bool attivo = false;
    long diagMosse = 0, diagFotogrammi = 0;   // diagnostica: movimenti del mouse ricevuti, fotogrammi disegnati
    double diagLente() const { return lente; }
    // riduzione a icona col genio di FluidWin (clic sull'icona dell'app gia' in primo piano); false = non possibile
    bool (*riduci)(HWND) = nullptr;
    void (*salvaLato)(int) = nullptr;
    // foto per l'animazione di chiusura, prima di chiudere una finestra dal menu del dock (false: niente animazione)
    bool (*preparaChiusura)(HWND) = nullptr;
    // il dock segue il mouse sul bordo in basso degli altri schermi (impostazione; spento resta sul principale). Si
    // imposta prima di inizializza
    bool altriSchermi = true;
    void impostaAltriSchermi(bool si) {
        if (si == altriSchermi) return;
        altriSchermi = si; bordoAltro = nullptr;
        // spento con il dock su un altro schermo: torna sul principale
        const HMONITOR principale = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        if (!si && monitor != principale) { if (registro) scrivi("altri schermi spento: torna sul principale"); cambiaSchermo(principale); }
        aggiornaTimerBordo();
    }

    // centro dello schermo del dock, ricordato fra un avvio e l'altro
    static void ricordaSchermo(const RECT& s) {
        const DWORD x = (DWORD)((s.left + s.right) / 2), y = (DWORD)((s.top + s.bottom) / 2);
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"SchermoDockX", REG_DWORD, &x, sizeof(x));
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"SchermoDockY", REG_DWORD, &y, sizeof(y));
    }
    static HMONITOR schermoRicordato() {
        DWORD x = 0, y = 0, n = sizeof(DWORD);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"SchermoDockX", RRF_RT_REG_DWORD, nullptr, &x, &n) != ERROR_SUCCESS) return nullptr;
        n = sizeof(DWORD);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"SchermoDockY", RRF_RT_REG_DWORD, nullptr, &y, &n) != ERROR_SUCCESS) return nullptr;
        return MonitorFromPoint({(LONG)(int)x, (LONG)(int)y}, MONITOR_DEFAULTTONULL);   // schermo staccato: nessuno
    }
    void (*registro)(const char*) = nullptr;   // diagnostica (registro di FluidWin con --log)
    void scrivi(const char* s) const { if (registro) registro(s); }

    // diagnostica: nel registro le operazioni del thread principale che durano piu' di 6 ms (fotogrammi persi)
    struct Cronometro {
        const Motore* m; const char* nome; double t0;
        Cronometro(const Motore* mm, const char* n) : m(mm), nome(n), t0(adesso()) {}
        ~Cronometro() { const double d = (adesso() - t0) * 1000; if (d > 6 && m->registro) { char b[96]; snprintf(b, 96, "lento: %s %.1f ms", nome, d); m->scrivi(b); } }
    };

    bool inizializza(HINSTANCE inst) {
        gIstanza() = this;
        // lo schermo dove stava il dock l'ultima volta (se c'e' ancora), altrimenti il principale
        HMONITOR mon = altriSchermi ? schermoRicordato() : nullptr;
        if (!mon) mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        monitor = mon;
        MONITORINFO mi{}; mi.cbSize = sizeof(mi); GetMonitorInfoW(mon, &mi);
        schermo = mi.rcMonitor;
        ::vetro::schermoDock() = schermo; sis.schermo(schermo);
        // Misure sempre alla scala dello schermo principale, anche se il dock nasce su un altro: cosi' passa da uno
        // schermo all'altro subito, senza ricreare niente. Prima si faceva con la scala del suo schermo e ogni
        // passaggio a uno con un'altra scala riavviava FluidWin (2 s senza dock, con la barra di Windows che ricompariva)
        dpi = ::vetro::dpiMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
        S = latoIcone * dpi; M = S * INGRANDITE;   // icone a riposo e ingrandite (impostazione: impostaLatoIcone)
        PAD = 8 * dpi; GAP = distanzaIcone * dpi; MARGINE = 8 * dpi;   // (GAP: impostazione, impostaDistanzaIcone)
        RAGGIO = raggio::vetro() * dpi;   // come gli angoli DWM del vetro: fondo e vetro devono coincidere
        altezzaDock = S + 2 * PAD;
        W = lunghezzaBordo();   // (ai lati: l'altezza dello schermo; lato si sceglie prima di inizializza)
        H = (int)std::ceil(altezzaDock + MARGINE + (M - S) + 64 * dpi);   // spazio per ingrandimento, rimbalzo ed etichetta

        // Finestra di fondo sotto la superficie Direct2D delle icone.
        WNDCLASSW wv{}; wv.lpfnWndProc = procVetro; wv.hInstance = inst; wv.lpszClassName = L"FluidWin.DockVetro";
        RegisterClassW(&wv);
        vetro = creaSfondoDock(inst);

        // icone: finestra larga quanto lo schermo, disegnata con Direct2D; la regione limita i clic al dock
        WNDCLASSW wi{}; wi.lpfnWndProc = procIcone; wi.hInstance = inst; wi.lpszClassName = L"FluidWin.DockIcone";
        wi.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wi);
        icone = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                wi.lpszClassName, L"Dock", WS_POPUP, origine().x, origine().y, finW(), finH(),
                                nullptr, nullptr, inst, nullptr);
        BOOL niente = TRUE; DwmSetWindowAttribute(icone, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
        if (!grafica()) return false;
        if (!creaPannello(inst)) return false;
        if (!creaLauncher(inst)) return false;
        avvisiRisparmio = RegisterPowerSettingNotification(icone, &guidRisparmio, DEVICE_NOTIFY_WINDOW_HANDLE);
        notch.clic = [this] { apriCentro(P_NOTIFICHE); };   // un clic sul notch: le notifiche
        notch.apriMusica = [this](const std::wstring& a) { apriAppMusica(a); };   // un clic sulla musica: la sua app
        notch.crea(inst);
        bersaglioDrop.d = this;
        { const HRESULT hr = RegisterDragDrop(icone, &bersaglioDrop);   // file trascinati sul cestino (serve OleInitialize)
          if (registro) { char b[64]; snprintf(b, 64, "trascinamento sul dock: 0x%08lx", (unsigned long)hr); scrivi(b); } }
        notch.font(fontTesto, fontTitoli);

        // nessuno spazio riservato: le finestre ingrandite prendono tutto lo schermo e il dock si nasconde sotto il bordo
        posizionaFinestra();

        // la barra di Windows si nasconde da sola (impostazione ufficiale), si rimette com'era all'uscita
        // (solo se FluidWin ha salvato com'era: senza, dopo un crash il guardiano non potrebbe rimetterla)
        APPBARDATA tb{}; tb.cbSize = sizeof(tb);
        statoBarraPrima = (UINT)SHAppBarMessage(ABM_GETSTATE, &tb);
        if (barraSalvata) { tb.lParam = statoBarraPrima | ABS_AUTOHIDE; SHAppBarMessage(ABM_SETSTATE, &tb); }

        avviaAudio();
        NotifyIpInterfaceChange(AF_UNSPEC, notificaRete, this, FALSE, &avvisiRete);
        aggiornaStato(true);
        leggiOrdineFissate();   // (l'ordine scelto trascinando le icone, #23)
        leggiOrdineWidget();
        caricaNascoste();       // (le app nascoste dal dock, PR #20)
        aiAvvisi = leggiAIAvvisi();
        aggiornaApp();
        attivo = true;
        aggiornaTimerBordo();
        ShowWindow(vetro, SW_SHOWNOACTIVATE);

        ShowWindow(icone, SW_SHOWNOACTIVATE);
        notch.inBasso(lato == 1);   // (col dock in alto il notch scende dal bordo in basso)
        notch.posto(schermo, dpi);
        notch.mostra(true);
        dirty = true;
        // comandi delle app (jump list): il thread li legge subito, cosi' sono pronti al primo tasto destro
        if (!jumpList.avvia()) scrivi("dock: thread delle jump list non partito, niente comandi delle app nei menu");
        if (mostraAI) aiMon.avvia(icone, WM_AI_AGGIORNATO);
        wplugMon.avvia(icone, WM_WPLUGIN_AGGIORNATO);
        return true;
    }

    // anteprime delle finestre sulle icone (impostazione "Anteprime delle finestre"; spenta: chiude quelle aperte)
    void impostaAnteprime(bool a) { anteprimeAccese = a; if (!a) ant.chiudi(); }

    // all'uscita, dopo chiudi: aspetta i thread del widget (vedi widget::Dati::ferma) e quello delle jump list
    // (jumplist::Indice::ferma), ognuno al massimo ms. false: almeno uno non ha finito
    bool fermaWidget(DWORD ms) {
        ripristinaCLIAINascoste();
        const bool a = widD.ferma(ms);
        const bool b = jumpList.ferma(ms);
        const bool c = wlan.ferma(ms);   // (anche le reti Wi-Fi: una scansione o un collegamento in corso)
        const bool d = aiMon.ferma(ms);
        const bool f = wplugMon.ferma(ms);
        return a && b && c && d && f;
    }
    // all'uscita: il thread di Wi-Fi, Bluetooth e luminosita' finisce la richiesta in corso invece di essere troncato
    // da ExitProcess a meta' (audit 1.5.0, B-06). False: non e' finito in tempo (gli handle restano validi)
    bool fermaSistema(DWORD ms) { return sis.ferma(ms); }

    void chiudi() {
        ripristinaCLIAINascoste();
        if (avvisiRisparmio) { UnregisterPowerSettingNotification(avvisiRisparmio); avvisiRisparmio = nullptr; }
        if (avvisiRete) { CancelMibChangeNotify2(avvisiRete); avvisiRete = nullptr; }
        chiudiAudio();
        mix.chiudi();   // sessioni e enumeratore del mixer (B-06; li rifa' leggi() se il dock riparte)
        if (dropLauncherOk) { RevokeDragDrop(launcher); dropLauncherOk = false; }
        sugg.nascondi();
        fermaIcone();
        fermaNotifiche();
        logoControllo.Reset();
        rilasciaGeometrieSimboli();
        sfondoDock.chiudi();
        vetroComposto = false;
        if (!attivo) return;
        attivo = false;
        aggiornaTimerBordo();
        aggiornaAppbar();   // lo spazio riservato si libera (le finestre ingrandite tornano fino in fondo)
        // (solo se il dock l'aveva cambiata: senza, si annullerebbe una scelta fatta intanto dall'utente, R20261121-115814-S2)
        if (barraSalvata) { APPBARDATA tb{}; tb.cbSize = sizeof(tb); tb.lParam = statoBarraPrima; SHAppBarMessage(ABM_SETSTATE, &tb); }
        ShowWindow(icone, SW_HIDE); ShowWindow(vetro, SW_HIDE); notch.mostra(false);
        nascondiSchede(); nascondiLauncher();
    }

    // Da chiamare quando cambiano le finestre aperte (lo fa FluidWin con gli eventi)
    void segnaCambiamento() { appDaAggiornare = true; }

    // Lingua dell'interfaccia cambiata: date, nomi delle voci fisse e pannelli si rifanno nella lingua nuova
    void linguaCambiata() {
        testoOra.clear();   // le date si ricalcolano anche se l'ora non e' cambiata
        aggiornaStato(true);
        appDaAggiornare = true; dirty = true; pDirty = true; lDirty = true;
    }

    // true se il dock deve disegnare il prossimo fotogramma (ingrandimento, rimbalzo, etichetta in movimento)
    bool serveFotogramma() const { return attivo && !nascostoSchermoIntero && !perso && (dirty || inMovimento || pannelloDaDisegnare() || launcherDaDisegnare()); }

    // Il dock va sullo schermo 'verso' (nullptr: schermi cambiati, cioe' risoluzione cambiata, monitor collegato o
    // tolto: resta su quello dov'era se c'e' ancora, altrimenti torna sul principale). Le misure restano quelle dello
    // schermo principale (anche su uno con un'altra scala: cambiarle vorrebbe dire ricreare tutto)
    void cambiaSchermo(HMONITOR verso = nullptr) {
        if (presaDock) terminaPresa(false);
        if (!verso) {
            const POINT c = {(schermo.left + schermo.right) / 2, (schermo.top + schermo.bottom) / 2};
            verso = MonitorFromPoint(c, MONITOR_DEFAULTTOPRIMARY);
        }
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(verso, &mi)) return;
        // (uno schermo con un'altra scala non cambia niente: le misure restano quelle dello schermo principale)
        monitor = verso;
        schermo = mi.rcMonitor;
        ::vetro::schermoDock() = schermo; sis.schermo(schermo);
        const int w = lunghezzaBordo();
        if (w != W && w > 0) ridimensiona(w, H);
        posizionaFinestra();
        if (appbarOk) aggiornaAppbar();   // lo spazio riservato passa al nuovo schermo
        rettVetro = RECT{};          // il vetro si rimette al prossimo fotogramma
        regioneDock = regioneEtichetta = RECT{};
        if (registro) { char b[96]; snprintf(b, 96, "ora su %ld,%ld-%ld,%ld", schermo.left, schermo.top, schermo.right, schermo.bottom); scrivi(b); }
        // nascondersi o no dipende dalle finestre del nuovo schermo
        controllaFinestre(true);
        notch.posto(schermo, dpi);   // il notch va in alto al centro del nuovo schermo
        ricordaSchermo(schermo);
        dirty = true;
    }

    // superficie della finestra delle icone a una misura nuova (schermo di un'altra larghezza, icone di un'altra misura)
    void ridimensiona(int w, int h) {
        if (!sc || !dc || w <= 0 || h <= 0) return;
        const int fw = verticale() ? h + extraLato() : w, fh = verticale() ? w : h;
        if (ridimensionaSuperficie(fw, fh)) { W = w; H = h; }
    }

    bool ridimensionaSuperficie(int fw, int fh) {
        dc->SetTarget(nullptr);
        if (bersaglio) { bersaglio->Release(); bersaglio = nullptr; }
        const HRESULT resize = sc->ResizeBuffers(0, (UINT)fw, (UINT)fh, DXGI_FORMAT_UNKNOWN, 0);
        controllaGpu(resize);
        IDXGISurface* sup = nullptr;
        if (SUCCEEDED(sc->GetBuffer(0, __uuidof(IDXGISurface), (void**)&sup))) {
            D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            dc->CreateBitmapFromDxgiSurface(sup, &bp, &bersaglio); sup->Release();
        }
        dc->SetTarget(bersaglio);
        if (!bersaglio) perso = true;   // superficie non ricreata: si riparte da capo (riavvio di FluidWin)
        return SUCCEEDED(resize) && bersaglio;
    }

    // Come su macOS: il mouse fermo sul bordo in basso di un altro schermo porta li' il dock. Prima scende sotto il
    // bordo dello schermo dov'e', poi risale su quello nuovo
    void spostaVerso(HMONITOR m) {
        if (!m || m == monitor || spostamento || presaDock) return;
        spostamento = m;
        chiudiTutte(); if (lAperto) chiudiLauncher();
        if (registro) scrivi("si sposta su un altro schermo");
        dirty = true;
    }

    // la GPU e' stata persa (driver aggiornato o riavviato, errore della scheda video): FluidWin si riavvia da solo
    bool perso = false;
    bool gpuPersa() { if (!perso && dev && dev->GetDeviceRemovedReason() != S_OK) perso = true; return perso; }
    void controllaGpu(HRESULT hr) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == (HRESULT)D2DERR_RECREATE_TARGET) perso = true;
    }

    // Disegna un fotogramma per l'istante t; vsync = attende il vblank (se nessun altro lo fa)
    void disegna(double t, bool vsync) {
        if (!attivo || nascostoSchermoIntero || perso) return;
        if (presaDock) aggiornaPresa();
        if (fotoRotazione) {
            if (disegnaRotazione(t)) {
                controllaGpu(sc->Present(vsync ? 1 : 0, 0));
                return;
            }
        }
        if (appDaAggiornare && t - ultimoAggiornamento > 0.25) aggiornaApp();
        dtFotogramma = std::clamp(t - ultimoT, 1.0 / 240, 1.0 / 30);   // le animazioni non dipendono dalla frequenza
        ultimoT = t;
        // una sola attesa del vblank: sull'ultimo Present del fotogramma
        bool p = pannelloDaDisegnare();
        const bool lnc = launcherDaDisegnare();
        if (dirty || inMovimento) {
            render(t); diagFotogrammi++;
            p = pannelloDaDisegnare();   // la larghezza del dock puo' aver richiesto un nuovo disegno del centro
            controllaGpu(sc->Present(vsync && !p && !lnc ? 1 : 0, 0));
            dirty = false;
        }
        if (p && renderPannello()) controllaGpu(scP->Present(vsync && !lnc ? 1 : 0, 0));
        if (lnc && renderLauncher()) controllaGpu(scL->Present(vsync ? 1 : 0, 0));
    }

    // ogni 500 ms (timer di FluidWin)
    void timer() {
        Cronometro cr(this, "timer del dock");
        // fissate cambiate (o un minuto passato): la lettura parte da qui anche se nessuna finestra si muove. Ogni 2 s:
        // il controllo costa ~50 microsecondi (misurato), e un collegamento nuovo compare comunque entro 2 s
        if (giroFissate++ % 4 == 0) controllaFissate(false);
        if ((mostraAI && aiNascondiCLI) || !aiCliNascosteSwHide.empty() || !aiCliFinestre.empty()) {
            const auto primaCli = aiCliFinestre;
            aggiornaCLIAINascoste();
            if (aiCliFinestre != primaCli) appDaAggiornare = true;
        }
        if (appDaAggiornare) { aggiornaApp(); dirty = true; }
        if (vetroDaRiposizionare) posizionaVetri();
        aggiornaStato(false);
        // appunti aperti: si aggiornano quando si copia qualcosa
        if (pannelloTipo == P_APPUNTI && !pChiusura && appunti::Cronologia::io().versione != versioneAppunti) {
            versioneAppunti = appunti::Cronologia::io().versione;
            const float nuova = altezzaVista(P_APPUNTI);
            if (nuova != PH) { PH = nuova; pAnimazione = true; }
            pSopra = pPremuto = -1; evidP.clear(); pDirty = true;
        }
        // mixer aperto: si rilegge ogni secondo (app che iniziano o smettono di suonare, volumi cambiati da fuori)
        if (pannelloTipo == P_MIXER && !pChiusura && trascinaMixer < 0 && ++giroMixer % 2 == 0) rileggiMixer();
        // reti Wi-Fi aperte: la copia nuova del thread (l'altezza segue le reti) e una scansione ogni 10 s
        if (pannelloTipo == P_WIFI && !pChiusura) {
            if (wlan.pronto.exchange(false)) {
                copiaWifi();
                const float nuova = altezzaVista(P_WIFI);
                if (nuova != PH) { PH = nuova; pAnimazione = true; }
                // (anche il premuto: le reti possono aver cambiato ordine, e un clic iniziato sulla rete A non deve
                // collegare la rete B finita nella stessa riga. R20261119-145819-S1. E le zone: fino al ridisegno sono
                // quelle dell'elenco vecchio, e una pressione in quel momento prenderebbe l'indice di A per la riga dove
                // ora sta B (R20261119-150434). Senza zone fino al prossimo fotogramma un clic non fa niente)
                pSopra = pPremuto = -1; elementi.clear(); pDirty = true;
            }
            if (adesso() - wlCercataT > 10) { wlCercataT = adesso(); wlan.cerca(); }
        }
        // Bluetooth aperto: l'elenco si rilegge ogni 3 s (un dispositivo si accende o si spegne da solo)
        if (pannelloTipo == P_BLUETOOTH && !pChiusura && adesso() - btLettoT > 3) aggiornaBt();
        // centro di controllo aperto: il tempo del timer, lo stato del microfono e i nomi delle piastrelle
        // (rete Wi-Fi collegata e dispositivo Bluetooth) si aggiornano; i nomi si rileggono ogni 2 s
        if (pannelloTipo == P_CONTROLLO && !pChiusura && ++giroNomi % 4 == 0) sis.rileggiNomi();
        if (pannelloTipo == P_CONTROLLO && (comodita::timerAttivo() || comodita::timerSuona() || sensori::Sensori::io().versione != versioneSensoriCentro
                                            || sensori::Sensori::io().versioneTempo != versioneTempoCentro)) {
            versioneSensoriCentro = sensori::Sensori::io().versione; versioneTempoCentro = sensori::Sensori::io().versioneTempo; pDirty = true;
            if (!pChiusura) riadattaControllo();   // la batteria puo' comparire o sparire (ripresa dalla sospensione)
        }
        sincronizzaAI();
        sincronizzaWPlugin();
        // poco dopo l'avvio si preparano icone ed elenco delle app dello Store: il primo pannello si apre subito
        if (conteggioTimer == 6) leggiAppSfondo();
        // (l'elenco di tutte le app dopo 1 s invece di 6: chi apre subito il launcher le trova gia' pronte)
        if (conteggioTimer == 2 && tutteApp.empty()) leggiTutteApp();
        raccogliIcone();
        // rete di sicurezza: il pannello si chiude quando perde il fuoco anche se WM_ACTIVATE non arriva
        if (!paginaImpostazioni && !nessunaScheda() && !schedaFinestra(GetForegroundWindow())) {
            // (solo se il pannello aveva avuto il primo piano e Windows non glielo ha rimbalzato via: su alcuni PC non glielo
            // da' mai o lo toglie subito, e prima si richiudeva da solo dopo 0,6 s. Li' lo chiude un clic fuori, vedi
            // controllaClicFuori, o Esc)
            if (adesso() - pT0 > 0.6 && pFuocoAvuto && !pRipreso) chiudiTutte();
        }
        // Impostazioni dentro il centro di controllo: la loro finestra e' figlia del pannello e non riceve WM_ACTIVATEAPP,
        // e WM_ACTIVATE e la rete qui sopra le lasciano stare; cosi' un clic su un'altra app non chiudeva piu' il centro
        // (revisione 1.4.0, M1). Un'altra app in primo piano lo chiude; le finestre di FluidWin (scelta del colore, file
        // dei cursori) non contano
        if (paginaImpostazioni && !nessunaScheda() && !pChiusura) {
            const HWND fg = GetForegroundWindow();
            DWORD pid = 0;
            if (fg) GetWindowThreadProcessId(fg, &pid);
            if (fg && pid != GetCurrentProcessId()) { scrivi("impostazioni nel centro: un'altra app in primo piano, si chiude"); chiudiTutte(); }
        }
        if (lAperto && !lChiusura && GetForegroundWindow() != launcher && adesso() - lT0 > 0.6) chiudiLauncher();
    }

    // Dove deve entrare il genio per questa finestra: l'icona della sua app nel dock (coordinate schermo)
    // Riduzione "caduta nel dock" (1.3.0): il riquadro della finestra ha toccato le icone. Quella dell'app sobbalza un
    // poco, le due vicine per parte meno; le icone di fondo e App no (non sono "colpite" dalle finestre)
    void sobbalza(HWND h) {
        const Voce* v = voceDi(h);
        if (!v) return;
        int k = -1;
        for (size_t i = 0; i < voci.size(); i++) if (&voci[i] == v) k = (int)i;
        if (k < 0) return;
        static const float AMP[3] = {1.0f, 0.5f, 0.22f};
        for (int d = -2; d <= 2; d++) {
            const int j = k + d;
            if (j < 1 || j >= (int)primaFine || voci[j].uscente) continue;
            // (il tempo lo da' render, l'orologio dei fotogrammi del dock: il dock puo' essere fermo da un pezzo)
            voci[j].sobbalzoDopo = std::abs(d) * 0.035;   // (le vicine un attimo dopo: l'onda si allarga)
            voci[j].sobbalzoAmp = AMP[std::abs(d)];
        }
        dirty = true;
    }

    bool iconaPer(HWND h, RECT& out) {
        if (!attivo || nascostoSchermoIntero) return false;
        // l'elenco si rifa' solo se la finestra non c'e' ancora: si chiama mentre una finestra si sta riducendo,
        // e rifarlo tutto adesso ritarderebbe la partenza dell'animazione
        Voce* v = voceDi(h);
        if (!v) { aggiornaApp(); v = voceDi(h); }
        if (!v) return false;
        for (size_t i = 0; i < voci.size(); i++) if (&voci[i] == v) return rettIcona(i, out);
        return false;
    }

    // Finestra appena comparsa: e' di un'app lanciata da poco dal dock? Se si', dove sta la sua icona (da li' esce
    // col genio). Ogni lancio vale per una sola finestra.
    bool aperturaDaDock(HWND h, RECT& out) {
        const double t = adesso();
        lanci.erase(std::remove_if(lanci.begin(), lanci.end(), [&](const Lancio& l) { return t - l.t > 20; }), lanci.end());
        if (lanci.empty() || !attivo || nascostoSchermoIntero) return false;
        const std::wstring exe = exeProcesso(h), id = aumidFinestra(h);
        for (size_t k = 0; k < lanci.size(); k++) {
            const Lancio& l = lanci[k];
            if (!(stessoExe(l.exe, l.sqPrima, l.sqDopo, exe) || (!l.aumid.empty() && l.aumid == id))) continue;
            const std::wstring c = l.chiave;
            lanci.erase(lanci.begin() + k);
            for (size_t i = 0; i < voci.size(); i++) if (!voci[i].uscente && chiave(voci[i]) == c) return rettIcona(i, out);
            return false;
        }
        return false;
    }

    // La piu' bassa delle finestre del dock (il suo vetro, se sta sotto le icone): il genio va subito sotto, cosi' gli passa dietro
    HWND finestraPiuBassa() const {
        for (HWND x = GetWindow(icone, GW_HWNDNEXT); x; x = GetWindow(x, GW_HWNDNEXT))
            if (x == vetro) return x;
        return icone;
    }

    // Da chiamare quando cambia la finestra in primo piano o la sua posizione: con una finestra ingrandita
    // (o grande quanto lo schermo) il dock si nasconde e riesce solo portando il mouse sul bordo in basso
    void controllaFinestre(bool forza = false) {
        if (!attivo) return;
        HWND fg = GetForegroundWindow();
        if (!fg) return;
        wchar_t c[64] = L""; GetClassNameW(fg, c, 64);
        // le nostre finestre e quelle di passaggio di Windows (Alt+Tab, Visualizzazione attivita', Start): resta com'e'
        static const wchar_t* passaggio[] = {L"Shell_TrayWnd", L"ForegroundStaging", L"XamlExplorerHostIslandWindow", L"MultitaskingViewFrame",
                                             L"Windows.UI.Core.CoreWindow", L"TaskSwitcherWnd", L"#32768"};
        if (!wcsncmp(c, L"FluidWin.", 9)) return;
        for (auto x : passaggio) if (!wcscmp(c, x)) return;
        bool n = false;
        char perche[200] = "";
        // il monitor si chiede ogni volta: Windows rinnova questi identificativi quando lo schermo si spegne e si
        // riaccende o cambia risoluzione, e uno salvato all'avvio non corrisponderebbe piu' a nulla
        monitor = MonitorFromRect(&schermo, MONITOR_DEFAULTTOPRIMARY);
        if (wcscmp(c, L"Progman") && wcscmp(c, L"WorkerW")) {
            // la finestra stessa e la sua proprietaria (alcune app hanno una proprietaria invisibile: si guarda solo se si vede)
            for (HWND r : {GetAncestor(fg, GA_ROOT), GetAncestor(fg, GA_ROOTOWNER)}) {
                if (!r || n || !IsWindowVisible(r) || IsIconic(r) || MonitorFromWindow(r, MONITOR_DEFAULTTONULL) != monitor) continue;
                RECT w; GetWindowRect(r, &w);
                snprintf(perche, sizeof(perche), "%p fg %p zoom %d rett %ld,%ld-%ld,%ld schermo %ld,%ld-%ld,%ld", (void*)r, (void*)fg,
                         (int)IsZoomed(r), w.left, w.top, w.right, w.bottom, schermo.left, schermo.top, schermo.right, schermo.bottom);
                // alcune app ingrandite lasciano 1-2 px liberi sul bordo della barra di Windows a scomparsa
                // (con lo spazio riservato le finestre ingrandite si fermano sopra il dock: non lo coprono)
                n = (IsZoomed(r) && !spazioRiservato) || (w.left <= schermo.left + 2 && w.top <= schermo.top + 2 && w.right >= schermo.right - 2 && w.bottom >= schermo.bottom - 2);
                // come i dock "intelligenti": si nasconde anche quando la finestra in primo piano gli finisce sopra
                if (!n) {
                    RECT vis{}; if (FAILED(DwmGetWindowAttribute(r, DWMWA_EXTENDED_FRAME_BOUNDS, &vis, sizeof(vis)))) vis = w;
                    const float topDock = yBaseRiposo() - S - PAD;
                    const RECT dockR = aSchermo({zonaDockL, topDock, zonaDockR, (float)H});
                    RECT x;
                    n = IntersectRect(&x, &vis, &dockR) != FALSE;
                }
            }
        }
        // a scomparsa spento: il dock resta su sopra qualsiasi finestra (le app a schermo intero lo tolgono a parte,
        // vedi schermoIntero)
        if (!autoNascondi) n = false;
        // app a schermo intero (vedi schermoIntero): giu' anche col dock fisso, che altrimenti coprirebbe il video
        if (appSchermoIntero) { n = true; if (!*perche) snprintf(perche, sizeof(perche), "app a schermo intero"); }
        if (!forza && n == vuoleNascondersi) return;
        vuoleNascondersi = n; dirty = true;
        if (registro) { char b[360]; snprintf(b, 360, "a scomparsa: %s (primo piano %ls) %s", n ? "nascosto" : "visibile", c, perche); scrivi(b); }
        aggiornaTimerBordo();
        if (!n) { rivelato = false; fuoriDal = -1; }
    }

    // tipo: 0 niente, 1 app a schermo intero (video, presentazione), 2 gioco
    // Solo coi giochi il dock si toglie del tutto (li' il mouse sul bordo e' normale). Con le altre app a schermo intero
    // (browser con F11, ChatGPT a tutto schermo, video) scende sotto il bordo e risale col mouse in fondo, come sotto una
    // finestra ingrandita (vedi controllaFinestre): prima si toglieva anche li' e il bordo non lo faceva piu' risalire
    void schermoIntero(int tipo) {
        if (tipo == 2 && presaDock) terminaPresa(false);
        notch.modo(tipo == 0 ? notch::NORMALE : notch::NASCOSTO);   // video, presentazioni e giochi: via
        if ((tipo == 1) != appSchermoIntero) {
            appSchermoIntero = tipo == 1;
            if (registro) scrivi(appSchermoIntero ? "app a schermo intero: dock sotto il bordo, risale col mouse" : "app a schermo intero finita");
            controllaFinestre(true);
        }
        const bool si = tipo == 2;
        if (si == nascostoSchermoIntero) return;
        nascostoSchermoIntero = si;
        for (HWND h : {icone, vetro}) {
            if (!si && h == vetro && GetPropW(h, VETRO_FUORI)) continue;   // (fuori dallo schermo: lo rimette aggiornaVetro)
            ShowWindow(h, si ? SW_HIDE : SW_SHOWNOACTIVATE);
        }
        if (si) { nascondiSchede(); nascondiLauncher(); }
        if (!si) dirty = true;
        aggiornaTimerBordo();
    }

    notch::Notch& ilNotch() { return notch; }
    // fascia del dock sullo schermo m (dal bordo al suo lato interno, lunga quanto il bordo), per i menu: vuota se li'
    // non c'e' o resta giu'. E' quella a riposo (dock su, icone non ingrandite), non quella del momento: un menu aperto
    // mentre il dock risale finiva poi sotto di lui (R20261120-145131-S2)
    RECT fasciaSu(HMONITOR m) const {
        if (!attivo || nascostoSchermoIntero || MonitorFromRect(&schermo, MONITOR_DEFAULTTONEAREST) != m) return RECT{};
        const bool restaGiu = vuoleNascondersi && !rivelato && nessunaScheda() && !dockSu && !lAperto;
        if (restaGiu) return RECT{};
        return aSchermo({0, std::floor(yBaseRiposo() - S - PAD - 2 * dpi), (float)W, (float)H});
    }
    // lato del dock se r (schermo) e' una sua icona (il centro nella sua fascia a riposo), altrimenti 0: la curva del genio
    // e la caduta vanno verso quel lato (verso la barra di Windows, in basso, se il bersaglio e' lei)
    int latoPer(const RECT& r) const {
        if (!attivo || lato == 0) return 0;
        const RECT f = aSchermo({0, yBaseRiposo() - S - PAD - 2 * dpi, (float)W, (float)H});
        const POINT c = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        return PtInRect(&f, c) ? lato : 0;
    }

    // impostazioni: notch acceso o spento, e ora e data in fondo al dock, dopo il centro di controllo
    void impostaNotch(bool si) { notch.abilita(si); dirty = true; }   // (spento: musica e timer nella testa del dock)
    void impostaDimensioneNotch(int k) {   // (issue #48: piccolo, normale, grande)
        if (!notch.dimensione(k)) return;
        dirty = true;
        if (registro) { char s[48]; snprintf(s, sizeof(s), "notch: dimensione %d", k); scrivi(s); }
    }
    // impostazione "Angoli": raggio del fondo (il vetro lo cambia raggio::riapplica), notch e capsule
    void impostaAngoli() { RAGGIO = raggio::vetro() * dpi; notch.aggiornaAngoli(); dirty = true; }
    // impostazione "Posizione": il dock passa su un altro bordo dello schermo (pannelli, launcher e anteprime aperti si
    // chiudono: sono messi rispetto al lato di prima). Col dock in alto il notch scende dal bordo in basso
    void impostaLato(int l) {
        l = std::clamp(l, 0, 3);
        if (l == lato) return;
        if (!attivo) { lato = l; return; }   // (all'avvio lo legge inizializza)
        chiudiTutte(); if (lAperto) chiudiLauncher(); ant.chiudi();
        // spazio riservato: si toglie dal bordo di prima e si rifa' su quello nuovo
        if (appbarOk) { const bool s = spazioRiservato; spazioRiservato = false; aggiornaAppbar(); spazioRiservato = s; }
        lato = l;
        ridimensiona(lunghezzaBordo(), H);   // (anche con la stessa lunghezza: ai lati la superficie e' girata)
        if (!muoveDock) posizionaFinestra();
        rettVetro = RECT{};
        regioneDock = regioneEtichetta = RECT{};
        if (spazioRiservato) aggiornaAppbar();
        notch.inBasso(lato == 1); notch.posto(schermo, dpi);
        controllaFinestre(true);
        if (registro) { char b[64]; snprintf(b, 64, "dock: lato %d", lato); scrivi(b); }
        dirty = true;
    }
    void impostaOraNelDock(bool si) {
        if (si == oraNelDock) return;
        oraNelDock = si;
        if (!si) { rettOra = {}; oraSopra = oraPremuta = false; }
        dirty = true;
    }
    // formato dell'ora (0 come Windows, 1 12 ore, 2 24 ore) e parti della data accanto all'ora del notch
    void impostaOrologio(int formato, bool giorno, bool data) {
        notch.formatoOra(formato);   // (serve anche a tazza e luna per l'ora di fine)
        if (formato == oraFormato && giorno == notchGiorno && data == notchData) return;
        oraFormato = formato; notchGiorno = giorno; notchData = data;
        testoOra.clear();          // (i testi si rifanno nel prossimo aggiornaStato: ora, data e notch)
        aggiornaStato(true);
        dirty = true;
    }
    // impostazione "Apertura": 0 lenta, 1 normale, 2 veloce
    void impostaRitardoNotch(int k) { notch.impostaRitardo(k <= 0 ? 450 : k >= 2 ? 150 : 300); }

    void impostaAI(bool si) {
        if (si == mostraAI) return;
        mostraAI = si;
        if (!si) {
            ripristinaCLIAINascoste();
            if (pannelloTipo == P_AI) chiudiPannello();
            aiMon.ferma();
        } else if (icone) {
            aiMon.avvia(icone, WM_AI_AGGIORNATO);
        }
        appDaAggiornare = true;
        if (attivo) aggiornaApp();
        dirty = true;
    }
    static bool leggiAIAvvisi() {
        DWORD v = 1, n = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin\\Impostazioni", L"AIAvvisi",
                         RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS) {
            return v != 0;
        }
        return true;
    }
    bool aiAvvisi = leggiAIAvvisi();
    void impostaAIAvvisi(bool si) {
        if (si == aiAvvisi) return;
        aiAvvisi = si;
        const DWORD v = si ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin\\Impostazioni", L"AIAvvisi",
                        REG_DWORD, &v, sizeof(v));
    }
    void impostaAINascondiCLI(bool si) {
        if (aiNascondiCLI == si) return;
        aiNascondiCLI = si;
        if (!si) ripristinaCLIAINascoste();
        else aggiornaCLIAINascoste();
        appDaAggiornare = true;
        if (attivo) aggiornaApp();
        controllaFinestre(true);
        dirty = true;
    }
    std::vector<std::pair<std::wstring, std::pair<std::wstring, bool>>> elencoWPlugin() const {
        std::vector<std::pair<std::wstring, std::pair<std::wstring, bool>>> r;
        r.reserve(wplugStato.widgets.size());
        for (const auto& w : wplugStato.widgets) r.emplace_back(w.id, std::make_pair(w.nome, w.abilitato));
        return r;
    }
    bool widgetWPlugin(const std::wstring& id, wplugin::Widget& out) const {
        if (const wplugin::Widget* w = trovaWPlugin(wplugin::dettagli::sanificaId(id))) {
            out = *w;
            return true;
        }
        return false;
    }
    void impostaConfigWPluginBool(const std::wstring& id, const std::wstring& key, bool val) {
        const std::wstring sid = wplugin::dettagli::sanificaId(id);
        if (!wplugin::salvaConfigBool(sid, key, val)) return;
        for (auto& w : wplugStato.widgets) {
            if (w.id != sid) continue;
            for (auto& cv : w.config) {
                if (cv.chiave == key && cv.tipo == L"toggle") cv.valBool = val;
            }
        }
        wplugMon.ricaricaOra();
    }
    void impostaConfigWPluginStr(const std::wstring& id, const std::wstring& key, const std::wstring& val) {
        const std::wstring sid = wplugin::dettagli::sanificaId(id);
        if (!wplugin::salvaConfigStr(sid, key, val)) return;
        for (auto& w : wplugStato.widgets) {
            if (w.id != sid) continue;
            for (auto& cv : w.config) {
                if (cv.chiave == key && (cv.tipo == L"choice" || cv.tipo == L"color")) cv.valStr = val;
            }
        }
        wplugMon.ricaricaOra();
    }
    void impostaConfigWPluginNum(const std::wstring& id, const std::wstring& chiave, double val) {
        const std::wstring sid = wplugin::dettagli::sanificaId(id);
        if (!wplugin::salvaConfigNum(sid, chiave, val)) return;
        for (auto& w : wplugStato.widgets) {
            if (w.id != sid) continue;
            for (auto& cv : w.config) {
                if (cv.chiave == chiave && cv.tipo == L"slider") {
                    cv.valNum = wplugin::dettagli::snapSlider(val, cv.minNum, cv.maxNum, cv.stepNum);
                }
            }
        }
        wplugMon.ricaricaOra();
    }
    void impostaWPlugin(const std::wstring& id, bool si) {
        wplugMon.impostaAbilitazione(id, si);
        for (auto& w : wplugStato.widgets) if (w.id == id) w.abilitato = si;
        wplugVer = wplugMon.versione.load(std::memory_order_relaxed);
        if (!si) {
            if (pannelloTipo == P_WPLUGIN && wplugIdAperto == id) chiudiPannello();
        }
        appDaAggiornare = true;
        if (attivo) aggiornaApp();
        dirty = true;
    }
    void ricaricaWPlugin() {
        wplugMon.sincronizzaSubito();
        sincronizzaWPlugin();
    }
    // impostazioni del dock: a scomparsa (spento: resta su anche sopra le finestre ingrandite, che restano grandi
    // quanto lo schermo; sotto le app a schermo intero e i giochi si toglie comunque).
    void impostaAutoNascondi(bool si) {
        if (si == autoNascondi) return;
        autoNascondi = si;
        controllaFinestre(true);
    }
    // impostazione: le finestre ingrandite si fermano sopra il dock (spazio riservato, appbar) o vanno fino in fondo
    void impostaSpazio(bool si) {
        if (si == spazioRiservato) return;
        spazioRiservato = si;
        aggiornaAppbar();
        controllaFinestre(true);
    }
    // impostazione: lato delle icone a riposo (px a 100%). Con loro cambiano le ingrandite (stessa proporzione),
    // l'altezza del dock, la finestra delle icone e lo spazio riservato
    void impostaLatoIcone(int px) {
        px = std::clamp(px, 24, 96);
        if (px == latoIcone) return;
        latoIcone = px;
        if (!attivo) return;   // (all'avvio le misure le prende inizializza)
        S = latoIcone * dpi; M = S * INGRANDITE;
        altezzaDock = S + 2 * PAD;
        const int h = (int)std::ceil(altezzaDock + MARGINE + (M - S) + 64 * dpi);
        if (h != H) ridimensiona(W, h);
        posizionaFinestra();
        rettVetro = RECT{};
        regioneDock = regioneEtichetta = RECT{};
        if (appbarOk) aggiornaAppbar();
        controllaFinestre(true);
        dirty = true;
    }
    // impostazione: distanza fra le icone (px a 100%). Anche i separatori si allargano con lei; la finestra delle
    // icone e' larga quanto lo schermo, quindi basta ridisporre
    void impostaDistanzaIcone(int px) {
        px = std::clamp(px, 2, 32);
        if (px == distanzaIcone) return;
        distanzaIcone = px;
        GAP = distanzaIcone * dpi;
        dirty = true;
    }
    // impostazione: colore del fondo del dock. 0 = automatico (chiaro o scuro col tema), altrimenti 0x01RRGGBB.
    // Il colore tinge il velo sopra il vetro; puntini, separatori e testi diventano chiari o scuri a seconda di quanto
    // e' chiaro il colore (render: scuro)
    void impostaColore(DWORD c) {
        const bool aut = !(c & 0x01000000);
        const D2D1_COLOR_F col = D2D1::ColorF(((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, 1);
        if (aut == coloreAuto && (aut || (col.r == coloreFondo.r && col.g == coloreFondo.g && col.b == coloreFondo.b))) return;
        coloreAuto = aut; coloreFondo = col;
        fondoScuro = 0.2126f * col.r + 0.7152f * col.g + 0.0722f * col.b < 0.55f;
        // il vetro acrilico sotto: chiaro o scuro come il colore (automatico: come il tema)
        BOOL s = coloreAuto ? temaScuro() : fondoScuro;
        if (vetro) DwmSetWindowAttribute(vetro, DWMWA_USE_IMMERSIVE_DARK_MODE, &s, sizeof(s));
        dirty = true;
    }
    void impostaMateriale(int blur, int op, int sat, int bordo) {
        if (blur == sfocatura && op == opacita && sat == saturazione && bordo == luceBordo) return;
        sfocatura = blur; opacita = op; saturazione = sat; luceBordo = bordo;
        dirty = true;
    }
    bool filtraSfondoDock() const { return vetroComposto; }
    // da dove prendere l'icona dell'app di una finestra (panoramica, #53): quella della sua icona nel dock (collegamento,
    // app di pacchetto o exe), altrimenti l'exe del processo
    std::wstring iconaDiFinestra(HWND h) const {
        for (const auto& v : voci) {
            if (v.uscente || std::find(v.finestre.begin(), v.finestre.end(), h) == v.finestre.end()) continue;
            if (!v.avvio.empty() && v.avvio[0] != L'*') return v.avvio;
            if (!v.exe.empty()) return v.exe;
        }
        return exeProcesso(h);
    }
    // eseguibile di un'app che il dock conosce (per AppUserModelID o per nome): l'icona vera delle sue notifiche
    std::wstring exeDiApp(const std::wstring& aumid, const std::wstring& nome) const {
        for (const auto& v : voci) {
            if (v.exe.empty() || v.avvio.empty() || v.avvio[0] == L'*') continue;
            if ((!aumid.empty() && !_wcsicmp(v.aumid.c_str(), aumid.c_str())) || (!nome.empty() && !_wcsicmp(v.nome.c_str(), nome.c_str()))) return v.exe;
        }
        for (const auto& a : tutteApp)   // (anche le app del launcher che non sono nel dock)
            if (!nome.empty() && !_wcsicmp(a.nome.c_str(), nome.c_str()) && a.avvio.size() > 4 && !_wcsicmp(a.avvio.c_str() + a.avvio.size() - 4, L".exe")) return a.avvio;
        return L"";
    }
    // scala con cui e' fatto il dock e quella di adesso del suo schermo (cambiata dalle Impostazioni: si riparte)
    // (il dock e' fatto alla scala dello schermo principale, su qualsiasi schermo stia)
    bool scalaCambiata() const { return attivo && std::fabs(::vetro::dpiMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)) - dpi) > 0.01f; }
    // numeri delle notifiche per app (dal banner, ogni secondo e mezzo): si ridisegna solo se cambiano
    void numeriNotificheNuovi(const std::unordered_map<std::wstring, int>& c) { if (c != numeriNotifiche) { numeriNotifiche = c; dirty = true; } }   // volume e notifiche li mostra il notch (fluidwin.cpp)

    std::vector<std::pair<std::wstring, std::wstring>> elencoNascoste() const {
        std::vector<std::pair<std::wstring, std::wstring>> r;
        r.reserve(appNascoste.size());
        for (const auto& x : appNascoste) r.emplace_back(x.chiave, x.nome);
        return r;
    }
    void nascondiApp(const std::wstring& exe, const std::wstring& aumid, const std::wstring& nome) {
        const std::wstring c = chiaveNascosta(exe, aumid);
        if (c == L"exe:") return;
        for (const auto& x : appNascoste) if (x.chiave == c) return;
        appNascoste.push_back({c, nome.empty() ? c : nome});
        salvaNascoste();
        invalidaFissate(); appDaAggiornare = true; dirty = true;
        aggiornaApp();
    }
    // (chiave per valore: dal sottomenu arriva appNascoste[k].chiave, e remove_if, spostando gli elementi, cambiava il
    // termine del confronto a meta' strada, R20261120-022133-S3)
    void mostraAppNascosta(const std::wstring chiave) {
        if (chiave.empty()) appNascoste.clear();
        else appNascoste.erase(std::remove_if(appNascoste.begin(), appNascoste.end(),
                                              [&](const AppNascosta& x) { return x.chiave == chiave; }),
                               appNascoste.end());
        salvaNascoste();
        invalidaFissate(); appDaAggiornare = true; dirty = true;
        aggiornaApp();
    }

private:
    static Motore*& gIstanza() { static Motore* m = nullptr; return m; }

    // app lanciate dal dock e non ancora comparse (per il genio d'apertura)
    struct Lancio { std::wstring chiave, exe, aumid; double t; std::wstring sqPrima, sqDopo; };
    std::vector<Lancio> lanci;
    void segnaLancio(const Voce& v) { lanci.push_back({chiave(v), v.exe, v.aumid, adesso(), v.sqPrima, v.sqDopo}); }

public:
    // per le prove (solo con --log): nome, exe, finestre e rettangolo a schermo di ogni icona
    void scriviIcone() {
        if (!registro) return;
        for (size_t i = 0; i < voci.size(); i++) {
            RECT r{}; if (voci[i].uscente || !rettIcona(i, r)) continue;
            char t[400]; snprintf(t, sizeof t, "prova: icona %zu %ls [%ls] finestre %zu a %ld,%ld,%ld,%ld", i, voci[i].nome.c_str(), voci[i].exe.c_str(), voci[i].finestre.size(), r.left, r.top, r.right, r.bottom);
            scrivi(t);
        }
    }
private:
    // icona i del dock a riposo (senza ingrandimento), in coordinate schermo: cosi' il bersaglio del genio non si
    // muove durante l'animazione. Dock nascosto: risale per qualche istante, il tempo che la finestra entri o esca
    bool rettIcona(size_t i, RECT& out) {
        if (vuoleNascondersi) { rivelaFino = adesso() + 1.4; dirty = true; posizionaVetri(); }
        const auto pos = posizioniRiposo();
        if (i >= pos.size()) return false;
        out = aSchermo({pos[i], yBaseRiposo() - S, pos[i] + S, yBaseRiposo()});   // (sul lato del dock)
        return true;
    }

    // ---- misure (pixel) ----
    float dpi = 1, S = 48, M = 74, PAD = 8, GAP = 6, MARGINE = 8, RAGGIO = 8, altezzaDock = 64;
    RECT schermo{};
    int W = 0, H = 0;
    UINT statoBarraPrima = 0;
public:
    bool barraSalvata = true;   // StatoBarra scritto nel registro (fluidwin.cpp): senza, la barra non va a scomparsa
private:

    // ---- stato ----
    std::vector<Voce> voci;
    size_t primaNonFissata = 0;      // indice della prima app aperta ma non aggiunta alla barra (separatore)
    size_t primaFine = 0;            // indice della prima voce di fondo (pila, cestino, centro di controllo): altro separatore
    std::vector<std::wstring> ordineAperte;   // le app aperte restano nel posto in cui sono comparse la prima volta
    struct AppNascosta { std::wstring chiave, nome; };
    std::vector<HWND> finestreNascoste;   // finestre delle app nascoste dal dock (ultimo aggiornaApp): per "Mostra il desktop"
    std::vector<AppNascosta> appNascoste;

    static std::wstring chiaveNascosta(const std::wstring& exe, const std::wstring& aumid) {
        if (!aumid.empty()) return L"aumid:" + minuscolo(aumid);
        return L"exe:" + minuscolo(exe);
    }
    bool eNascosta(const std::wstring& exe, const std::wstring& aumid) const {
        const std::wstring c = chiaveNascosta(exe, aumid);
        const std::wstring ce = !exe.empty() ? L"exe:" + minuscolo(exe) : std::wstring();
        for (const auto& x : appNascoste)
            if (x.chiave == c || (!ce.empty() && x.chiave == ce)) return true;
        return false;
    }
    void caricaNascoste() {
        appNascoste.clear();
        DWORD n = 0;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"AppNascoste", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS || n < sizeof(wchar_t)) return;
        std::vector<wchar_t> b(n / sizeof(wchar_t) + 2, 0);
        DWORD sz = n;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"AppNascoste", RRF_RT_REG_MULTI_SZ, nullptr, b.data(), &sz) != ERROR_SUCCESS) return;
        for (const wchar_t* p = b.data(); *p; p += wcslen(p) + 1) {
            const std::wstring s(p);
            const size_t t = s.find(L'\t');
            if (t == std::wstring::npos || t == 0) continue;
            const std::wstring k = s.substr(0, t), nm = s.substr(t + 1);
            if (k.empty() || nm.empty()) continue;
            if (std::any_of(appNascoste.begin(), appNascoste.end(), [&](const AppNascosta& x) { return x.chiave == k; })) continue;   // (doppioni)
            appNascoste.push_back({k, nm});
        }
    }
    void salvaNascoste() const {
        if (appNascoste.empty()) {
            RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"AppNascoste");
            return;
        }
        std::vector<wchar_t> b;
        for (const auto& x : appNascoste) {
            const std::wstring s = x.chiave + L"\t" + x.nome;
            b.insert(b.end(), s.begin(), s.end());
            b.push_back(L'\0');
        }
        b.push_back(L'\0');
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"AppNascoste", REG_MULTI_SZ,
                        b.data(), (DWORD)(b.size() * sizeof(wchar_t)));
    }
    bool dirty = true, inMovimento = false, appDaAggiornare = true, nascostoSchermoIntero = false, vetroDaRiposizionare = false;
    bool appSchermoIntero = false;   // app (non gioco) a schermo intero: dock giu', risale dal bordo (schermoIntero)
    double ultimoAggiornamento = -10, ultimoT = 0, dtFotogramma = 1.0 / 180;
    bool mouseDentro = false, mouseSulDock = false; float mouseX = 0, mouseY = 0;
    double lente = 0, lenteVel = 0;  // 0 = icone normali, 1 = ingrandimento pieno (molla)
    // a scomparsa: con una finestra a schermo intero il dock scende sotto il bordo e riesce col mouse in fondo
    HMONITOR monitor = nullptr;
    HMONITOR spostamento = nullptr;   // schermo verso cui il dock sta andando (prima scende, poi si sposta e risale)
    HMONITOR bordoAltro = nullptr; double bordoAltroDa = -1;   // mouse sul bordo in basso di un altro schermo, da quando
    // impostazione: ora e data in fondo al dock, dopo il centro di controllo (larghezzaCoda)
    bool oraNelDock = false;
    bool mostraAI = false;
    bool aiNascondiCLI = false;
    std::unordered_set<HWND> aiCliFinestre;
    std::unordered_set<HWND> aiCliNascosteSwHide;
    void ripristinaCLIAINascoste() {
        for (HWND h : aiCliNascosteSwHide) {
            if (IsWindow(h) && !IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
        }
        aiCliNascosteSwHide.clear();
        aiCliFinestre.clear();
    }
    void aggiornaCLIAINascoste() {
        for (auto it = aiCliNascosteSwHide.begin(); it != aiCliNascosteSwHide.end();) {
            if (!IsWindow(*it)) it = aiCliNascosteSwHide.erase(it);
            else ++it;
        }
        if (!mostraAI || !aiNascondiCLI) {
            if (!aiCliNascosteSwHide.empty() || !aiCliFinestre.empty()) ripristinaCLIAINascoste();
            return;
        }
        aiCliFinestre = ai::finestreTerminaliAI(aiStato, aiCliNascosteSwHide);
        for (auto it = aiCliNascosteSwHide.begin(); it != aiCliNascosteSwHide.end();) {
            const HWND h = *it;
            if (!aiCliFinestre.count(h)) {
                if (IsWindow(h) && !IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
                it = aiCliNascosteSwHide.erase(it);
            } else {
                ++it;
            }
        }
        for (HWND h : aiCliFinestre) {
            if (IsWindow(h) && IsWindowVisible(h) && IsIconic(h)) {
                ShowWindow(h, SW_HIDE);
                aiCliNascosteSwHide.insert(h);
            }
        }
    }
    double presenzaOraDock = 0, velocitaOraDock = 0;
    // Testa del dock (1.3.0, notch a scomparsa): all'inizio del dock, speculare a ora e data in fondo, una capsula con la
    // musica (copertina e barrette), il timer in corso (anello e tempo che resta) e i segni di "Tieni sveglio" e "Non
    // disturbare". Col mouse sopra musica e timer mostrano i loro tasti (vedi statoTesta). Con il notch fisso non c'e'
    double testaK = 0;                // 0..1: comparsa (la larghezza entra nella disposizione, il dock si allarga)
    float largTesta = 0;              // larghezza dei contenuti (l'ultima, anche mentre sparisce)
    bool testaMusica = false, testaTimer = false, testaSveglio = false, testaSilenzio = false;   // cosa mostra (deciso in render)
    double tSveglio = -10, tSilenzio = -10;   // quando si sono accesi (rimbalzo e onda del segno)
    double kMus = 0, kTim = 0, vkMus = 0, vkTim = 0;   // 0..1: musica e timer allargati coi tasti (mouse sopra), con le velocita' delle molle
    double vTestaK = 0, pSv = 0, vSv = 0, pSi = 0, vSi = 0, pMu = 0, vMu = 0, pTi = 0, vTi = 0;   // presenze delle parti (molle)
    float scTesta = 1;                // scala con la lente del dock (come le icone vicine)
    D2D1_RECT_F rettTesta{}, rettMus{}, rettTim{};   // posti per il mouse: tutta la testa, musica, timer (vuoti se non ci sono)
    D2D1_RECT_F tastoTesta[5]{};      // indietro, play/pausa, avanti, +1 min, stop
    int tastoPremuto = -1;            // tasto premuto (-2: la testa fuori dai tasti, -1: niente)
    double evTesta = 0;
    ID2D1Bitmap* bTesta = nullptr; UINT versioneTesta = 0xFFFFFFFF;   // copertina del brano
    double ultimaMusica = -100;       // quando suonava l'ultima volta (in pausa resta qualche secondo)
    int periodoTesta = 0;             // TIMER_TESTA (ms, 0 spento): 60 con le barrette che ballano, 250 per i secondi del timer
    bool autoNascondi = true;         // impostazione: il dock scende sotto le finestre ingrandite o che lo coprono
    int sfocatura = 22, opacita = 30, saturazione = 120, luceBordo = 60;
    vetrodock::Sfondo sfondoDock;
    bool vetroComposto = false;
    float contrastoCapsule() const { return std::clamp((90 - opacita) / 82.0f, 0.0f, 1.0f); }
    int latoIcone = 42;               // impostazione: lato delle icone a riposo, px a 100%
    int distanzaIcone = 6;            // impostazione: distanza fra le icone, px a 100% (GAP)
    static constexpr float INGRANDITE = 66.0f / 42.0f;   // icone ingrandite dalla lente: proporzione fissa con quelle a riposo
    bool coloreAuto = true, fondoScuro = false;           // impostazione: colore del fondo (vedi impostaColore)
    D2D1_COLOR_F coloreFondo{};
    bool spazioRiservato = false;     // impostazione: spazio riservato in basso (appbar)...
    bool appbarOk = false;            // ... e registrato davvero presso Windows

    // registra (o toglie) il dock come appbar sul bordo in basso del suo schermo: altezza del dock con un margine sopra
    // uguale a quello sotto. Si richiama quando cambia lo schermo e quando Windows sposta le appbar (ABN_POSCHANGED)
    // Explorer riavviato: la sua registrazione dell'appbar non c'e' piu'. Si rifa' da capo (prima appbarOk restava vero
    // e le finestre ingrandite tornavano sopra il dock, R20261121-001416-S8)
public:
    void explorerRiavviato() {
        if (!appbarOk) return;
        // TaskbarCreated arriva anche senza un vero riavvio di Explorer, con la registrazione ancora valida: ABM_NEW
        // fallirebbe e appbarOk resterebbe falso con lo spazio riservato. Si toglie prima (innocuo se non c'e' piu')
        // e si rifa' da capo (R20261121-115814-S4)
        APPBARDATA ab{}; ab.cbSize = sizeof(ab); ab.hWnd = icone;
        SHAppBarMessage(ABM_REMOVE, &ab);
        appbarOk = false;
        aggiornaAppbar();
    }
private:
    void aggiornaAppbar() {
        APPBARDATA ab{}; ab.cbSize = sizeof(ab); ab.hWnd = icone;
        if (!spazioRiservato || !attivo || !icone) {
            if (appbarOk) {
                SHAppBarMessage(ABM_REMOVE, &ab); appbarOk = false;
                RegDeleteKeyValueW(HKEY_CURRENT_USER, CHIAVE_APPBAR, L"Appbar");
                scrivi("spazio del dock tolto: le finestre ingrandite arrivano in fondo");
            }
            return;
        }
        if (!appbarOk) {
            ab.uCallbackMessage = WM_APPBAR;
            if (!SHAppBarMessage(ABM_NEW, &ab)) { scrivi("spazio del dock: registrazione non riuscita"); return; }
            appbarOk = true;
            const DWORD v = (DWORD)(ULONG_PTR)icone;
            RegSetKeyValueW(HKEY_CURRENT_USER, CHIAVE_APPBAR, L"Appbar", REG_DWORD, &v, sizeof(v));
        }
        const int alto = (int)std::ceil(S + 2 * PAD + 2 * MARGINE);
        // (sul lato del dock: in alto e ai lati lo spazio si riserva su quel bordo)
        static const UINT BORDI[4] = {ABE_BOTTOM, ABE_TOP, ABE_LEFT, ABE_RIGHT};
        ab.uEdge = BORDI[std::clamp(lato, 0, 3)];
        switch (lato) {
            case 1: ab.rc = {schermo.left, schermo.top, schermo.right, schermo.top + alto}; break;
            case 2: ab.rc = {schermo.left, schermo.top, schermo.left + alto, schermo.bottom}; break;
            case 3: ab.rc = {schermo.right - alto, schermo.top, schermo.right, schermo.bottom}; break;
            default: ab.rc = {schermo.left, schermo.bottom - alto, schermo.right, schermo.bottom};
        }
        SHAppBarMessage(ABM_QUERYPOS, &ab);   // (Windows puo' spostarla accanto ad altre appbar sullo stesso bordo)
        switch (lato) {
            case 1: ab.rc.bottom = ab.rc.top + alto; break;
            case 2: ab.rc.right = ab.rc.left + alto; break;
            case 3: ab.rc.left = ab.rc.right - alto; break;
            default: ab.rc.top = ab.rc.bottom - alto;
        }
        SHAppBarMessage(ABM_SETPOS, &ab);
        if (registro) { char b[120]; snprintf(b, 120, "spazio del dock: %ld px sul lato %d (%ld,%ld-%ld,%ld)", (long)alto, lato, ab.rc.left, ab.rc.top, ab.rc.right, ab.rc.bottom); scrivi(b); }
    }
    bool vuoleNascondersi = false, rivelato = false;
    double yNascosto = 0, velNascosto = 0;   // px sotto la posizione normale (dock)
    double rivelaFino = 0, fuoriDal = -1;    // comparsa temporanea (per il genio) e da quando il mouse e' lontano
    float zonaDockL = 0, zonaDockR = 0;      // dove sta il dock (coordinate finestra), per capire a chi e' vicino il mouse
    bool timerBordoAttivo = false;
    POINT ultimoPtBordo{LONG_MIN, LONG_MIN};
    // TIMER_BORDO gira solo quando c'e' davvero un motivo per sondare il puntatore (dock nascosto/rivelato, pannello
    // aperto per i clic fuori, oppure passaggio automatico fra piu' monitor): a riposo su schermo singolo sta spento
    void aggiornaTimerBordo() {
        const bool multi = altriSchermi && GetSystemMetrics(SM_CMONITORS) > 1;
        const bool serve = attivo && !nascostoSchermoIntero && icone &&
                           (vuoleNascondersi || rivelato || spostamento != nullptr || !nessunaScheda() || multi);
        if (serve == timerBordoAttivo) return;
        timerBordoAttivo = serve;
        ultimoPtBordo = {LONG_MIN, LONG_MIN};
        if (serve) SetTimer(icone, TIMER_BORDO, 40, nullptr);
        else if (icone) KillTimer(icone, TIMER_BORDO);
    }
    // tirato dal mouse: il fondo si allunga un poco verso il puntatore
    double tiroX = 0, tiroY = 0, velTiroX = 0, velTiroY = 0;
    int sopra = -1;                  // icona sotto il mouse
    int premuta = -1;
    // Riordino trascinando (issue #23): premuta un'icona e spostato il mouse di qualche pixel, l'icona segue il mouse e
    // le vicine scivolano a farle posto. Le app aggiunte alla barra fra loro, le altre aperte fra loro; App e le icone
    // di fondo restano ferme. L'ordine delle aggiunte si salva in HKCU\Software\FluidWin (OrdineFissate, i loro
    // collegamenti; i file di Windows non si toccano), quello delle altre resta per la sessione (ordineAperte)
    float premutaX = 0;              // x della pressione (coordinate della finestra delle icone)
    bool trascinando = false;
    int trascinata = -1;             // indice della voce trascinata
    float presa = 0.5f;              // dove la si e' presa, 0..1 della larghezza dell'icona
    std::vector<std::wstring> ordineFissate;   // collegamenti delle app aggiunte, nell'ordine scelto (vuoto: quello di Windows)
    std::vector<std::wstring> ordineWidget;    // ordine scelto trascinando i widget del dock
    RECT rettVetro{}, rettVetroStato{}, rettVetroOra{}, regioneDock{}, regioneIsola{}, regioneEtichetta{};
    RECT baseVetroCentro{}, metaVetroCentro{};
    UINT larghezzaSuperficieCentro = 0;
    double aperturaVetroCentro = 0;
    bool centroDalDock = false;
    // Divisione gelatinosa Liquid Glass per dock lunghi: oltre sogliaSplitDock (px a 100% DPI) il centro di controllo
    // si stacca dal dock in 6 passaggi invece di stirarsi su tutta la larghezza del dock.
    bool centroSeparato = false;
    float sogliaSplitDock = 564.0f;
    float larghezzaIdealeCentro = 356.0f;
    float staccoCentroSeparato = 52.0f;
    float velocitaSplitCentro = 1.35f;
    vetroliquido::Ottica otticaLiquida{};
    vetroliquido::CostantiGpu ultimeCostantiLiquide{};
    POINT origineScenaLiquida{};

    void leggiTaraturaLaboratorio() {
        auto leggiMillesimi = [](const wchar_t* nome, float& destinazione, float minV, float maxV) {
            DWORD val = 0, dimVal = sizeof(val);
            if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin\\LaboratorioVetro", nome,
                             RRF_RT_REG_DWORD, nullptr, &val, &dimVal) == ERROR_SUCCESS) {
                destinazione = std::clamp(float(int(val)) / 1000.0f, minV, maxV);
            }
        };
        leggiMillesimi(L"SogliaSplit", sogliaSplitDock, 260.0f, 1600.0f);
        leggiMillesimi(L"LarghezzaCentro", larghezzaIdealeCentro, 310.0f, 520.0f);
        leggiMillesimi(L"StaccoCentro", staccoCentroSeparato, 12.0f, 96.0f);
        leggiMillesimi(L"VelocitaSplit", velocitaSplitCentro, 0.20f, 3.0f);
        leggiMillesimi(L"Spessore", otticaLiquida.spessore, 8.0f, 140.0f);
        leggiMillesimi(L"Bezel", otticaLiquida.bezel, 6.0f, 70.0f);
        leggiMillesimi(L"IOR", otticaLiquida.ior, 1.05f, 2.95f);
        leggiMillesimi(L"Dispersione", otticaLiquida.dispersione, 0.0f, 0.25f);
        leggiMillesimi(L"Speculare", otticaLiquida.speculare, 0.0f, 1.5f);
        leggiMillesimi(L"Viscosita", otticaLiquida.viscosita, 0.4f, 2.4f);
    }

    float lunghezzaBaseDock() const {
        if (IsRectEmpty(&baseVetroCentro)) return 0.0f;
        return verticale() ? float(baseVetroCentro.bottom - baseVetroCentro.top)
                           : float(baseVetroCentro.right - baseVetroCentro.left);
    }
    double durataAperturaCentro() const {
        return !centroDalDock ? 0.25 : (centroSeparato ? (0.58 / std::max(0.2, double(velocitaSplitCentro))) : 0.42);
    }
    double durataChiusuraCentro() const {
        return !centroDalDock ? 0.17 : durataAperturaCentro();
    }

    void applicaVetroCentro() {
        if (IsRectEmpty(&baseVetroCentro)) return;
        RECT meta = baseVetroCentro;
        // (centro di controllo o launcher nati dal dock: mai insieme, il launcher chiude prima il centro)
        if (centroDalDock || launcherDalDock) UnionRect(&meta, &baseVetroCentro, &metaVetroCentro);
        if (vetroComposto && (centroDalDock || launcherDalDock)) {
            // In modalita' Liquid Glass la finestra ospita l'intero ingombro dell'animazione (+ margine ombra morbida),
            // cosi' non si ridimensiona la finestra Win32 a ogni fotogramma e le spalle/goccia non vengono mai tagliate.
            RECT ingombro = meta;
            const LONG margine = std::lround(14.0f * dpi);
            InflateRect(&ingombro, margine, margine);
            aggiornaVetroSchermo(vetro, rettVetro, ingombro);
            return;
        }
        auto passo = [&](LONG a, LONG b) { return LONG(std::lround(a + (b-a)*aperturaVetroCentro)); };
        const RECT& b = baseVetroCentro;
        aggiornaVetroSchermo(vetro, rettVetro, {passo(b.left,meta.left), passo(b.top,meta.top),
                                               passo(b.right,meta.right), passo(b.bottom,meta.bottom)});
    }
    D2D1_RECT_F rettEtichetta{};
    // etichetta (nome dell'icona, data lunga sull'ora del dock o brano/timer nella testa)
    double etichettaAlfa = 0; std::wstring etichettaTesto; float etichettaCx = 0, etichettaTop = 0;

    // ---- ora, data, rete e audio ----
    D2D1_RECT_F rettOra{};           // capsula di ora e data in fondo al dock (vuota se oraNelDock e' spento)
    double evidenzaOra = 0;          // 0..1, sfondo dell'ora in fondo al dock sotto il mouse
    bool oraSopra = false, oraPremuta = false;
    std::wstring testoOra, testoData, testoDataLunga, testoNotch;
    int oraFormato = 0; bool notchGiorno = true, notchData = true;   // orologio (vedi impostaOrologio)
    const wchar_t *fontTesto = L"Segoe UI Variable Text", *fontTitoli = L"Segoe UI Variable Display";   // scelti in grafica()
    notch::Notch notch;                  // ora e data in alto al centro, come il notch del Mac e dell'iPhone (notch.h)
    std::wstring misuratoOra, misuratoData; float larghezzaOra = 0;   // ultima misura dei due testi
    float volume = 0; bool muto = false, audioOk = false;
    int rete = 0; std::wstring nomeRete;   // 0 = nessuna, 1 = cavo, 2 = Wi-Fi
    int conteggioTimer = 0;
    IMMDeviceEnumerator* audio = nullptr;
    IAudioEndpointVolume* volumeAttivo = nullptr;
    // gli avvisi del volume sono registrati davvero (RegisterControlChangeNotify puo' fallire anche se quelli dei
    // dispositivi riescono): senza, il volume si rilegge come prima a ogni giro (R20261129-012511-S2)
    bool volumeAscoltato = false;
    bool uscitaDaRileggere = true;
    HANDLE avvisiRete = nullptr;
    std::atomic<bool> reteCambiata{true};

    struct AscoltoAudio final : IMMNotificationClient, IAudioEndpointVolumeCallback {
        std::atomic<ULONG> ref{1};
        std::atomic<bool> uscitaCambiata{true};
        std::atomic<bool> volumeCambiato{true};
        virtual ~AscoltoAudio() = default;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (!ppv) return E_POINTER;
            if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
                *ppv = static_cast<IMMNotificationClient*>(this); AddRef(); return S_OK;
            }
            if (riid == __uuidof(IAudioEndpointVolumeCallback)) {
                *ppv = static_cast<IAudioEndpointVolumeCallback*>(this); AddRef(); return S_OK;
            }
            *ppv = nullptr; return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ref.fetch_add(1, std::memory_order_relaxed) + 1; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG r = ref.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (r == 0) delete this;
            return r;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { uscitaCambiata.store(true, std::memory_order_relaxed); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { uscitaCambiata.store(true, std::memory_order_relaxed); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { uscitaCambiata.store(true, std::memory_order_relaxed); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
            if (flow == eRender && role == eConsole) {
                uscitaCambiata.store(true, std::memory_order_relaxed);
                volumeCambiato.store(true, std::memory_order_relaxed);
            }
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override {
            volumeCambiato.store(true, std::memory_order_relaxed);
            return S_OK;
        }
    };
    AscoltoAudio* ascoltoAudio = nullptr;

    static VOID NETIOAPI_API_ notificaRete(PVOID contesto, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE) {
        if (contesto) static_cast<Motore*>(contesto)->reteCambiata.store(true, std::memory_order_relaxed);
    }

    void agganciaVolumeAudio() {
        if (volumeAttivo) {
            if (ascoltoAudio) volumeAttivo->UnregisterControlChangeNotify(ascoltoAudio);
            volumeAttivo->Release();
            volumeAttivo = nullptr;
        }
        volumeAttivo = volumeDispositivo();
        volumeAscoltato = volumeAttivo && ascoltoAudio && SUCCEEDED(volumeAttivo->RegisterControlChangeNotify(ascoltoAudio));
        if (volumeAttivo && ascoltoAudio && !volumeAscoltato && registro) scrivi("audio: avvisi del volume non registrati, il volume si rilegge a ogni giro");
    }

    void avviaAudio() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&audio))) || !audio) return;
        ascoltoAudio = new AscoltoAudio();
        if (FAILED(audio->RegisterEndpointNotificationCallback(ascoltoAudio))) {
            ascoltoAudio->Release();
            ascoltoAudio = nullptr;
        }
        agganciaVolumeAudio();
    }

    void chiudiAudio() {
        if (volumeAttivo) {
            if (ascoltoAudio) volumeAttivo->UnregisterControlChangeNotify(ascoltoAudio);
            volumeAttivo->Release();
            volumeAttivo = nullptr;
        }
        if (audio) {
            if (ascoltoAudio) audio->UnregisterEndpointNotificationCallback(ascoltoAudio);
            audio->Release();
            audio = nullptr;
        }
        if (ascoltoAudio) {
            ascoltoAudio->Release();
            ascoltoAudio = nullptr;
        }
    }

    // ---- grafica ----
    ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain1* sc = nullptr; IDCompositionDevice* dcomp = nullptr; IDCompositionTarget* target = nullptr; IDCompositionVisual* visual = nullptr;
    ID2D1Factory1* f2d = nullptr; ID2D1Device* d2dev = nullptr; ID2D1DeviceContext* dc = nullptr; ID2D1Bitmap1* bersaglio = nullptr;
    IDWriteFactory* fdw = nullptr; IDWriteTextFormat *testo = nullptr, *fmtOra = nullptr, *fmtData = nullptr;
    ID2D1SolidColorBrush* pennello = nullptr;
    ID2D1StrokeStyle* tratto = nullptr;   // estremi arrotondati, per i simboli

    // tema chiaro/scuro: dal registro al massimo 4 volte al secondo (prima lo si leggeva a ogni fotogramma)
    static bool temaScuro(bool rileggi = false) {
        static bool scuro = false; static ULONGLONG letto = 0;
        const ULONGLONG ora = GetTickCount64();
        if (!rileggi && letto && ora - letto < 250) return scuro;
        DWORD v = 1, n = sizeof(v);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n);
        scuro = v == 0; letto = ora;
        return scuro;
    }

    // Vetro del dock scuro: dal tema col colore automatico, altrimenti da quanto e' chiaro il colore scelto. I pannelli e
    // il launcher nati dal dock ci disegnano sopra: le loro scritte devono seguire il vetro, non il tema (col colore
    // scelto scuro, #2C2C2E, e il tema chiaro, scritte e riquadri scuri su vetro scuro: segnalato dall'utente)
    bool vetroScuro() const { return coloreAuto ? temaScuro() : fondoScuro; }
    // 0 chiaro .. 1 scuro, sfumato in 0,35 s quando cambia (cambio di tema dal centro o dalle Impostazioni: prima un
    // taglio netto). Basato sull'orologio: chiamarlo piu' volte nello stesso fotogramma non lo fa avanzare di piu'
    double kVetro = -1, tKVetro = 0;
    double kScuroVetro() {
        const double obj = vetroScuro() ? 1.0 : 0.0, t = adesso();
        if (kVetro < 0) { kVetro = obj; tKVetro = t; return obj; }
        const double passo = std::clamp(t - tKVetro, 0.0, 0.1) / 0.35;
        tKVetro = t;
        kVetro = std::abs(obj - kVetro) <= passo ? obj : kVetro + (obj > kVetro ? passo : -passo);
        return kVetro;
    }
    bool vetroInTransizione() { return kScuroVetro() != (vetroScuro() ? 1.0 : 0.0); }

    HWND creaSfondoDock(HINSTANCE inst) {
        HWND h = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TRANSPARENT,
                                 L"FluidWin.DockVetro", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
        if (h && sfondoDock.avvia(h)) {
            BOOL niente = TRUE; DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
            int angoli = 1; DwmSetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &angoli, sizeof(angoli));
            vetroComposto = true;
            return h;
        }
        sfondoDock.chiudi();
        if (h) DestroyWindow(h);
        scrivi("vetro del dock: composizione non disponibile, uso acrilico di Windows");
        return creaVetro(inst);
    }

    HWND creaVetro(HINSTANCE inst) {
        HWND v = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                                 L"FluidWin.DockVetro", L"", WS_POPUP | WS_THICKFRAME, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
        SetLayeredWindowAttributes(v, 0, 255, LWA_ALPHA);
        MARGINS mg{-1, -1, -1, -1}; DwmExtendFrameIntoClientArea(v, &mg);
        BOOL scuro = temaScuro(); DwmSetWindowAttribute(v, DWMWA_USE_IMMERSIVE_DARK_MODE, &scuro, sizeof(scuro));
        int tipo = 3; DwmSetWindowAttribute(v, DWMWA_SYSTEMBACKDROP_TYPE, &tipo, sizeof(tipo));
        raggio::registra(v);   // angoli: quelli dell'impostazione "Angoli" (anche cambiandola dopo)
        BOOL niente = TRUE; DwmSetWindowAttribute(v, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
        return v;
    }

    bool grafica() {
        // la device di Direct3D condivisa con genio e gelatina (gpu.h): una sola per tutto FluidWin
        dev = gpu::condivisa().dev; ctx = gpu::condivisa().ctx;
        if (!dev) return false;
        dev->AddRef(); ctx->AddRef();
        // Ogni passo puo' fallire: un errore da' false (FluidWin va avanti senza dock), mai un puntatore nullo usato
        // alla riga dopo (audit FW-AUDIT-004). Gli oggetti locali si rilasciano qui; quelli nei membri restano fino
        // all'uscita (succede una volta, all'avvio)
        IDXGIDevice1* dd = nullptr;
        if (FAILED(dev->QueryInterface(__uuidof(IDXGIDevice1), (void**)&dd)) || !dd) return false;
        dd->SetMaximumFrameLatency(1);
        IDXGIFactory2* fab = nullptr;
        if (FAILED(CreateDXGIFactory2(0, __uuidof(IDXGIFactory2), (void**)&fab))) { dd->Release(); return false; }
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = finW(); sd.Height = finH(); sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        const HRESULT hsc = fab->CreateSwapChainForComposition(dev, &sd, nullptr, &sc);
        fab->Release();
        if (FAILED(hsc) || FAILED(DCompositionCreateDevice(dd, __uuidof(IDCompositionDevice), (void**)&dcomp))) { dd->Release(); return false; }
        if (FAILED(dcomp->CreateTargetForHwnd(icone, TRUE, &target)) || FAILED(dcomp->CreateVisual(&visual))) { dd->Release(); return false; }
        visual->SetContent(sc); target->SetRoot(visual); dcomp->Commit();

        D2D1_FACTORY_OPTIONS fo{};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo, (void**)&f2d))) { dd->Release(); return false; }
        creaLogoControllo();
        creaGeometrieSimboli();
        const HRESULT hd2 = f2d->CreateDevice(dd, &d2dev);
        dd->Release();
        if (FAILED(hd2) || FAILED(d2dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) return false;
        IDXGISurface* sup = nullptr;
        if (FAILED(sc->GetBuffer(0, __uuidof(IDXGISurface), (void**)&sup)) || !sup) return false;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        const HRESULT hbm = dc->CreateBitmapFromDxgiSurface(sup, &bp, &bersaglio); sup->Release();
        if (FAILED(hbm)) return false;
        dc->SetTarget(bersaglio);
        if (FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &pennello))) return false;
        if (FAILED(f2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                      D2D1_LINE_JOIN_ROUND), nullptr, 0, &tratto))) return false;

        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&fdw)) || !fdw) return false;
        bool fontOk = true;   // un formato non creato: niente dock (lo usano tutti i disegni senza controlli)
        auto formato = [&](const wchar_t* font, DWRITE_FONT_WEIGHT peso, float px, IDWriteTextFormat** out) {
            if (FAILED(fdw->CreateTextFormat(font, nullptr, peso, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, px * dpi, L"it-it", out)) || !*out) {
                // ripiego su Segoe UI (c'e' sempre): solo se manca anche quello il dock non parte
                if (FAILED(fdw->CreateTextFormat(L"Segoe UI", nullptr, peso, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, px * dpi, L"it-it", out)) || !*out) { fontOk = false; return; }
            }
            testi::allinea(*out, DWRITE_TEXT_ALIGNMENT_CENTER);   // (in arabo da destra a sinistra, vedi testi.h)
            (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        // font dell'interfaccia: Inter se e' installato (il piu' vicino a quello di iOS), altrimenti Segoe UI Variable
        const wchar_t *fTesto = L"Segoe UI Variable Text", *fTitoli = L"Segoe UI Variable Display";
        {
            IDWriteFontCollection* sys = nullptr; fdw->GetSystemFontCollection(&sys, TRUE);
            auto esiste = [&](const wchar_t* n) { UINT32 i = 0; BOOL e = FALSE; if (sys) sys->FindFamilyName(n, &i, &e); return e == TRUE; };
            for (const wchar_t* n : {L"Inter Variable", L"Inter Variable Text", L"Inter"}) if (esiste(n)) { fTesto = fTitoli = n; break; }
            for (const wchar_t* n : {L"Inter Variable Display", L"Inter Display"}) if (esiste(n)) { fTitoli = n; break; }
            if (sys) sys->Release();
            if (registro) { char b[160]; snprintf(b, 160, "font: testo %ls, titoli %ls", fTesto, fTitoli); scrivi(b); }
        fontTesto = fTesto; fontTitoli = fTitoli;
        }
        formato(fTesto, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, &testo);
        formato(fTitoli, DWRITE_FONT_WEIGHT_SEMI_BOLD, 15.0f, &fmtOra);
        formato(fTesto, DWRITE_FONT_WEIGHT_NORMAL, 11.5f, &fmtData);
        // testi dei pannelli: allineati a sinistra, con "..." se non entrano
        auto sinistra = [&](const wchar_t* font, DWRITE_FONT_WEIGHT peso, float px, IDWriteTextFormat** out) {
            formato(font, peso, px, out); testi::allinea(*out, DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        sinistra(fTitoli, DWRITE_FONT_WEIGHT_SEMI_BOLD, 15.0f, &fmtTitolo);
        sinistra(fTitoli, DWRITE_FONT_WEIGHT_SEMI_BOLD, 34.0f, &fmtGrande);
        sinistra(fTesto, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, &fmtVoce);
        sinistra(fTesto, DWRITE_FONT_WEIGHT_NORMAL, 11.5f, &fmtSotto);
        sinistra(fTesto, DWRITE_FONT_WEIGHT_MEDIUM, 13.0f, &fmtNotizia);   // titoli delle notizie: a capo, al massimo due righe
        formato(fTesto, DWRITE_FONT_WEIGHT_NORMAL, 11.0f, &fmtNome);
        if (!fontOk) return false;
        fmtNotizia->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP); fmtNotizia->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        fmtNotizia->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 17.0f * dpi, 13.5f * dpi);   // righe fisse: ne entrano esattamente due
        const DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        for (IDWriteTextFormat* f : {fmtNome, fmtSotto, fmtVoce, fmtNotizia}) {
            IDWriteInlineObject* punti = nullptr;
            if (SUCCEEDED(fdw->CreateEllipsisTrimmingSign(f, &punti))) { f->SetTrimming(&tr, punti); punti->Release(); }
        }
        return true;
    }

    // ---- icone ----
    // pixel dell'icona (premoltiplicati), senza Direct2D: si puo' chiamare anche da un altro thread
    static bool pixelIcona(const std::wstring& percorso, int lato, int& w, int& h, std::vector<UINT>& px) {
        IShellItemImageFactory* fab = nullptr;
        if (FAILED(SHCreateItemFromParsingName(percorso.c_str(), nullptr, IID_PPV_ARGS(&fab)))) return false;
        HBITMAP hb = nullptr;
        HRESULT hr = fab->GetImage({lato, lato}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hb);
        fab->Release();
        if (FAILED(hr) || !hb) return false;
        BITMAP bm{}; GetObject(hb, sizeof(bm), &bm);
        w = bm.bmWidth; h = bm.bmHeight;
        px.assign((size_t)w * h, 0);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        HDC scr = GetDC(nullptr); GetDIBits(scr, hb, 0, h, px.data(), &bi, DIB_RGB_COLORS); ReleaseDC(nullptr, scr);
        DeleteObject(hb);
        bool alfa = false;
        for (UINT p : px) if (p >> 24) { alfa = true; break; }
        // GetImage restituisce colori non premoltiplicati: Direct2D li vuole premoltiplicati
        for (UINT& p : px) {
            UINT a = alfa ? (p >> 24) : 255;
            UINT r = ((p >> 16) & 255) * a / 255, g = ((p >> 8) & 255) * a / 255, b = (p & 255) * a / 255;
            p = (a << 24) | (r << 16) | (g << 8) | b;
        }
        return true;
    }

    ID2D1Bitmap1* bitmapDaPixel(int w, int h, const std::vector<UINT>& px) {
        ID2D1Bitmap1* out = nullptr;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        dc->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, &bp, &out);
        return out;
    }

    ID2D1Bitmap1* caricaIcona(const std::wstring& percorso, int lato = 256) {
        Cronometro cr(this, "caricaIcona");
        int w = 0, h = 0; std::vector<UINT> px;
        if (!pixelIcona(percorso, lato, w, h, px)) return nullptr;
        ID2D1Bitmap1* out = nullptr;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        dc->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, &bp, &out);
        return out;
    }

    Voce* voceDi(HWND h) {
        for (auto& v : voci) if (!v.uscente) for (HWND f : v.finestre) if (f == h) return &v;
        return nullptr;
    }

    static bool finestraDaDock(HWND h) {
        if (!IsWindowVisible(h) || GetAncestor(h, GA_ROOT) != h) return false;
        const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & WS_EX_TOOLWINDOW) return false;
        if (GetWindow(h, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return false;
        DWORD cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof(cl));
        if (cl) return false;
        wchar_t c[64]; GetClassNameW(h, c, 64);
        if (!wcscmp(c, L"Shell_TrayWnd") || !wcscmp(c, L"Progman") || !wcscmp(c, L"WorkerW") ||
            !wcscmp(c, L"FluidWin.DockIcone") || !wcscmp(c, L"FluidWin.DockVetro") || !wcscmp(c, L"Windows.UI.Core.CoreWindow")) return false;
        // senza titolo di solito non e' una finestra d'app, ma con WS_EX_APPWINDOW la barra di Windows la mostra lo
        // stesso: alcune app (Mailbird, Avalonia) non danno un titolo alla finestra principale, e senza questa il dock
        // non la vedeva e a ogni clic rilanciava l'app
        if (GetWindowTextLengthW(h) == 0 && !(ex & WS_EX_APPWINDOW)) return false;
        return true;
    }

    static std::wstring chiave(const Voce& v) { return (v.exe.empty() || v.avvio.rfind(L"shell:", 0) == 0) ? v.avvio : v.exe; }
    // cosa apre il clic: il pacchetto (collegamento dello Store vecchio), l'exe di adesso (Squirrel, versione
    // cancellata) o il collegamento
    static const std::wstring& daAprire(const Voce& v) { return !v.pacchetto.empty() ? v.pacchetto : !v.ripiego.empty() ? v.ripiego : v.avvio; }
    // ... e con quali argomenti: solo per il ripiego, che sostituisce il collegamento e ne perderebbe gli argomenti
    // (il collegamento e il pacchetto li hanno gia', R20261121-230321-S3)
    static const wchar_t* argomentiDaAprire(const Voce& v) {
        return v.pacchetto.empty() && !v.ripiego.empty() && !v.argomenti.empty() ? v.argomenti.c_str() : nullptr;
    }
    // ... e da quale cartella: quella dell'exe, con le maiuscole vere. Prima non se ne passava nessuna e l'app ereditava
    // quella di FluidWin (System32 se avviato con Windows): G-Helper partiva senza finestra e chiudeva quella gia' aperta
    // (#39). Un collegamento con una cartella sua tiene la sua: ShellExecute usa questa solo se manca (provato con
    // sviluppo\prove\finto_ghelper.cpp). I pacchetti dello Store non ne hanno bisogno
    static std::wstring cartellaDaAprire(const Voce& v) {
        if (!v.pacchetto.empty()) return L"";
        return cartellaDi(percorsoVero(!v.ripiego.empty() ? v.ripiego : v.exe));
    }
    // apre la voce: il collegamento, il pacchetto o l'exe (con le maiuscole vere anche lui: aperto da un percorso in
    // minuscolo, l'exe vede la sua cartella con maiuscole diverse da quella di lavoro, provato come sopra)
    static void apriVoce(const Voce& v) {
        const std::wstring cartella = cartellaDaAprire(v);
        ShellExecuteW(nullptr, L"open", percorsoVero(daAprire(v)).c_str(), argomentiDaAprire(v), cartella.empty() ? nullptr : cartella.c_str(), SW_SHOWNORMAL);
    }
    // la voce trascinata, senza ambiguita': le aggiunte per collegamento (due collegamenti allo stesso exe, per esempio
    // due profili di un browser, sono due icone: con chiave() si ritrovava l'ultima, R20261120-013029-S1); le altre per
    // chiave, come le raggruppa aggiornaApp
    static std::wstring identita(const Voce& v) { return v.fissata ? L"F:" + v.avvio : L"A:" + chiave(v); }

    // ---- app fissate ----
    // Leggerle costa: ogni collegamento aperto dalla shell, ~5 ms l'uno (24 ms con 5 fissate, misurato con la 1.4.0,
    // quando si rileggevano nel thread principale dentro aggiornaApp una volta al minuto). Ora le legge un thread di
    // lavoro (leggiFissate, senza toccare lo stato del dock) e il dock usa la copia di prima finche' non arriva quella
    // nuova; solo la prima lettura, all'avvio, e' qui, per avere subito le icone. Si rileggono quando la cartella o la
    // lista di Windows cambiano (controllaFissate, anche dal timer: prima un collegamento nuovo aspettava un evento delle
    // finestre) o dopo un minuto (un .lnk cambiato senza toccare la cartella, R20261121-001416-S14)
    std::vector<Voce> fissateCache;                 // le app fissate (senza icone ne' finestre)
    ULONGLONG fissateT = 0, fissateTBand = 0; double fissateLette = -1e9; bool fissateOk = false;
    bool fissateInLettura = false;                  // una lettura nel thread di lavoro: una alla volta
    bool fissateCartellaLetta = false;              // la cartella si leggeva all'ultima lettura (se cambia, si rilegge)
    unsigned fissateVersione = 0;                   // cresce con invalidaFissate: una lettura partita prima non vale
    std::wstring cartellaFissate;                   // User Pinned\TaskBar\ (calcolata una volta)
public:
    // diagnostica delle app fissate (ultima lettura): lista di Windows letta, voci per tipo, scartate
    struct DiagFissate { bool lista = false; int collegamenti = 0, pacchetto = 0, squirrel = 0, morte = 0, doppie = 0, scartate = 0, iconeRotte = 0; } diagFissate;
private:
    struct LetturaFissate { std::vector<Voce> voci; DiagFissate diag; std::vector<std::string> righe; };

    // la cartella e la chiave Taskband sono cambiate? (ora di scrittura: due chiamate di sistema, nessun file aperto)
    static void statoFissate(const std::wstring& dir, bool& letta, ULONGLONG& tCart, ULONGLONG& tBand) {
        WIN32_FILE_ATTRIBUTE_DATA ad{};
        letta = GetFileAttributesExW(dir.c_str(), GetFileExInfoStandard, &ad);
        tCart = letta ? ((ULONGLONG)ad.ftLastWriteTime.dwHighDateTime << 32) | ad.ftLastWriteTime.dwLowDateTime : 0;
        // (anche la lista di Windows: fissare un'app di pacchetto non tocca la cartella, solo la chiave Taskband)
        tBand = 0;
        HKEY k = nullptr; FILETIME ft{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Taskband", 0, KEY_READ, &k) == ERROR_SUCCESS) {
            if (RegQueryInfoKeyW(k, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &ft) == ERROR_SUCCESS)
                tBand = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
            RegCloseKey(k);
        }
    }

    // Legge le app fissate, nell'ordine della barra di Windows. Va anche in un thread di lavoro (COM inizializzato):
    // usa solo i suoi argomenti (nascoste: le chiavi di appNascoste, copiate) e funzioni senza stato del dock
    static LetturaFissate leggiFissate(const std::wstring& dir, const std::vector<std::wstring>& nascoste) {
        LetturaFissate r;
        std::vector<Voce>& nuove = r.voci;
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW((dir + L"*.lnk").c_str(), &fd);
        std::vector<std::pair<ULONGLONG, std::wstring>> lnk;
        if (fh != INVALID_HANDLE_VALUE) {
            do lnk.push_back({((ULONGLONG)fd.ftCreationTime.dwHighDateTime << 32) | fd.ftCreationTime.dwLowDateTime, dir + fd.cFileName});
            while (FindNextFileW(fh, &fd));
            FindClose(fh);
        }
        std::sort(lnk.begin(), lnk.end());
        // Ordine e voci come la barra di Windows (fissateWindows): prima la sua lista (collegamenti che ci sono
        // ancora e app di pacchetto), poi i collegamenti che stanno solo nella cartella (quelli di "Aggiungi al
        // dock", e i resti lasciati da installazioni e aggiornamenti: questi si scartano sotto se non aprono nulla
        // o sono doppi). Senza la lista (valore mancante o di forma diversa) solo la cartella, come prima
        struct Candidata { std::wstring lnk, aumid, nome; bool daWindows; };
        std::vector<Candidata> cand;
        std::vector<FissataWindows> win;
        const bool winOk = fissateWindows(win);
        if (winOk)
            for (auto& f : win) {
                if (!f.lnk.empty()) {
                    bool c = false;
                    for (auto& l : lnk) if (!_wcsicmp(l.second.c_str(), f.lnk.c_str())) { c = true; break; }
                    if (!c) continue;   // (tolto dalla cartella, per esempio con "Rimuovi dal dock")
                }
                cand.push_back({f.lnk, f.aumid, f.nome, true});
            }
        for (auto& l : lnk) {
            bool gia = false;
            for (auto& c : cand) if (!_wcsicmp(c.lnk.c_str(), l.second.c_str())) { gia = true; break; }
            if (!gia) cand.push_back({l.second, L"", L"", false});
        }
        r.diag.lista = winOk;
        // (le righe del registro le scrive il thread principale, quando la lettura arriva)
        auto scrivi1 = [&](const char* cosa, const std::wstring& n) { char b[300]; snprintf(b, 300, "fissata %s: %ls", cosa, n.c_str()); r.righe.emplace_back(b); };
        // destinazione che non esiste (e niente con cui sostituirla): il clic non aprirebbe nulla
        auto morta = [](const Voce& x) {
            return x.avvio.size() > 4 && !x.exe.empty() && x.pacchetto.empty() && x.ripiego.empty() &&
                   GetFileAttributesW(x.exe.c_str()) == INVALID_FILE_ATTRIBUTES;
        };
        for (auto& c : cand) {
            Voce v; v.fissata = true;
            if (c.lnk.empty()) {   // app di pacchetto fissata in Windows: si apre e prende l'icona dalla cartella delle app
                v.avvio = L"shell:AppsFolder\\" + c.aumid; v.aumid = c.aumid;
                IShellItem* si = nullptr;
                if (FAILED(SHCreateItemFromParsingName(v.avvio.c_str(), nullptr, IID_PPV_ARGS(&si))) || !si) {
                    r.diag.scartate++; scrivi1("app di pacchetto non installata, scartata", v.avvio); continue;
                }
                v.nome = c.nome;
                if (v.nome.empty()) {
                    wchar_t* s = nullptr;
                    if (SUCCEEDED(si->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s) { v.nome = s; CoTaskMemFree(s); }
                }
                si->Release();
                if (v.nome.empty()) v.nome = c.aumid;
                // (come eNascosta con l'exe vuoto: la chiave dell'AUMID)
                if (std::find(nascoste.begin(), nascoste.end(), chiaveNascosta(L"", c.aumid)) != nascoste.end()) continue;
                r.diag.pacchetto++; scrivi1("app di pacchetto", v.avvio);
                bool doppia = false;
                for (const Voce& x : nuove) if (!x.aumid.empty() && !_wcsicmp(x.aumid.c_str(), v.aumid.c_str())) { doppia = true; break; }
                if (doppia) { r.diag.doppie++; scrivi1("doppia, scartata", v.avvio); continue; }
                nuove.push_back(std::move(v));
                continue;
            }
            const std::wstring& p = c.lnk;
            v.avvio = p;
            v.nome = p.substr(p.find_last_of(L'\\') + 1); v.nome = v.nome.substr(0, v.nome.size() - 4);
            IShellLinkW* sl = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) {
                IPersistFile* pf = nullptr;
                if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf))) && SUCCEEDED(pf->Load(p.c_str(), STGM_READ))) {
                    wchar_t dest[MAX_PATH] = L"";
                    if (SUCCEEDED(sl->GetPath(dest, MAX_PATH, nullptr, SLGP_RAWPATH))) {
                        // (espanso per intero: con un risultato piu' lungo del buffer, o un errore, il buffer non
                        // e' una stringa valida, R20261121-001416-S4)
                        const DWORD serve = ExpandEnvironmentStringsW(dest, nullptr, 0);
                        std::wstring esp(serve ? serve : 1, L'\0');
                        const DWORD fatti = serve ? ExpandEnvironmentStringsW(dest, esp.data(), serve) : 0;
                        esp.resize(fatti && fatti <= serve ? fatti - 1 : 0);
                        v.exe = minuscolo(esp.empty() ? std::wstring(dest) : esp);
                        wchar_t arg[1024] = L"";
                        if (SUCCEEDED(sl->GetArguments(arg, 1024))) { v.argomenti = arg; exeSquirrel(v.exe, arg, v.sqPrima, v.sqDopo); }
                    }
                    wchar_t ic[MAX_PATH] = L""; int ii = 0;
                    if (SUCCEEDED(sl->GetIconLocation(ic, MAX_PATH, &ii)) && ic[0]) {
                        wchar_t icEsp[MAX_PATH] = L"";
                        const DWORD k = ExpandEnvironmentStringsW(ic, icEsp, MAX_PATH);
                        v.iconaRotta = k && k <= MAX_PATH && GetFileAttributesW(icEsp) == INVALID_FILE_ATTRIBUTES;
                    }
                    IPropertyStore* ps = nullptr;
                    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&ps)))) {
                        PROPVARIANT pv; PropVariantInit(&pv);
                        if (SUCCEEDED(ps->GetValue(PKEY_AppUserModel_ID, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) v.aumid = pv.pwszVal;
                        PropVariantClear(&pv); ps->Release();
                    }
                }
                if (pf) pf->Release();
                sl->Release();
            }
            // Esplora file: il collegamento non ha un exe (punta a una cartella della shell), solo l'AUMID; le sue
            // finestre invece non hanno AUMID. Senza questo comparivano due icone: "File Explorer" e "Windows Explorer"
            if (v.exe.empty() && v.aumid == L"Microsoft.Windows.Explorer") {
                wchar_t w[MAX_PATH]; if (GetWindowsDirectoryW(w, MAX_PATH)) v.exe = minuscolo(std::wstring(w) + L"\\explorer.exe");
            }
            // app di pacchetto aggiornata dopo che la si e' fissata: l'exe del collegamento non c'e' piu' (niente
            // icona, il clic non la apre). Si apre (e prende l'icona) dalla cartella delle app, che vale per ogni
            // versione. Solo in questo caso: la prima volta avvioPacchetto elenca tutte le app (~1 s)
            if (v.exe.find(L"\\windowsapps\\") != std::wstring::npos && GetFileAttributesW(v.exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
                v.pacchetto = avvioPacchetto(v.exe);
                if (v.aumid.empty() && v.pacchetto.size() > 17) v.aumid = v.pacchetto.substr(17);   // dopo "shell:AppsFolder\"
            }
            // Squirrel fissato mentre era aperto: il collegamento punta a "app-<versione>\x.exe", cancellata dal
            // primo aggiornamento. Si riconoscono le finestre di ogni versione e si apre quella di adesso
            if (!v.exe.empty() && v.sqPrima.empty() && v.pacchetto.empty() && GetFileAttributesW(v.exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
                std::wstring att;
                if (squirrelVersione(v.exe, v.sqPrima, v.sqDopo, att)) { v.ripiego = att; r.diag.squirrel++; scrivi1("Squirrel di una versione cancellata", v.nome + L" -> " + att); }
            }
            const bool vuota = morta(v);
            if (vuota) r.diag.morte++;
            // fuori dalla lista di Windows e senza destinazione: un resto (la barra di Windows non la mostra)
            if (vuota && winOk && !c.daWindows) { r.diag.scartate++; scrivi1("senza destinazione e fuori dalla lista di Windows, scartata", v.nome); continue; }
            // doppia: stesso AUMID di una gia' presa, e una delle due senza destinazione (prima quella prendeva le
            // finestre e l'icona giusta restava vuota accanto) oppure stessa destinazione e stessi argomenti. Due
            // collegamenti vivi con lo stesso AUMID ma argomenti diversi (due profili di un browser) restano due
            // icone (R20261121-230321-S1: prima bastava l'AUMID, e un profilo spariva)
            size_t doppia = SIZE_MAX;
            if (!v.aumid.empty())
                for (size_t k = 0; k < nuove.size(); k++) {
                    const Voce& x = nuove[k];
                    if (x.aumid.empty() || _wcsicmp(x.aumid.c_str(), v.aumid.c_str()) != 0) continue;
                    if (vuota || morta(x) || (x.exe == v.exe && x.argomenti == v.argomenti)) { doppia = k; break; }
                }
            if (doppia != SIZE_MAX) {
                r.diag.doppie++;
                if (morta(nuove[doppia]) && !vuota) { scrivi1("doppia, sostituisce quella senza destinazione", v.nome); nuove[doppia] = std::move(v); }
                else scrivi1("doppia, scartata", v.nome);
                continue;
            }
            r.diag.collegamenti++;
            if (v.iconaRotta) r.diag.iconeRotte++;
            scrivi1(c.daWindows ? "dalla barra di Windows" : "solo nella cartella", v.nome + (vuota ? L" (senza destinazione)" : L"") + (v.iconaRotta ? L" (file dell'icona mancante: icona dall'exe)" : L""));
            nuove.push_back(std::move(v));
        }
        return r;
    }

    // Rilegge le fissate se serve: cartella o lista di Windows cambiate, un minuto passato, o invalidaFissate.
    // subito: qui, nel thread principale (solo la prima volta); altrimenti nel thread di lavoro, una lettura alla volta
    void controllaFissate(bool subito) {
        if (fissateInLettura) return;
        if (cartellaFissate.empty()) {
            wchar_t c[MAX_PATH];
            if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, c))) return;
            cartellaFissate = std::wstring(c) + L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\";        }
        bool letta = false; ULONGLONG tCart = 0, tBand = 0;
        statoFissate(cartellaFissate, letta, tCart, tBand);
        // Una cartella che non si legge (mancante, senza permessi) e' uno stato come un altro: si rilegge quando cambia
        // o dopo un minuto. Prima la copia letta cosi' non valeva mai, e ogni lettura finita ne faceva partire subito
        // un'altra (40 in 10 s, R20261128-180847-S1)
        if (fissateOk && letta == fissateCartellaLetta && tCart == fissateT && tBand == fissateTBand && adesso() - fissateLette < 60) return;
        // (l'ora dell'ultima lettura cambia solo quando si rileggono davvero i collegamenti: prima ogni consultazione
        // la rinnovava, e un .lnk cambiato senza toccare la cartella restava vecchio per sempre, R20261121-001416-S14)
        fissateT = tCart; fissateTBand = tBand; fissateLette = adesso(); fissateCartellaLetta = letta;        std::vector<std::wstring> nascoste;
        nascoste.reserve(appNascoste.size());
        for (const auto& x : appNascoste) nascoste.push_back(x.chiave);
        const unsigned versione = fissateVersione;
        // la lettura arrivata diventa la copia del dock; se nel frattempo e' stata invalidata (app nascosta o mostrata)
        // non vale come valida, e il prossimo aggiornaApp ne chiede un'altra
        auto applica = [this, versione](LetturaFissate& r) {
            fissateCache = std::move(r.voci); diagFissate = r.diag;
            fissateOk = versione == fissateVersione;
            if (registro) for (const auto& s : r.righe) scrivi(s.c_str());
        };
        if (subito) { LetturaFissate r = leggiFissate(cartellaFissate, nascoste); applica(r); return; }
        fissateInLettura = true;
        auto ris = std::make_shared<LetturaFissate>();
        // (arrivata la lettura, il dock si ricompone con la copia nuova: aggiornaApp senza la lettura costa ~0,5 ms)
        inSottofondo([ris, dir = cartellaFissate, nascoste = std::move(nascoste)] { *ris = leggiFissate(dir, nascoste); },
                     [this, ris, applica] { fissateInLettura = false; applica(*ris); appDaAggiornare = true; dirty = true; });
    }
    // le app nascoste sono cambiate: la copia delle fissate va riletta (anche se una lettura e' in corso)
    void invalidaFissate() { fissateOk = false; fissateVersione++; }
    std::unordered_map<HWND, std::pair<DWORD, std::wstring>> exeFinestre;   // finestra -> (processo, eseguibile)
    std::unordered_map<std::wstring, std::wstring> nomiExe;                 // eseguibile -> nome leggibile

    // App aggiunte alla barra (i loro collegamenti) + app con finestre aperte
    void aggiornaApp() {
        Cronometro cr(this, "aggiornaApp");
        appDaAggiornare = false; ultimoAggiornamento = ultimoT;
        // icona premuta (e trascinata): la si ritrova per nome, gli indici possono cambiare
        const std::wstring chiavePremuta = (premuta >= 0 && premuta < (int)voci.size()) ? chiave(voci[premuta]) : L"";
        const std::wstring chiaveTrascinata = (trascinando && trascinata >= 0 && trascinata < (int)voci.size()) ? identita(voci[trascinata]) : L"";
        std::vector<Voce> nuove;
        // 0) prima icona: il launcher di tutte le app (disegnata dal dock, senza finestre)
        { Voce l; l.fissata = true; l.avvio = AVVIO_LAUNCHER; l.nome = testi::t(L"App", L"App"); nuove.push_back(std::move(l)); }
        // 1) aggiunte alla barra: la copia di controllaFissate (la prima volta letta qui, poi da un thread di lavoro)
        controllaFissate(!fissateOk && fissateCache.empty() && voci.empty());
        for (const Voce& f : fissateCache) nuove.push_back(f);
        const size_t fissate = nuove.size();
        // aggiunte nell'ordine scelto trascinandole (#23); quelle non ancora in elenco (aggiunte dopo) in fondo, nel loro
        if (!ordineFissate.empty())
            std::stable_sort(nuove.begin() + 1, nuove.begin() + fissate, [&](const Voce& a, const Voce& b) {
                return std::find(ordineFissate.begin(), ordineFissate.end(), a.avvio) < std::find(ordineFissate.begin(), ordineFissate.end(), b.avvio);
            });
        // 2) finestre aperte: si agganciano all'app fissata corrispondente, o creano una nuova voce
        aggiornaCLIAINascoste();
        struct Ctx {
            std::vector<HWND> v;
            const std::unordered_set<HWND>* nascosteAI;
        } ctxF{{}, (mostraAI && aiNascondiCLI) ? &aiCliFinestre : nullptr};
        EnumWindows([](HWND h, LPARAM l) -> BOOL {
            const auto* c = (Ctx*)l;
            if (c->nascosteAI && c->nascosteAI->count(h)) return TRUE;
            if (finestraDaDock(h)) ((Ctx*)l)->v.push_back(h);
            return TRUE;
        }, (LPARAM)&ctxF);
        // eseguibile di ogni finestra: si chiede al sistema una volta sola per finestra (stesso processo)
        for (auto it = exeFinestre.begin(); it != exeFinestre.end();)
            it = std::find(ctxF.v.begin(), ctxF.v.end(), it->first) == ctxF.v.end() ? exeFinestre.erase(it) : std::next(it);
        finestreNascoste.clear();
        for (HWND h : ctxF.v) {
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            auto ef = exeFinestre.find(h);
            if (ef == exeFinestre.end() || ef->second.first != pid) ef = exeFinestre.insert_or_assign(h, std::make_pair(pid, exeProcesso(h))).first;
            const std::wstring& exe = ef->second.second;
            if (exe.empty()) continue;
            const bool appFrame = exe.find(L"applicationframehost") != std::wstring::npos;
            std::wstring id = aumidFinestra(h);
            if (id.empty() && appFrame) id = aumidAppFrame(h);
            Voce* trovata = nullptr;
            // app nascosta (PR #20): si aggancia solo a un'app aggiunta alla barra (quelle non si nascondono). Prima il
            // filtro veniva dopo la ricerca, e una nascosta che condivide l'exe con un'altra aperta ci finiva dentro,
            // a seconda dell'ordine delle finestre (R20261120-022133-S1). Le sue finestre restano per "Mostra il desktop"
            const bool nascosta = eNascosta(exe, id);
            // prima l'AUMID in tutto l'elenco, poi l'exe: due app web dello stesso browser (AUMID diversi) finivano
            // nella prima icona con quell'exe, e "Chiudi tutte le finestre" prendeva anche l'altra (R20261121-001416-S6).
            // Il ripiego sull'exe resta com'era quando l'AUMID non trova niente (niente icone doppie, issue #2)
            if (!id.empty())
                for (auto& v : nuove) {
                    if (nascosta && !v.fissata) continue;
                    if (!v.aumid.empty() && !_wcsicmp(id.c_str(), v.aumid.c_str())) { trovata = &v; break; }
                }
            if (!trovata)
                for (auto& v : nuove) {
                    if (nascosta && !v.fissata) continue;
                    if (appFrame && !id.empty() && ((!v.aumid.empty() && _wcsicmp(id.c_str(), v.aumid.c_str()) != 0) || v.avvio.rfind(L"shell:", 0) == 0)) continue;
                    if (stessoExe(v.exe, v.sqPrima, v.sqDopo, exe)) { trovata = &v; break; }
                }
            if (!trovata && nascosta) { finestreNascoste.push_back(h); continue; }
            if (!trovata) {
                Voce v; v.exe = exe; v.aumid = id;
                // app di pacchetto aperta ma non fissata (WhatsApp, Impostazioni...): si apre e prende l'icona dalla
                // cartella delle app, come le fissate. Con l'exe l'icona era quella generica di Windows (l'icona vera
                // sta nel manifesto del pacchetto, non nel file). L'AUMID di un'app di pacchetto contiene sempre "!";
                // molte finestre pero' non lo dicono: si ricava dal percorso sotto WindowsApps (avvioPacchetto)
                bool pacchettoId = !id.empty() && id.find(L'!') != std::wstring::npos;
                std::wstring avvioPac;
                if (!pacchettoId && exe.find(L"\\windowsapps\\") != std::wstring::npos) {
                    avvioPac = avvioPacchetto(exe);
                    if (avvioPac.size() > 17) { pacchettoId = true; v.aumid = avvioPac.substr(17); }
                }
                v.avvio = pacchettoId ? (avvioPac.empty() ? L"shell:AppsFolder\\" + id : avvioPac) : exe;
                const std::wstring& nk = pacchettoId ? v.avvio : exe;
                auto nm = nomiExe.find(nk);   // il nome leggibile si legge dal file una volta sola
                if (nm == nomiExe.end()) {
                    std::wstring n = pacchettoId ? nomePacchetto(v.avvio) : L"";
                    if (n.empty()) n = nomeExe(exe);
                    nm = nomiExe.emplace(nk, std::move(n)).first;
                }
                v.nome = nm->second;
                nuove.push_back(std::move(v));
                trovata = &nuove.back();
            }
            trovata->finestre.push_back(h);
        }
        // ordine stabile delle app aperte non fissate: quello di prima comparsa, non l'ordine delle finestre
        for (size_t i = fissate; i < nuove.size(); i++)
            if (std::find(ordineAperte.begin(), ordineAperte.end(), chiave(nuove[i])) == ordineAperte.end()) ordineAperte.push_back(chiave(nuove[i]));
        std::stable_sort(nuove.begin() + fissate, nuove.end(), [&](const Voce& a, const Voce& b) {
            return std::find(ordineAperte.begin(), ordineAperte.end(), chiave(a)) < std::find(ordineAperte.begin(), ordineAperte.end(), chiave(b));
        });
        // in fondo, come su macOS: la pila dei Download, il cestino e per ultimo il centro di controllo (disegnati dal dock)
        // (Download e cestino si possono nascondere dal loro menu, issue #27, PR #38 di CJKaufman: stessa lista delle app
        // nascoste, con la chiave "aumid:*pila" / "aumid:*cestino"; si rimettono da "App nascoste" come le altre)
        if (!eNascosta(L"", AVVIO_PILA)) { Voce p; p.fissata = true; p.avvio = AVVIO_PILA; p.nome = testi::t(L"Download", L"Downloads"); nuove.push_back(std::move(p)); }
        if (!eNascosta(L"", AVVIO_CESTINO)) { Voce c; c.fissata = true; c.avvio = AVVIO_CESTINO; c.nome = testi::t(L"Cestino", L"Recycle Bin"); nuove.push_back(std::move(c)); }
        {
            std::vector<Voce> widgets;
            if (mostraAI) { Voce c; c.fissata = true; c.avvio = AVVIO_AI; c.nome = testi::t(L"Monitor AI", L"AI Monitor"); widgets.push_back(std::move(c)); }
            for (const auto& w : wplugStato.widgets) {
                if (!w.abilitato) continue;
                Voce c; c.fissata = true; c.avvio = AVVIO_WPLUGIN_PREF + w.id; c.nome = w.nome;
                widgets.push_back(std::move(c));
            }
            if (!ordineWidget.empty()) {
                std::stable_sort(widgets.begin(), widgets.end(), [&](const Voce& a, const Voce& b) {
                    return std::find(ordineWidget.begin(), ordineWidget.end(), a.avvio) < std::find(ordineWidget.begin(), ordineWidget.end(), b.avvio);
                });
            }
            for (auto& wv : widgets) nuove.push_back(std::move(wv));
        }
        { Voce c; c.fissata = true; c.avvio = AVVIO_CONTROLLO; c.nome = testi::t(L"Centro di controllo", L"Control Center"); nuove.push_back(std::move(c)); }
        // icone, rimbalzi e dimensioni gia' esistenti si conservano; le voci nuove crescono da zero
        const bool primaVolta = voci.empty();
        std::vector<bool> ritrovata(voci.size(), false);
        for (auto& v : nuove) {
            bool vecchiaTrovata = false;
            for (size_t j = 0; j < voci.size(); j++) {
                Voce& vecchia = voci[j];
                if (ritrovata[j]) continue;   // anche una voce che si stava restringendo: se l'app si riapre torna a crescere
                const bool vShell = v.avvio.rfind(L"shell:", 0) == 0;
                const bool vecchiaShell = vecchia.avvio.rfind(L"shell:", 0) == 0;
                const bool stessoAvvio = (vShell && vecchiaShell) ? !_wcsicmp(vecchia.avvio.c_str(), v.avvio.c_str()) : vecchia.avvio == v.avvio;
                if (stessoAvvio || (!v.exe.empty() && !vShell && !vecchiaShell && vecchia.exe == v.exe)) {
                    v.icona = vecchia.icona; vecchia.icona = nullptr;
                    v.rimbalzoT0 = v.finestre.empty() ? vecchia.rimbalzoT0 : -1;   // l'app si e' aperta: fine del rimbalzo
                    v.sobbalzoT0 = vecchia.sobbalzoT0; v.sobbalzoDopo = vecchia.sobbalzoDopo; v.sobbalzoAmp = vecchia.sobbalzoAmp;
                    v.scala = vecchia.scala; v.dx = vecchia.dx;
                    ritrovata[j] = true; vecchiaTrovata = true;
                    break;
                }
            }
            if (!v.icona && v.avvio != AVVIO_LAUNCHER && v.avvio != AVVIO_CONTROLLO && v.avvio != AVVIO_CESTINO && v.avvio != AVVIO_AI && !eWPlugin(v.avvio)) {
                // all'avvio subito (non c'e' ancora niente da animare); poi dal thread delle icone, senza fermare il dock
                if (primaVolta) v.icona = caricaIcona(sorgenteIcona(v));
                else chiediIcona(sorgenteIcona(v), 256);
                if (!vecchiaTrovata && !primaVolta) v.scala = 0;   // voce nuova: cresce da zero
            } else if (!vecchiaTrovata && !primaVolta && eWPlugin(v.avvio)) {
                v.scala = 0;
            }
        }
        // le app chiuse restano al loro posto mentre si restringono
        size_t fissateTot = fissate;
        for (size_t j = 0; j < voci.size(); j++) {
            if (ritrovata[j]) continue;
            Voce& vecchia = voci[j];
            if (vecchia.uscente && vecchia.scala < 0.02) continue;
            vecchia.uscente = true; vecchia.finestre.clear(); vecchia.rimbalzoT0 = -1;
            size_t pos = std::min(j, nuove.size());
            // (una voce di fondo che esce, Download o cestino nascosti, non e' fra le fissate: contandola il separatore
            // fra fissate e aperte si spostava finche' l'icona si restringeva)
            if (vecchia.fissata && !voceDiFondo(vecchia.avvio)) { pos = std::min(pos, fissateTot); fissateTot++; }
            else pos = std::max(pos, fissateTot);
            ID2D1Bitmap1* ic = std::exchange(vecchia.icona, nullptr);   // l'icona passa alla voce uscente: estratta prima del move
            Voce u = std::move(vecchia);
            u.icona = ic;
            nuove.insert(nuove.begin() + pos, std::move(u));
        }
        // (un'app che si chiude puo' essere finita dopo le voci di fondo: loro restano in fondo, nel loro ordine)
        std::stable_partition(nuove.begin(), nuove.end(), [](const Voce& v) { return !voceDiFondo(v.avvio); });
        primaFine = nuove.size();
        for (size_t i = 0; i < nuove.size(); i++) if (voceDiFondo(nuove[i].avvio)) { primaFine = i; break; }
        for (auto& vecchia : voci) if (vecchia.icona) vecchia.icona->Release();
        voci = std::move(nuove);
        primaNonFissata = fissateTot;
        premuta = -1;
        if (!chiavePremuta.empty())
            for (size_t i = 0; i < voci.size(); i++) if (!voci[i].uscente && chiave(voci[i]) == chiavePremuta) premuta = (int)i;
        if (trascinando) {   // (l'app trascinata si e' chiusa nel frattempo: il trascinamento finisce)
            trascinata = -1;
            for (size_t i = 0; i < voci.size(); i++) if (!voci[i].uscente && identita(voci[i]) == chiaveTrascinata) { trascinata = (int)i; break; }
            if (trascinata < 0) fineTrascina();
        }
        sopra = -1;   // si ricalcola al prossimo fotogramma
        dirty = true;
    }

    // ---- riordino trascinando (#23) ----
    // x di ogni icona come la disegnerebbe adesso render (lente compresa, senza gli scostamenti dx)
    std::vector<float> posizioniAdesso() const { return disponi(dimensioni(posizioniRiposo())); }
    // gruppo della voce i: [inizio, fine) delle aggiunte alla barra o delle altre aperte (vuoto: non si sposta)
    std::pair<size_t, size_t> gruppo(int i) const {
        if (i < 1 || i >= (int)voci.size() || voci[i].uscente) return {0, 0};
        if (i >= (int)primaFine) {
            if (!eWidgetDock(voci[i].avvio)) return {0, 0};
            size_t a = (size_t)i, b = (size_t)i + 1;
            while (a > primaFine && !voci[a - 1].uscente && eWidgetDock(voci[a - 1].avvio)) a--;
            while (b < voci.size() && !voci[b].uscente && eWidgetDock(voci[b].avvio)) b++;
            return {a, b};
        }
        return (size_t)i < primaNonFissata ? std::make_pair((size_t)1, primaNonFissata) : std::make_pair(primaNonFissata, primaFine);
    }
    bool trascinabile(int i) const { const auto [a, b] = gruppo(i); return b > a + 1; }

    void iniziaTrascina() {
        trascinando = true; trascinata = premuta;
        premuta = -1;   // (da qui conta trascinata: niente clic al rilascio)
        const D2D1_RECT_F& r = voci[trascinata].rett;
        presa = r.right > r.left ? std::clamp((premutaX - r.left) / (r.right - r.left), 0.0f, 1.0f) : 0.5f;
        ant.chiudi();
        if (registro) { char b[200]; snprintf(b, 200, "dock: trascino %ls", voci[trascinata].nome.c_str()); scrivi(b); }
        dirty = true;
    }

    // la voce trascinata passa davanti alle vicine quando il suo centro supera il loro; le vicine scivolano (dx)
    void passoTrascina() {
        if (trascinata < 0 || trascinata >= (int)voci.size()) return;
        const auto [a, b] = gruppo(trascinata);
        if (b <= a) return;
        for (int giri = 0; giri < 40; giri++) {
            const auto riposo = posizioniRiposo();
            const float c = mouseX - presa * S + S / 2;   // centro dell'icona trascinata
            int j = -1;
            if ((size_t)trascinata + 1 < b && c > riposo[trascinata + 1] + S / 2) j = trascinata + 1;
            else if ((size_t)trascinata > a && c < riposo[trascinata - 1] + S / 2) j = trascinata - 1;
            if (j < 0) break;
            const float primaX = voci[j].rett.left;   // dove si vede adesso la vicina (ultimo disegno, lente compresa)
            std::swap(voci[trascinata], voci[j]);
            const auto dopo = posizioniAdesso();
            voci[trascinata].dx = primaX - dopo[trascinata];   // (la vicina e' ora all'indice trascinata): parte da li'
            trascinata = j;
            ricordaOrdine();
            dirty = true;
        }
    }

    // l'ordine di adesso diventa quello che aggiornaApp rispetta
    void ricordaOrdine() {
        std::vector<std::wstring> f;
        for (size_t i = 1; i < primaNonFissata && i < voci.size(); i++) if (voci[i].fissata) f.push_back(voci[i].avvio);
        // (anche quelle in elenco ma non trovate adesso, per esempio collegamenti spariti per un attimo: restano in fondo)
        for (const auto& k : ordineFissate) if (std::find(f.begin(), f.end(), k) == f.end()) f.push_back(k);
        ordineFissate = std::move(f);
        // aperte: le chiavi del gruppo, nell'ordine nuovo, al posto della prima di loro in ordineAperte
        std::vector<std::wstring> g;
        for (size_t i = primaNonFissata; i < primaFine && i < voci.size(); i++) g.push_back(chiave(voci[i]));
        size_t pos = ordineAperte.size();
        for (size_t k = 0; k < ordineAperte.size(); k++)
            if (std::find(g.begin(), g.end(), ordineAperte[k]) != g.end()) { pos = std::min(pos, k); }
        std::vector<std::wstring> r;
        for (size_t k = 0; k < ordineAperte.size(); k++) {
            if (k == pos) r.insert(r.end(), g.begin(), g.end());
            if (std::find(g.begin(), g.end(), ordineAperte[k]) == g.end()) r.push_back(ordineAperte[k]);
        }
        if (pos == ordineAperte.size()) r.insert(r.end(), g.begin(), g.end());
        ordineAperte = std::move(r);
        std::vector<std::wstring> w;
        for (size_t i = primaFine; i < voci.size(); i++) if (!voci[i].uscente && eWidgetDock(voci[i].avvio)) w.push_back(voci[i].avvio);
        for (const auto& k : ordineWidget) if (std::find(w.begin(), w.end(), k) == w.end()) w.push_back(k);
        ordineWidget = std::move(w);
    }

    // fine: l'icona si posa al suo posto scivolando da dove la si e' lasciata; l'ordine delle aggiunte si salva
    void fineTrascina() {
        if (!trascinando) return;
        trascinando = false;
        if (trascinata >= 0 && trascinata < (int)voci.size()) {
            voci[trascinata].dx = voci[trascinata].rett.left - posizioniAdesso()[trascinata];   // da dove la si vede
            const bool fissata = (size_t)trascinata < primaNonFissata;
            const bool widget = eWidgetDock(voci[trascinata].avvio);
            if (registro) { char b[200]; snprintf(b, 200, "dock: %ls posata al posto %d", voci[trascinata].nome.c_str(), trascinata); scrivi(b); }
            if (fissata) salvaOrdineFissate();
            if (widget) salvaOrdineWidget();
        }
        trascinata = -1; premuta = -1;
        if (GetCapture() == icone) ReleaseCapture();
        // il WM_MOUSELEAVE arrivato durante il trascinamento e' stato ignorato: se il mouse ora e' fuori, si esce adesso;
        // se e' dentro, si riarma l'avviso di uscita
        POINT p; GetCursorPos(&p);
        if (WindowFromPoint(p) != icone) { mouseDentro = false; mouseSulDock = false; sopra = -1; oraSopra = false; }
        else { TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, icone, 0}; TrackMouseEvent(&tm); }
        dirty = true;
    }

    // REG_MULTI_SZ: un collegamento per stringa
    void salvaOrdineFissate() const {
        std::wstring s;
        for (const auto& k : ordineFissate) { s += k; s.push_back(L'\0'); }
        s.push_back(L'\0');
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineFissate", REG_MULTI_SZ, s.data(), (DWORD)(s.size() * sizeof(wchar_t)));
    }
    void leggiOrdineFissate() {
        ordineFissate.clear();
        DWORD n = 0;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineFissate", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS || n < 4 || n > 256 * 1024) return;
        // (due zeri in piu' in fondo: la lista finisce anche se il valore e' stato scritto senza il doppio zero)
        std::vector<wchar_t> b(n / sizeof(wchar_t) + 2, L'\0');
        DWORD cap = (DWORD)((b.size() - 2) * sizeof(wchar_t));
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineFissate", RRF_RT_REG_MULTI_SZ, nullptr, b.data(), &cap) != ERROR_SUCCESS) return;
        for (const wchar_t* p = b.data(); p < b.data() + b.size() && *p; p += wcslen(p) + 1) ordineFissate.emplace_back(p);
    }
    void salvaOrdineWidget() const {
        std::wstring s;
        for (const auto& k : ordineWidget) { s += k; s.push_back(L'\0'); }
        s.push_back(L'\0');
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineWidget", REG_MULTI_SZ, s.data(), (DWORD)(s.size() * sizeof(wchar_t)));
    }
    void leggiOrdineWidget() {
        ordineWidget.clear();
        DWORD n = 0;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineWidget", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &n) != ERROR_SUCCESS || n < 4 || n > 256 * 1024) return;
        std::vector<wchar_t> b(n / sizeof(wchar_t) + 2, L'\0');
        DWORD cap = (DWORD)((b.size() - 2) * sizeof(wchar_t));
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FluidWin", L"OrdineWidget", RRF_RT_REG_MULTI_SZ, nullptr, b.data(), &cap) != ERROR_SUCCESS) return;
        for (const wchar_t* p = b.data(); p < b.data() + b.size() && *p; p += wcslen(p) + 1) ordineWidget.emplace_back(p);
    }

    // ---- lato dello schermo (impostazione "Posizione", 1.3.0, Fase 3) ----
    // Il dock si calcola sempre come se stesse in basso: x lungo il dock (0..W, W = lunghezza del bordo), y di traverso
    // (0..H, il bordo dello schermo a y = H). Queste funzioni lo portano sul lato scelto: sfondi, separatori, pallini e
    // ritagli si girano con la trasformazione base(); icone, testi e simboli restano dritti (dritto: si sposta solo il
    // loro centro). Ai lati la finestra e' piu' spessa di extraLato, lo spazio dell'etichetta accanto alle icone
    int lato = 0;   // 0 in basso, 1 in alto, 2 a sinistra, 3 a destra
    bool verticale() const { return lato >= 2; }
    int extraLato() const { return verticale() ? (int)std::ceil(360 * dpi) : 0; }
    int Hf() const { return H + extraLato(); }
    int finW() const { return verticale() ? Hf() : W; }
    int finH() const { return verticale() ? W : H; }
    int lunghezzaBordo() const { return verticale() ? (int)(schermo.bottom - schermo.top) : (int)(schermo.right - schermo.left); }
    D2D1_MATRIX_3X2_F base() const {   // logico -> finestra (Matrix3x2F: m11, m12, m21, m22, dx, dy)
        switch (lato) {
            case 1: return D2D1::Matrix3x2F(1, 0, 0, -1, 0, (float)H);
            case 2: return D2D1::Matrix3x2F(0, 1, -1, 0, (float)H, 0);
            case 3: return D2D1::Matrix3x2F(0, 1, 1, 0, (float)(Hf() - H), 0);
            default: return D2D1::Matrix3x2F::Identity();
        }
    }
    D2D1_POINT_2F fis(float x, float y) const {
        switch (lato) {
            case 1: return {x, H - y};
            case 2: return {H - y, x};
            case 3: return {y + (Hf() - H), x};
            default: return {x, y};
        }
    }
    D2D1_RECT_F fis(const D2D1_RECT_F& r) const {
        const D2D1_POINT_2F a = fis(r.left, r.top), b = fis(r.right, r.bottom);
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    }
    // finestra -> logico (il mouse)
    void logico(float X, float Y, float& x, float& y) const {
        switch (lato) {
            case 1: x = X; y = H - Y; break;
            case 2: x = Y; y = H - X; break;
            case 3: x = Y; y = X - (Hf() - H); break;
            default: x = X; y = Y;
        }
    }
    // angolo in alto a sinistra della finestra delle icone sullo schermo
    POINT origine() const {
        if (muoveDock) return origineLibera;
        switch (lato) {
            case 1: case 2: return {schermo.left, schermo.top};
            case 3: return {schermo.right - Hf(), schermo.top};
            default: return {schermo.left, schermo.bottom - H};
        }
    }
    // rettangolo logico -> schermo
    RECT aSchermo(const D2D1_RECT_F& r) const {
        const D2D1_RECT_F f = fis(r); const POINT o = origine();
        return {o.x + (LONG)std::lround(f.left), o.y + (LONG)std::lround(f.top), o.x + (LONG)std::lround(f.right), o.y + (LONG)std::lround(f.bottom)};
    }
    // punto dello schermo -> logico
    void logicoSchermo(POINT pt, float& x, float& y) const { const POINT o = origine(); logico((float)(pt.x - o.x), (float)(pt.y - o.y), x, y); }
    // disegno dritto attorno al centro logico (cx, cy), con una scala; piano() torna alla trasformazione del lato
    void dritto(float cx, float cy, float s = 1) {
        const D2D1_POINT_2F p = fis(cx, cy);
        dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s, {cx, cy}) * D2D1::Matrix3x2F::Translation(p.x - cx, p.y - cy));
    }
    void piano() { dc->SetTransform(base()); }
    void posizionaFinestra() { const POINT o = origine(); SetWindowPos(icone, HWND_TOPMOST, o.x, o.y, finW(), finH(), SWP_NOACTIVATE); }
    // il punto p dello schermo e' sul bordo del dock (o oltre, verso l'esterno) dello schermo r?
    bool sulBordo(POINT p, const RECT& r) const {
        switch (lato) {
            case 1: return p.y <= r.top + 1;
            case 2: return p.x <= r.left + 1;
            case 3: return p.x >= r.right - 2;
            default: return p.y >= r.bottom - 2;
        }
    }
    // dove si apre un menu del dock (pt: il clic, schermo): fuori dal dock, dal suo lato interno. In basso sopra il clic
    // (verso l'alto), in alto sotto il dock, ai lati accanto (a destra il menu lo sposta a sinistra, vedi menu::areaLibera).
    // Prima era sempre 100 px a sinistra del clic: col dock a sinistra finiva fuori dallo schermo, o su quello accanto
    POINT puntoMenu(POINT pt) const {
        const POINT o = origine();
        const D2D1_POINT_2F bi = fis(0, yBaseRiposo() - S - PAD - 2 * dpi);   // bordo interno del dock a riposo
        switch (lato) {
            case 1: return {pt.x - (LONG)(100 * dpi), o.y + (LONG)std::lround(bi.y + 6 * dpi)};
            case 2: return {o.x + (LONG)std::lround(bi.x + 6 * dpi), pt.y - (LONG)(20 * dpi)};
            case 3: return {o.x + (LONG)std::lround(bi.x - 6 * dpi), pt.y - (LONG)(20 * dpi)};
            default: return {pt.x - (LONG)(100 * dpi), pt.y - (LONG)(14 * dpi)};
        }
    }
    // posizione lungo il bordo del punto p dello schermo (x logica)
    float lungoBordo(POINT p) const { return verticale() ? (float)(p.y - schermo.top) : (float)(p.x - schermo.left); }

    // ---- disposizione ----
    float yBaseRiposo() const { return H - MARGINE - PAD; }                       // bordo inferiore delle icone, dock visibile
    float yBaseIcone() const { return yBaseRiposo() + (float)yNascosto; }        // ... e dove sono adesso (coordinate finestra)

    // molla smorzata a piccoli passi (zeta < 1 = rimbalza, effetto gelatina); true se si muove ancora
    bool molla(double& x, double& v, double obiettivo, double k, double zeta, double eps = 0.05) const {
        const int n = 4; const double dt = dtFotogramma / n, c = 2 * std::sqrt(k) * zeta;
        for (int i = 0; i < n; i++) { v += (k * (obiettivo - x) - c * v) * dt; x += v * dt; }
        if (std::abs(obiettivo - x) < eps && std::abs(v) < eps * 10) { x = obiettivo; v = 0; return false; }
        return true;
    }

    // dock nascosto: il mouse sul bordo in basso lo fa risalire; quando si allontana torna giu'
    // un clic fuori dal centro di controllo lo chiude anche se non ha mai avuto il primo piano (su alcuni PC Windows non
    // glielo da' e WM_ACTIVATE non arriva): non dipende piu' dal fuoco per chiudersi, e quindi nemmeno per restare aperto
    bool clicPrima = false;
    double chiusoDaClicFuori = -1;   // quando un clic fuori ha chiuso il pannello (vedi apriCentro)
    void controllaClicFuori() {
        const bool clic = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
        const bool nuovo = clic && !clicPrima;
        clicPrima = clic;
        if (!nuovo || paginaImpostazioni || nessunaScheda() || pChiusura || adesso() - pT0 < 0.15) return;
        POINT pt; GetCursorPos(&pt);
        RECT rp{}; if (pannello && GetWindowRect(pannello, &rp) && PtInRect(&rp, pt)) return;
        const RECT is = rettIsolaSchermo(), ia = rettAISchermo();
        if (PtInRect(&is, pt) || PtInRect(&ia, pt) || suIconaWPluginSchermo(pt)) return;   // l'icona del centro, AI o widget: decide il suo clic
        // l'icona del centro e la data in fondo al dock, con la stessa misura del clic del dock (iconaInPunto: mezzo
        // spazio per lato e qualche pixel in piu'; oraInPunto): decide il loro clic, che chiude il pannello. Prima qui
        // contava solo l'icona stretta e la data per niente: un clic sulla data (o sul bordo dell'icona) a pannello
        // aperto lo chiudeva da qui e subito dopo il clic del dock lo trovava "in chiusura" e lo riapriva (stress test
        // della 1.5.0: 8 volte su 10 dalla data, 9 su 10 dal bordo dell'icona)
        {
            float lx = 0, ly = 0; logicoSchermo(pt, lx, ly);
            const int i = iconaInPunto(lx, ly);
            if ((i >= 0 && voci[i].avvio == AVVIO_CONTROLLO) || oraInPunto(lx, ly)) return;
        }
        if (schedaFinestra(WindowFromPoint(pt))) return;
        if (registro) {
            char b[160];
            snprintf(b, sizeof(b), "centro di controllo: clic fuori, si chiude (punto %ld,%ld; icona del centro %ld,%ld-%ld,%ld)",
                     pt.x, pt.y, is.left, is.top, is.right, is.bottom);
            scrivi(b);
        }
        chiusoDaClicFuori = adesso();
        chiudiTutte();
    }

    void controllaBordo() {
        controllaClicFuori();
        POINT pt{};
        if (!GetCursorPos(&pt)) return;
        const bool tasti = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
        // cursore immobile senza temporizzatori attivi (salto schermo o discesa del dock rivelato): nessuna query Win32
        if (!rivelato && pt.x == ultimoPtBordo.x && pt.y == ultimoPtBordo.y && !tasti && !bordoAltro && fuoriDal < 0) return;
        ultimoPtBordo = pt;
        // un altro schermo: col mouse fermo sul suo bordo dal lato del dock (e nessun tasto premuto, per non spostarlo
        // trascinando una finestra) il dock va li'
        if (!(pt.x >= schermo.left && pt.x < schermo.right && pt.y >= schermo.top && pt.y < schermo.bottom)) {
            const HMONITOR m = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
            MONITORINFO mi{}; mi.cbSize = sizeof(mi);
            if (m && altriSchermi && !tasti && !nascostoSchermoIntero && GetMonitorInfoW(m, &mi) && sulBordo(pt, mi.rcMonitor)) {
                if (m != bordoAltro) { bordoAltro = m; bordoAltroDa = adesso(); }
                else if (adesso() - bordoAltroDa > 0.2) { bordoAltro = nullptr; spostaVerso(m); }
            } else bordoAltro = nullptr;
            // il dock rivelato sullo schermo lasciato torna giu' come al solito (il mouse e' lontano)
        } else bordoAltro = nullptr;
        float x = 0, ly = 0; logicoSchermo(pt, x, ly);   // (x lungo il bordo del dock, ly di traverso)
        const bool zonaDock = x >= zonaDockL - 10 * dpi && x <= zonaDockR + 10 * dpi;
        if (sulBordo(pt, schermo) && PtInRect(&schermo, pt) && zonaDock) {
            // risalendo torna sopra a tutto (anche alle finestre "sempre in primo piano" ingrandite dopo di lui)
            if (!rivelato) {
                rivelato = true; fuoriDal = -1; dirty = true; posizionaVetri();
                if (registro) { char b[120]; snprintf(b, 120, "bordo: risale il dock (mouse %ld,%ld, nascosto per schermo intero %d)", pt.x, pt.y, (int)nascostoSchermoIntero); scrivi(b); }
            }
        }
        const bool alto = ly >= yBaseRiposo() - M - PAD - 30 * dpi;   // (vicino al dock, dal lato interno)
        if (rivelato) {
            // "sopra al dock" dalla posizione vera del mouse (mouseDentro puo' restare vero se Windows non avvisa dell'uscita)
            const bool sopraIcone = WindowFromPoint(pt) == icone;
            const bool vicino = (sopraIcone && mouseSulDock) || (alto && x >= zonaDockL - 40 * dpi && x <= zonaDockR + 40 * dpi);
            // (pannello, impostazioni o anteprime delle finestre aperti: il dock resta su; le anteprime senza il dock
            // sotto restavano sospese a mezz'aria)
            // (anche durante il riordino delle icone: il mouse puo' salire, il dock non deve scendere, R20261120-013029-S2)
            if (vicino || lAperto || !nessunaScheda() || dockSu || ant.aperta() || trascinando) fuoriDal = -1;
            else if (fuoriDal < 0) fuoriDal = adesso();
            else if (adesso() - fuoriDal > 0.35) { rivelato = false; fuoriDal = -1; dirty = true; aggiornaTimerBordo(); }
        }
    }

    // il separatore compare e scompare insieme alla prima app aperta non fissata
    float larghezzaSeparatore() const {
        if (primaNonFissata == 0 || primaNonFissata >= voci.size()) return 0;
        double k = 0; for (size_t i = primaNonFissata; i < voci.size(); i++) k = std::max(k, voci[i].scala);
        return (float)((GAP * 2 + 1) * k);
    }

    // separatore prima dell'icona i: fra fissate e aperte, e prima delle voci di fondo (uno solo se coincidono)
    float sepPrima(size_t i) const {
        if (i == 0) return 0;
        if (i == primaNonFissata) return larghezzaSeparatore();
        if (i == primaFine) return (float)(GAP * 2 + 1);
        return 0;
    }

    // ora e data in fondo al dock: separatore e testo (larghezzaOra la misura render quando il testo cambia)
    // (ai lati l'ora e la data stanno una sopra l'altra nello spessore del dock: lungo il dock conta l'altezza delle due righe)
    float larghezzaCoda() const {
        if (larghezzaOra <= 0) return 0;
        const float contenuto = verticale() ? 46 * dpi : larghezzaOra + 16 * dpi;
        return (GAP * 2 + 1 + contenuto * kOra()) * (float)std::clamp(presenzaOraDock, 0.0, 1.0);
    }
    // testa del dock (musica e timer): capsula e separatore, scalati con la comparsa
    float larghezzaTesta() const { return testaK > 0.001 && largTesta > 0 ? (float)((largTesta + GAP * 2 + 1) * testaK) : 0; }
    // le due righe dell'ora (~34 px) devono stare nell'altezza delle icone: con icone piccole il testo si rimpicciolisce
    float scalaOra() const { return std::clamp((S - 6 * dpi) / (34 * dpi), 0.7f, 1.0f); }
    // ... e ai lati anche la larghezza del testo nello spessore del dock
    float kOra() const { return verticale() ? std::min(scalaOra(), (S - 2 * dpi) / std::max(1.0f, larghezzaOra + 16 * dpi)) : scalaOra(); }

    // x di ogni icona a riposo; lo spazio prima di un'icona cresce e cala con lei
    std::vector<float> posizioniRiposo() const { return disponi(std::vector<float>(voci.size(), S)); }

    // dato il lato di ogni icona (gia' ingrandito), restituisce la x sinistra di ognuna, dock centrato
    std::vector<float> disponi(const std::vector<float>& lato, float* totale = nullptr) const {
        std::vector<float> x(voci.size());
        float tot = 0;
        for (size_t i = 0; i < voci.size(); i++) {
            if (i > 0) tot += GAP * (float)voci[i].scala;
            tot += sepPrima(i);
            tot += lato[i] * (float)voci[i].scala;
        }
        tot += larghezzaCoda();   // ora e data in fondo (impostazione): il dock resta centrato con loro
        const float testa = larghezzaTesta();   // musica e timer all'inizio (notch a scomparsa)
        tot += testa;
        float cur = W / 2.0f - tot / 2.0f + testa;
        for (size_t i = 0; i < voci.size(); i++) {
            if (i > 0) cur += GAP * (float)voci[i].scala;
            cur += sepPrima(i);
            x[i] = cur; cur += lato[i] * (float)voci[i].scala;
        }
        if (totale) *totale = tot;
        return x;
    }

    // lato di ogni icona con l'ingrandimento "a lente" attorno al mouse (prima della scala di comparsa)
    std::vector<float> dimensioni(const std::vector<float>& riposo) const {
        std::vector<float> d(voci.size(), S);
        if (lente <= 0.001) return d;
        const float raggio = S * 2.6f;
        for (size_t i = 0; i < voci.size(); i++) {
            const float c = riposo[i] + S * (float)voci[i].scala / 2;
            const float dist = std::min(std::abs(mouseX - c) / raggio, 1.0f);
            const float k = (std::cos(dist * (float)M_PI) + 1) / 2;   // 1 sotto il mouse, 0 a distanza
            d[i] = S + (M - S) * k * (float)lente;
        }
        return d;
    }

    // avvicinamento esponenziale indipendente dalla frequenza dei fotogrammi (tau in secondi)
    double verso(double attuale, double obiettivo, double tau) const {
        const double r = obiettivo + (attuale - obiettivo) * std::exp(-dtFotogramma / tau);
        return std::abs(r - obiettivo) < 0.004 ? obiettivo : r;
    }

    // ---- disegno ----
    bool presaDock = false, muoveDock = false;
    double presaDa = 0, ondaDa = 0;
    POINT puntoPresa{}, origineIniziale{}, origineLibera{};
    int latoPrevisto = 0, latoPresa = 0;
    float presaDalCentro = 0, presaY = 0, anticipoPresa = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> fotoOndaDock;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> fotoRotazione;
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> sagomaRotazione;
    D2D1_POINT_2F presaFoto{};
    D2D1_POINT_2F centroFoto{};
    D2D1_POINT_2F offsetCentro{}, offsetInizialeCentro{};
    double inizioRotazione = 0;
    float daAngolo = 0, adAngolo = 0, angolo = 0;
    int latoFoto = 0, latoRotazione = 0;
    bool posaDopoRotazione = false;
    POINT puntoPosa{};
    D2D1_RECT_F superficiePresa{}, ultimoContorno{};
    float ultimoRaggioPresa = -1;
    std::vector<D2D1_POINT_2F> perimetro;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> ondaPresa;

    void rilevaLato(POINT p) {
        float distanza[] = {float(schermo.bottom - p.y), float(p.y - schermo.top),
                            float(p.x - schermo.left), float(schermo.right - p.x)};
        if (latoPresa < 2) {
            // Il dock orizzontale ingombra più del cursore: anticipa il giro nella direzione del trascinamento.
            const float dx = float(p.x - puntoPresa.x);
            distanza[2] -= std::clamp(-dx, 0.f, anticipoPresa);
            distanza[3] -= std::clamp(dx, 0.f, anticipoPresa);
        }
        const int vicino = int(std::min_element(distanza, distanza + 4) - distanza);
        if (distanza[vicino] + 12 * dpi < distanza[latoPrevisto]) latoPrevisto = vicino;
    }
    void terminaPresa(bool posa) {
        POINT p{};
        if (posa && !posaDopoRotazione && muoveDock && GetCursorPos(&p)) {
            rilevaLato(p);
            preparaRotazione(p);
            if (fotoRotazione) { puntoPosa = p; posaDopoRotazione = true; return; }
        }
        const int finale = posa && muoveDock ? latoPrevisto : latoPresa;
        if (fotoRotazione) chiudiRotazione();
        posaDopoRotazione = false;
        presaDock = muoveDock = false;
        fotoOndaDock.Reset();
        if (GetCapture() == icone) ReleaseCapture();
        if (lato != finale) impostaLato(finale);
        else posizionaFinestra();
        if (posa && finale != latoPresa && salvaLato) salvaLato(finale);
        mouseDentro = mouseSulDock = false; sopra = -1;
        rivelaFino = adesso() + 1; dirty = true;
    }
    void aggiornaPresa() {
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { terminaPresa(false); return; }
        if (posaDopoRotazione) return;
        // (il tasto principale: con i tasti del mouse invertiti, per i mancini, e' quello destro fisico)
        if (!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) { terminaPresa(true); return; }
        POINT p{}; if (!GetCursorPos(&p)) return;
        const LONG dx = p.x - puntoPresa.x, dy = p.y - puntoPresa.y;
        if (!muoveDock) {
            if (adesso() - presaDa < 0.15 && std::max(std::abs(dx), std::abs(dy)) < 6*dpi) return;
            muoveDock = true; ondaDa = adesso(); origineLibera = origineIniziale;
            catturaOndaDock();
            chiudiTutte(); if (lAperto) chiudiLauncher(); ant.chiudi();
        }
        rilevaLato(p);
        preparaRotazione(p);
    }

    void preparaRotazione(POINT p) {
        if (fotoRotazione && latoRotazione == latoPrevisto) return;
        if (!fotoRotazione) {
            if (latoPrevisto == lato) return;
            // I lati paralleli hanno lo stesso orientamento delle icone.
            if (verticale() == (latoPrevisto >= 2)) {
                impostaLato(latoPrevisto);
                mouseX = W * .5f + presaDalCentro;
                fotoOndaDock.Reset();
                return;
            }
            RECT r{};
            fotoRotazione = catturaDock(&r);
            if (fotoRotazione) {
                const auto dim = fotoRotazione->GetSize();
                if (FAILED(f2d->CreateRoundedRectangleGeometry({{0,0,dim.width,dim.height},RAGGIO,RAGGIO}, &sagomaRotazione)) ||
                    !ridimensionaSuperficie(schermo.right-schermo.left,schermo.bottom-schermo.top)) {
                    fotoRotazione.Reset(); sagomaRotazione.Reset();
                }
            }
            if (!fotoRotazione) {
                impostaLato(latoPrevisto);
                mouseX = W * .5f + presaDalCentro;
                fotoOndaDock.Reset();
                return;
            }
            const auto presa = fis(W * .5f + presaDalCentro, presaY);
            presaFoto = {origineLibera.x + presa.x - r.left, origineLibera.y + presa.y - r.top};
            centroFoto = {float(r.right-r.left)*.5f,float(r.bottom-r.top)*.5f};
            offsetCentro = {centroFoto.x-presaFoto.x,centroFoto.y-presaFoto.y};
            latoFoto = lato; angolo = 0;
            SetPropW(vetro,VETRO_FUORI,(HANDLE)1);
            ShowWindow(vetro,SW_HIDE);
            // Il ritaglio precedente appartiene alla finestra prima dell'ingrandimento.
            if (HRGN vuota = CreateRectRgn(0,0,0,0))
                if (!SetWindowRgn(icone,vuota,FALSE)) DeleteObject(vuota);
            SetWindowPos(icone, nullptr, schermo.left, schermo.top, schermo.right-schermo.left, schermo.bottom-schermo.top,
                         SWP_NOACTIVATE|SWP_NOZORDER);
        }
        constexpr float orientamento[] = {0,0,90,90};
        latoRotazione = latoPrevisto;
        daAngolo = angolo;
        offsetInizialeCentro = offsetCentro;
        adAngolo = angolo + std::remainder(orientamento[latoRotazione]-orientamento[latoFoto]-angolo,360.f);
        inizioRotazione = adesso();
        puntoRotazione = p;
    }

    POINT puntoRotazione{};

    void chiudiRotazione() {
        fotoRotazione.Reset(); sagomaRotazione.Reset();
        ridimensiona(lunghezzaBordo(), H);
        rettVetro = regioneDock = regioneEtichetta = RECT{};
        dirty = true;
    }

    bool disegnaRotazione(double t) {
        const float frazione = std::clamp(float((t-inizioRotazione)/.17),0.f,1.f);
        if (frazione >= 1) {
            chiudiRotazione();
            if (posaDopoRotazione) { terminaPresa(true); return false; }
            impostaLato(latoRotazione);
            mouseX = W*.5f + presaDalCentro;
            fotoOndaDock.Reset();
            return false;
        }
        const float progresso = frazione*frazione*(3-2*frazione);
        angolo = daAngolo+(adAngolo-daAngolo)*progresso;
        auto m = D2D1::Matrix3x2F::Translation(-centroFoto.x,-centroFoto.y) * D2D1::Matrix3x2F::Rotation(angolo);
        D2D1_RECT_F limite{};
        sagomaRotazione->GetBounds(m,&limite);
        if (!posaDopoRotazione) GetCursorPos(&puntoRotazione);
        constexpr float margine = 4;
        const float scala = std::min({1.f,(schermo.right-schermo.left-2*margine)/(limite.right-limite.left),
                                         (schermo.bottom-schermo.top-2*margine)/(limite.bottom-limite.top)});
        if (scala < 1) {
            m = m * D2D1::Matrix3x2F::Scale(scala,scala);
            sagomaRotazione->GetBounds(m,&limite);
        }
        const auto entra = [](float v,float minimo,float massimo) { return minimo<=massimo ? std::clamp(v,minimo,massimo) : (minimo+massimo)*.5f; };
        // La distanza dal cursore si riallinea alla presa sul nuovo lato senza spostare il perno dal centro.
        const float lungo = latoFoto < 2 ? centroFoto.x-presaFoto.x : centroFoto.y-presaFoto.y;
        const float dx = centroFoto.x-presaFoto.x, dy = centroFoto.y-presaFoto.y;
        const float attraverso = latoFoto == 0 ? dy : latoFoto == 1 ? -dy : latoFoto == 2 ? -dx : dx;
        const D2D1_POINT_2F offset[] = {{lungo,attraverso},{lungo,-attraverso},{-attraverso,lungo},{attraverso,lungo}};
        const auto fine = offset[latoRotazione];
        offsetCentro = {offsetInizialeCentro.x+(fine.x-offsetInizialeCentro.x)*progresso,
                        offsetInizialeCentro.y+(fine.y-offsetInizialeCentro.y)*progresso};
        const float x = entra(puntoRotazione.x-schermo.left+offsetCentro.x,margine-limite.left,schermo.right-schermo.left-margine-limite.right);
        const float y = entra(puntoRotazione.y-schermo.top+offsetCentro.y,margine-limite.top,schermo.bottom-schermo.top-margine-limite.bottom);
        const HRGN regione = CreateRectRgn(int(std::floor(x+limite.left)),int(std::floor(y+limite.top)),
                                         int(std::ceil(x+limite.right)),int(std::ceil(y+limite.bottom)));
        if (regione && !SetWindowRgn(icone,regione,FALSE)) DeleteObject(regione);
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0,0,0,0));
        dc->SetTransform(m * D2D1::Matrix3x2F::Translation(x,y));
        dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(),sagomaRotazione.Get()),nullptr);
        dc->DrawBitmap(fotoRotazione.Get(),nullptr,1,D2D1_INTERPOLATION_MODE_LINEAR);
        dc->PopLayer();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        controllaGpu(dc->EndDraw());
        return true;
    }

    void posizionaPresa(const D2D1_RECT_F& ingombro) {
        POINT p{}; if (!GetCursorPos(&p)) return;
        const auto presa = fis(W * 0.5f + presaDalCentro, presaY);
        POINT o{p.x - LONG(std::lround(presa.x)), p.y - LONG(std::lround(presa.y))};
        auto limita = [](LONG v, LONG minimo, LONG massimo) {
            return minimo <= massimo ? std::clamp(v,minimo,massimo) : minimo+(massimo-minimo)/2;
        };
        o.x = limita(o.x,schermo.left-LONG(std::floor(ingombro.left)),schermo.right-LONG(std::ceil(ingombro.right)));
        o.y = limita(o.y,schermo.top-LONG(std::floor(ingombro.top)),schermo.bottom-LONG(std::ceil(ingombro.bottom)));
        if (o.x != origineLibera.x || o.y != origineLibera.y || IsRectEmpty(&rettVetro)) {
            origineLibera = o; posizionaFinestra(); dirty = true;
        }
    }

    // Una sola foto del vetro già composto (sfondo e icone), limitata al dock.
    void catturaOndaDock() { fotoOndaDock = catturaDock(); }
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> catturaDock(RECT* posizione = nullptr) {
        RECT r{};
        if (!GetWindowRect(vetro,&r) || !IsWindowVisible(vetro)) return {};
        if (posizione) *posizione = r;
        const int w=r.right-r.left, h=r.bottom-r.top;
        if (w<2 || h<2 || w>schermo.right-schermo.left || h>schermo.bottom-schermo.top) return {};
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> foto;
        HDC sch=GetDC(nullptr), mem=sch ? CreateCompatibleDC(sch) : nullptr;
        BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        void* dati=nullptr;
        HBITMAP bmp=mem ? CreateDIBSection(mem,&info,DIB_RGB_COLORS,&dati,nullptr,0) : nullptr;
        if (bmp) {
            auto vecchia=SelectObject(mem,bmp);
            if (BitBlt(mem,0,0,w,h,sch,r.left,r.top,SRCCOPY|CAPTUREBLT) && GdiFlush()) {
                auto prop=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
                dc->CreateBitmap(D2D1::SizeU(w,h),dati,w*4,&prop,&foto);
            }
            SelectObject(mem,vecchia); DeleteObject(bmp);
        }
        if(mem) DeleteDC(mem);
        if(sch) ReleaseDC(nullptr,sch);
        return foto;
    }
    static constexpr float durataFronte = .90f;
    static constexpr float velocitaAnimazionePresa = 2.00f;
    // Decelerazione uniforme: la derivata passa da 4/3 a 2/3.
    static float avanzamentoOnda(float u) { return u*(4-u)/3; }
    // Inversa della stessa curva per sincronizzare rifrazione e accensione del bordo.
    static float arrivoOnda(float dist,float massimo) {
        const float x=std::clamp(dist/massimo,0.f,1.f);
        return durataFronte*3*x/(2+std::sqrt(4-3*x));
    }
    void rifrazioneDock(const D2D1_RECT_F& f,float tempo,float massimo) {
        if (!fotoOndaDock) return;
        if (tempo>durataFronte+.23f) { fotoOndaDock.Reset(); return; }
        const float w=f.right-f.left,h=f.bottom-f.top;
        auto foto=fotoOndaDock->GetSize();
        const float passo=std::max(4.f,std::round(5*dpi)), margine=2*dpi;
        // (contatori interi: le stesse celle di prima, senza l'errore che si accumula sommando float)
        for(int iy=0;margine+(float)iy*passo+passo<=h-margine;iy++) for(int ix=0;margine+(float)ix*passo+passo<=w-margine;ix++) {
            const float y=margine+(float)iy*passo, x=margine+(float)ix*passo;
            const float rx=x+passo/2-w/2, ry=y+passo/2-h/2, dist=std::hypot(rx,ry);
            const float eta=tempo-arrivoOnda(dist,massimo);
            if (eta<=0 || eta>.23f || dist<1) continue;
            // Le celle restano all'interno del bordo arrotondato.
            if (std::hypot(std::max(0.f,std::abs(rx)+passo/2-w/2+RAGGIO),std::max(0.f,std::abs(ry)+passo/2-h/2+RAGGIO))>RAGGIO) continue;
            const float inv=std::exp(-19*eta), sposta=12*dpi*std::sin(39*eta)*inv;
            const float sx=std::clamp(x+rx/dist*sposta,0.f,w-passo), sy=std::clamp(y+ry/dist*sposta,0.f,h-passo);
            dc->DrawBitmap(fotoOndaDock.Get(),{f.left+x,f.top+y,f.left+x+passo,f.top+y+passo},
                std::min(1.f,inv*3)*std::min(1.f,eta*130),D2D1_INTERPOLATION_MODE_LINEAR,
                {sx*foto.width/w,sy*foto.height/h,(sx+passo)*foto.width/w,(sy+passo)*foto.height/h});
        }
    }
    void animaPresa(double) {
        const auto f = superficiePresa;
        const float w = f.right-f.left, h = f.bottom-f.top, sp = 1.1f*dpi;
        if (std::min(w,h) <= 2*sp) return;
        const D2D1_POINT_2F centro{(f.left+f.right)/2,(f.top+f.bottom)/2};
        const float tempo = float(adesso()-ondaDa)*velocitaAnimazionePresa;
        const float massimo = std::hypot(w,h)*0.5f;
        const float u = std::clamp(tempo/durataFronte,0.f,1.f);
        const float raggio = massimo*avanzamentoOnda(u);
        rifrazioneDock(f,tempo,massimo);
        if (u < 1 && raggio > 0) {
            if (!ondaPresa) {
                const D2D1_GRADIENT_STOP stop[] = {{0,{0.4f,0.7f,1,0}}, {.77f,{0.4f,0.7f,1,0}},
                    {.89f,{0.7f,0.82f,1,0.38f}}, {1,{0.7f,0.55f,1,0}}};
                Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> colori;
                if (SUCCEEDED(dc->CreateGradientStopCollection(stop,4,&colori)))
                    dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(centro,{0,0},1,1),colori.Get(),&ondaPresa);
            }
            if (ondaPresa) {
                ondaPresa->SetOpacity(1-u*u);
                ondaPresa->SetCenter(centro); ondaPresa->SetRadiusX(raggio); ondaPresa->SetRadiusY(raggio);
                dc->FillRoundedRectangle({f,RAGGIO,RAGGIO},ondaPresa.Get());
            }
        }
        if (f.left != ultimoContorno.left || f.right != ultimoContorno.right || f.top != ultimoContorno.top ||
            f.bottom != ultimoContorno.bottom || RAGGIO != ultimoRaggioPresa) {
            perimetro.clear();
            const float m = sp/2, r = std::max(0.f,RAGGIO-m);
            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> g;
            if (FAILED(f2d->CreateRoundedRectangleGeometry({{f.left+m,f.top+m,f.right-m,f.bottom-m},r,r},&g))) return;
            float lunghezza = 0; if (FAILED(g->ComputeLength(nullptr,&lunghezza))) return;
            const int n = std::clamp(int(lunghezza/(5*dpi)),48,512);
            for (int i=0;i<n;++i) {
                D2D1_POINT_2F p{};
                if (FAILED(g->ComputePointAtLength(lunghezza*i/n,nullptr,&p,nullptr))) { perimetro.clear(); return; }
                perimetro.push_back(p);
            }
            ultimoContorno=f; ultimoRaggioPresa=RAGGIO;
        }
        constexpr D2D1_COLOR_F tinte[] = {{.24f,.52f,1,1},{.66f,.36f,1,1},{1,.34f,.66f,1},{1,.60f,.24f,1},{.30f,.86f,1,1}};
        for (size_t i=0;i<perimetro.size();++i) {
            const auto p=perimetro[i];
            const float luce=std::clamp((tempo-arrivoOnda(std::hypot(p.x-centro.x,p.y-centro.y),massimo))/.38f,0.f,1.f);
            const float alfa=.86f*luce*luce*(3-2*luce);
            const float fase=5*std::fmod(float(i)/perimetro.size()+tempo*.40f,1.f);
            const int k=int(fase)%5; const float v=fase-int(fase);
            const auto a=tinte[k], b=tinte[(k+1)%5];
            pennello->SetColor({a.r+(b.r-a.r)*v,a.g+(b.g-a.g)*v,a.b+(b.b-a.b)*v,alfa});
            dc->DrawLine(p,perimetro[(i+1)%perimetro.size()],pennello,sp,tratto);
        }
    }
    void render(double t) {
        // chiaro o scuro: dal tema, o da quanto e' chiaro il colore scelto per il dock (puntini, separatori, testi)
        // (cambio di tema: il vetro sfuma, i testi passano a meta' strada)
        const bool scuro = kScuroVetro() > 0.5;
        bool movimento = vetroInTransizione();

        // comparsa e scomparsa delle icone
        for (auto& v : voci) {
            const double o = v.uscente ? 0.0 : 1.0;
            if (v.scala != o) { v.scala = verso(v.scala, o, 0.07); movimento = true; }
        }
        for (size_t i = 0; i < voci.size();) {
            if (voci[i].uscente && voci[i].scala <= 0) {
                if (voci[i].icona) voci[i].icona->Release();
                voci.erase(voci.begin() + i);
                if (i < primaNonFissata) primaNonFissata--;
                if (i < primaFine) primaFine--;
                if (trascinando && (int)i < trascinata) trascinata--;   // (la trascinata non e' mai uscente)
                premuta = -1; sopra = -1;
            } else i++;
        }

        // riordino (#23): le icone spostate scivolano al posto nuovo (la trascinata no: segue il mouse)
        for (size_t i = 0; i < voci.size(); i++) {
            Voce& v = voci[i];
            if (v.dx == 0 || (trascinando && (int)i == trascinata)) continue;
            v.dx = std::abs(v.dx) < 0.5 ? 0 : verso(v.dx, 0, 0.07);
            movimento = true;
        }

        // molla dell'ingrandimento: solo col mouse sul dock (non sull'isola di stato). Ferma col centro di controllo o il
        // launcher nati dal vetro del dock (PR #47 di CJKaufman): il vetro e' lo stesso, e ingrandendo le icone il pannello
        // aperto si allargava e tremava; come sul Mac, l'ingrandimento torna a riposo e riprende alla chiusura
        const bool lenteFerma = centroDalDock || launcherDalDock;
        const double obiettivo = (mouseDentro && mouseSulDock && !lenteFerma) ? 1.0 : 0.0, dt = dtFotogramma / 2;
        const double kMolla = 520, smorz = 2 * std::sqrt(kMolla) * 0.95;
        for (int i = 0; i < 2; i++) { const double acc = kMolla * (obiettivo - lente) - smorz * lenteVel; lenteVel += acc * dt; lente += lenteVel * dt; }
        if (std::abs(obiettivo - lente) < 0.001 && std::abs(lenteVel) < 0.01) { lente = obiettivo; lenteVel = 0; }
        if (lente != obiettivo || lenteVel != 0) movimento = true;

        // a scomparsa: scende piano sotto il bordo, risale con un piccolo rimbalzo (gelatina)
        const double fuori = altezzaDock + MARGINE + 6 * dpi;
        // spostamento su un altro schermo: scende tutto e, arrivato sotto il bordo, passa sull'altro e risale
        if (spostamento && yNascosto >= fuori - 1) {
            const HMONITOR m = spostamento; spostamento = nullptr;
            cambiaSchermo(m);
            yNascosto = fuori; velNascosto = 0;
            rivelato = true; fuoriDal = -1;   // risale anche se sul nuovo schermo dovrebbe stare nascosto (il mouse e' li')
            aggiornaTimerBordo();
            movimento = true;
        }
        // con un pannello del centro di controllo aperto (anche dal notch) il dock resta su; scende quando si chiude
        const bool giu = !presaDock && (spostamento || (vuoleNascondersi && !rivelato && t > rivelaFino && !lAperto && nessunaScheda() && !dockSu));
        if (giu) movimento |= molla(yNascosto, velNascosto, fuori, 260, 0.9);
        else movimento |= molla(yNascosto, velNascosto, 0, 340, 0.42);
        if (vuoleNascondersi && t <= rivelaFino) movimento = true;   // allo scadere della comparsa temporanea deve riscendere

        // ora e data in fondo al dock: si rimisurano solo quando cambia il testo (la larghezza entra nella disposizione)
        if (oraNelDock && (testoOra != misuratoOra || testoData != misuratoData)) {
            misuratoOra = testoOra; misuratoData = testoData;
            larghezzaOra = std::max(larghezzaTesto(testoOra, fmtOra), larghezzaTesto(testoData, fmtData));
        }
        const double obiettivoOra = oraNelDock ? 1.0 : 0.0;
        if (presenzaOraDock != obiettivoOra || velocitaOraDock != 0)
            movimento |= molla(presenzaOraDock, velocitaOraDock, obiettivoOra, 250, 1.0, 0.003);

        // testa del dock (notch a scomparsa): cosa mostra e quanto e' larga, prima della disposizione
        movimento |= statoTesta(t);

        // il dock resta centrato e si allarga attorno alle icone ingrandite
        const auto riposo = posizioniRiposo();
        const auto dim = dimensioni(riposo);
        float tot = 0;
        const auto xs = disponi(dim, &tot);
        const float sinistra = W / 2.0f - tot / 2.0f;
        const float yb = yBaseIcone();

        // tirato dal mouse: il fondo si allunga un poco verso il puntatore e torna con una piccola oscillazione
        double tx = 0, ty = 0;
        if (mouseDentro && mouseSulDock && !lenteFerma) {
            tx = std::clamp((mouseX - W / 2.0f) / (tot / 2 + PAD), -1.0f, 1.0f) * 7 * dpi;
            ty = 5 * dpi;
        }
        movimento |= molla(tiroX, velTiroX, tx, 180, 0.38);
        movimento |= molla(tiroY, velTiroY, ty, 180, 0.38);

        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        piano();   // (il lato dello schermo: vedi base)
        // fondo del dock, sopra al vetro acrilico e con la sua stessa forma. Mentre risale si allunga con la
        // velocita' e all'arrivo si schiaccia un poco
        const float allunga = (float)std::clamp(-velNascosto * 0.010, -3.0 * dpi, 7.0 * dpi);
        const float baseT = std::round(yb - S - PAD - allunga), fondoB = std::round(yb + PAD);
        const float fondoL = std::round(sinistra - PAD + (float)std::min(0.0, tiroX));
        const float fondoR = std::round(sinistra + tot + PAD + (float)std::max(0.0, tiroX));
        const float fondoT = std::round(baseT - (float)tiroY);
        const D2D1_COLOR_F tinta = !coloreAuto ? coloreFondo :
            scuro ? D2D1::ColorF(0.12f, 0.12f, 0.14f) : D2D1::ColorF(1, 1, 1);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        // (con Liquid Glass attivo, tinta, spessore e riflesso bordo sono gia' disegnati dallo shader SDF su vetro:
        // su icone sarebbero doppi; restano invece come fallback se vetroComposto e' spento)
        if (!vetroComposto || (!sfondoDock.modalitaLiquidaAttiva() && !(centroDalDock || launcherDalDock)))
            vetrodock::disegnaSuperficie(dc, pennello, fis({fondoL, fondoT, fondoR, fondoB}), RAGGIO, dpi,
                                         tinta, opacita / 100.0f, luceBordo / 100.0f);
        superficiePresa = fis({fondoL, fondoT, fondoR, fondoB});
        if (muoveDock) {
            const float cima = dim.empty() ? fondoT : std::min(fondoT,yb-*std::max_element(dim.begin(),dim.end()));
            posizionaPresa(fis({fondoL-2*dpi,cima-2*dpi,fondoR+2*dpi,fondoB+2*dpi}));
        }
        piano();
        baseVetroCentro = aSchermo({fondoL, fondoT, fondoR, fondoB});
        if (centroDalDock && !verticale()) allineaPannelloAlDock();
        applicaVetroCentro();
        zonaDockL = fondoL; zonaDockR = fondoR;

        // icone (la trascinata per ultima, sopra le altre)
        const bool conTrascinata = trascinando && trascinata >= 0 && trascinata < (int)voci.size();
        for (size_t k = 0; k < voci.size(); k++) {
            const size_t i = !conTrascinata ? k : k < (size_t)trascinata ? k : k + 1 < voci.size() ? k + 1 : (size_t)trascinata;
            Voce& v = voci[i];
            const bool presa_ = conTrascinata && (int)i == trascinata;
            const float sc = (float)v.scala, d = dim[i] * sc;
            // trascinata: dove la tiene il mouse (dentro il dock); le altre: al loro posto piu' lo scostamento che scivola
            const float x = presa_ ? std::clamp(mouseX - presa * d, sinistra - d / 2, sinistra + tot - d / 2) : xs[i] + (float)v.dx;
            if (sepPrima(i) > 0) {
                const float sep = sepPrima(i), sx = xs[i] - (sep + GAP * sc) / 2;
                pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.22f * sep / (GAP * 2 + 1)));
                dc->DrawLine({sx, yb - S * 0.85f}, {sx, yb - S * 0.15f}, pennello, 1.0f);
            }
            float salto = 0;
            if (v.rimbalzoT0 >= 0) {
                const double e = t - v.rimbalzoT0;
                if (e > 3.0) v.rimbalzoT0 = -1;
                else { salto = (float)(std::abs(std::sin(e * M_PI / 0.55)) * S * 0.45 * std::exp(-e * 0.35)); movimento = true; }
            }
            if (v.sobbalzoDopo >= 0) { v.sobbalzoT0 = t + v.sobbalzoDopo; v.sobbalzoDopo = -1; }
            if (v.sobbalzoT0 >= 0 && t >= v.sobbalzoT0) {   // sobbalzo: un saltello che si smorza in ~0,6 s
                const double e = t - v.sobbalzoT0;
                if (e > 0.6) v.sobbalzoT0 = -1;
                else { salto += (float)(std::abs(std::sin(e * M_PI / 0.2)) * S * 0.14 * v.sobbalzoAmp * std::exp(-e * 5.5)); movimento = true; }
            } else if (v.sobbalzoT0 >= 0) movimento = true;   // (le vicine aspettano il loro turno)
            if (presa_) salto = 6 * dpi;   // trascinata: un poco sollevata
            const float premuto = (premuta == (int)i) ? 0.86f : 1.0f;   // un attimo piu' scura e piccola mentre la premi
            const float dd = d * premuto;
            D2D1_RECT_F r = {x + (d - dd) / 2, yb - dd - salto, x + (d - dd) / 2 + dd, yb - salto};
            v.rett = {x, yb - d, x + d, yb};
            if (d < 0.5f) continue;
            const float alfa = (premuto < 1 ? 0.8f : 1.0f) * std::min(1.0f, sc * 1.5f);
            dritto((r.left + r.right) / 2, (r.top + r.bottom) / 2);   // (icona e numero dritti anche ai lati e in alto)
            if (v.icona) dc->DrawBitmap(v.icona, r, alfa, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            else if (v.avvio == AVVIO_LAUNCHER) disegnaIconaApp(r, alfa, scuro);
            else if (v.avvio == AVVIO_CONTROLLO) disegnaIconaControllo(r, alfa, scuro);
            else if (v.avvio == AVVIO_AI) {
                disegnaIconaAI(r, alfa, scuro);
                if (aiStato.statoGlobale == ai::Stato::Occupato) movimento = true;
            }
            else if (eWPlugin(v.avvio)) {
                if (const wplugin::Widget* pw = trovaWPlugin(idWPlugin(v.avvio))) {
                    disegnaIconaWPlugin(r, alfa, scuro, *pw);
                    if (!pw->iconaAnimazione.empty() && pw->iconaAnimazione != L"none") movimento = true;
                } else {
                    wplugin::Widget vuoto; vuoto.nome = v.nome; vuoto.id = idWPlugin(v.avvio);
                    disegnaIconaWPlugin(r, alfa, scuro, vuoto);
                }
            }
            else if (v.avvio == AVVIO_CESTINO) disegnaIconaCestino(r, alfa, scuro, dropSopra == (int)i);
            else {
                pennello->SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.9f * alfa));
                dc->FillRoundedRectangle({r, dd * 0.22f, dd * 0.22f}, pennello);
            }
            // numero delle notifiche (come su Mac e iPhone): pallino rosso in alto a destra
            if (const int n = numeroDi(v); n > 0 && dd > 4) {
                wchar_t b[8]; if (n > 99) wcscpy(b, L"99+"); else swprintf(b, 8, L"%d", n);
                const float rb = std::max(9.0f * dpi, dd * 0.17f), lb = std::max(rb * 2, larghezzaTesto(b, fmtNome) + 9 * dpi);
                const float bx = r.right - lb * 0.72f, by = r.top - rb * 0.25f;
                pennello->SetColor(D2D1::ColorF(1.0f, 0.23f, 0.19f, alfa));
                dc->FillRoundedRectangle({{bx, by, bx + lb, by + 2 * rb}, rb, rb}, pennello);
                pennello->SetColor(D2D1::ColorF(1, 1, 1, alfa));
                scrivi(b, fmtNome, {bx, by, bx + lb, by + 2 * rb});
            }
            piano();
            // app aperte: una lineetta per finestra, affiancate, al massimo tre (una anche sotto App, Monitor AI,
            // widget e il centro di controllo mentre sono attivi/aperti). Prima erano puntini piu' lontani
            // dall'icona: col dock ai lati uscivano dal bordo del vetro. Le lineette stanno piu' vicine e sono basse
            const auto schedaAperta = [&](int t) {
                return pannelloTipo == t && !pChiusura;
            };
            const bool aiAttivo = v.avvio == AVVIO_AI && (schedaAperta(P_AI) || aiStato.occupati > 0);
            const bool wplugAttivo = eWPlugin(v.avvio) && schedaAperta(P_WPLUGIN) && wplugIdAperto == idWPlugin(v.avvio);
            const bool ctrlAttivo = v.avvio == AVVIO_CONTROLLO &&
                (pannelloTipo != P_NESSUNO && !pChiusura && pannelloTipo != P_AI && pannelloTipo != P_WPLUGIN);
            if (!v.finestre.empty() || ctrlAttivo || aiAttivo || wplugAttivo || (v.avvio == AVVIO_LAUNCHER && lAperto && !lChiusura)) {
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.85f * sc) : D2D1::ColorF(0, 0, 0, 0.62f * sc));
                const int linee = (int)std::clamp<size_t>(v.finestre.size(), 1, 3);
                const float lung = (linee == 1 ? 12.0f : 7.0f) * dpi, spazio = 3.0f * dpi, alto = 2.4f * dpi;
                const float tot = linee * lung + (linee - 1) * spazio, cy = yb + PAD * 0.42f;
                for (int k = 0; k < linee; k++) {
                    const float x0 = x + d / 2 - tot / 2 + k * (lung + spazio);
                    dc->FillRoundedRectangle({{x0, cy - alto / 2, x0 + lung, cy + alto / 2}, alto / 2, alto / 2}, pennello);
                }
            }
        }

        // ora e data in fondo al dock (impostazione): un separatore, poi l'ora e sotto la data, dopo il centro di controllo
        if (const float coda = larghezzaCoda(); coda > 0) {
            const float x0 = sinistra + tot - coda;
            const float progresso = (float)std::clamp(presenzaOraDock, 0.0, 1.0);
            const float alfa = progresso * progresso * (3 - 2 * progresso);
            const float separatore = x0 + (GAP + 0.5f) * progresso;
            pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.22f * alfa));
            dc->DrawLine({separatore, yb - S * 0.85f}, {separatore, yb - S * 0.15f}, pennello, 1.0f);
            const D2D1_RECT_F r = {x0 + (GAP * 2 + 1) * progresso, yb - S, x0 + coda, yb};
            rettOra = oraNelDock ? D2D1_RECT_F{r.left, fondoT, r.right, fondoB} : D2D1_RECT_F{};
            dc->PushAxisAlignedClip({r.left, fondoT, r.right, fondoB}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const double e = verso(evidenzaOra, (oraSopra && mouseDentro) ? 1.0 : 0.0, 0.05);
            if (e != evidenzaOra) movimento = true;
            evidenzaOra = e;
            const float s = oraPremuta ? 0.92f : 1.0f;   // si "schiaccia" un poco alla pressione
            const float k = kOra();                              // icone piccole (e ai lati, testo largo): piu' piccolo (vedi kOra)
            const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
            const float h2 = 17 * dpi;                           // altezza di una riga (a grandezza piena)
            // capsula attorno al testo: la stessa per il fondo e per l'evidenza del mouse
            const float pw = (larghezzaOra / 2 + 8 * dpi) * k * s, ph = (h2 + 3 * dpi) * k * s;
            const D2D1_ROUNDED_RECT capsula = {{cx - pw, cy - ph, cx + pw, cy + ph}, std::min(9 * dpi, ph) * raggio::fattore(), std::min(9 * dpi, ph) * raggio::fattore()};
            dritto(cx, cy);   // (capsula e testo dritti: ai lati stanno nello spessore del dock)
            // All'aumentare della trasparenza, il testo riceve un fondo di contrasto.
            {
                const float quanto = contrastoCapsule();
                if (quanto > 0.02f) {
                    pennello->SetColor(scuro ? D2D1::ColorF(0.12f, 0.12f, 0.14f, 0.5f * quanto * alfa) : D2D1::ColorF(1, 1, 1, 0.6f * quanto * alfa));
                    dc->FillRoundedRectangle(capsula, pennello);
                }
            }
            if (e > 0.01) {
                pennello->SetColor(D2D1::ColorF(1, 1, 1, (scuro ? 0.12f : 0.55f) * (float)e * alfa));
                dc->FillRoundedRectangle(capsula, pennello);
            }
            // testo disegnato a grandezza piena e rimpicciolito attorno al centro (pressione e icone piccole)
            dritto(cx, cy, s * k);
            const D2D1_COLOR_F ink = scuro ? D2D1::ColorF(1, 1, 1, 0.92f * alfa) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.86f * alfa);
            const float lt = larghezzaOra / 2 + 8 * dpi;
            pennello->SetColor(ink);
            dc->DrawText(testoOra.c_str(), (UINT32)testoOra.size(), fmtOra, {cx - lt, cy - h2 - 1 * dpi, cx + lt, cy + 1 * dpi}, pennello);
            pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.72f});
            dc->DrawText(testoData.c_str(), (UINT32)testoData.size(), fmtData, {cx - lt, cy + 1 * dpi, cx + lt, cy + h2 - 1 * dpi}, pennello);
            piano();
            dc->PopAxisAlignedClip();
        } else {
            rettOra = {}; oraSopra = oraPremuta = false; evidenzaOra = 0;
        }

        // testa del dock (musica e timer, notch a scomparsa): all'inizio, prima della prima icona
        movimento |= disegnaTestaDock(sinistra, yb, scuro, t);

        // icona sotto il mouse ricalcolata sulle posizioni appena disegnate (il dock si muove anche col mouse fermo)
        sopra = (mouseDentro && mouseSulDock) ? iconaInPunto(mouseX, mouseY) : -1;

        // etichetta: nome dell'app, data lunga sull'ora del dock o descrizione nella testa
        bool etichettaVoluta = false;
        // (non con le anteprime aperte: le coprirebbe, e il nome e' gia' nei loro titoli)
        if (sopra >= 0 && premuta < 0 && !trascinando && !ant.aperta()) {
            const Voce& v = voci[sopra];
            if (v.avvio == AVVIO_AI) {
                if (aiStato.occupati > 0) {
                    wchar_t b[64];
                    swprintf(b, 64, testi::t(L"Monitor AI · %d attivi", L"AI Monitor · %d busy"), aiStato.occupati);
                    etichettaTesto = b;
                } else if (aiStato.inAttesa > 0) {
                    etichettaTesto = testi::t(L"Monitor AI · In attesa", L"AI Monitor · Needs input");
                } else if (aiStato.statoGlobale == ai::Stato::Completato && !aiLetto) {
                    etichettaTesto = testi::t(L"Monitor AI · Fatto", L"AI Monitor · Done");
                } else {
                    etichettaTesto = testi::t(L"Monitor AI", L"AI Monitor");
                }
            } else if (eWPlugin(v.avvio)) {
                const wplugin::Widget* pw = trovaWPlugin(idWPlugin(v.avvio));
                etichettaTesto = (pw && !pw->tooltip.empty()) ? pw->tooltip : (pw && !pw->nome.empty() ? pw->nome : v.nome);
            } else {
                etichettaTesto = v.nome;
            }
            etichettaCx = (v.rett.left + v.rett.right) / 2; etichettaTop = v.rett.top - 12 * dpi;
            etichettaVoluta = true;
        } else if (oraSopra && !oraPremuta && nessunaScheda()) {   // con un pannello aperto l'etichetta lo coprirebbe
            etichettaTesto = testoDataLunga;
            etichettaCx = (rettOra.left + rettOra.right) / 2; etichettaTop = rettOra.top - 10 * dpi;
            etichettaVoluta = true;
        } else if (mouseDentro && inTesta(mouseX, mouseY) && tastoPremuto == -1 && nessunaScheda() && !ant.aperta()) {
            // testa: titolo e artista del brano, "Timer", o i segni accesi
            const musica::Brano& br = notch.musicaOra();
            if (dentro(rettMus, mouseX, mouseY)) {
                etichettaTesto = br.titolo.empty() ? testi::t(L"Musica", L"Music") : br.artista.empty() ? br.titolo : br.titolo + L" · " + br.artista;
                etichettaCx = (rettMus.left + rettMus.right) / 2;
            } else if (dentro(rettTim, mouseX, mouseY)) {
                etichettaTesto = testi::t(L"Timer", L"Timer");
                etichettaCx = (rettTim.left + rettTim.right) / 2;
            } else {
                etichettaTesto.clear();
                if (testaSveglio) etichettaTesto = testi::t(L"Tieni sveglio acceso", L"Keep awake on");
                if (testaSilenzio) etichettaTesto += (etichettaTesto.empty() ? L"" : L" · ") + std::wstring(testi::t(L"Non disturbare acceso", L"Do not disturb on"));
                etichettaCx = mouseX;
            }
            etichettaTop = rettTesta.top - 12 * dpi;
            etichettaVoluta = !etichettaTesto.empty();
        }
        const double et = verso(etichettaAlfa, etichettaVoluta ? 1.0 : 0.0, 0.025);
        if (et != etichettaAlfa) movimento = true;
        etichettaAlfa = et;
        if (etichettaAlfa > 0.01 && !etichettaTesto.empty()) disegnaEtichetta(scuro);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());   // (lo stesso contesto disegna launcher e pannelli: senza il giro del lato)
        if (muoveDock) animaPresa(t);
        controllaGpu(dc->EndDraw());
        inMovimento = movimento || presaDock;

        // la regione della finestra limita i clic al dock (con le icone ingrandite) e all'isola di stato
        float regTop = fondoT;
        for (auto& v : voci) regTop = std::min(regTop, v.rett.top);
        if (rettTesta.right > rettTesta.left) regTop = std::min(regTop, rettTesta.top - 6 * dpi);   // (testa ingrandita con la lente)
        // l'icona trascinata e' disegnata 6 px piu' su del suo rett (che resta quello per il mouse): dentro anche lei
        // (R20261120-013029-S3)
        if (trascinando && trascinata >= 0 && trascinata < (int)voci.size()) regTop = std::min(regTop, voci[trascinata].rett.top - 6 * dpi);
        // solo se cambia: ogni SetWindowRgn genera un WM_MOUSEMOVE, che farebbe ridisegnare il dock all'infinito
        // la regione ritaglia anche il disegno: l'etichetta, finche' e' visibile, deve starci dentro
        // (dock nascosto: regioni vuote, nessun clic rubato alle finestre a schermo intero)
        // (rettangoli logici portati sul lato della finestra; l'etichetta e' gia' nelle coordinate della finestra)
        auto rettFin = [&](float l, float t, float r, float b) -> RECT {
            if (t >= b || l >= r) return RECT{};
            const D2D1_RECT_F f = fis(D2D1_RECT_F{l, t, r, b});
            return {(int)std::floor(f.left), (int)std::floor(f.top), (int)std::ceil(f.right), (int)std::ceil(f.bottom)};
        };
        const RECT rd = rettFin(fondoL - 2, std::min(regTop - 2, (float)H), fondoR + 2, (float)H);
        RECT re{};
        if (etichettaAlfa > 0.01) re = {(int)rettEtichetta.left - 2, (int)rettEtichetta.top - 2, (int)rettEtichetta.right + 2, (int)rettEtichetta.bottom + 2};
        if (!EqualRect(&rd, &regioneDock) || !EqualRect(&re, &regioneEtichetta)) {
            regioneDock = rd; regioneEtichetta = re;
            HRGN rg = CreateRectRgnIndirect(&rd);
            if (!IsRectEmpty(&re)) { HRGN rt = CreateRectRgnIndirect(&re); CombineRgn(rg, rg, rt, RGN_OR); DeleteObject(rt); }
            SetWindowRgn(icone, rg, FALSE);
        }
    }

    // ---- testa del dock: musica, timer, tieni sveglio e non disturbare col notch a scomparsa ----
    // Tre parti, da sinistra: i segni di "Tieni sveglio" (tazzina) e "Non disturbare" (luna), che entrano con un piccolo
    // rimbalzo e un'onda; la musica (copertina e barrette); il timer (anello e tempo). Col mouse sopra la musica si
    // allarga con indietro / play-pausa / avanti, il timer con +1 min e stop: si controllano dal dock, senza il notch

    // cosa mostra, presenze, allargamenti, scala con la lente, larghezza, copertina e ritmo del ridisegno; true se anima.
    // Ogni parte (tazzina, luna, musica, timer) entra ed esce con una molla senza rimbalzo (prima la larghezza cambiava
    // di colpo all'accendersi di un segno e il dock scattava)
    bool statoTesta(double t) {
        const musica::Brano& br = notch.musicaOra();
        if (br.c && br.suona) ultimaMusica = t;
        const bool fisso = notch.fisso();
        // in pausa resta 8 s (e finche' ci sono sopra il mouse o un tasto premuto): pausa e ripresa non fanno ballare il dock
        const bool sullaMusica = mouseDentro && testaMusica && dentro(rettMus, mouseX, mouseY);
        testaMusica = !fisso && br.c && (br.suona || t - ultimaMusica < 8 || sullaMusica || (tastoPremuto >= 0 && tastoPremuto <= 2));
        testaTimer = !fisso && comodita::timerAttivo();
        const bool sv = !fisso && comodita::sveglio(), si = !fisso && comodita::silenzio();
        if (sv && !testaSveglio) tSveglio = t;      // (comparsa: rimbalzo e onda)
        if (si && !testaSilenzio) tSilenzio = t;
        testaSveglio = sv; testaSilenzio = si;
        const bool vuole = testaMusica || testaTimer || testaSveglio || testaSilenzio;
        bool anima = false;
        // molla critica (niente rimbalzo), ~0,35 s: comparsa della testa e di ogni parte
        auto entra = [&](double& p, double& v, bool voluto, double k = 120) { anima |= molla(p, v, voluto ? 1.0 : 0.0, k, 1.0, 0.002); };
        entra(testaK, vTestaK, vuole);
        entra(pSv, vSv, testaSveglio); entra(pSi, vSi, testaSilenzio);
        entra(pMu, vMu, testaMusica); entra(pTi, vTi, testaTimer);
        // allargamenti col mouse sopra (o con un tasto premuto), un poco piu' svelti
        entra(kMus, vkMus, testaMusica && ((mouseDentro && dentro(rettMus, mouseX, mouseY)) || (tastoPremuto >= 0 && tastoPremuto <= 2)), 200);
        entra(kTim, vkTim, testaTimer && ((mouseDentro && dentro(rettTim, mouseX, mouseY)) || tastoPremuto == 3 || tastoPremuto == 4), 200);
        // scala con la lente del dock, come un'icona al suo posto: col mouse vicino cresce insieme alle icone
        scTesta = 1;
        if (lente > 0.001 && rettTesta.right > rettTesta.left && mouseDentro) {
            // distanza dal bordo piu' vicino, 0 sopra la capsula: e' larga, e dal centro (come un'icona) i tasti a destra
            // la facevano rimpicciolire mentre ci si andava sopra
            const float raggio = S * 2.6f;
            const float fuori = std::max({0.0f, rettTesta.left - mouseX, mouseX - rettTesta.right});
            const float dist = std::min(fuori / raggio, 1.0f);
            const float kk = (std::cos(dist * (float)M_PI) + 1) / 2;
            scTesta = 1 + (M / S - 1) * kk * (float)lente;
        }
        // larghezza: le parti pesano quanto la loro presenza (si allargano e stringono con la molla)
        const float d = dpi * scTesta;
        float w = 0, prima = 0;   // prima: quanto c'e' gia' a sinistra (lo spazio di 12 px compare con la parte)
        auto parte = [&](double p, float largo) {
            if (p <= 0.001) return;
            w += (float)p * largo + 12 * d * (float)p * std::min(1.0f, prima);
            prima += (float)p;
        };
        w += (float)(pSv + pSi) * 20 * d;   // (tazzina e luna una accanto all'altra, senza spazio)
        prima = std::min(1.0f, (float)(pSv + pSi));
        parte(pMu, larghezzaMusica());
        parte(pTi, larghezzaTimer());
        if (w > 0) largTesta = std::round(w + 20 * d);
        if (testaK <= 0.001 && !vuole) { rettTesta = rettMus = rettTim = {}; tastoPremuto = -1; }
        if (t - tSveglio < 0.7 || t - tSilenzio < 0.7) anima = true;   // rimbalzo e onda dei segni
        // copertina (si rifa' quando cambia il brano)
        const UINT ver = br.versione ^ (UINT)br.copertina.size();
        if (testaMusica && ver != versioneTesta) {
            versioneTesta = ver;
            if (bTesta) { bTesta->Release(); bTesta = nullptr; }
            if (br.copertina.size() >= (size_t)musica::LATO * musica::LATO)
                dc->CreateBitmap(D2D1::SizeU(musica::LATO, musica::LATO), br.copertina.data(), musica::LATO * 4,
                                 D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &bTesta);
        }
        // barrette che ballano: ~16 fotogrammi al secondo; solo il timer: 4 (i secondi). Niente se non si vede
        const int periodo = testaK <= 0.001 ? 0 : pMu > 0.001 && br.suona ? 60 : pTi > 0.001 ? 250 : 0;
        if (periodo != periodoTesta) {
            periodoTesta = periodo;
            if (periodo) SetTimer(icone, TIMER_TESTA, periodo, nullptr); else KillTimer(icone, TIMER_TESTA);
        }
        return anima;
    }
    // larghezze piene di musica e timer (con i tasti in proporzione all'allargamento), alla scala attuale
    float larghezzaMusica() const { const float d = dpi * scTesta; return S * scTesta * 0.62f + 22 * d + (float)kMus * (3 * 26 + 6) * d; }
    float cifreTimer() {   // larghezza del tempo a grandezza 1 (cifre a larghezza fissa mentre i secondi scorrono)
        std::wstring z = comodita::durata(comodita::timerResto());
        for (wchar_t& c : z) if (c >= L'0' && c <= L'9') c = L'0';
        return larghezzaTesto(z, fmtOra);
    }
    float larghezzaTimer() { const float d = dpi * scTesta; return 24 * d + cifreTimer() * scTesta + (float)kTim * (44 + 6 + 26 + 4) * d; }

    static bool dentro(const D2D1_RECT_F& r, float x, float y) { return r.right > r.left && x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

    // (ogni 500 ms da aggiornaStato) brano, pausa, timer, segni o notch fisso cambiati, o pausa da piu' di 8 s
    UINT firmaTesta = 0xFFFFFFFF;
    bool testaCambiata() {
        const musica::Brano& br = notch.musicaOra();
        // anche col dock giu' (nessun disegno): gli 8 s della pausa contano da quando ha smesso davvero (R20261120-141156-S2)
        if (br.c && br.suona) ultimaMusica = adesso();
        const UINT f = (notch.fisso() ? 1u : 0u) | (br.c ? 2u : 0u) | (br.suona ? 4u : 0u) | (comodita::timerAttivo() ? 8u : 0u) |
                       (comodita::sveglio() ? 16u : 0u) | (comodita::silenzio() ? 32u : 0u) | (br.versione << 6);
        const bool scaduta = testaMusica && !br.suona && adesso() - ultimaMusica >= 8;
        if (f == firmaTesta && !scaduta) return false;
        firmaTesta = f;
        return true;
    }

    bool inTesta(float x, float y) const {
        return rettTesta.right > rettTesta.left && x >= rettTesta.left && x < rettTesta.right && y >= rettTesta.top - 6 * dpi && y <= rettTesta.bottom + PAD;
    }
    // tasto della testa sotto il mouse: 0 indietro, 1 play/pausa, 2 avanti, 3 +1 min, 4 stop; -1 nessuno
    // il punto logico (x, y) e' sul tasto r? Il tasto e' disegnato dritto attorno al suo centro (dritto): si confronta
    // sullo schermo, cosi' ai lati la pillola "+1 min", larga e bassa, si prende dove la si vede (R20261120-190507-S1)
    bool sulTasto(const D2D1_RECT_F& r, float x, float y) const {
        const D2D1_POINT_2F p = fis(x, y), c = fis((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        return std::abs(p.x - c.x) <= (r.right - r.left) / 2 && std::abs(p.y - c.y) <= (r.bottom - r.top) / 2;
    }
    int tastoTestaIn(float x, float y) const {
        for (int i = 0; i < 5; i++) {
            // (solo ad allargamento finito: prima i tasti stanno gia' al posto finale, oltre lo spazio concesso, e potevano
            // finire sopra il timer, R20261120-145131-S1)
            const bool vale = i <= 2 ? kMus > 0.98 : kTim > 0.98;
            if (vale && sulTasto(tastoTesta[i], x, y)) return i;
        }
        return -1;
    }
    void premiTastoTesta(int b) {
        if (b >= 0 && b <= 2) notch.comandoMusica(b);
        else if (b == 3) comodita::aggiungiTimer(60000);
        else if (b == 4) comodita::fermaTimer();
        dirty = true;
    }

    // tazzina (tieni sveglio) e luna (non disturbare), come nel notch, col colore del dock
    void segnoTesta(bool tazza, float cx, float cy, D2D1_COLOR_F ink) {
        const float d = dpi;
        pennello->SetColor(ink);
        if (tazza) {
            dc->FillRoundedRectangle({{cx - 5 * d, cy - 2 * d, cx + 3 * d, cy + 5 * d}, 1.6f * d, 1.6f * d}, pennello);
            dc->DrawEllipse({{cx + 4 * d, cy + 1.2f * d}, 2.2f * d, 2.2f * d}, pennello, 1.3f * d);
            dc->DrawLine({cx - 2.5f * d, cy - 4 * d}, {cx - 2.5f * d, cy - 6.5f * d}, pennello, 1.1f * d);
            dc->DrawLine({cx + 0.5f * d, cy - 4 * d}, {cx + 0.5f * d, cy - 6.5f * d}, pennello, 1.1f * d);
            return;
        }
        disegnaGeo(geoLunaTesta.Get(), cx, cy);
    }

    // un tasto rotondo della testa (evidenza col mouse sopra, piu' scuro premuto)
    void fondoTasto(int i, bool scuro, float a) {
        const D2D1_RECT_F& r = tastoTesta[i];
        const bool sopraT = mouseDentro && sulTasto(r, mouseX, mouseY);
        if (!sopraT && tastoPremuto != i) return;
        const float q = tastoPremuto == i ? 0.22f : 0.12f;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, q * a) : D2D1::ColorF(0, 0, 0, q * 0.6f * a));
        const float rr = (r.bottom - r.top) / 2;
        dc->FillRoundedRectangle({r, rr, rr}, pennello);
    }

    // disegna la testa all'inizio del dock (x0: dove comincia), alla scala della lente (scTesta); true se sta animando.
    // Ogni parte e' ritagliata alla sua larghezza del momento e sfuma con la sua presenza: entrando e uscendo si scopre
    // e si copre, senza salti
    bool disegnaTestaDock(float x0, float yb, bool scuro, double t) {
        if (larghezzaTesta() <= 0) { rettTesta = rettMus = rettTim = {}; return false; }
        const float k = (float)std::clamp(testaK, 0.0, 1.0), cw = largTesta * k, sc = scTesta, d = dpi * sc, Ss = S * sc;
        const D2D1_RECT_F r = {x0, yb - Ss, x0 + cw, yb};
        rettTesta = r;
        // separatore fra la testa e la prima icona
        pennello->SetColor(D2D1::ColorF(scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, scuro ? 1.f : 0.f, 0.22f * k));
        const float sx = x0 + cw + (GAP + 0.5f) * k;
        dc->DrawLine({sx, yb - S * 0.85f}, {sx, yb - S * 0.15f}, pennello, 1.0f);
        // capsula: fondo come ora e data in coda (solo col vetro trasparente), evidenza col mouse sopra
        const float cy = (r.top + r.bottom) / 2, ph = Ss * 0.42f;
        const D2D1_ROUNDED_RECT capsula = {{r.left, cy - ph, r.right, cy + ph}, std::min(10 * d, ph) * raggio::fattore(), std::min(10 * d, ph) * raggio::fattore()};
        const double e = verso(evTesta, (mouseDentro && inTesta(mouseX, mouseY)) ? 1.0 : 0.0, 0.05);
        bool anima = e != evTesta;
        evTesta = e;
        {
            const float quanto = contrastoCapsule();
            if (quanto > 0.02f) {
                pennello->SetColor(scuro ? D2D1::ColorF(0.12f, 0.12f, 0.14f, 0.5f * quanto * k) : D2D1::ColorF(1, 1, 1, 0.6f * quanto * k));
                dc->FillRoundedRectangle(capsula, pennello);
            }
        }
        if (e > 0.01) {
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f * (float)e * k) : D2D1::ColorF(1, 1, 1, 0.55f * (float)e * k));
            dc->FillRoundedRectangle(capsula, pennello);
        }
        // contenuti: entrano con la comparsa, tagliati alla capsula mentre si allarga
        dc->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const D2D1_COLOR_F ink0 = scuro ? D2D1::ColorF(1, 1, 1, 0.92f * k) : D2D1::ColorF(0.08f, 0.08f, 0.1f, 0.86f * k);
        float x = r.left + 10 * d, prima = 0;
        // segni: rimbalzo (scala con un poco di oltre) e un'onda che si allarga e sfuma, per 0,7 s dalla comparsa
        for (int i = 0; i < 2; i++) {
            const float p = (float)std::clamp(i == 0 ? pSv : pSi, 0.0, 1.0);
            if (p <= 0.01f) continue;
            const D2D1_COLOR_F ink = {ink0.r, ink0.g, ink0.b, ink0.a * p};
            const double et = t - (i == 0 ? tSveglio : tSilenzio);
            const float cx = x + 10 * d * p;
            float sp = 1;   // rimbalzo della comparsa
            if (et < 0.7) {
                const float u = (float)std::clamp(et / 0.45, 0.0, 1.0), c1 = 1.70158f, c3 = c1 + 1;
                sp = 0.4f + 0.6f * (1 + c3 * (u - 1) * (u - 1) * (u - 1) + c1 * (u - 1) * (u - 1));   // easeOutBack
                const float o = (float)std::clamp(et / 0.7, 0.0, 1.0);
                pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.5f * (1 - o)});
                dc->DrawEllipse({{cx, cy}, (7 + 9 * o) * d, (7 + 9 * o) * d}, pennello, 1.2f * d);
            }
            dritto(cx, cy, sc * sp * (0.6f + 0.4f * p));
            segnoTesta(i == 0, cx, cy, ink);   // (disegnato a grandezza 1 attorno al centro: lo scala la trasformazione)
            piano();
            x += 20 * d * p;
        }
        prima = std::min(1.0f, (float)(pSv + pSi));
        if (pMu > 0.001) {
            const float p = (float)std::clamp(pMu, 0.0, 1.0);
            x += 12 * d * p * prima;
            const float x1 = x, largo = larghezzaMusica();
            const D2D1_COLOR_F ink = {ink0.r, ink0.g, ink0.b, ink0.a * p};
            dc->PushAxisAlignedClip({x1, r.top, x1 + largo * p, r.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const float q = Ss * 0.62f;
            const D2D1_RECT_F rc = {x, cy - q / 2, x + q, cy + q / 2};
            dritto((rc.left + rc.right) / 2, cy);   // (copertina dritta)
            ID2D1BitmapBrush* bb = nullptr;
            if (bTesta && SUCCEEDED(dc->CreateBitmapBrush(bTesta, &bb)) && bb) {
                const D2D1_SIZE_F bs = bTesta->GetSize();
                bb->SetTransform(D2D1::Matrix3x2F::Scale(q / bs.width, q / bs.height) * D2D1::Matrix3x2F::Translation(rc.left, rc.top));
                bb->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                bb->SetOpacity(k * p);
                dc->FillRoundedRectangle({rc, q * 0.22f, q * 0.22f}, bb);
                bb->Release();
            } else {   // senza copertina: riquadro con una nota
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.14f * k * p) : D2D1::ColorF(0, 0, 0, 0.10f * k * p));
                dc->FillRoundedRectangle({rc, q * 0.22f, q * 0.22f}, pennello);
                const float nx = (rc.left + rc.right) / 2, ny = cy;
                pennello->SetColor(ink);
                dc->FillEllipse({{nx - 2.5f * d, ny + 3.5f * d}, 2.6f * d, 2.1f * d}, pennello);
                dc->DrawLine({nx, ny + 3.5f * d}, {nx, ny - 5.5f * d}, pennello, 1.3f * d);
                dc->DrawLine({nx, ny - 5.5f * d}, {nx + 4 * d, ny - 3.5f * d}, pennello, 1.3f * d);
            }
            piano();
            // barrette: ballano mentre suona, ferme e basse in pausa (come nel notch)
            const musica::Brano& br = notch.musicaOra();
            const float bx = rc.right + 8 * d, lb = 2.4f * d, passo = (14 * d - lb) / 3;
            dritto(bx + 7 * d, cy);   // (barrette in piedi anche ai lati)
            pennello->SetColor(ink);
            for (int i = 0; i < 4; i++) {
                float kb = 0.25f;
                if (br.suona) kb = (float)(0.35 + 0.65 * std::fabs(std::sin(t * (5.1 + i * 1.7) + i * 1.3)));
                const float hb = std::max(2.4f * d, 12 * d * kb);
                dc->FillRoundedRectangle({{bx + i * passo, cy - hb / 2, bx + i * passo + lb, cy + hb / 2}, lb / 2, lb / 2}, pennello);
            }
            piano();
            x = bx + 14 * d;
            // tasti (col mouse sopra): indietro, play/pausa, avanti; disegnati solo nello spazio gia' concesso
            const float km = (float)std::clamp(kMus, 0.0, 1.0);
            dc->PushAxisAlignedClip({x, r.top, x + km * (3 * 26 + 6) * d, r.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            for (int i = 0; i < 3; i++) {
                const float tc = x + 6 * d + (13 + 26 * i) * d;
                tastoTesta[i] = {tc - 12 * d, cy - 12 * d, tc + 12 * d, cy + 12 * d};
                if (km < 0.02f) continue;
                fondoTasto(i, scuro, km * k * p);
                dritto(tc, cy);   // (simboli dritti: ai lati i tasti stanno in colonna)
                pennello->SetColor({ink.r, ink.g, ink.b, ink.a * km});
                const float tr = 4.2f * d;
                D2D1_MATRIX_3X2_F primaTasto{}; dc->GetTransform(&primaTasto);
                auto triangolo = [&](float ax, bool destra) {   // punta a destra o a sinistra
                    if (!geoTriangoloTesta) return;
                    const float sxT = destra ? tr : -tr;
                    dc->SetTransform(D2D1::Matrix3x2F::Scale(sxT, tr) * D2D1::Matrix3x2F::Translation(ax, cy) * primaTasto);
                    dc->FillGeometry(geoTriangoloTesta.Get(), pennello);
                    dc->SetTransform(primaTasto);
                };
                if (i == 1) {
                    if (br.suona) {   // pausa: due barre
                        dc->FillRoundedRectangle({{tc - 4 * d, cy - 5 * d, tc - 1.3f * d, cy + 5 * d}, 1 * d, 1 * d}, pennello);
                        dc->FillRoundedRectangle({{tc + 1.3f * d, cy - 5 * d, tc + 4 * d, cy + 5 * d}, 1 * d, 1 * d}, pennello);
                    } else triangolo(tc + 1 * d, true);
                } else {
                    const bool destra = i == 2;
                    triangolo(tc + (destra ? -2.5f : 2.5f) * d, destra);
                    triangolo(tc + (destra ? 2.5f : -2.5f) * d, destra);
                }
                piano();
            }
            dc->PopAxisAlignedClip();
            dc->PopAxisAlignedClip();
            x = x1 + largo * p;
            rettMus = p > 0.5f ? D2D1_RECT_F{x1 - 6 * d, r.top, x + 6 * d, r.bottom} : D2D1_RECT_F{};
            prima = std::min(1.0f, prima + p);
        } else rettMus = {};
        if (pTi > 0.001) {
            const float p = (float)std::clamp(pTi, 0.0, 1.0);
            x += 12 * d * p * prima;
            const float x1 = x, largo = larghezzaTimer();
            dc->PushAxisAlignedClip({x1, r.top, x1 + largo * p, r.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const D2D1_COLOR_F ink = {ink0.r, ink0.g, ink0.b, ink0.a * p};
            // anello che si svuota e il tempo che resta, in arancio come nel notch
            const float rr = 7 * d, ax = x + rr + 2 * d;
            dritto(ax, cy);   // (l'arco parte sempre dall'alto)
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.22f * k * p) : D2D1::ColorF(0, 0, 0, 0.16f * k * p));
            dc->DrawEllipse({{ax, cy}, rr, rr}, pennello, 2.2f * d);
            const float av = std::clamp((float)comodita::timerAvanzamento(), 0.0f, 1.0f);
            pennello->SetColor(D2D1::ColorF(1.0f, 0.62f, 0.04f, k * p));
            if (av >= 0.999f) dc->DrawEllipse({{ax, cy}, rr, rr}, pennello, 2.2f * d);
            else if (av > 0.001f) {
                ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* sk = nullptr;
                if (SUCCEEDED(f2d->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&sk))) {
                    const float ang = av * 2 * (float)M_PI;
                    sk->BeginFigure({ax, cy - rr}, D2D1_FIGURE_BEGIN_HOLLOW);
                    sk->AddArc(D2D1::ArcSegment({ax + rr * std::sin(ang), cy - rr * std::cos(ang)}, {rr, rr}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                                av > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                    sk->EndFigure(D2D1_FIGURE_END_OPEN);
                    if (SUCCEEDED(sk->Close())) dc->DrawGeometry(g, pennello, 2.2f * d);
                }
                if (sk) sk->Release();
                if (g) g->Release();
            }
            piano();
            // tempo che resta (scritto a grandezza 1 e scalato attorno al suo inizio)
            const std::wstring cifre = comodita::durata(comodita::timerResto());
            const float tw = cifreTimer();
            const float xt = ax + rr + 6 * d;
            // (dritto attorno al centro della scritta: ai lati sta in mezzo allo spessore del dock)
            const float tcx = xt + tw * sc / 2;
            dritto(tcx, cy, sc);
            dc->DrawText(cifre.c_str(), (UINT32)cifre.size(), fmtOra, {tcx - tw / 2, cy - 10 * dpi, tcx + tw / 2, cy + 10 * dpi}, pennello);
            piano();
            x = xt + tw * sc;
            // tasti (col mouse sopra): +1 min e stop, disegnati solo nello spazio gia' concesso
            const float kt = (float)std::clamp(kTim, 0.0, 1.0);
            tastoTesta[3] = {x + 6 * d, cy - 11 * d, x + 50 * d, cy + 11 * d};
            tastoTesta[4] = {x + 56 * d, cy - 12 * d, x + 80 * d, cy + 12 * d};
            if (kt > 0.02f) {
                dc->PushAxisAlignedClip({x, r.top, x + kt * (44 + 6 + 26 + 4) * d, r.bottom}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                const D2D1_RECT_F& rp = tastoTesta[3];
                const bool sopraP = mouseDentro && sulTasto(rp, mouseX, mouseY);
                dritto((rp.left + rp.right) / 2, cy);   // (pillola e scritta dritte anche ai lati)
                pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, (tastoPremuto == 3 ? 0.30f : sopraP ? 0.22f : 0.14f) * kt * k * p)
                                         : D2D1::ColorF(0, 0, 0, (tastoPremuto == 3 ? 0.18f : sopraP ? 0.13f : 0.08f) * kt * k * p));
                dc->FillRoundedRectangle({rp, 11 * d, 11 * d}, pennello);
                pennello->SetColor({ink.r, ink.g, ink.b, ink.a * kt});
                const std::wstring piu = testi::t(L"+1 min", L"+1 min");
                const float pcx = (rp.left + rp.right) / 2;
                dritto(pcx, cy, sc);
                dc->DrawText(piu.c_str(), (UINT32)piu.size(), fmtData, {pcx - 22 * dpi, cy - 11 * dpi, pcx + 22 * dpi, cy + 11 * dpi}, pennello);
                piano();
                const D2D1_RECT_F& rs = tastoTesta[4];
                const float scx = (rs.left + rs.right) / 2;
                pennello->SetColor(D2D1::ColorF(1.0f, 0.42f, 0.32f, (tastoPremuto == 4 ? 1.0f : 0.85f) * kt * k * p));
                dc->FillEllipse({{scx, cy}, 11 * d, 11 * d}, pennello);
                pennello->SetColor(D2D1::ColorF(1, 1, 1, kt * k * p));
                dc->FillRoundedRectangle({{scx - 3.5f * d, cy - 3.5f * d, scx + 3.5f * d, cy + 3.5f * d}, 1.2f * d, 1.2f * d}, pennello);
                dc->PopAxisAlignedClip();
            }
            dc->PopAxisAlignedClip();
            x = x1 + largo * p;
            rettTim = p > 0.5f ? D2D1_RECT_F{x1 - 6 * d, r.top, x + 6 * d, r.bottom} : D2D1_RECT_F{};
        } else rettTim = {};
        dc->PopAxisAlignedClip();
        if (t - tSveglio < 0.7 || t - tSilenzio < 0.7) anima = true;
        return anima;
    }

    // velo chiaro, bordo luminoso e sottile contorno scuro: stessa forma del vetro sotto
    // fondo di vetro (velo e bordi sopra il vetro acrilico); a: opacita' (quella del dock, impostazione; 1 i pannelli)
    // tinta: colore scelto per il dock (nullptr: chiaro o scuro col tema), piu' coprente perche' si veda
    void disegnaFondo(const D2D1_RECT_F& f, bool scuro, float a = 1, const D2D1_COLOR_F* tinta = nullptr) {
        pennello->SetColor(tinta ? D2D1::ColorF(tinta->r, tinta->g, tinta->b, 0.62f * a)
                                 : scuro ? D2D1::ColorF(0.12f, 0.12f, 0.14f, 0.35f * a) : D2D1::ColorF(1, 1, 1, 0.38f * a));
        dc->FillRoundedRectangle({f, RAGGIO, RAGGIO}, pennello);
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.14f * a) : D2D1::ColorF(1, 1, 1, 0.75f * a));
        dc->DrawRoundedRectangle({{f.left + 0.5f, f.top + 0.5f, f.right - 0.5f, f.bottom - 0.5f}, std::max(0.0f, RAGGIO - 0.5f), std::max(0.0f, RAGGIO - 0.5f)}, pennello, 1.0f);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.45f : 0.10f) * a));
        dc->DrawRoundedRectangle({{f.left - 0.5f, f.top - 0.5f, f.right + 0.5f, f.bottom + 0.5f}, RAGGIO + 0.5f, RAGGIO + 0.5f}, pennello, 1.0f);
    }

    void disegnaEtichetta(bool scuro) {
        const float a = (float)etichettaAlfa;
        IDWriteTextLayout* lay = nullptr;
        if (FAILED(fdw->CreateTextLayout(etichettaTesto.c_str(), (UINT32)etichettaTesto.size(), testo, 800, 40, &lay))) return;
        DWRITE_TEXT_METRICS tm{}; lay->GetMetrics(&tm);
        float lw = tm.widthIncludingTrailingWhitespace + 22 * dpi;
        const float lh = 28 * dpi;
        // Disegnata dritta nelle coordinate della finestra, dal lato interno dell'icona: sopra (dock in basso), sotto
        // (in alto), a destra o a sinistra (ai lati, dove la finestra ha extraLato in piu' per lei). Dentro lo schermo
        // anche per gli elementi vicino al bordo
        const D2D1_POINT_2F p = fis(etichettaCx, etichettaTop);
        D2D1_RECT_F rr{};
        if (verticale()) {
            lw = std::min(lw, (float)extraLato() - 6 * dpi);   // (un titolo lunghissimo si taglia: lo spazio e' quello)
            const float cy = std::clamp(p.y, lh / 2 + 6 * dpi, finH() - lh / 2 - 6 * dpi);
            const float x0 = lato == 2 ? p.x : p.x - lw;
            rr = {x0, cy - lh / 2, x0 + lw, cy + lh / 2};
            lay->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        } else {
            const float cx = std::clamp(p.x, lw / 2 + 6 * dpi, W - lw / 2 - 6 * dpi), top = lato == 1 ? p.y : p.y - lh;
            rr = {cx - lw / 2, top, cx + lw / 2, top + lh};
        }
        rettEtichetta = rr;
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        pennello->SetColor(scuro ? D2D1::ColorF(0.18f, 0.18f, 0.2f, 0.92f * a) : D2D1::ColorF(0.96f, 0.96f, 0.97f, 0.95f * a));
        dc->FillRoundedRectangle({rr, 7 * dpi * raggio::fattore(), 7 * dpi * raggio::fattore()}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, 0.15f * a));
        dc->DrawRoundedRectangle({rr, 7 * dpi * raggio::fattore(), 7 * dpi * raggio::fattore()}, pennello, 1.0f);
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, a) : D2D1::ColorF(0.1f, 0.1f, 0.1f, a));
        lay->SetMaxWidth(lw); lay->SetMaxHeight(lh);
        dc->DrawTextLayout({rr.left, rr.top}, lay, pennello);
        piano();
        lay->Release();
    }

    // ---- misura testo e simboli ----
    float larghezzaTesto(const std::wstring& s, IDWriteTextFormat* f) {
        IDWriteTextLayout* lay = nullptr;
        if (FAILED(fdw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, 1000, 100, &lay))) return 0;
        DWRITE_TEXT_METRICS tm{}; lay->GetMetrics(&tm); lay->Release();
        return tm.widthIncludingTrailingWhitespace;
    }

    // simboli disegnati a mano, tratti morbidi in stile SF Symbols (coordinate in px a 96 dpi, scalate)
    void linea(float x1, float y1, float x2, float y2, float cx, float cy, float sp = 1.8f) {
        dc->DrawLine({cx + x1 * dpi, cy + y1 * dpi}, {cx + x2 * dpi, cy + y2 * dpi}, pennello, sp * dpi, tratto);
    }

    void arco(float cx, float cy, float r, float a0, float a1, float sp = 1.8f) {
        ID2D1PathGeometry* g = nullptr;
        if (FAILED(f2d->CreatePathGeometry(&g))) return;
        ID2D1GeometrySink* s = nullptr;
        if (FAILED(g->Open(&s))) { g->Release(); return; }   // (R20261121-001416-S5)
        const float rr = r * dpi;
        s->BeginFigure({cx + rr * std::cos(a0), cy + rr * std::sin(a0)}, D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddArc(D2D1::ArcSegment({cx + rr * std::cos(a1), cy + rr * std::sin(a1)}, {rr, rr}, 0,
                                   D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close(); s->Release();
        dc->DrawGeometry(g, pennello, sp * dpi, tratto);
        g->Release();
    }

    void simboloWidget(float cx, float cy) {
        const float l = 6.5f * dpi, g = 2.5f * dpi, r = 2.0f * dpi;
        for (int i = 0; i < 4; i++) {
            const float x = cx - l - g / 2 + (i % 2) * (l + g), y = cy - l - g / 2 + (i / 2) * (l + g);
            dc->FillRoundedRectangle({{x, y, x + l, y + l}, r, r}, pennello);
        }
    }

    void simboloFreccia(float cx, float cy) {
        linea(-5, 2.5f, 0, -2.5f, cx, cy, 2.0f);
        linea(0, -2.5f, 5, 2.5f, cx, cy, 2.0f);
    }

    void simboloRete(float cx, float cy, D2D1_COLOR_F inchiostro) {
        const float pi = (float)M_PI;
        if (rete == 2) {   // Wi-Fi: tre archi e un punto
            const float by = cy + 6 * dpi;
            dc->FillEllipse({{cx, by - 0.5f * dpi}, 1.6f * dpi, 1.6f * dpi}, pennello);
            for (float r : {5.5f, 9.5f, 13.5f}) arco(cx, by, r, -pi * 0.75f, -pi * 0.25f, 2.0f);
            return;
        }
        // cavo: "<···>" come su macOS; senza connessione sbiadito e barrato
        if (rete == 0) pennello->SetColor({inchiostro.r, inchiostro.g, inchiostro.b, inchiostro.a * 0.35f});
        linea(-5, -5, -9, 0, cx, cy); linea(-9, 0, -5, 5, cx, cy);
        linea(5, -5, 9, 0, cx, cy); linea(9, 0, 5, 5, cx, cy);
        for (float x : {-3.0f, 0.0f, 3.0f}) dc->FillEllipse({{cx + x * dpi, cy}, 1.2f * dpi, 1.2f * dpi}, pennello);
        if (rete == 0) { pennello->SetColor(inchiostro); linea(-8, 8, 8, -8, cx, cy, 2.0f); }
    }

    void simboloVolume(float cx, float cy) {
        const float x0 = cx - 4 * dpi;   // l'altoparlante sta a sinistra, le onde a destra
        if (geoConoVolume) {
            D2D1_MATRIX_3X2_F prima{}; dc->GetTransform(&prima);
            dc->SetTransform(D2D1::Matrix3x2F::Translation(x0, cy) * prima);
            dc->FillGeometry(geoConoVolume.Get(), pennello);
            dc->DrawGeometry(geoConoVolume.Get(), pennello, 1.0f * dpi, tratto);   // angoli ammorbiditi
            dc->SetTransform(prima);
        }
        if (!audioOk || muto) {
            linea(6, -3, 11, 2, x0, cy); linea(11, -3, 6, 2, x0, cy);
            return;
        }
        const int onde = volume <= 0.001f ? 0 : volume < 0.34f ? 1 : volume < 0.67f ? 2 : 3;
        for (int i = 0; i < onde; i++) disegnaGeo(geoOndaVolume[i].Get(), x0 + 1.5f * dpi, cy, 1.8f * dpi);
    }

    // aggiorna la connessione solo su notifica del kernel (o ogni 2 s di riserva se la notifica non e' registrata)
    bool aggiornaReteSeServe(bool forza = false) {
        const bool daLeggere = forza || (avvisiRete ? reteCambiata.exchange(false, std::memory_order_relaxed) : (conteggioTimer % 4 == 0));
        if (!daLeggere) return false;
        if (forza) reteCambiata.store(false, std::memory_order_relaxed);
        const int r0 = rete;
        const std::wstring n0 = nomeRete;
        leggiRete();
        return r0 != rete || n0 != nomeRete;
    }

    // sincronizza audio, uscita e rete quando si entra nella vista del centro di controllo
    void sincronizzaControllo() {
        if (ascoltoAudio && ascoltoAudio->uscitaCambiata.exchange(false, std::memory_order_relaxed)) {
            agganciaVolumeAudio();
            uscitaDaRileggere = true;
        }
        if (uscitaDaRileggere || !ascoltoAudio) { uscitaDaRileggere = false; leggiUscita(); }
        if (!ascoltoAudio || !volumeAscoltato || ascoltoAudio->volumeCambiato.exchange(false, std::memory_order_relaxed)) leggiVolume();
        aggiornaReteSeServe(!avvisiRete);
        sis.avvia(); sis.rileggi();
    }

    // ora, testa del dock e (solo a pannello aperto e su evento) audio e rete: niente sondaggi COM/IP a riposo
    void aggiornaStato(bool tutto) {
        if (!tutto) ++conteggioTimer;
        aggiornaLingua();
        SYSTEMTIME st; GetLocalTime(&st);
        wchar_t b[96];
        // ora: come Windows (impostazione del sistema) oppure 12/24 ore scelti qui
        b[0] = 0;
        if (oraFormato == 2) GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"HH:mm", b, 96);
        else if (oraFormato == 1) GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"h:mm tt", b, 96);   // (stessi am/pm di Windows)
        else GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, b, 96);
        if (!b[0]) swprintf(b, 96, L"%02d:%02d", st.wHour, st.wMinute);   // (riserva: un'ora c'e' sempre)
        if (testoOra != b) {
            testoOra = b;
            const wchar_t* loc = testi::locale();
            if (GetDateFormatEx(loc, 0, &st, testi::t(L"ddd d MMM", L"ddd, MMM d"), b, 96, nullptr)) testoData = b;
            if (GetDateFormatEx(loc, 0, &st, testi::t(L"dddd d MMMM yyyy", L"dddd, MMMM d, yyyy"), b, 96, nullptr)) { testoDataLunga = b; if (!testoDataLunga.empty()) testoDataLunga[0] = (wchar_t)towupper(testoDataLunga[0]); }
            // con un calendario non gregoriano scelto in Windows la data del pannello (sopra il calendario) e' nel suo
            // (issue #24); ora, data breve del dock e notch restano quelle di sempre
            if (const calendario::Mese& cm = calendario::meseUtente(loc); cm.ok && !cm.dataLunga.empty()) testoDataLunga = cm.dataLunga;
            // giorno e data del notch: due parti, ognuna si spegne dalle impostazioni; senza entrambe resta solo l'ora
            const wchar_t* f = notchGiorno && notchData ? testi::t(L"dddd d MMMM", L"dddd, MMMM d")
                             : notchGiorno ? L"dddd" : notchData ? testi::t(L"d MMMM", L"MMMM d") : nullptr;
            testoNotch.clear();
            if (f && GetDateFormatEx(loc, 0, &st, f, b, 96, nullptr)) { testoNotch = b; if (!testoNotch.empty()) testoNotch[0] = (wchar_t)towupper(testoNotch[0]); }
            notch.testi(testoOra, testoNotch);   // il notch mostra ora e data
            if (oraNelDock || presenzaOraDock > 0) dirty = true;
            if (pannelloTipo == P_NOTIFICHE) pDirty = true;
        }
        if (tutto) {
            leggiVolume();
            reteCambiata.store(true, std::memory_order_relaxed);
            uscitaDaRileggere = true;
        }
        if (ascoltoAudio && ascoltoAudio->uscitaCambiata.exchange(false, std::memory_order_relaxed)) {
            agganciaVolumeAudio();
            uscitaDaRileggere = true;
        }
        if (pannelloTipo == P_CONTROLLO && !pChiusura) {
            if (uscitaDaRileggere || !ascoltoAudio) {
                uscitaDaRileggere = false;
                const std::wstring u0 = nomeUscita; leggiUscita();
                if (u0 != nomeUscita) pDirty = true;
            }
            if (!ascoltoAudio || !volumeAscoltato || ascoltoAudio->volumeCambiato.exchange(false, std::memory_order_relaxed)) {
                const float v0 = volume; const bool m0 = muto, ok0 = audioOk;
                leggiVolume();
                if (std::abs(v0 - volume) > 0.004f || m0 != muto || ok0 != audioOk) pDirty = true;
            }
            if (aggiornaReteSeServe()) pDirty = true;
        }
        // testa del dock: musica e timer cambiano senza che il dock lo sappia (li legge il notch): si ridisegna qui
        if (testaCambiata()) dirty = true;
        if (widD.pronto.exchange(false) && pannelloTipo == P_WIDGET) { wid = widD.copia(); pDirty = true; }
        // radio e luminosita' lette dal thread: il pannello si ridisegna (e si allunga se la luminosita' e' regolabile)
        if (sis.pronto.exchange(false) && pannelloTipo == P_CONTROLLO && !pChiusura) { riadattaControllo(); pDirty = true; }
    }

    IAudioEndpointVolume* volumeDispositivo() {
        if (!audio) return nullptr;
        IMMDevice* d = nullptr;
        if (FAILED(audio->GetDefaultAudioEndpoint(eRender, eConsole, &d))) return nullptr;
        IAudioEndpointVolume* v = nullptr;
        d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, (void**)&v);
        d->Release();
        return v;
    }

    void leggiVolume() {
        if (!volumeAttivo) agganciaVolumeAudio();
        audioOk = volumeAttivo != nullptr;
        if (!volumeAttivo) return;
        float l = 0; BOOL m = FALSE;
        if (FAILED(volumeAttivo->GetMasterVolumeLevelScalar(&l)) || FAILED(volumeAttivo->GetMute(&m))) {
            agganciaVolumeAudio();
            audioOk = volumeAttivo != nullptr;
            if (!volumeAttivo) return;
            volumeAttivo->GetMasterVolumeLevelScalar(&l);
            volumeAttivo->GetMute(&m);
        }
        volume = l; muto = m != FALSE;
    }

    void cambiaVolume(float delta) {
        if (!volumeAttivo) agganciaVolumeAudio();
        if (!volumeAttivo) return;
        float l = 0; volumeAttivo->GetMasterVolumeLevelScalar(&l);
        l = std::clamp(std::round((l + delta) * 50) / 50, 0.0f, 1.0f);   // passi del 2%
        volumeAttivo->SetMasterVolumeLevelScalar(l, nullptr);
        if (delta > 0) volumeAttivo->SetMute(FALSE, nullptr);
        leggiVolume();
        if (pannelloTipo == P_CONTROLLO) pDirty = true;
    }

    // connessione attiva: una scheda accesa con un gateway (Wi-Fi o cavo)
    void leggiRete() {
        Cronometro cr(this, "leggiRete");
        ULONG n = 16 * 1024;
        std::vector<BYTE> buf(n);
        const ULONG fl = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
        ULONG r = GetAdaptersAddresses(AF_UNSPEC, fl, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &n);
        if (r == ERROR_BUFFER_OVERFLOW) { buf.resize(n); r = GetAdaptersAddresses(AF_UNSPEC, fl, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(), &n); }
        rete = 0; nomeRete.clear();
        if (r != NO_ERROR) return;
        for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || !a->FirstGatewayAddress || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            const int tipo = a->IfType == IF_TYPE_IEEE80211 ? 2 : 1;
            if (tipo > rete || rete == 0) { rete = tipo; nomeRete = a->FriendlyName ? a->FriendlyName : testi::t(L"Rete", L"Network"); }
            if (tipo == 1) break;   // col cavo collegato e' quella in uso
        }
    }

    // ---- pannelli in stile iOS (al posto di quelli di Windows, che si agganciano alla barra e la fanno risalire) ----
    enum { P_NESSUNO, P_SFONDO, P_CONTROLLO, P_NOTIFICHE, P_WIDGET, P_MIXER, P_APPUNTI, P_WIFI, P_BLUETOOTH, P_AI, P_WPLUGIN };
    static const UINT WM_AI_AGGIORNATO = WM_APP + 33;
    static const UINT WM_WPLUGIN_AGGIORNATO = WM_APP + 53;
    ai::Monitor aiMon;
    ai::Riepilogo aiStato;
    uint64_t aiVer = 0;
    bool aiLetto = false;
    float aiScroll = 0;
    float aiScrollMax = 0;
    void sincronizzaAI();
    float altezzaAI() const;
    void disegnaAI(bool scuro, D2D1_COLOR_F ink);
    void focusAgente(const ai::Agente& a);
    wplugin::Monitor wplugMon;
    wplugin::Riepilogo wplugStato;
    uint64_t wplugVer = 0;
    std::wstring wplugIdAperto;
    float wplugScroll = 0;
    float wplugScrollMax = 0;
    const wplugin::Widget* trovaWPlugin(const std::wstring& id) const {
        for (const auto& w : wplugStato.widgets) if (w.id == id) return &w;
        return nullptr;
    }
    void sincronizzaWPlugin();
    float altezzaWPlugin() const;
    void disegnaWPlugin(bool scuro, D2D1_COLOR_F ink);
    void apriWPlugin(const std::wstring& id);
    // reti Wi-Fi (vista P_WIFI, wifi.h): ultima copia del thread, per il disegno
    wifi::Wifi wlan;
    std::vector<wifi::Rete> wlReti;
    int wlStato = wifi::S_AVVIO, wlEsito = wifi::E_NIENTE;
    std::string wlEsitoDi;
    bool wlCerca = false;
    double wlCercataT = -100;   // ultima scansione chiesta (la vista aperta ne chiede una ogni 10 s)
    // dispositivi Bluetooth (bluetooth.h): l'elenco costa meno di 2 ms, si legge qui e si tiene per il disegno
    std::vector<bt::Dispositivo> btDisp;
    bool btValido = false;             // c'e' una radio (Bluetooth non spento/assente)
    double btLettoT = -100;            // ultima lettura (vista aperta: si rilegge ogni 3 s)
    void aggiornaBt();                 // (definita in centro.h: puo' cambiare l'altezza della vista)
    float altezzaBluetooth() const;
    int righeBluetooth() const;
    void disegnaBluetooth(bool scuro, D2D1_COLOR_F ink);
    double wifiK = -1;          // pallina dell'interruttore Wi-Fi della vista: 0 spento .. 1 acceso (animata)
    double btK = -1;            // lo stesso per l'interruttore della vista Bluetooth
    void copiaWifi() { wlReti = wlan.reti(wlStato, wlEsito, wlEsitoDi, wlCerca); }
    float altezzaWifi() const;
    int righeWifi() const;   // reti che entrano nella vista (stesso numero per altezza, disegno e zone)
    void disegnaWifi(bool scuro, D2D1_COLOR_F ink);
    void simboloSegnale(float cx, float cy, int livello, D2D1_COLOR_F c);
    void simboloLucchetto(float cx, float cy);
    widget::Dati widD;                   // meteo e notizie (scaricati in un thread a parte)
    widget::Istantanea wid;              // l'ultima copia, per il disegno
    jumplist::Indice jumpList;           // comandi delle app (tasto destro sulle icone), letti dai file di Windows
    IDWriteTextFormat* fmtNotizia = nullptr;
    enum Azione { A_APP, A_TUTTE, A_RETE, A_BLUETOOTH, A_VOLUME, A_MUTO, A_AUDIO, A_SCHERMO, A_ENERGIA, A_RISPARMIO, A_LINGUA, A_IMPOSTAZIONI,
                  A_NOTIFICA, A_RIMUOVI, A_CANCELLA, A_IMPOST_NOTIFICHE, A_TEMA, A_FLUIDWIN, A_LUMINOSITA,
                  A_WIDGET, A_SFONDO, A_NOTIZIA, A_NOTIFICHE, A_INDIETRO, A_SVEGLIO, A_SILENZIO, A_TIMER, A_MICROFONO,
                  A_MIXER_VOL, A_MIXER_MUTO, A_MIXER_PRED, A_ALTRE_USCITE,
                  A_APPUNTI, A_APPUNTI_VOCE, A_APPUNTI_TOGLI, A_APPUNTI_SVUOTA,
                  A_W_CITTA, A_W_LUOGO, A_W_UNITA, A_W_ANNULLA, A_W_FONTE,
                  A_WIFI_RETI, A_WIFI_RETE, A_WIFI_RADIO, A_WIFI_SCOLLEGA, A_WIFI_IMPOSTAZIONI, A_WIFI_PRIVACY,
                  A_BLUETOOTH_RETI, A_BLUETOOTH_RADIO, A_BLUETOOTH_DISPOSITIVO, A_BLUETOOTH_AGGIUNGI,
                  A_AI_AGENTE, A_AI_PULISCI, A_AI_HOOK_MENU, A_AI_NUOVA_CHAT,
                  A_WPLUGIN_TOGGLE, A_WPLUGIN_ITEM, A_WPLUGIN_FOOTER };
    // Ricerca della citta' nella scheda del meteo (widget): aperta o no, avanzamento dell'animazione 0..1 (la scheda si
    // allunga e il contenuto cambia), testo scritto, testo gia' chiesto, istante dell'ultimo tasto (si cerca 0,3 s
    // dopo, non a ogni lettera), luoghi trovati con lo stato della ricerca, riga scelta con le frecce. Stanno fuori
    // dalle schede (scambiaScheda): il widget vive solo nella scheda 0
    bool wCitta = false;
    double wK = 0, wCambiato = 0, wUnitaPos = -1;
    std::wstring wTesto, wCercato;
    std::vector<widget::Luogo> wLuoghi;
    int wStato = widget::R_VUOTA, wSel = 0;
    int wRighe = 6;   // risultati che entrano nel pannello (schermi bassi: meno di 6; vedi disegnaWidget)
    void apriRicercaCitta();
    void chiudiRicercaCitta();
    void passoCitta();
    void cercaCitta();
    void carattereCitta(wchar_t c);
    void scegliLuogo(int i);
    void menuFonte(const D2D1_RECT_F& r);
    sistema::Sistema sis;                // Wi-Fi, Bluetooth e luminosita' (letti e cambiati in un thread a parte)
    static constexpr GUID guidRisparmio{0x550e8400,0xe29b,0x41d4,{0xa7,0x16,0x44,0x66,0x55,0x44,0x00,0x00}};
    HPOWERNOTIFY avvisiRisparmio = nullptr;
    int statoRisparmio = -1;
    bool risparmioEnergiaAttivo() const {
        return statoRisparmio < 0 ? sistema::Sistema::risparmioEnergia() : statoRisparmio != 0;
    }
    double temaK = -1;                   // simbolo del tema: 0 sole (chiaro) .. 1 luna (scuro), animato
    bool trascinaLum = false;
    // notifiche (pannello dell'ora)
    notifiche::Lettore lettoreN;           // (sul thread principale: solo per togliere notifiche, che e' veloce)
    std::vector<notifiche::Notifica> listaN;
    bool permessoN = false;
    // Leggere le notifiche aspetta Windows ~1 s (GetNotificationsAsync, anche con poche notifiche): lo fa un thread a
    // parte. Il pannello si apre subito con l'ultimo elenco letto e si aggiorna quando arriva quello nuovo
    // (WM_NOTIFICHE_LETTE). Prima si leggeva al clic e tutto FluidWin restava fermo un secondo
    static const UINT WM_NOTIFICHE_LETTE = WM_APP + 32;
    CRITICAL_SECTION csN{}; bool csNOk = false;
    HANDLE eventoN = nullptr, threadNH = nullptr;
    std::atomic<LONG> fineN{0};             // (atomico: lo scrive il thread principale mentre il thread lo legge, R20261113-010114-S3)
    volatile LONG genN = 0;                 // genN: numero dell'ultima richiesta
    std::vector<notifiche::Notifica> lettaN; bool permessoLetto = false; LONG genLetta = 0;   // dal thread (sotto csN)
    LONG genValida = 0;                     // letture partite prima di questa richiesta: vecchie (notifiche tolte nel frattempo)
    bool letteN = false;                    // arrivata almeno una lettura (prima il pannello mostra "…")
    ULONGLONG chiestaN = 0;                 // ultima richiesta (il mouse sull'ora la anticipa, non a raffica)
    static DWORD WINAPI threadNotifiche(LPVOID p);
    void chiediNotifiche();
    void notificheLette();
    void fermaNotifiche();
    std::unordered_map<std::wstring, ID2D1Bitmap1*> iconeN;   // per AppUserModelID (nullptr = provata, nessuna icona)
    std::unordered_map<std::wstring, std::wstring> iconeNDaExe;   // eseguibile chiesto al posto dell'AppUserModelID -> AppUserModelID
    IDWriteTextFormat* fmtGrande = nullptr;
    struct AppSfondo { std::wstring nome, exe, avvio, chiaveReg; ID2D1Bitmap* icona = nullptr; };
    struct Elemento { D2D1_RECT_F r; Azione azione; int indice; };

    HWND pannello = nullptr, vetroPannello = nullptr;
    IDXGISwapChain1* scP = nullptr; IDCompositionTarget* targetP = nullptr; IDCompositionVisual* visualP = nullptr;
    IDCompositionEffectGroup* effettoP = nullptr; ID2D1Bitmap1* bersaglioP = nullptr;
    IDWriteTextFormat *fmtTitolo = nullptr, *fmtVoce = nullptr, *fmtSotto = nullptr, *fmtNome = nullptr;
    int pannelloTipo = P_NESSUNO, pannelloChiuso = P_NESSUNO;
    bool pDirty = false, pAnimazione = false, pChiusura = false, pMouseDentro = false, trascinaVolume = false;
    double pT0 = 0, pChiusoT = -10, pK = -1;
    // passaggio alle impostazioni e ritorno: -1 il contenuto svanisce sul posto (il vetro lo prende la finestra delle
    // impostazioni, che cresce da qui), 1 ricompare sul posto (le impostazioni ci sono appena rientrate), 0 niente
    int pDissolvi = 0; double pDissT0 = 0; float pOpContenuto = 1;
    float PW = 0, PH = 0, PWMAX = 0, PHMAX = 0;
    float phDisponibile = 0;             // spazio sopra l'isola all'ultima apertura (vedi altezzaMassimaP)
    RECT rettPannello{};                 // posizione finale sullo schermo
    std::vector<AppSfondo> appSfondo;
    std::vector<Elemento> elementi;      // zone cliccabili del pannello, ricalcolate a ogni disegno
    std::vector<double> evidP;           // evidenziazione (0..1) di ogni zona
    int pSopra = -1, pPremuto = -1;
    // Segnaposto minimo (1 byte) di compatibilita': launcher.h (riservato al Blocco 4) scrive ancora altra.pDirty = true.
    struct { bool pDirty = false; } altra;
    // ---- viste del centro di controllo, tutte nella stessa finestra ----
    // Il centro di controllo e' una finestra sola: "In background", "Widget" e "Notifiche" ci si aprono dentro. La vista
    // nuova nasce in un cerchio che si allarga dal punto toccato, mentre quella di prima si allontana (piu' piccola e
    // sfumata) e la finestra cambia altezza con una molla; tornando indietro ("<" nella testata) il cerchio si richiude
    // verso il pulsante da cui era nato e il centro di controllo torna avanti
    bool pRipreso = false;                // primo piano gia' ripreso una volta dopo l'apertura (vedi WM_ACTIVATE)
    bool pFuocoAvuto = false;             // il pannello ha avuto il primo piano almeno una volta da quando e' aperto
    double phVis = 0, phVel = 0;          // altezza che si vede: va verso PH (quella della vista) con una molla
    int vistaPrima = P_NESSUNO; float phPrima = 0; double tVista = -1; bool vistaAvanti = true;
    D2D1_POINT_2F origineVista{}, origineRitorno{};
    D2D1::Matrix3x2F baseVista = D2D1::Matrix3x2F::Identity();   // trasformazione della vista che si sta disegnando
    static constexpr float TESTA = 44;     // testata delle viste interne (punti): "<" e titolo
    static constexpr double DURATA_VISTA = 0.46;
    bool schedaFinestra(HWND h) const;
    bool nessunaScheda() const;
    std::wstring nomeUscita;             // dispositivo audio in uso
    std::unordered_map<std::wstring, ID2D1Bitmap*> cacheIcone;

    static double adesso();

    bool pannelloDaDisegnare() const;

    bool creaPannello(HINSTANCE inst);

    void apriPannello(int tipo);

    void preparaVista(int tipo);

    float altezzaVista(int tipo) const;

    void cambiaVista(int tipo, D2D1_POINT_2F origine);
    void tornaIndietro();
    bool inTransizione() const;

    void ordinaPannello();

    void chiudiTutte();

    void nascondiSchede();

    void chiudiPannello();

    void cediPannello();

    float altezzaControllo() const;
    struct MisureControllo {
        float tessera, spazioRiga, cursore, raggioScorciatoia;
        float altezza(int extra) const {
            return 12 + 4*tessera + 3*spazioRiga + 12 + cursore + extra*(6+cursore)
                   + 6 + 32 + 10 + 2*raggioScorciatoia + 4 + 18 + 10;
        }
    };
    static constexpr MisureControllo controlloNormale{46, 6, 34, 19};
    static constexpr MisureControllo controlloStretto{40, 4, 30, 17};

    bool controlloCompatto() const;
    int righeControllo() const;
    bool rigaLuminosita() const;
    bool rigaBatteria() const;
    // altezza del centro di controllo rifatta se le sue righe sono cambiate a pannello aperto
    void riadattaControllo() {
        if (paginaImpostazioni) return;
        // (altezzaVista: col dock ai lati il centro di controllo riempie il vetro nella modalita' corta, vedi scalaLato)
        const float nuova = altezzaVista(P_CONTROLLO);
        if (nuova != PH) {   // (col dock in alto resta fermo il bordo in alto, sotto il dock)
            PH = nuova;
            if (centroDalDock && centroSeparato && verticale()) {
                LONG top = (baseVetroCentro.top + baseVetroCentro.bottom - LONG(PH)) / 2;
                top = std::clamp(top, schermo.top + 8, std::max(schermo.top + 8, schermo.bottom - LONG(PH) - 8));
                rettPannello.top = top;
                rettPannello.bottom = top + (int)PH;
            } else {
                if (lato == 1) rettPannello.bottom = rettPannello.top + (int)PH; else rettPannello.top = rettPannello.bottom - (int)PH;
            }
            posizionaPannello(pK < 0 ? 1 : pK);
        }
    }

    void nascondiPannello();

    void posizionaPannello(double k);
    void allineaPannelloAlDock();

    bool renderPannello();

    void disegnaVista(int tipo, float h, bool scuro, D2D1_COLOR_F ink, const D2D1::Matrix3x2F& t);

    void disegnaTesta(int tipo, bool scuro, D2D1_COLOR_F ink);

    int aggiungi(const D2D1_RECT_F& r, Azione a, int indice);

    UINT menuScheda(const std::vector<menu::Voce>& v, POINT pt, HWND h);

    double evidenzia(int e, const D2D1_RECT_F& r, bool scuro, float raggio);

    void scrivi(const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r);

    void chevronDestra(float x, float cy);

    void disegnaSfondo(bool scuro, D2D1_COLOR_F ink);

    // ---- notifiche e calendario (clic sull'ora) ----
    static constexpr float N_TESTA = 84, N_CAL = 176, N_TITOLO = 40, N_SCHEDA = 70, N_PIEDE = 48;
    float altezzaMassimaP() const;
    int schedeVisibili() const;
    float altezzaNotifiche() const;

    void ricaricaNotifiche();

    static std::wstring quandoN(INT64 t);

    void disegnaNotifiche(bool scuro, D2D1_COLOR_F ink);

    // riquadro con cerchio colorato, titolo e sottotitolo (rete, Bluetooth)
    // margine: spazio a destra dei testi (la piastrella Wi-Fi lo allarga per la freccia delle reti)
    void piastrella(const D2D1_RECT_F& r, Azione a, bool acceso, const std::wstring& titolo, const std::wstring& sotto,
                    bool scuro, D2D1_COLOR_F ink, float margine = 8) {
        const int e = aggiungi(r, a, 0);
        const float rp = std::max(6.0f, raggio::vetro() - 10.0f) * dpi;   // concentrica con l'angolo del pannello
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.10f) : D2D1::ColorF(0, 0, 0, 0.05f));
        dc->FillRoundedRectangle({r, rp, rp}, pennello);
        evidenzia(e, r, scuro, rp);
        const float cx = r.left + 24 * dpi, cy = (r.top + r.bottom) / 2;
        pennello->SetColor(acceso ? D2D1::ColorF(0.0f, 0.478f, 1.0f, 1.0f) : (scuro ? D2D1::ColorF(1, 1, 1, 0.18f) : D2D1::ColorF(0, 0, 0, 0.10f)));
        const float rSimbolo = (a == A_FLUIDWIN ? 13 : 15) * dpi;
        dc->FillEllipse({{cx, cy}, rSimbolo, rSimbolo}, pennello);
        const D2D1_COLOR_F simbolo = acceso ? D2D1::ColorF(1, 1, 1, 1) : ink;
        pennello->SetColor(simbolo);
        if (a == A_RETE) simboloRete(cx, cy, simbolo);
        else if (a == A_BLUETOOTH) simboloBluetooth(cx, cy);
        else if (a == A_TEMA) simboloTema(cx, cy);
        else if (a == A_SVEGLIO) simboloCaffe(cx, cy);
        else if (a == A_SILENZIO) simboloLuna(cx, cy);
        else if (a == A_TIMER) simboloTimer(cx, cy);
        else if (a == A_MICROFONO) simboloMicrofono(cx, cy, acceso);
        else if (a == A_FLUIDWIN) {
            // logo di FluidWin tenue e nitido sul fondo, ingranaggio grande al centro. Prima: logo "sfocato" da 8 copie
            // semitrasparenti e ingranaggio piccolo spostato in alto a sinistra: a 17 px restava una macchia (collaudo
            // del 27/11 su schermo al 100%)
            D2D1_MATRIX_3X2_F prima; dc->GetTransform(&prima);
            const float scala = 19 * dpi / 172;
            if (logoControllo) {
                dc->SetTransform(D2D1::Matrix3x2F::Scale(scala, scala) * D2D1::Matrix3x2F::Translation(cx - 134 * scala, cy - 136 * scala) * prima);
                pennello->SetColor({ink.r, ink.g, ink.b, .22f});
                dc->FillGeometry(logoControllo.Get(), pennello);
            }
            dc->SetTransform(D2D1::Matrix3x2F::Scale(1.35f, 1.35f, {cx, cy}) * prima);
            pennello->SetColor(ink);
            simboloIngranaggio(cx, cy);
            dc->SetTransform(prima);
        } else simboloGoccia(cx, cy);
        pennello->SetColor(ink);
        scrivi(titolo, fmtVoce, {cx + 22 * dpi, cy - 18 * dpi, r.right - margine * dpi, cy});
        pennello->SetColor({ink.r, ink.g, ink.b, ink.a * 0.62f});
        scrivi(sotto, fmtSotto, {cx + 22 * dpi, cy, r.right - margine * dpi, cy + 17 * dpi});
    }

    void disegnaControllo(bool scuro, D2D1_COLOR_F ink);

    // ---- widget: meteo e notizie ----
    void disegnaWidget(bool scuro, D2D1_COLOR_F ink);

    void simboloMeteo(int c, float cx, float cy, float s);

    void simboloBluetooth(float cx, float cy);

    void simboloTema(float cx, float cy);

    void simboloLuna(float cx, float cy);

    void simboloCaffe(float cx, float cy);

    void simboloTimer(float cx, float cy);

    void simboloMicrofono(float cx, float cy, bool acceso);
    UINT versioneSensoriCentro = 0, versioneTempoCentro = 0;   // per ridisegnare il riquadro del microfono quando cambia
    // ---- numeri delle notifiche, cestino, pila ----
    std::unordered_map<std::wstring, int> numeriNotifiche;   // AppUserModelID (minuscolo) -> quante
    int giroFissate = 0;
    int giroNomi = 0;                                        // (rilettura dei nomi delle piastrelle col pannello aperto)
    int dropSopra = -1;                                      // icona sotto un trascinamento di file (il cestino)
    pila::Pila pilaDownload;
    int numeroDi(const Voce& v) const {
        if (numeriNotifiche.empty() || v.avvio.empty() || v.avvio[0] == L'*') return 0;
        const std::wstring a = minuscolo(v.aumid);
        int n = 0;
        for (const auto& [k, c] : numeriNotifiche) if ((!a.empty() && k == a) || (!v.exe.empty() && k == v.exe)) n += c;
        return n;
    }
    void apriPila(const Voce& v) {
        if (pilaDownload.aperta()) { pilaDownload.chiudi(); return; }
        const RECT r = aSchermo(v.rett);   // (sul lato del dock)
        pilaDownload.apri(r, cartellaDownload(), v.nome, lato);
    }
    // percorsi dei file trascinati, tutti interi, di qualsiasi lunghezza: uno non letto per intero annulla tutto (vuoto).
    // Prima un buffer fisso poteva troncare un nome lungo o saltarlo, e il Cestino riceveva una lista diversa da quella
    // trascinata (R20261121-001416-S2). DragQueryFile vuole l'handle del blocco, non il puntatore di GlobalLock: con
    // memoria mobile i due sono diversi e non si trovava nessun file (audit FW-AUDIT-016)
    static std::vector<std::wstring> percorsiTrascinati(IDataObject* o) {
        std::vector<std::wstring> r;
        FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM m{};
        if (!o || FAILED(o->GetData(&f, &m))) return r;
        if (const HDROP hd = (HDROP)m.hGlobal) {
            const UINT n = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n; i++) {
                const UINT len = DragQueryFileW(hd, i, nullptr, 0);
                std::wstring p(len + 1, L'\0');
                if (!len || DragQueryFileW(hd, i, p.data(), len + 1) != len) { r.clear(); break; }
                p.resize(len);
                r.push_back(std::move(p));
            }
        }
        ReleaseStgMedium(&m);
        return r;
    }
    // trascinamento fermo su un'app (#55): la sua finestra piu' in alto davanti (ripristinata se ridotta), come la barra
    void davantiPerTrascinamento(int i) {
        const Voce& v = voci[i];
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
            if (std::find(v.finestre.begin(), v.finestre.end(), h) != v.finestre.end()) {
                if (registro) scrivi("trascinamento fermo su un'app del dock: la sua finestra davanti");
                portaDavanti(h);
                return;
            }
    }
    // file lasciati su un'app del dock (#55): si aprono con lei. Collegamento o exe: i file come argomenti, dopo quelli
    // della voce (come "Apri con"); app di pacchetto: ActivateForFile, che aspetta l'app (fino a secondi), quindi in un
    // thread. Se l'app e' gia' aperta di solito il nuovo processo passa i file a quello che c'e'
    void apriFileCon(int i, const std::vector<std::wstring>& f) {
        Voce& v = voci[i];
        const std::wstring cosa = daAprire(v);
        if (v.finestre.empty()) { segnaLancio(v); v.rimbalzoT0 = ultimoT; appDaAggiornare = true; }   // rimbalza come al clic
        // Windows lascia il primo piano solo a chi ha mandato l'ultimo input, e il rilascio del trascinamento era della
        // sorgente: un tasto senza effetti (0xE8, come panoramica::portaDavanti) da' a FluidWin il permesso di passarlo
        INPUT in[2]{};
        in[0].type = in[1].type = INPUT_KEYBOARD;
        in[0].ki.wVk = in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
        char t[200];
        if (cosa.rfind(L"shell:AppsFolder\\", 0) == 0) {
            struct Lavoro { std::wstring aumid; std::vector<std::wstring> f; };
            auto* l = new Lavoro{cosa.substr(17), f};
            const HANDLE th = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
                std::unique_ptr<Lavoro> l((Lavoro*)p);
                if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 0;
                std::vector<PIDLIST_ABSOLUTE> id;
                for (const auto& x : l->f) { PIDLIST_ABSOLUTE q = nullptr; if (SUCCEEDED(SHParseDisplayName(x.c_str(), nullptr, &q, 0, nullptr)) && q) id.push_back(q); }
                IShellItemArray* arr = nullptr; IApplicationActivationManager* m = nullptr;
                if (!id.empty() && SUCCEEDED(SHCreateShellItemArrayFromIDLists((UINT)id.size(), (PCIDLIST_ABSOLUTE_ARRAY)id.data(), &arr)) &&
                    SUCCEEDED(CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&m)))) {
                    DWORD pid = 0; m->ActivateForFile(l->aumid.c_str(), arr, L"open", &pid);
                }
                if (m) m->Release();
                if (arr) arr->Release();
                for (auto q : id) CoTaskMemFree(q);
                CoUninitialize();
                return 0;
            }, l, 0, nullptr);
            if (th) CloseHandle(th); else delete l;
            if (registro) { snprintf(t, sizeof t, "file trascinati su un'app del dock (%d): app di pacchetto, ActivateForFile%s", (int)f.size(), th ? "" : " non partito"); scrivi(t); }
            return;
        }
        std::wstring arg = argomentiDaAprire(v) ? argomentiDaAprire(v) : L"";
        for (const auto& p : f) {
            if (!arg.empty()) arg += L' ';
            // (una barra in fondo, "C:\", toglierebbe valore alla virgoletta di chiusura: si raddoppia)
            arg += L'"'; arg += p; if (!p.empty() && p.back() == L'\\') arg += L'\\'; arg += L'"';
        }
        const std::wstring cartella = cartellaDaAprire(v), file = percorsoVero(cosa);
        SHELLEXECUTEINFOW se{}; se.cbSize = sizeof(se);
        se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        se.lpVerb = L"open"; se.lpFile = file.c_str(); se.lpParameters = arg.c_str();
        se.lpDirectory = cartella.empty() ? nullptr : cartella.c_str(); se.nShow = SW_SHOWNORMAL;
        const BOOL ok = ShellExecuteExW(&se);
        if (ok && se.hProcess) { AllowSetForegroundWindow(GetProcessId(se.hProcess)); CloseHandle(se.hProcess); }
        if (registro) { snprintf(t, sizeof t, "file trascinati su un'app del dock (%d): %s (errore %lu)", (int)f.size(), ok ? "aperti" : "non aperti", ok ? 0UL : GetLastError()); scrivi(t); }
    }
    // file trascinati sul dock:
    // - sul cestino si spostano nel Cestino di Windows (come trascinarli sull'icona del desktop);
    // - su un'app (#55), come la barra di Windows: fermi 0,7 s sull'icona, la sua finestra viene davanti (e il file si
    //   lascia li'); lasciati sull'icona, si aprono con quell'app (vedi apriFileCon)
    struct Bersaglio : IDropTarget {
        Motore* d = nullptr; bool file = false;
        int candidata = -1; ULONGLONG tSopra = 0; bool attivata = false;   // icona sotto il trascinamento, da quando
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IDropTarget) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }
        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* o, DWORD, POINTL pt, DWORD* e) override {
            FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            file = o && o->QueryGetData(&f) == S_OK;
            candidata = -1;
            return DragOver(0, pt, e);
        }
        bool app(int i) const { return i >= 0 && i < (int)d->voci.size() && !d->voci[i].uscente && !d->voci[i].avvio.empty() && d->voci[i].avvio[0] != L'*'; }
        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* e) override {
            float x = 0, y = 0; d->logicoSchermo({pt.x, pt.y}, x, y);
            d->mouseDentro = true; d->mouseSulDock = true; d->mouseX = x; d->mouseY = y;   // la lente segue il trascinamento
            const int i = d->iconaInPunto(x, y);
            // fermi su un'app con finestre: la sua finestra davanti, una volta (OLE chiama DragOver anche a mouse fermo)
            const ULONGLONG t = GetTickCount64();
            if (i != candidata) { candidata = i; tSopra = t; attivata = false; }
            // fermi sull'icona "App" col file: si apre il launcher, cosi' si puo' lasciare il file su una sua tessera
            // (come lo Start di Windows). Poi il trascinamento continua nella finestra del launcher.
            else if (!attivata && file && i >= 0 && d->voci[i].avvio == AVVIO_LAUNCHER && t - tSopra >= 500) {
                attivata = true;
                if (!d->lAperto) d->apriLauncher();
            }
            else if (!attivata && app(i) && !d->voci[i].finestre.empty() && t - tSopra >= 700) { attivata = true; d->davantiPerTrascinamento(i); }
            const int s = (file && i >= 0 && d->voci[i].avvio == AVVIO_CESTINO) ? i : -1;
            // (solo se la sorgente permette lo spostamento: *e porta gli effetti che consente)
            const int c = (*e & DROPEFFECT_MOVE) ? s : -1;
            if (c != d->dropSopra) d->dropSopra = c;
            d->dirty = true;
            // su un'app: "copia" (o "collegamento"), mai "sposta": con MOVE Esplora file cancellerebbe gli originali
            if (c >= 0) *e = DROPEFFECT_MOVE;   // (aspetto del cursore: "sposta" nel Cestino)
            else if (file && app(i)) *e = (*e & DROPEFFECT_COPY) ? DROPEFFECT_COPY : (*e & DROPEFFECT_LINK) ? DROPEFFECT_LINK : DROPEFFECT_NONE;
            else *e = DROPEFFECT_NONE;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragLeave() override { candidata = -1; d->dropSopra = -1; d->mouseDentro = false; d->mouseSulDock = false; d->sopra = -1; d->dirty = true; return S_OK; }
        HRESULT STDMETHODCALLTYPE Drop(IDataObject* o, DWORD k, POINTL pt, DWORD* e) override {
            DragOver(k, pt, e);
            const bool cestino = d->dropSopra >= 0;
            const int a = (!cestino && *e != DROPEFFECT_NONE && app(candidata)) ? candidata : -1;
            DragLeave();
            if ((!cestino && a < 0) || !o) { *e = DROPEFFECT_NONE; return S_OK; }
            const std::vector<std::wstring> f = percorsiTrascinati(o);
            if (f.empty()) { *e = DROPEFFECT_NONE; return S_OK; }
            if (a >= 0) {
                d->apriFileCon(a, f);
                // (copia o collegamento, da DragOver: la sorgente non fa niente, i file restano dove sono)
                return S_OK;
            }
            std::wstring lista;   // percorsi separati da \0, con \0\0 in fondo (come vuole SHFileOperation)
            for (const auto& p : f) { lista += p; lista.push_back(L'\0'); }
            lista.push_back(L'\0');
            if (d->registro) d->scrivi("file trascinati sul cestino: nel Cestino di Windows");
            // nel Cestino (FOF_ALLOWUNDO: si possono ripristinare), in un thread a parte per non fermare il dock
            auto* copia = new std::wstring(std::move(lista));
            const HANDLE t = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
                std::wstring* l = (std::wstring*)p;
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = l->c_str(); op.fFlags = FOF_ALLOWUNDO;
                SHFileOperationW(&op);
                CoUninitialize(); delete l; return 0;
            }, copia, 0, nullptr);
            if (!t) { delete copia; if (d->registro) d->scrivi("cestino: thread non partito, file non toccati"); *e = DROPEFFECT_NONE; return S_OK; }
            CloseHandle(t);
            // Spostamento "ottimizzato": i file li sposta FluidWin. Alla sorgente si risponde NONE e si scrive
            // CFSTR_PERFORMEDDROPEFFECT = NONE: con MOVE (com'era prima) Esplora file considera lo spostamento non fatto
            // e cancella lui gli originali, senza Cestino (documentazione della shell, "Handling Optimized Move
            // Operations"; audit FW-AUDIT-017)
            if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {
                if (DWORD* v = (DWORD*)GlobalLock(g)) { *v = DROPEFFECT_NONE; GlobalUnlock(g); }
                FORMATETC pf = {(CLIPFORMAT)RegisterClipboardFormatW(L"Performed DropEffect"), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
                STGMEDIUM sm{}; sm.tymed = TYMED_HGLOBAL; sm.hGlobal = g;
                if (FAILED(o->SetData(&pf, &sm, TRUE))) GlobalFree(g);   // (con TRUE, se riesce, la memoria e' sua)
            }
            *e = DROPEFFECT_NONE;
            return S_OK;
        }
    } bersaglioDrop;
    // file trascinati su una tessera del launcher (aperta durante il trascinamento): la tessera si accende, lasciandoli
    // li' si aprono con quell'app. Come il dock (#55), mai lo spostamento: la sorgente non deve perdere i suoi file.
    struct BersaglioLauncher : IDropTarget {
        Motore* d = nullptr;
        bool file = false;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == IID_IUnknown || r == IID_IDropTarget) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }
        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* o, DWORD, POINTL pt, DWORD* e) override {
            FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            file = o && o->QueryGetData(&f) == S_OK;
            if (d && d->registro) { char b[64]; snprintf(b, 64, "launcher: DragEnter file=%d", (int)file); d->scrivi(b); }
            return DragOver(0, pt, e);
        }
        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* e) override {
            int i = -1;
            if (file && d && d->launcher) {
                POINT p{pt.x, pt.y}; ScreenToClient(d->launcher, &p);
                i = d->lCellaIn((float)p.x, (float)p.y);
                if (i >= 0 && d->appDi(i).extra) i = -1;   // impostazioni, web e calcoli non aprono file
            }
            if (i != d->lDropSopra) {
                d->lDropSopra = i; d->lDirty = true;
                if (d->registro) { char b[96]; snprintf(b, 96, "launcher: DragOver cella %d", i); d->scrivi(b); }
            }
            *e = i >= 0 ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragLeave() override { if (d->lDropSopra != -1) { d->lDropSopra = -1; d->lDirty = true; } return S_OK; }
        HRESULT STDMETHODCALLTYPE Drop(IDataObject* o, DWORD k, POINTL pt, DWORD* e) override {
            DragOver(k, pt, e);
            const int i = d->lDropSopra;
            if (i < 0 || !o) { *e = DROPEFFECT_NONE; return S_OK; }
            const std::vector<std::wstring> f = percorsiTrascinati(o);
            if (d->registro) { char b[96]; snprintf(b, 96, "launcher: Drop cella %d, %zu file", i, f.size()); d->scrivi(b); }
            d->lDropSopra = -1; d->lDirty = true;
            if (f.empty()) { *e = DROPEFFECT_NONE; return S_OK; }
            d->apriFileConApp(i, f);
            return S_OK;   // (copia: la sorgente non fa niente, i file restano dove sono)
        }
    };
    // mixer del volume (vista P_MIXER, mixer.h): indice delle righe = uscita * 1000 + app + 1 (0 = l'uscita)
    mixer::Mixer mix;
    int trascinaMixer = -1;
    int giroMixer = 0;
    float altezzaMixer() const;
    void disegnaMixer(bool scuro, D2D1_COLOR_F ink);
    void mixerDaMouse(float x);
    void rileggiMixer();
    void menuUscite(const D2D1_RECT_F& r);
    // cronologia degli appunti (vista P_APPUNTI, appunti.h): anteprime delle immagini per id della voce
    std::unordered_map<UINT, ID2D1Bitmap1*> immaginiAppunti;
    UINT versioneAppunti = 0;
    float altezzaAppunti() const;
    void disegnaAppunti(bool scuro, D2D1_COLOR_F ink);
    void simboloAppunti(float cx, float cy);

    void simboloGoccia(float cx, float cy);

    void simboloSole(float cx, float cy);

    void simboloEnergia(float cx, float cy);
    void simboloFoglia(float cx, float cy, bool acceso);

    void simboloIngranaggio(float cx, float cy);

    void simboloCampana(float cx, float cy);

    // ---- dati dei pannelli ----
    static std::wstring risolviCartella(const std::wstring& p);

    ID2D1Bitmap* bitmapDaPng(const BYTE* d, DWORD n);

    // icona grande dall'eseguibile (dal thread delle icone: intanto nullptr, cioe' il segnaposto); se non si puo'
    // leggere (app dello Store), la piccola foto salvata da Windows (fotoIconaSfondo)
    std::unordered_map<std::wstring, std::wstring> chiaviSfondo;   // eseguibile -> sottochiave di NotifyIconSettings
    ID2D1Bitmap* iconaSfondo(const std::wstring& exe, HKEY, const wchar_t* sotto);

    ID2D1Bitmap* fotoIconaSfondo(const std::wstring& exe);

    static std::wstring avvioPacchetto(const std::wstring& exe);

    static std::wstring nomeDaTooltip(std::wstring t);

    // Le icone di notifica che Windows ricorda, solo di programmi in esecuzione adesso. Leggerle costa centinaia di
    // millisecondi (tutti i processi del sistema, il registro, l'elenco delle app dello Store): lo fa un thread a
    // parte, e intanto il pannello mostra l'elenco di prima
    bool lavoroSfondo = false;
    void leggiAppSfondo();

    float altezzaSfondo() const;

    static std::vector<AppSfondo> elencaAppSfondo();

    void leggiUscita();

    void impostaVolume(float l, bool togliMuto);

    void volumeDaMouse(float x);

    void luminositaDaMouse(float x);

public:
    void aggiornaTemaVetri();
private:

    static void apriPagina(const wchar_t* uri);

    void pannelloWindows();

    void apriAppSfondo(const AppSfondo& a);

    void eseguiPannello(const Elemento& e);

    int elementoIn(float x, float y) const;

    static LRESULT CALLBACK procPannello(HWND h, UINT m, WPARAM w, LPARAM l);

    bool oraInPunto(float x, float y) const {
        return rettOra.right > rettOra.left && x >= rettOra.left && x < rettOra.right && y >= rettOra.top && y <= rettOra.bottom;
    }

    bool sullOra(float x, float y) const {
        return rettOra.right > rettOra.left && x >= rettOra.left - 2 && x <= rettOra.right + PAD + 2 && y >= rettOra.top - 2 && y <= rettOra.bottom + 2;
    }

    // il vetro segue il fondo, con la stessa forma. Tagliato sullo schermo del dock: scendendo il fondo esce
    // dal bordo, e ai lati oltre il bordo c'e' spesso l'altro schermo (dock a destra del secondario, a sinistra del
    // principale): il vetro ci finiva sopra come una striscia staccata. Tutto fuori: nascosto, segnato con
    // VETRO_FUORI, e rimesso quando rientra (con WS_THICKFRAME Windows non lo farebbe piu' piccolo della misura minima
    // di una finestra)
    static constexpr const wchar_t* VETRO_FUORI = L"FluidWin.VetroFuori";
    void aggiornaVetro(HWND h, RECT& ultimo, float l, float t, float r, float b) {
        if (!h) return;
        aggiornaVetroSchermo(h, ultimo, aSchermo({l,t,r,b}));
    }
    void aggiornaVetroSchermo(HWND h, RECT& ultimo, const RECT& pieno) {
        if (!h) return;
        RECT nuovo{};
        // (sotto i 16 px Windows lo allarga alla sua misura minima, 14 px misurati, verso l'altro schermo: nascosto)
        if (!IntersectRect(&nuovo, &pieno, &schermo) || nuovo.right - nuovo.left < 16 || nuovo.bottom - nuovo.top < 16) {
            ultimo = {};
            if (IsWindowVisible(h)) {
                SetPropW(h, VETRO_FUORI, (HANDLE)1);
                SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
            }
            return;
        }
        if (h == vetro && vetroComposto) {
            // (automatico: dal bianco al grigio scuro con il tema, sfumando al cambio; vedi kScuroVetro)
            D2D1_COLOR_F tinta = coloreFondo;
            if (coloreAuto) {
                const double k = kScuroVetro(); const float s = (float)(k * k * (3 - 2 * k));
                tinta = D2D1::ColorF(1 - .88f * s, 1 - .88f * s, 1 - .86f * s);
            }
            sfondoDock.impostaSaturazione(saturazione / 100.0f);

            RECT dLoc = IsRectEmpty(&baseVetroCentro) ? pieno : baseVetroCentro;
            RECT cLoc = (centroDalDock || launcherDalDock) ? metaVetroCentro : dLoc;
            OffsetRect(&dLoc, -pieno.left, -pieno.top);
            OffsetRect(&cLoc, -pieno.left, -pieno.top);

            vetroliquido::Scena scena{};
            scena.larghezza = pieno.right - pieno.left;
            scena.altezza = pieno.bottom - pieno.top;
            scena.dpi = dpi;
            scena.lato = std::clamp(lato, 0, 3);
            scena.dividi = centroDalDock && centroSeparato;
            scena.progresso = (centroDalDock || launcherDalDock) ? (float)std::clamp(aperturaVetroCentro, 0.0, 1.0) : 0.0f;
            scena.dock = dLoc;
            scena.centro = cLoc;
            scena.raggioDock = RAGGIO;
            scena.raggioCentro = std::max(RAGGIO, 20.0f * dpi * raggio::fattore());
            scena.tinta = tinta;
            scena.opacitaTinta = opacita / 100.0f;
            scena.luceBordo = luceBordo / 100.0f;
            scena.sfocatura = (float)sfocatura;
            scena.soloShader = false;
            scena.ottica = otticaLiquida;
            if (!(centroDalDock || launcherDalDock)) scena.ottica.ombraEsterna = 0.0f;

            origineScenaLiquida = {pieno.left, pieno.top};
            bool okComposizione = sfondoDock.impostaLiquido(scena, origineScenaLiquida,
                                                            pieno.left - nuovo.left, pieno.top - nuovo.top,
                                                            &ultimeCostantiLiquide);
            if (!okComposizione) {
                // Fallback rettangolare di composizione prima di cedere all'acrilico di Windows
                okComposizione = sfondoDock.imposta((float)sfocatura, saturazione / 100.0f, dpi, RAGGIO,
                                                    pieno.right - pieno.left, pieno.bottom - pieno.top,
                                                    pieno.left - nuovo.left, pieno.top - nuovo.top);
                if (okComposizione) {
                    sfondoDock.tintaCentro(centroDalDock || launcherDalDock, tinta, opacita / 100.f,
                                           pieno.right - pieno.left, pieno.bottom - pieno.top);
                }
            }
            // GPU persa (driver riavviato, TDR): non si ripiega sull'acrilico, FluidWin si riavvia al prossimo giro del
            // timer (gpuPersa) e ricrea Liquid Glass; prima per quel mezzo secondo si distruggeva il vetro per niente
            // (revisione di Gemini 1.2, 29/11)
            if (!okComposizione && gpuPersa()) { scrivi("vetro del dock: GPU persa, si aspetta il riavvio"); return; }
            if (!okComposizione) {
                scrivi("vetro del dock: aggiornamento composizione fallito, uso acrilico di Windows");
                const bool daMostrare = IsWindowVisible(h) || GetPropW(h, VETRO_FUORI);
                sfondoDock.chiudi(); vetroComposto = false;
                HWND acrilico = creaVetro(GetModuleHandleW(nullptr));
                if (acrilico) {
                    DestroyWindow(h);
                    h = vetro = acrilico;
                    BOOL sc = coloreAuto ? temaScuro() : fondoScuro;
                    DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &sc, sizeof(sc));
                    if (daMostrare) SetPropW(h, VETRO_FUORI, (HANDLE)1);
                    ultimo = {};
                }
            }
        }
        const bool rimetti = GetPropW(h, VETRO_FUORI) && attivo && !nascostoSchermoIntero;
        if (!EqualRect(&nuovo, &ultimo) || rimetti) {
            ultimo = nuovo;
            SetWindowPos(h, icone, nuovo.left, nuovo.top, nuovo.right - nuovo.left, nuovo.bottom - nuovo.top,
                         SWP_NOACTIVATE | SWP_NOREDRAW | (rimetti ? SWP_SHOWWINDOW : 0));
            if (rimetti) RemovePropW(h, VETRO_FUORI);
            vetroDaRiposizionare = true;   // al prossimo timer si rimette in ordine anche la finestra delle icone
        }
    }

    void posizionaVetri() {
        vetroDaRiposizionare = false;
        SetWindowPos(icone, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (vetro) SetWindowPos(vetro, icone, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (centroDalDock) ordinaPannello();
        // launcher nato dal dock: sopra le icone e quindi sopra il vetro del dock che gli fa da fondo (senza, il vetro
        // sfocato finiva sopra il contenuto del launcher)
        if (launcherDalDock && launcher) SetWindowPos(launcher, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    // ---- launcher: tutte le app, con la ricerca (tasto Win o icona "App" del dock) ----
    // extra: risultato che non e' un'app vera (pagina delle impostazioni, calcolo, ricerca sul web). L'icona la disegna
    // il launcher; non passa dal thread delle icone e non entra nelle sezioni "fissate" e "recenti".
    enum TipoExtra { TE_NESSUNO = 0, TE_IMPOSTAZIONE, TE_WEB, TE_CALCOLO };
    struct AppL {
        std::wstring nome, avvio, minuscolo;
        std::wstring aiuto;                 // riga piccola sotto il nome (oggi solo il calcolo: "Invio per copiare")
        ID2D1Bitmap1* icona = nullptr;
        bool provata = false;
        int extra = TE_NESSUNO;
    };
    // indice nella griglia: un'app di tutteApp oppure un risultato di extra. Cosi' la griglia, la tastiera e il mouse
    // restano un elenco solo, senza copiare le AppL (e senza toccare il possesso delle icone).
    struct IndiceL { int i = 0; bool extra = false; };
    HWND launcher = nullptr, vetroLauncher = nullptr;
    IDXGISwapChain1* scL = nullptr; IDCompositionTarget* targetL = nullptr; IDCompositionVisual* visualL = nullptr;
    IDCompositionEffectGroup* effettoL = nullptr; ID2D1Bitmap1* bersaglioL = nullptr;
    float LW = 0, LH = 0, LEXTRA = 0;      // misure del launcher; sotto, lo spazio fino all'icona da cui esce
    float LHMAX = 0;                       // altezza della sua superficie (LH si adatta allo schermo a ogni apertura)
    HWND primaDelLauncher = nullptr;       // finestra in primo piano prima dell'apertura
    bool lRipreso = false;                 // primo piano gia' ripreso una volta dopo l'apertura (vedi WM_ACTIVATE)
    RECT rettLauncher{};                   // il launcher vero e proprio (la finestra arriva piu' in basso, fino all'icona)
    POINT ancora{};                        // icona "App": da qui cresce e qui rientra (coordinate della finestra)
    std::vector<AppL> tutteApp;
    std::vector<AppL> extra;              // risultati non-app della ricerca (impostazioni, calcolo, web)
    std::vector<IndiceL> filtrate;
    std::wstring query;
    // App fissate dall'utente e app usate di recente: solo gli avvio (AppUserModelID o percorso shell), nell'ordine
    // scelto. Stanno in HKCU\Software\FluidWin\Launcher; le voci sparite dall'elenco si tengono finche' l'app torna.
    std::vector<std::wstring> fisse, recenti;
    bool lConfigLetta = false;
    int nFisse = 0, nRecenti = 0;         // quante voci di fisse/recenti si vedono in filtrate (query vuota)
    // Misure delle sezioni: lRigheY[y] e' la sommita' della riga y (le etichette alzano le righe successive), lEtichette
    // sono le intestazioni "Fissate", "Recenti", "Tutte le app" da disegnare. Si rifanno a ogni filtra().
    struct EtichettaL { float y = 0; std::wstring testo; };
    std::vector<float> lRigheY;
    std::vector<EtichettaL> lEtichette;
    bool lAperto = false, lChiusura = false, lDirty = false, lAnim = false, lRegione = false, lMouseDentro = false;
    double lScala = 0.15, lVel = 0, lAlfa = 0, lT0 = 0, lChiusoT = -10, lLetto = -1e9;
    // Launcher che nasce dal vetro del dock, come il centro di controllo (centroDalDock): niente vetro suo, e' il vetro
    // del dock che si allarga fino a coprirlo (applicaVetroCentro, aperturaVetroCentro = lK) e il contenuto compare
    // quando il vetro lo raggiunge. lK: 0 = solo il dock, 1 = launcher aperto; in chiusura parte da lK0 all'istante lTC
    bool launcherDalDock = false;
    double lK = 0, lK0 = 0, lTC = 0;
    static constexpr double L_APRE = 0.42, L_CHIUDE = 0.22;   // durate (s), come il centro di controllo
    double lScroll = 0, lScrollObj = 0;
    // barra di scorrimento: si trascina (la si prende dove si vuole), un clic sul binario salta di una pagina
    bool lTrascinoBarra = false, lSopraBarra = false;
    float lPresaY = 0; double lPresaScroll = 0;
    int lSel = 0, lSopra = -1;
    bool lSopraEnergia = false;
    // trascinamento di un'app fissata: si riordina sotto il mouse, senza una seconda finestra (la tessera si sposta)
    int lPresaFissa = -1, lSuggerito = -1;
    bool lTrascinoFissa = false;
    float lPresaFx = 0, lPresaFy = 0;   // presa della tessera (lPresaY e' della barra)
    suggerimento::Suggerimento sugg;   // nome intero della tessera sotto il mouse (le etichette sono corte)
    // file trascinati su una tessera: la tessera si accende e il file si apre con quell'app (vedi apriFileConApp)
    int lDropSopra = -1;
    bool dropLauncherOk = false;
    BersaglioLauncher dropLauncher;
    // File e cartelle nel launcher (indice.h; issue #14: "la ricerca mostra solo le app"). Mentre si scrive, 0,2 s dopo
    // l'ultimo tasto, un thread chiede all'indice di Windows; sotto la griglia compare la sezione con i risultati del
    // testo lFileTesto e, in fondo, "Cerca in Esplora file". lFileGen scarta i risultati di un testo vecchio; lFileH e'
    // l'altezza della sezione, animata (la griglia si accorcia); lSelFile la riga scelta con le frecce (-1: nella
    // griglia; lFileRighe() = la riga di Esplora file); iconeFile per percorso (lato 48 nel thread delle icone)
    std::vector<indice::File> lFile;
    std::wstring lFileTesto;
    unsigned lFileGen = 0;
    bool lFileInCorso = false, lFileAttesa = false;   // una ricerca nell'indice alla volta (vedi cercaFileLauncher)
    double lFileH = 0;
    int lSelFile = -1, lSopraFile = -1;
    std::unordered_map<std::wstring, ID2D1Bitmap1*> iconeFile;
    static constexpr float LF_TESTA = 32, LF_RIGA = 44, LF_ESPLORA = 40;
    static constexpr int LF_MAX = 6;
    int lFileRighe() const;
    float lFileAlto() const;
    int lFileIn(float x, float y) const;
    void cercaFileLauncher();
    void apriFile(int k);
    void menuFile(int k, POINT pt);
    bool disegnaFileLauncher(bool scuro, D2D1_COLOR_F ink);
    double lFileOp = 1;   // opacita' delle righe dei file: 1 se sono del testo scritto, 0,45 se di uno vecchio (animata)
    bool lSelTastiera = false;   // l'app scelta l'ha scelta la tastiera (si tiene in vista); rotella, barra e testo nuovo no
    IContextMenu2* menuShell2 = nullptr; IContextMenu3* menuShell3 = nullptr;   // durante il menu di Windows di un'app
    // Icone: le prepara un thread a parte (ognuna costa decine di ms), il disegno non le aspetta mai: intanto si
    // vede un segnaposto. Le chiedono il dock (256 px), le app in background (128), il launcher (96) e le notifiche
    // (64); la richiesta e' (percorso, lato). Quando una e' pronta il thread avvisa la finestra del dock, e
    // raccogliIcone la consegna a chi la aspetta
    static const UINT WM_ICONA_PRONTA = WM_APP + 30;
    struct IconaPronta { std::wstring percorso; int lato = 0, w = 0, h = 0; std::vector<UINT> px; bool ok = false; };
    CRITICAL_SECTION csIcone{}; bool csIconeOk = false;
    std::vector<IconaPronta> iconePronte;
    std::deque<std::pair<std::wstring, int>> iconeDaFare;
    std::unordered_set<std::wstring> iconeChieste;   // lato + percorso: gia' in coda (non si chiede due volte)
    HANDLE eventoIcone = nullptr, threadIconeH = nullptr;
    std::atomic<LONG> fineIcone{0};   // (atomico come fineN, R20261113-010114-S3)
    int iconeAttese = 0;

    static DWORD WINAPI threadIcone(LPVOID p);

    static std::wstring chiaveIcona(const std::wstring& percorso, int lato);

    // Lavori lenti (elenchi della shell, tutti i processi del sistema) in un thread a parte. 'fai' gira nel thread e
    // non deve toccare il Motore; 'applica' gira poi nel thread principale, con un messaggio alla finestra del dock
    static const UINT WM_LAVORO_FATTO = WM_APP + 31;
    struct Sottofondo { std::function<void()> fai, applica; HWND dest; };
    static DWORD WINAPI threadSottofondo(LPVOID p);
    void inSottofondo(std::function<void()> fai, std::function<void()> applica);

    void chiediIcona(const std::wstring& percorso, int lato);

    void fermaIcone();

    static std::wstring sorgenteIcona(const Voce& v);

    bool raccogliIcone();

    bool launcherDaDisegnare() const;

    bool creaLauncher(HINSTANCE inst);

    static bool appUtile(const std::wstring& nome, const std::wstring& par);

    // L'elenco di tutte le app (cartella App della shell) costa centinaia di millisecondi: lo legge un thread a parte.
    // subito = adesso, nel thread principale (solo la prima volta che serve e non c'e' ancora niente da mostrare)
    bool lavoroTutte = false;
    void leggiTutteApp(bool subito = false);

    void applicaTutteApp(std::vector<AppL> nuove);

    static std::vector<AppL> elencaTutteApp();

    static bool iniziali(const std::wstring& nome, const std::wstring& q);
    static bool sottosequenza(const std::wstring& nome, const std::wstring& q);
    void filtra(bool mantieni = false);
    const AppL& appDi(int k) const { const IndiceL& x = filtrate[k]; return x.extra ? extra[x.i] : tutteApp[x.i]; }
    int rigaDi(int i) const;
    int colonnaDi(int i) const;
    int indiceCella(int riga, int colonna) const;

    // fissate e recenti: file di stato in HKCU, ricerca per avvio nell'elenco app, pin/unpin e riordino col mouse
    void caricaLauncher();
    static void scriviLista(const wchar_t* nome, const std::vector<std::wstring>& v);
    static std::vector<std::wstring> leggiLista(const wchar_t* nome);
    void salvaFisse() const { scriviLista(L"Fisse", fisse); }
    void salvaRecenti() const { scriviLista(L"Recenti", recenti); }
    int trovaApp(const std::wstring& avvio) const;
    bool eFissa(const std::wstring& avvio) const;
    void alternaFissa(const std::wstring& avvio);
    void segnaRecente(const std::wstring& avvio);
    void spostaFissa(int da, int a);
    void disponiRighe();
    void disegnaEtichette(D2D1_COLOR_F ink);
    void disegnaSimboloExtra(int tipo, const D2D1_RECT_F& r, D2D1_COLOR_F ink);
    void apriExtra(int i);
    void apriFileConApp(int i, const std::vector<std::wstring>& f);
    void nascondiSuggerito();
    void mostraSuggerito();

    float lColonne() const;
    float lCellaW() const;
    float lCellaH() const;
    D2D1_RECT_F lRettBarra() const;
    D2D1_RECT_F lCursoreBarra() const;
    float lGrigliaTop() const;
    float lGrigliaBottom() const;
    double lScrollMax() const;
    D2D1_RECT_F lCella(int i) const;
    int lCellaIn(float x, float y) const;

    static void prendiFuoco(HWND w);

public:
    void volumeTasto(int verso, float& livello, bool& silenzio);

    std::vector<std::pair<std::wstring, std::wstring>> elencoApp();

    D2D1_RECT_F rettCentro() const;
    D2D1_RECT_F rettAI() const;
    D2D1_RECT_F rettWPlugin(const std::wstring& id) const;
    RECT rettIsolaSchermo() const;
    RECT rettAISchermo() const;
    RECT rettWPluginSchermo(const std::wstring& id) const;
    bool suIconaWPluginSchermo(POINT pt) const;
    bool isolaVisibile() const;

    void apriPannelloIsola(int tipo);

    void apriCentro(int tipo);

    // apertura in attesa che l'altro (launcher o centro di controllo) abbia finito di chiudersi: 1 launcher, 2 centro
    int dopo = 0, dopoTipo = 0; double dopoT0 = 0;
    void apriDopo(int cosa, int tipo);
    void suTimerDopo();

    // apre le impostazioni di FluidWin (dal centro di controllo): da = rettangolo del vetro del pannello sullo schermo,
    // da cui le impostazioni crescono
    void (*impostazioni)(const RECT* da) = nullptr;
    bool paginaImpostazioni = false;
    double extraImpostazioni = 0, velocitaExtraImpostazioni = 0;
    double salitaImpostazioni = 0, velocitaSalitaImpostazioni = 0;
    static constexpr float larghezzaExtraImpostazioni = 136;
    static constexpr float LARGHEZZA_IMPOSTAZIONI = 780;   // larghezza naturale delle impostazioni (LARGO = 780 in impostazioni.h)
    static constexpr float ALTEZZA_IMPOSTAZIONI = 524;     // altezza comoda e ariosa per leggere tutte le sezioni
    // px in piu' verso cui si allarga e sale il pannello quando diventa le impostazioni
    float extraImpostazioniObiettivo = 0;
    float salitaImpostazioniObiettivo = 0;
    // Dock ai lati: il centro di controllo nasce dal vetro del dock, che e' alto quanto il dock. Il pannello prende
    // tutta quell'altezza (prima stava centrato, piu' basso, e il vetro unito restava vuoto sopra e sotto) e il centro
    // di controllo si ingrandisce di questo fattore per riempirla, larghezza compresa (1: dock in basso o in alto)
    float scalaLato = 1;
    static constexpr float SCALA_LATO_MAX = 1.45f;
    // altezza (px della misura naturale) che avanza oltre scalaLato: disegnaControllo la divide fra i gruppi (tessere,
    // cursori, uscita, scorciatoie) invece di lasciarla vuota sopra e sotto. 0 tranne mentre si disegna
    float riempiControllo = 0;
    void (*dipingiImpostazioni)(ID2D1RenderTarget*, ID2D1SolidColorBrush*, bool) = nullptr;
    HWND (*ingressoImpostazioni)() = nullptr;
    void aggiornaPaginaImpostazioni() { pDirty = true; }
    void (*mostraPaginaImpostazioni)(HWND, LONG, LONG) = nullptr;
    void (*adattaPaginaImpostazioni)() = nullptr;
    void (*staccaPaginaImpostazioni)() = nullptr;
    void tornaAiComandi() {
        paginaImpostazioni = false;
        PH = altezzaVista(P_CONTROLLO); pDirty = pAnimazione = true;
        SetFocus(pannello);
    }
    void (*esci)() = nullptr;   // "Esci da FluidWin" (issue #16): l'uscita normale, che rimette Windows com'era
    // le impostazioni aperte dal centro di controllo si sono richiuse nel suo rettangolo: il centro ricompare li'
    void riapriControllo();
    // impostazioni aperte dal centro di controllo: il dock resta su come col pannello aperto (scende quando si chiudono)
    bool dockSu = false;
    void tieniSu(bool b) { if (dockSu != b) { dockSu = b; dirty = true; } }
    // un genio verso il dock (o fuori dal dock) e' in corso: su ancora per 0,25 s (lo si chiama a ogni fotogramma del
    // genio, quindi scende 0,25 s dopo che la finestra e' entrata)
    void tieniPerGenio() {
        const double fino = adesso() + 0.25;
        if (fino > rivelaFino) { const bool prima = adesso() <= rivelaFino; rivelaFino = fino; if (!prima) { dirty = true; posizionaVetri(); } }
    }

    void apriLauncher();

private:
    void chiudiLauncher();

    void nascondiLauncher();

    void posizionaLauncher();

    void avviaApp(int i);

    D2D1_RECT_F rettEnergia() const;

    void menuApp(int i, POINT pt);

    void aggiungiAlDock(const std::wstring& nome, const std::wstring& exe, const std::wstring& id, const std::wstring& avvio);

    void menuEnergia(POINT pt);

    static void energia(int s);

    void selezionaVisibile();

    void disegnaIconaApp(const D2D1_RECT_F& r, float alfa, bool scuro);

    // cestino: piastrella di vetro e secchio con coperchio (pieno o vuoto, uguale:
    // l'utente non voleva i fogli che spuntavano).
    // Con dei file trascinati sopra il coperchio si alza un poco
    void disegnaIconaCestino(const D2D1_RECT_F& r, float alfa, bool scuro, bool sopraDrop) {
        const float d = r.right - r.left;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f * alfa) : D2D1::ColorF(1, 1, 1, 0.82f * alfa));
        dc->FillRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.3f : 0.08f) * alfa));
        dc->DrawRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello, 1.0f);
        const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        const D2D1_COLOR_F ink = scuro ? D2D1::ColorF(1, 1, 1, 0.9f * alfa) : D2D1::ColorF(0.25f, 0.25f, 0.3f, alfa);
        const float bw = d * 0.20f, top = cy - d * 0.12f, bot = cy + d * 0.27f, sp = std::max(1.2f, d * 0.035f);
        pennello->SetColor(ink);
        D2D1_MATRIX_3X2_F prima{}; dc->GetTransform(&prima);   // (quella dell'icona dritta: il coperchio si gira dentro di lei)
        if (geoSecchioCestino && d > 0.5f) {
            dc->SetTransform(D2D1::Matrix3x2F::Scale(d, d) * D2D1::Matrix3x2F::Translation(cx, cy) * prima);
            dc->DrawGeometry(geoSecchioCestino.Get(), pennello, (sp * 1.4f) / d, tratto);
            dc->SetTransform(prima);
        }
        for (int k = -1; k <= 1; k++) dc->DrawLine({cx + k * bw * 0.42f, top + d * 0.07f}, {cx + k * bw * 0.34f, bot - d * 0.06f}, pennello, sp, tratto);
        const float alza = sopraDrop ? d * 0.07f : 0;
        dc->SetTransform(D2D1::Matrix3x2F::Rotation(sopraDrop ? -14.0f : 0.0f, {cx - bw * 1.2f, top - d * 0.04f}) * D2D1::Matrix3x2F::Translation(0, -alza) * prima);
        dc->DrawLine({cx - bw * 1.2f, top - d * 0.04f}, {cx + bw * 1.2f, top - d * 0.04f}, pennello, sp * 1.5f, tratto);
        dc->DrawLine({cx - bw * 0.3f, top - d * 0.10f}, {cx + bw * 0.3f, top - d * 0.10f}, pennello, sp * 1.5f, tratto);
        dc->SetTransform(prima);
    }

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> logoControllo;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geoConoVolume, geoOndaVolume[3], geoSecchioCestino;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geoLunaTesta, geoTriangoloTesta;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geoFulmine, geoArcoMic, geoLuna, geoGoccia, geoArcoEnergia, geoCampana, geoFoglia;

    void disegnaGeo(ID2D1Geometry* g, float px, float py, float spessore = 0) {
        if (!g) return;
        D2D1_MATRIX_3X2_F prima{}; dc->GetTransform(&prima);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(px, py) * prima);
        if (spessore > 0) dc->DrawGeometry(g, pennello, spessore, tratto);
        else dc->FillGeometry(g, pennello);
        dc->SetTransform(prima);
    }

    void rilasciaGeometrieSimboli() {
        geoConoVolume.Reset();
        for (auto& o : geoOndaVolume) o.Reset();
        geoSecchioCestino.Reset();
        geoLunaTesta.Reset();
        geoTriangoloTesta.Reset();
        geoFulmine.Reset();
        geoArcoMic.Reset();
        geoLuna.Reset();
        geoGoccia.Reset();
        geoArcoEnergia.Reset();
        geoCampana.Reset();
        geoFoglia.Reset();
    }

    void creaGeometrieSimboli() {
        const float d = dpi;
        auto apri = [&](Microsoft::WRL::ComPtr<ID2D1PathGeometry>& out, Microsoft::WRL::ComPtr<ID2D1GeometrySink>& s) {
            out.Reset(); s.Reset();
            return SUCCEEDED(f2d->CreatePathGeometry(&out)) && SUCCEEDED(out->Open(&s));
        };
        auto falce = [&](Microsoft::WRL::ComPtr<ID2D1PathGeometry>& out, float r1, float ox, float oy, float r2) {
            Microsoft::WRL::ComPtr<ID2D1EllipseGeometry> a, b;
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(f2d->CreateEllipseGeometry({{0, 0}, r1, r1}, &a)) &&
                SUCCEEDED(f2d->CreateEllipseGeometry({{ox, oy}, r2, r2}, &b)) &&
                apri(g, s) && SUCCEEDED(a->CombineWithGeometry(b.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, s.Get())) &&
                SUCCEEDED(s->Close())) {
                out = std::move(g);
            }
        };
        {   // cono e onde dell'altoparlante (simboloVolume)
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-6 * d, -2.8f * d}, D2D1_FIGURE_BEGIN_FILLED);
                const D2D1_POINT_2F pt[] = {{-3 * d, -2.8f * d}, {1.5f * d, -6.5f * d}, {1.5f * d, 6.5f * d}, {-3 * d, 2.8f * d}, {-6 * d, 2.8f * d}};
                s->AddLines(pt, 5); s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoConoVolume = std::move(g);
            }
            const float a = (float)M_PI * 0.27f, raggi[3] = {4.5f, 8.0f, 11.5f};
            for (int i = 0; i < 3; i++) {
                if (apri(g, s)) {
                    const float rr = raggi[i] * d;
                    s->BeginFigure({rr * std::cos(-a), rr * std::sin(-a)}, D2D1_FIGURE_BEGIN_HOLLOW);
                    s->AddArc(D2D1::ArcSegment({rr * std::cos(a), rr * std::sin(a)}, {rr, rr}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                    if (SUCCEEDED(s->Close())) geoOndaVolume[i] = std::move(g);
                }
            }
        }
        {   // secchio del cestino (coordinate unitarie, scalate con la misura dell'icona)
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-0.20f, -0.12f}, D2D1_FIGURE_BEGIN_HOLLOW);
                const D2D1_POINT_2F p[] = {{-0.16f, 0.27f}, {0.16f, 0.27f}, {0.20f, -0.12f}};
                s->AddLines(p, 3); s->EndFigure(D2D1_FIGURE_END_OPEN);
                if (SUCCEEDED(s->Close())) geoSecchioCestino = std::move(g);
            }
        }
        falce(geoLunaTesta, 6.0f * d, 3.6f * d, -2.6f * d, 5.0f * d);
        falce(geoLuna, 7.5f * d, 4.5f * d, -3.5f * d, 7.5f * 0.85f * d);
        {   // triangolo dei tasti musica nella testa del dock (unitario, punta a destra)
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-1, -1}, D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine({1, 0}); s->AddLine({-1, 1});
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoTriangoloTesta = std::move(g);
            }
        }
        {   // fulmine della batteria in carica
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({1.5f * d, -4.5f * d}, D2D1_FIGURE_BEGIN_FILLED);
                const D2D1_POINT_2F p[] = {{-3 * d, 0.8f * d}, {-0.2f * d, 0.8f * d}, {-1.5f * d, 4.5f * d}, {3 * d, -0.8f * d}, {0.2f * d, -0.8f * d}};
                s->AddLines(p, 5); s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoFulmine = std::move(g);
            }
        }
        {   // archetto del microfono
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-6.5f * d, -1 * d}, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1::ArcSegment({6.5f * d, -1 * d}, {6.5f * d, 6.5f * d}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                if (SUCCEEDED(s->Close())) geoArcoMic = std::move(g);
            }
        }
        {   // goccia di FluidWin
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                const float r = 6 * d;
                s->BeginFigure({0, -10 * d}, D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1::BezierSegment({2 * d, -6 * d}, {r, -2 * d}, {r, 2.5f * d}));
                s->AddArc(D2D1::ArcSegment({-r, 2.5f * d}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                s->AddBezier(D2D1::BezierSegment({-r, -2 * d}, {-2 * d, -6 * d}, {0, -10 * d}));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoGoccia = std::move(g);
            }
        }
        {   // arco del tasto energia
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                const float r = 7 * d, a0 = -(float)M_PI / 2 + 0.65f, a1 = -(float)M_PI / 2 - 0.65f;
                s->BeginFigure({r * std::cos(a0), r * std::sin(a0)}, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1::ArcSegment({r * std::cos(a1), r * std::sin(a1)}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                if (SUCCEEDED(s->Close())) geoArcoEnergia = std::move(g);
            }
        }
        {   // cupola della campana delle notifiche
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-7.5f * d, 4.5f * d}, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddLine({-6 * d, 2.5f * d});
                s->AddLine({-6 * d, -1.5f * d});
                s->AddArc({{6 * d, -1.5f * d}, {6 * d, 6.5f * d}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
                s->AddLine({6 * d, 2.5f * d});
                s->AddLine({7.5f * d, 4.5f * d});
                s->AddLine({-7.5f * d, 4.5f * d});
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoCampana = std::move(g);
            }
        }
        {   // foglia del risparmio energia (come quella di Windows 11): inclinata, punta in alto a destra
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> g; Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
            if (apri(g, s)) {
                s->BeginFigure({-5.5f * d, 5.5f * d}, D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1::BezierSegment({-7.5f * d, -2.5f * d}, {-0.5f * d, -7.5f * d}, {7 * d, -7 * d}));
                s->AddBezier(D2D1::BezierSegment({7.5f * d, 0.5f * d}, {2.5f * d, 7.5f * d}, {-5.5f * d, 5.5f * d}));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(s->Close())) geoFoglia = std::move(g);
            }
        }
    }

    void creaLogoControllo() {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> logo;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
        if (FAILED(f2d->CreatePathGeometry(&logo)) || FAILED(logo->Open(&s))) return;
        auto inizia = [&](float x, float y) { s->BeginFigure({x, y}, D2D1_FIGURE_BEGIN_FILLED); };
        auto linea = [&](float x, float y) { s->AddLine({x, y}); };
        auto arco = [&](float x, float y, float r, bool orario = true) {
            s->AddArc({{x, y}, {r, r}, 0, orario ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                       D2D1_ARC_SIZE_SMALL});
        };
        auto chiudi = [&] { s->EndFigure(D2D1_FIGURE_END_CLOSED); };

        // Le quattro forme di icona.svg, nelle coordinate originali del marchio.
        inizia(59, 50); linea(74, 50); arco(81, 57, 7); arco(87, 63, 6, false);
        linea(108, 63); arco(116, 71, 8); linea(116, 96); arco(108, 104, 8);
        linea(72, 104); arco(64, 96, 8); linea(64, 87); arco(58, 81, 6, false);
        linea(59, 81); arco(52, 74, 7); linea(52, 57); arco(59, 50, 7); chiudi();

        inizia(118, 56); arco(118, 50, 3); linea(210, 50); arco(210, 56, 3);
        arco(203, 63, 7, false); linea(203, 90); arco(189, 104, 14);
        linea(139, 104); arco(125, 90, 14); linea(125, 63); arco(118, 56, 7, false); chiudi();

        inizia(74, 112); linea(94, 112); arco(106, 124, 12); linea(106, 192);
        arco(94, 204, 12); linea(74, 204); arco(62, 192, 12);
        linea(62, 124); arco(74, 112, 12); chiudi();

        inizia(122, 112); linea(152, 112); arco(160, 120, 8); linea(160, 126);
        s->AddBezier({{160, 150}, {180, 162}, {204, 162}}); linea(208, 162);
        arco(216, 170, 8); linea(216, 214); arco(208, 222, 8); linea(184, 222);
        arco(176, 214, 8); linea(176, 200); s->AddBezier({{176, 180}, {160, 170}, {136, 170}});
        linea(122, 170); arco(114, 162, 8); linea(114, 120); arco(122, 112, 8); chiudi();
        if (SUCCEEDED(s->Close())) logoControllo = std::move(logo);
    }

    void disegnaIconaControllo(const D2D1_RECT_F& r, float alfa, bool scuro) {
        const float d = r.right - r.left;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f * alfa) : D2D1::ColorF(1, 1, 1, 0.82f * alfa));
        dc->FillRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.3f : 0.08f) * alfa));
        dc->DrawRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello, 1.0f);
        const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        if (logoControllo) {
            D2D1_MATRIX_3X2_F prima{}; dc->GetTransform(&prima);
            const float scala = d * 0.65f / 172;
            dc->SetTransform(D2D1::Matrix3x2F::Scale(scala, scala) *
                             D2D1::Matrix3x2F::Translation(cx - 134 * scala, cy - 136 * scala) * prima);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, alfa) : D2D1::ColorF(0.18f, 0.19f, 0.24f, alfa));
            dc->FillGeometry(logoControllo.Get(), pennello);
            dc->SetTransform(prima);
            return;
        }
        const float lw = d * 0.27f, lh = d * 0.115f, rk = lh * 0.78f;
        for (int k = 0; k < 2; k++) {
            const float y = cy + (k == 0 ? -1 : 1) * d * 0.15f;
            const D2D1_RECT_F p = {cx - lw, y - lh, cx + lw, y + lh};
            if (k == 0) pennello->SetColor(D2D1::ColorF(0.0f, 0.478f, 1.0f, alfa));
            else pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.28f * alfa) : D2D1::ColorF(0, 0, 0, 0.16f * alfa));
            dc->FillRoundedRectangle({p, lh, lh}, pennello);
            pennello->SetColor(D2D1::ColorF(1, 1, 1, alfa));
            dc->FillEllipse({{k == 0 ? p.right - lh : p.left + lh, y}, rk, rk}, pennello);
        }
    }

    // ---- lingua della tastiera (le lingue scelte nelle impostazioni di Windows; non tutti conoscono Win+Spazio) ----
    // Si legge quella del primo piano (in Windows e' per thread) ogni 500 ms col timer del dock: tre chiamate di poche
    // decine di microsecondi, nessun risveglio in piu'. Il cambio e' quello che Windows fa da Win+Spazio per la finestra
    // in primo piano: WM_INPUTLANGCHANGEREQUEST postato a lei (la sua DefWindowProc attiva la lingua; con l'opzione
    // di Windows "lingua diversa per ogni app" spenta, quella di serie, vale per tutte)
    // Tasto nel centro di controllo, accanto alla foglia (prima era una voce del dock: scelta dell'utente)
    std::vector<HKL> lingue;              // in ordine, come le elenca Windows (vuoto o una sola: niente tasto)
    HKL linguaAttuale = nullptr;
    HWND fgLingua = nullptr;              // ultima finestra in primo piano non di FluidWin: il centro di controllo la toglie
    std::wstring siglaLingua;             // "ITA", "ENG": come la barra di Windows (ISO 639-2)

    static std::wstring localeLingua(HKL k) {
        wchar_t n[LOCALE_NAME_MAX_LENGTH] = L"";
        if (!LCIDToLocaleName(MAKELCID(LOWORD((UINT_PTR)k), SORT_DEFAULT), n, LOCALE_NAME_MAX_LENGTH, 0)) return L"";
        return n;
    }
    // la sigla e' quella della disposizione dei tasti (parola alta dell'HKL), non della lingua: sul PC dell'utente
    // "inglese" e "italiano" sono due tastiere della stessa lingua, l'italiano (HKL 04090410 e 04100410), e con la
    // lingua erano due "ITA". Le disposizioni speciali (Fxxx: Dvorak, varianti) non portano una lingua: quella della lingua
    static LANGID linguaTasti(HKL k) {
        const WORD alta = HIWORD((UINT_PTR)k);
        return (alta & 0xF000) == 0xF000 || !alta ? LOWORD((UINT_PTR)k) : alta;
    }
    static std::wstring siglaDi(HKL k) {
        wchar_t s[16] = L"", n[LOCALE_NAME_MAX_LENGTH] = L"";
        if (!LCIDToLocaleName(MAKELCID(linguaTasti(k), SORT_DEFAULT), n, LOCALE_NAME_MAX_LENGTH, 0) ||
            !GetLocaleInfoEx(n, LOCALE_SISO639LANGNAME2, s, 16)) return L"?";
        CharUpperBuffW(s, (DWORD)wcslen(s));
        return s;
    }
    // nome della disposizione ("Stati Uniti", "Italiano") dal registro delle tastiere di Windows, solo per le normali
    static std::wstring nomeTasti(HKL k) {
        const WORD alta = HIWORD((UINT_PTR)k);
        if ((alta & 0xF000) == 0xF000) return L"";
        wchar_t chiave[96]; swprintf(chiave, 96, L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%08X", (unsigned)(alta ? alta : LOWORD((UINT_PTR)k)));
        HKEY h = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, chiave, 0, KEY_READ, &h) != ERROR_SUCCESS) return L"";
        wchar_t s[128] = L""; DWORD n = sizeof(s);
        if (RegLoadMUIStringW(h, L"Layout Display Name", s, sizeof(s), &n, 0, nullptr) != ERROR_SUCCESS) {   // (nella lingua di Windows)
            n = sizeof(s); s[0] = 0;
            if (RegGetValueW(h, nullptr, L"Layout Text", RRF_RT_REG_SZ, nullptr, s, &n) != ERROR_SUCCESS) s[0] = 0;
        }
        RegCloseKey(h);
        return s;
    }
    std::wstring nomeLingua(HKL k) const {
        if (!k) return testi::t(L"Lingua della tastiera", L"Keyboard language");
        wchar_t s[128] = L"";
        const std::wstring loc = localeLingua(k);
        std::wstring n = (!loc.empty() && GetLocaleInfoEx(loc.c_str(), LOCALE_SLOCALIZEDDISPLAYNAME, s, 128)) ? s : siglaDi(k);
        // piu' tastiere della stessa lingua: il nome della disposizione le distingue, come nel menu di Windows
        int uguali = 0;
        for (HKL x : lingue) if (LOWORD((UINT_PTR)x) == LOWORD((UINT_PTR)k)) uguali++;
        if (uguali > 1) { const std::wstring t = nomeTasti(k); if (!t.empty()) n += L" – " + t; }
        return n;
    }

    // (timer del dock) elenco delle lingue e quella in uso
    void aggiornaLingua() {
        if (conteggioTimer % 4 == 0 || lingue.empty()) {   // l'elenco ogni 2 s: si cambia di rado (impostazioni di Windows)
            HKL buf[64]; const int n = GetKeyboardLayoutList(64, buf);
            std::vector<HKL> nuove(buf, buf + std::max(0, n));
            if (nuove != lingue) {
                lingue = std::move(nuove);
                if (pannelloTipo == P_CONTROLLO) pDirty = true;   // il tasto compare o sparisce
                if (registro) { char b[64]; snprintf(b, 64, "lingue della tastiera: %zu", lingue.size()); scrivi(b); }
            }
        }
        if (lingue.size() < 2) return;
        const HWND fg = GetForegroundWindow();
        wchar_t c[64] = L""; if (fg) GetClassNameW(fg, c, 64);
        if (fg && wcsncmp(c, L"FluidWin.", 9)) fgLingua = fg;
        // (pannello nostro in primo piano: la tastiera del nostro thread e' quella di tutti, vedi cambiaLingua; quella
        // dell'app sullo sfondo si aggiorna solo quando torna davanti)
        const bool nostro = fg && GetWindowThreadProcessId(fg, nullptr) == GetCurrentThreadId();
        const HWND da = nostro ? fg : finestraInput((fgLingua && IsWindow(fgLingua)) ? fgLingua : fg);
        const HKL k = GetKeyboardLayout(da ? GetWindowThreadProcessId(da, nullptr) : 0);
        if (k && k != linguaAttuale) segnaLingua(k);
    }
    // la finestra che riceve davvero i tasti (idea della PR #44 di CJKaufman): per le app dello Store il primo piano e'
    // la cornice ApplicationFrameWindow di ApplicationFrameHost, che ha un suo thread (e una sua tastiera); l'app e' la
    // CoreWindow figlia. Poi il controllo col fuoco di quel thread, a cui Windows manda i tasti
    static HWND finestraInput(HWND h) {
        if (!h) return nullptr;
        wchar_t c[64] = L"";
        // (fra tutti i discendenti: nella Calcolatrice la CoreWindow non e' una figlia diretta e FindWindowEx non la trova)
        if (GetClassNameW(h, c, 64) && !wcscmp(c, L"ApplicationFrameWindow")) {
            HWND core = nullptr;
            EnumChildWindows(h, [](HWND f, LPARAM l) -> BOOL {
                wchar_t k[64] = L"";
                if (GetClassNameW(f, k, 64) && !wcscmp(k, L"Windows.UI.Core.CoreWindow")) { *(HWND*)l = f; return FALSE; }
                return TRUE;
            }, (LPARAM)&core);
            if (core) h = core;
        }
        GUITHREADINFO g{}; g.cbSize = sizeof(g);
        const DWORD tid = GetWindowThreadProcessId(h, nullptr);
        if (tid && GetGUIThreadInfo(tid, &g) && g.hwndFocus) return g.hwndFocus;
        return h;
    }
    void segnaLingua(HKL k) {
        linguaAttuale = k; siglaLingua = siglaDi(k);
        if (pannelloTipo == P_CONTROLLO) pDirty = true;
    }
    // Dal centro di controllo il primo piano e' il pannello (thread principale di FluidWin): WM_INPUTLANGCHANGEREQUEST
    // postato all'app sullo sfondo lo ignorano Progman di Explorer e le app Chrome/Electron (registro dell'utente: due
    // clic, tastiera invariata; provato su Progman). Con l'impostazione di serie di Windows (stessa lingua per tutte le
    // app) cambia la tastiera di tutti quella del thread in primo piano: qui la nostra, con ActivateKeyboardLayout; l'app
    // la prende tornando davanti (sviluppo\prove\prova_tsf.cpp: app di un altro processo che ignora il messaggio, cambiata
    // al ritorno). Il messaggio all'app resta, per l'opzione "lingua diversa per ogni app"
    void cambiaLingua(HKL k) {
        const HWND fg = GetForegroundWindow();
        const bool nostro = fg && GetWindowThreadProcessId(fg, nullptr) == GetCurrentThreadId();
        const bool attivata = nostro && ActivateKeyboardLayout(k, 0) != nullptr;
        const HWND a = finestraInput((fgLingua && IsWindow(fgLingua)) ? fgLingua : fg);
        const bool postata = a && !(nostro && a == fg) && PostMessageW(a, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)k);
        // (finestra elevata: UIPI scarta il messaggio; il timer rilegge quella vera)
        if (registro) { char b[192]; snprintf(b, 192, "lingua della tastiera: %ls, primo piano nostro %s, messaggio a %p %s", siglaDi(k).c_str(), nostro ? (attivata ? "cambiato" : "non cambiato") : "no", (void*)a, postata ? "postato" : "non postato"); scrivi(b); }
        if (attivata || postata) segnaLingua(k);
    }
    void linguaSuccessiva() {
        if (lingue.size() < 2) return;
        size_t i = 0;
        while (i < lingue.size() && lingue[i] != linguaAttuale) i++;
        cambiaLingua(lingue[i < lingue.size() ? (i + 1) % lingue.size() : 0]);
    }

    // tasto destro sul tasto della lingua del centro di controllo: tutte le tastiere, spuntata quella in uso
    void menuLingue(POINT pt, HWND h) {
        const std::vector<HKL> elenco = lingue;   // (copia: il menu ha un suo ciclo dei messaggi)
        std::vector<menu::Voce> vv = {menu::titolo(testi::t(L"Lingua della tastiera", L"Keyboard language"))};
        for (size_t k = 0; k < elenco.size(); k++) {
            auto x = menu::voce(nomeLingua(elenco[k]), 100 + (UINT)k);
            x.spuntata = elenco[k] == linguaAttuale;
            vv.push_back(x);
        }
        vv.push_back(menu::separatore());
        vv.push_back(menu::voce(testi::t(L"Impostazioni della tastiera…", L"Keyboard settings…"), 2));
        const int s = (int)menuScheda(vv, pt, h);
        if (s >= 100 && s - 100 < (int)elenco.size()) cambiaLingua(elenco[s - 100]);
        if (s == 2) { chiudiPannello(); apriPagina(L"ms-settings:keyboard"); }
    }

    void disegnaArcoAnello(float cx, float cy, float ra, float sw, float a0, float sweep, D2D1_COLOR_F col) {
        if (sweep >= 2.0f * (float)M_PI - 0.001f) {
            pennello->SetColor(col);
            dc->DrawEllipse({{cx, cy}, ra, ra}, pennello, sw);
            return;
        }
        if (sweep <= 0.001f) return;
        const float a1 = a0 + sweep;
        ID2D1PathGeometry* gArc = nullptr;
        ID2D1GeometrySink* sArc = nullptr;
        if (SUCCEEDED(f2d->CreatePathGeometry(&gArc)) && SUCCEEDED(gArc->Open(&sArc))) {
            sArc->BeginFigure({cx + ra * std::cos(a0), cy + ra * std::sin(a0)}, D2D1_FIGURE_BEGIN_HOLLOW);
            sArc->AddArc(D2D1::ArcSegment({cx + ra * std::cos(a1), cy + ra * std::sin(a1)}, {ra, ra}, 0,
                                          D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                          sweep > (float)M_PI ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sArc->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sArc->Close())) {
                pennello->SetColor(col);
                dc->DrawGeometry(gArc, pennello, sw, tratto);
            }
        }
        if (sArc) sArc->Release();
        if (gArc) gArc->Release();
    }

    void disegnaScintilla(float cx, float cy, float rs, D2D1_COLOR_F col) {
        const float k = rs * 0.17f;
        ID2D1PathGeometry* g = nullptr;
        ID2D1GeometrySink* s = nullptr;
        if (SUCCEEDED(f2d->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&s))) {
            s->BeginFigure({cx, cy - rs}, D2D1_FIGURE_BEGIN_FILLED);
            s->AddQuadraticBezier(D2D1::QuadraticBezierSegment({cx + k, cy - k}, {cx + rs, cy}));
            s->AddQuadraticBezier(D2D1::QuadraticBezierSegment({cx + k, cy + k}, {cx, cy + rs}));
            s->AddQuadraticBezier(D2D1::QuadraticBezierSegment({cx - k, cy + k}, {cx - rs, cy}));
            s->AddQuadraticBezier(D2D1::QuadraticBezierSegment({cx - k, cy - k}, {cx, cy - rs}));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(s->Close())) {
                pennello->SetColor(col);
                dc->FillGeometry(g, pennello);
            }
        }
        if (s) s->Release();
        if (g) g->Release();
    }

    void disegnaIconaAI(const D2D1_RECT_F& r, float alfa, bool scuro) {
        const float d = r.right - r.left;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f * alfa) : D2D1::ColorF(1, 1, 1, 0.82f * alfa));
        dc->FillRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.3f : 0.08f) * alfa));
        dc->DrawRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello, 1.0f);

        const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        const ai::Stato st = aiStato.statoGlobale;
        const bool busy = st == ai::Stato::Occupato;

        if (busy && d > 8.0f) {
            const float ra = d * 0.34f;
            const float sw = std::max(1.4f, d * 0.055f);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.12f * alfa) : D2D1::ColorF(0.15f, 0.35f, 0.90f, 0.12f * alfa));
            dc->DrawEllipse({{cx, cy}, ra, ra}, pennello, sw);

            const float a0 = (float)std::fmod(ultimoT * 2.8, 2.0 * M_PI);
            const float pulse = 0.5f + 0.5f * std::sin((float)ultimoT * 3.8f);
            const D2D1_COLOR_F colArc = D2D1::ColorF(0.16f + 0.38f * pulse, 0.78f - 0.30f * pulse, 1.0f, (0.78f + 0.22f * pulse) * alfa);
            disegnaArcoAnello(cx, cy, ra, sw, a0, (float)(1.35 * M_PI), colArc);
        }

        const float rs = d * (busy ? 0.21f : 0.25f);
        D2D1_COLOR_F colSpark = scuro ? D2D1::ColorF(1, 1, 1, 0.90f * alfa) : D2D1::ColorF(0.14f, 0.16f, 0.22f, 0.85f * alfa);
        if (busy) colSpark = scuro ? D2D1::ColorF(0.48f, 0.85f, 1.0f, alfa) : D2D1::ColorF(0.22f, 0.42f, 0.98f, alfa);
        else if (st == ai::Stato::InAttesa) colSpark = D2D1::ColorF(0.96f, 0.62f, 0.10f, alfa);
        else if (st == ai::Stato::Errore) colSpark = D2D1::ColorF(0.95f, 0.28f, 0.24f, alfa);
        else if (st == ai::Stato::Completato && !aiLetto) colSpark = D2D1::ColorF(0.20f, 0.78f, 0.36f, alfa);
        disegnaScintilla(cx, cy, rs, colSpark);

        if (aiStato.occupati > 1 && d > 10.0f) {
            wchar_t b[12];
            swprintf(b, 12, L"%d", aiStato.occupati);
            const float rb = std::max(6.5f * dpi, d * 0.14f);
            const float lb = std::max(rb * 2.0f, larghezzaTesto(b, fmtNome) + 6.0f * dpi);
            const float bx = r.right - lb - d * 0.05f, by = r.bottom - 2.0f * rb - d * 0.05f;
            pennello->SetColor(D2D1::ColorF(0.25f, 0.48f, 0.98f, 0.94f * alfa));
            dc->FillRoundedRectangle({{bx, by, bx + lb, by + 2.0f * rb}, rb, rb}, pennello);
            pennello->SetColor(D2D1::ColorF(1, 1, 1, alfa));
            scrivi(b, fmtNome, {bx, by, bx + lb, by + 2.0f * rb});
        }
    }

    void disegnaIconaWPlugin(const D2D1_RECT_F& r, float alfa, bool scuro, const wplugin::Widget& w) {
        const float d = r.right - r.left;
        pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.16f * alfa) : D2D1::ColorF(1, 1, 1, 0.82f * alfa));
        dc->FillRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello);
        pennello->SetColor(D2D1::ColorF(0, 0, 0, (scuro ? 0.3f : 0.08f) * alfa));
        dc->DrawRoundedRectangle({r, d * 0.24f, d * 0.24f}, pennello, 1.0f);
        if (d <= 8.0f) return;

        const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        const bool animPulse = (w.iconaAnimazione == L"pulse" || w.iconaAnimazione == L"breathe");
        const bool animWave = (w.iconaAnimazione == L"wave");
        const bool animSpin = (w.iconaAnimazione == L"spin");
        const double sec = (animPulse || animWave || animSpin) ? (vetro::ms() / 1000.0) : 0.0;
        const float pulse = animPulse ? (0.5f + 0.5f * (float)std::sin(sec * 2.4)) : 0.0f;

        auto lerpCol = [](D2D1_COLOR_F a, D2D1_COLOR_F b, float t) -> D2D1_COLOR_F {
            return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
        };
        const D2D1_COLOR_F baseAcc = w.iconaColore.valido
            ? D2D1::ColorF(w.iconaColore.r, w.iconaColore.g, w.iconaColore.b, alfa)
            : (scuro ? D2D1::ColorF(0.28f, 0.74f, 1.0f, alfa) : D2D1::ColorF(0.04f, 0.48f, 0.96f, alfa));
        const float waveGeneric = (animWave && w.iconaGlyph != L"tailscale") ? (0.5f + 0.5f * (float)std::sin(sec * 2.8)) : 0.0f;
        const D2D1_COLOR_F acc = animPulse
            ? lerpCol(baseAcc, D2D1::ColorF(1, 1, 1, alfa), 0.18f * pulse)
            : (waveGeneric > 0.0f ? lerpCol(baseAcc, D2D1::ColorF(1, 1, 1, alfa), 0.22f * waveGeneric) : baseAcc);
        const D2D1_COLOR_F glowAcc = w.iconaGlow.valido
            ? D2D1::ColorF(w.iconaGlow.r, w.iconaGlow.g, w.iconaGlow.b, alfa)
            : acc;
        const D2D1_COLOR_F ink = scuro ? D2D1::ColorF(1, 1, 1, 0.90f * alfa) : D2D1::ColorF(0.14f, 0.16f, 0.22f, 0.86f * alfa);
        const bool haAnello = w.iconaAnello >= 0;

        if (animPulse) {
            const float haloA = (0.10f + 0.12f * pulse) * alfa;
            pennello->SetColor(D2D1::ColorF(glowAcc.r, glowAcc.g, glowAcc.b, haloA * 0.22f));
            dc->FillEllipse({{cx, cy}, d * (0.37f + 0.035f * pulse), d * (0.37f + 0.035f * pulse)}, pennello);
            pennello->SetColor(D2D1::ColorF(glowAcc.r, glowAcc.g, glowAcc.b, haloA * 0.34f));
            dc->FillEllipse({{cx, cy}, d * (0.28f + 0.025f * pulse), d * (0.28f + 0.025f * pulse)}, pennello);
            pennello->SetColor(D2D1::ColorF(glowAcc.r, glowAcc.g, glowAcc.b, haloA * 0.48f));
            dc->FillEllipse({{cx, cy}, d * (0.19f + 0.015f * pulse), d * (0.19f + 0.015f * pulse)}, pennello);
        }

        if (haAnello) {
            const float ra = d * 0.33f;
            const float sw = std::max(1.8f, d * 0.075f);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.15f * alfa) : D2D1::ColorF(0, 0, 0, 0.10f * alfa));
            dc->DrawEllipse({{cx, cy}, ra, ra}, pennello, sw);
            const float sweep = 2.0f * (float)M_PI * (std::clamp(w.iconaAnello, 0, 100) / 100.0f);
            disegnaArcoAnello(cx, cy, ra, sw, -(float)M_PI / 2.0f, sweep, acc);
        }

        if (!w.iconaTesto.empty()) {
            IDWriteTextLayout* lay = nullptr;
            if (SUCCEEDED(fdw->CreateTextLayout(w.iconaTesto.c_str(), (UINT32)w.iconaTesto.size(), fmtVoce, 400, 100, &lay))) {
                lay->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                lay->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                lay->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                DWRITE_TEXT_METRICS tm{};
                lay->GetMetrics(&tm);
                const float maxW = d * (haAnello ? 0.44f : 0.72f);
                const float maxH = d * (haAnello ? 0.40f : 0.56f);
                const float scT = std::min(maxW / std::max(1.0f, tm.widthIncludingTrailingWhitespace),
                                           maxH / std::max(1.0f, tm.height)) * (animPulse ? (1.0f + 0.05f * pulse) : 1.0f);
                D2D1_MATRIX_3X2_F orig{};
                dc->GetTransform(&orig);
                D2D1::Matrix3x2F mText = D2D1::Matrix3x2F::Scale(scT, scT, {cx, cy});
                if (animSpin) mText = mText * D2D1::Matrix3x2F::Rotation((float)std::fmod(sec * 75.0, 360.0), {cx, cy});
                dc->SetTransform(mText * orig);
                pennello->SetColor((haAnello || !w.iconaColore.valido) ? ink : acc);
                lay->SetMaxWidth(400);
                lay->SetMaxHeight(100);
                dc->DrawTextLayout({cx - 200.0f, cy - 50.0f}, lay, pennello);
                dc->SetTransform(orig);
                lay->Release();
            }
            return;
        }

        D2D1_MATRIX_3X2_F orig{};
        const bool haTrasfGlyph = animPulse || animSpin;
        if (haTrasfGlyph) {
            dc->GetTransform(&orig);
            D2D1::Matrix3x2F xf = D2D1::Matrix3x2F::Identity();
            if (animPulse) {
                const float scP = 1.0f + 0.05f * pulse;
                xf = xf * D2D1::Matrix3x2F::Scale(scP, scP, {cx, cy});
            }
            if (animSpin) {
                xf = xf * D2D1::Matrix3x2F::Rotation((float)std::fmod(sec * 75.0, 360.0), {cx, cy});
            }
            dc->SetTransform(xf * orig);
        }

        const float s = haAnello ? 0.68f : 1.0f;
        if (w.iconaGlyph == L"spark") {
            disegnaScintilla(cx, cy, d * (haAnello ? 0.19f : 0.25f), acc);
        } else if (w.iconaGlyph == L"battery") {
            const float bw = d * 0.42f * s, bh = d * 0.24f * s, swB = std::max(1.2f, d * 0.045f * s);
            const D2D1_RECT_F rb = {cx - bw * 0.5f - d * 0.02f * s, cy - bh * 0.5f, cx + bw * 0.5f - d * 0.02f * s, cy + bh * 0.5f};
            pennello->SetColor(haAnello ? ink : acc);
            dc->DrawRoundedRectangle({rb, bh * 0.22f, bh * 0.22f}, pennello, swB);
            dc->FillRoundedRectangle({{rb.right + swB * 0.5f, cy - bh * 0.22f, rb.right + swB * 0.5f + d * 0.045f * s, cy + bh * 0.22f},
                                      1.0f * dpi, 1.0f * dpi}, pennello);
            const float pad = swB * 1.15f;
            const float lvl = (haAnello ? std::clamp(w.iconaAnello, 0, 100) : 75) / 100.0f;
            const float fw = std::max(0.0f, (rb.right - rb.left - 2.0f * pad) * lvl);
            if (fw > 0.5f) {
                pennello->SetColor(acc);
                dc->FillRoundedRectangle({{rb.left + pad, rb.top + pad, rb.left + pad + fw, rb.bottom - pad},
                                          bh * 0.10f, bh * 0.10f}, pennello);
            }
        } else if (w.iconaGlyph == L"thermometer") {
            const float swT = std::max(1.2f, d * 0.042f * s), stemW = d * 0.11f * s;
            const float topY = cy - d * 0.24f * s, bulbY = cy + d * 0.15f * s, bulbR = d * 0.105f * s;
            pennello->SetColor(haAnello ? ink : acc);
            dc->DrawRoundedRectangle({{cx - stemW * 0.5f, topY, cx + stemW * 0.5f, bulbY}, stemW * 0.5f, stemW * 0.5f}, pennello, swT);
            dc->DrawEllipse({{cx, bulbY}, bulbR, bulbR}, pennello, swT);
            pennello->SetColor(acc);
            dc->FillEllipse({{cx, bulbY}, bulbR * 0.68f, bulbR * 0.68f}, pennello);
            const float fillFrac = (haAnello ? std::clamp(w.iconaAnello, 15, 100) : 65) / 100.0f;
            const float mercTop = bulbY - (bulbY - topY - stemW * 0.4f) * fillFrac;
            dc->DrawLine({cx, bulbY}, {cx, mercTop}, pennello, std::max(1.2f, stemW * 0.48f), tratto);
        } else if (w.iconaGlyph == L"cpu") {
            const float hw = d * 0.18f * s, swC = std::max(1.2f, d * 0.042f * s), pinL = d * 0.075f * s;
            pennello->SetColor(haAnello ? ink : acc);
            dc->DrawRoundedRectangle({{cx - hw, cy - hw, cx + hw, cy + hw}, d * 0.045f * s, d * 0.045f * s}, pennello, swC);
            for (int k : {-1, 1}) {
                const float off = k * hw * 0.48f;
                dc->DrawLine({cx + off, cy - hw}, {cx + off, cy - hw - pinL}, pennello, swC, tratto);
                dc->DrawLine({cx + off, cy + hw}, {cx + off, cy + hw + pinL}, pennello, swC, tratto);
                dc->DrawLine({cx - hw, cy + off}, {cx - hw - pinL, cy + off}, pennello, swC, tratto);
                dc->DrawLine({cx + hw, cy + off}, {cx + hw + pinL, cy + off}, pennello, swC, tratto);
            }
            pennello->SetColor(acc);
            dc->FillRoundedRectangle({{cx - hw * 0.46f, cy - hw * 0.46f, cx + hw * 0.46f, cy + hw * 0.46f},
                                      d * 0.02f * s, d * 0.02f * s}, pennello);
        } else if (w.iconaGlyph == L"ring" && !haAnello) {
            const float ra = d * 0.28f, sw = std::max(1.8f, d * 0.07f);
            pennello->SetColor(scuro ? D2D1::ColorF(1, 1, 1, 0.15f * alfa) : D2D1::ColorF(0, 0, 0, 0.10f * alfa));
            dc->DrawEllipse({{cx, cy}, ra, ra}, pennello, sw);
            pennello->SetColor(acc);
            dc->DrawEllipse({{cx, cy}, ra, ra}, pennello, sw);
            dc->FillEllipse({{cx, cy}, d * 0.08f, d * 0.08f}, pennello);
        } else if (w.iconaGlyph == L"tailscale") {
            const float step = d * 0.175f * s;
            const float dotR = d * 0.058f * s;
            const D2D1_COLOR_F muted = scuro ? D2D1::ColorF(1, 1, 1, 0.22f * alfa)
                                             : D2D1::ColorF(0.14f, 0.16f, 0.22f, 0.18f * alfa);
            const D2D1_COLOR_F white = D2D1::ColorF(1, 1, 1, alfa);
            for (int row = 0; row < 3; row++) {
                for (int col = 0; col < 3; col++) {
                    const float px = cx + (col - 1) * step;
                    const float py = cy + (row - 1) * step;
                    const bool active = (row == 1) || (row == 2 && col == 1);
                    if (!active) {
                        pennello->SetColor(muted);
                        dc->FillEllipse({{px, py}, dotR, dotR}, pennello);
                        continue;
                    }
                    if (animWave) {
                        const int idx = (row == 1) ? col : 3;
                        const double phase = sec * 2.8 - idx * 0.65;
                        const float wv = 0.5f + 0.5f * (float)std::sin(phase);
                        const float glowR = dotR * (1.55f + 0.45f * wv);
                        pennello->SetColor(D2D1::ColorF(glowAcc.r, glowAcc.g, glowAcc.b, (0.14f + 0.22f * wv) * alfa));
                        dc->FillEllipse({{px, py}, glowR, glowR}, pennello);
                        const float rDot = dotR * (1.0f + 0.12f * wv);
                        const D2D1_COLOR_F crest = w.iconaGlow.valido ? lerpCol(glowAcc, white, 0.22f) : white;
                        pennello->SetColor(lerpCol(acc, crest, (w.iconaGlow.valido ? 0.50f : 0.35f) * wv));
                        dc->FillEllipse({{px, py}, rDot, rDot}, pennello);
                    } else if (animPulse) {
                        const float glowR = dotR * (1.55f + 0.35f * pulse);
                        pennello->SetColor(D2D1::ColorF(glowAcc.r, glowAcc.g, glowAcc.b, (0.12f + 0.16f * pulse) * alfa));
                        dc->FillEllipse({{px, py}, glowR, glowR}, pennello);
                        pennello->SetColor(acc);
                        dc->FillEllipse({{px, py}, dotR, dotR}, pennello);
                    } else {
                        pennello->SetColor(acc);
                        dc->FillEllipse({{px, py}, dotR, dotR}, pennello);
                    }
                }
            }
        } else {
            if (!haAnello) {
                pennello->SetColor(D2D1::ColorF(acc.r, acc.g, acc.b, 0.22f * alfa));
                dc->FillEllipse({{cx, cy}, d * 0.24f, d * 0.24f}, pennello);
            }
            pennello->SetColor(acc);
            dc->FillEllipse({{cx, cy}, d * (haAnello ? 0.12f : 0.16f), d * (haAnello ? 0.12f : 0.16f)}, pennello);
        }

        if (haTrasfGlyph) dc->SetTransform(orig);
    }

    bool renderLauncher();

    static LRESULT CALLBACK procLauncher(HWND h, UINT m, WPARAM w, LPARAM l);

    // ---- mouse ----
    // il mouse e' sull'icona App del dock?
    bool mouseSuIconaApp() const {
        POINT pt; GetCursorPos(&pt);
        float x = 0, y = 0; logicoSchermo(pt, x, y);
        const int i = iconaInPunto(x, y);
        return i >= 0 && voci[i].avvio == AVVIO_LAUNCHER;
    }
    int iconaInPunto(float x, float y) const {
        for (size_t i = 0; i < voci.size(); i++) {
            if (voci[i].uscente) continue;
            const auto& r = voci[i].rett;
            if (x >= r.left - GAP / 2 && x < r.right + GAP / 2 && y >= r.top - 4 && y <= r.bottom + PAD + 4) return (int)i;
        }
        return -1;
    }

    // "e' davanti" come la vede l'utente, non solo per Windows: il primo piano a volte e' un popup della stessa app
    // (menu, suggerimenti), il desktop o una finestra nostra, e la finestra dell'app e' comunque quella in cima
    bool appInPrimoPiano(const Voce& v, HWND& quale) {
        HWND fg = GetForegroundWindow();
        for (HWND c : {fg, fg ? GetAncestor(fg, GA_ROOTOWNER) : nullptr})
            if (c && std::find(v.finestre.begin(), v.finestre.end(), c) != v.finestre.end()) { quale = c; return !IsIconic(c); }
        // primo piano "di nessuno" (desktop, barra, FluidWin) o popup dello stesso processo dell'app:
        // conta la prima finestra vera dall'alto
        wchar_t c[64] = L""; if (fg) GetClassNameW(fg, c, 64);
        bool diNessuno = !fg || !IsWindowVisible(fg) || !wcsncmp(c, L"FluidWin.", 9) || !wcscmp(c, L"Progman") ||
                         !wcscmp(c, L"WorkerW") || !wcscmp(c, L"Shell_TrayWnd");
        DWORD pidFg = 0; if (fg) GetWindowThreadProcessId(fg, &pidFg);
        for (HWND h : v.finestre) { DWORD p = 0; GetWindowThreadProcessId(h, &p); if (pidFg && p == pidFg) diNessuno = true; }
        if (registro) { char b[160]; snprintf(b, 160, "clic dock: primo piano %ls non e' dell'app%s", c, diNessuno ? " (di nessuno)" : ""); scrivi(b); }
        if (!diNessuno) return false;
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (!IsWindowVisible(h) || IsIconic(h)) continue;
            const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
            // anche le finestre "ponte" dei popup WinUI: risultano visibili ma non si attivano e sono vuote
            if (ex & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE)) continue;
            RECT r; if (!GetWindowRect(h, &r) || r.right - r.left < 2 || r.bottom - r.top < 2) continue;
            BOOL nascosta = FALSE; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &nascosta, sizeof(nascosta));
            if (nascosta) continue;
            wchar_t k[64] = L""; GetClassNameW(h, k, 64);
            if (!wcsncmp(k, L"FluidWin.", 9) || !wcscmp(k, L"Progman") || !wcscmp(k, L"WorkerW")) continue;
            // una finestra di dialogo dell'app conta come l'app
            HWND radice = GetAncestor(h, GA_ROOTOWNER);
            for (HWND x : {h, radice})
                if (std::find(v.finestre.begin(), v.finestre.end(), x) != v.finestre.end()) { quale = x; return true; }
            if (registro) { char b[120]; snprintf(b, 120, "clic dock: in cima c'e' %ls", k); scrivi(b); }
            return false;
        }
        return false;
    }

    void clic(int i) {
        if (i < 0 || i >= (int)voci.size() || voci[i].uscente) return;
        Voce& v = voci[i];
        if (v.avvio == AVVIO_LAUNCHER) { apriLauncher(); return; }
        if (v.avvio == AVVIO_CONTROLLO) { apriCentro(P_CONTROLLO); return; }
        if (v.avvio == AVVIO_AI) { aiLetto = true; dirty = true; apriCentro(P_AI); return; }
        if (eWPlugin(v.avvio)) { apriWPlugin(idWPlugin(v.avvio)); return; }
        if (v.avvio == AVVIO_PILA) { apriPila(v); return; }
        if (v.avvio == AVVIO_CESTINO) { ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL); return; }
        if (v.finestre.empty()) {
            segnaLancio(v);   // la sua prima finestra uscira' dall'icona col genio
            apriVoce(v);
            v.rimbalzoT0 = ultimoT;   // rimbalza finche' l'app non si apre
            appDaAggiornare = true;
            return;
        }
        // app gia' in primo piano: un altro clic la riduce a icona (col genio, come col pulsante "_")
        HWND fg = nullptr;
        if (appInPrimoPiano(v, fg)) {
            if (!riduci || !riduci(fg)) PostMessageW(fg, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            return;
        }
        // altrimenti: se e' ridotta a icona la ripristina, se no la porta in primo piano
        HWND scelta = nullptr;
        for (HWND h : v.finestre) if (IsIconic(h)) { scelta = h; break; }
        // Le app avviate come amministratore (Gestione attivita', o qualsiasi app con "Esegui come amministratore"):
        // Windows non lascia a FluidWin ripristinarle con ShowWindow (errore 203, protezione UIPI) e il clic non faceva
        // niente. SwitchToThisWindow, quello di Alt+Tab e della barra di Windows, invece funziona
        if (scelta) { portaDavanti(scelta); return; }
        // la finestra piu' in alto fra quelle dell'app
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
            if (std::find(v.finestre.begin(), v.finestre.end(), h) != v.finestre.end()) { scelta = h; break; }
        if (scelta) portaDavanti(scelta);
    }

    // porta in primo piano una finestra dell'app, ripristinandola se e' ridotta a icona
    // (ripristinaAltrui: un'app bloccata non ferma il dock; il ripiego e' lo stesso delle app amministratore)
    void portaDavanti(HWND h) {
        if (IsIconic(h)) {
            if (!ripristinaAltrui(h) && IsIconic(h)) {
                SwitchToThisWindow(h, TRUE);
                if (registro) scrivi("clic dock: finestra che non risponde o di un'app amministratore, ripristinata come fa Alt+Tab");
            } else SetForegroundWindow(h);
        } else if (!SetForegroundWindow(h)) SwitchToThisWindow(h, TRUE);
    }

    // Clic sulla musica (notch o testa del dock): l'app che sta riproducendo in primo piano. Windows la indica con un
    // AppUserModelID: quello vero per le app di pacchetto e per chi lo dichiara (Firefox), altrimenti il nome dell'exe
    // ("Spotify.exe") o un nome breve ("Chrome", "MSEdge"). Si cerca in ordine: le icone del dock, poi le finestre
    // aperte; senza finestre (app chiusa nell'area di notifica) la si riapre come farebbe Windows. Dei browser si porta
    // davanti la finestra, non la scheda che suona: Windows non dice quale sia
public:
    // Win+1..9 e Win+0 (#50): con la barra di Windows nascosta Explorer li ignora (misurato: Win+1 apre Esplora file
    // con la barra visibile, niente con la barra nascosta). Li fa il dock, come la barra: l'app numero n (fissate e
    // aperte, nell'ordine del dock, senza App, pila, cestino e centro di controllo), con lo stesso effetto del clic
    bool apriNumero(int n) {
        int k = 0;
        for (size_t i = 0; i < voci.size(); i++) {
            if (voci[i].uscente || (!voci[i].avvio.empty() && voci[i].avvio[0] == L'*')) continue;
            if (++k == n) { clic((int)i); return true; }
        }
        return false;
    }

    void apriAppMusica(const std::wstring& aumidMusica) {
        if (aumidMusica.empty()) return;
        if (portaDavantiApp(aumidMusica, L"", "musica")) return;
        const std::wstring a = minuscolo(aumidMusica);
        auto corrisponde = [&](const std::wstring& aumidFin, const std::wstring& exe) { return appCorrisponde(a, aumidFin, exe); };
        // 3) nessuna finestra: icona fissata, app di pacchetto, o l'exe del processo che suona (le app che vivono
        // nell'area di notifica, come Spotify, al secondo avvio mostrano la finestra di quello gia' aperto)
        for (int i = 0; i < (int)voci.size(); i++)
            if (!voci[i].uscente && voci[i].finestre.empty() && corrisponde(voci[i].aumid, voci[i].exe)) { if (registro) scrivi("musica: clic, app fissata riaperta"); clic(i); return; }
        if (a.find(L'!') != std::wstring::npos) {
            if (registro) scrivi("musica: clic, app di pacchetto riaperta");
            ShellExecuteW(nullptr, L"open", (L"shell:AppsFolder\\" + aumidMusica).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        const std::wstring exe = exeInEsecuzione(a.size() > 4 && a.compare(a.size() - 4, 4, L".exe") == 0 ? a : a + L".exe");
        if (!exe.empty()) {
            if (registro) scrivi("musica: clic, app senza finestre riaperta dal suo exe");
            // nella cartella del suo exe e con le maiuscole vere, come apriVoce (#39: senza, partiva nella cartella di
            // lavoro di FluidWin, System32 quando parte con Windows; audit 1.5.0 B-05)
            const std::wstring vero = percorsoVero(exe), dir = cartellaDi(vero);
            ShellExecuteW(nullptr, L"open", vero.c_str(), nullptr, dir.empty() ? nullptr : dir.c_str(), SW_SHOWNORMAL);
        } else if (registro) scrivi("musica: clic, app che suona non trovata");
    }

    // Clic su una notifica (notch, banner, centro notifiche; #54): se l'app ha gia' una finestra si porta davanti
    // quella. Prima si apriva sempre shell:AppsFolder\<AUMID>, e per Chrome (notifiche di Telegram Web) era una finestra
    // nuova: UserNotificationListener non da' il contenuto di attivazione della notifica, quindi la scheda giusta non
    // la puo' aprire nessuno da fuori; davanti va la finestra dell'app, come per la musica. Senza finestre: l'AUMID,
    // come prima. true se si e' aperto qualcosa
    bool apriAppNotifica(const std::wstring& aumid, const std::wstring& nome) {
        if (portaDavantiApp(aumid, nome, "notifica")) return true;
        if (registro) { char t[300]; snprintf(t, sizeof t, "notifica: clic, nessuna finestra di %ls (%ls): app aperta dal suo AUMID", nome.c_str(), aumid.c_str()); scrivi(t); }
        return !aumid.empty() && (INT_PTR)ShellExecuteW(nullptr, L"open", (L"shell:AppsFolder\\" + aumid).c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32;
    }
private:
    // l'app con questo AppUserModelID (minuscolo) e' quella della finestra (suo AUMID o nome dell'exe)? Windows indica
    // le app con l'AUMID vero (app di pacchetto e chi lo dichiara), il nome dell'exe ("Spotify.exe") o un nome breve
    // ("Chrome", "MSEdge")
    // percorso (minuscolo) dell'exe in un AUMID a percorso: "{GUID cartella nota}\resto" con la cartella risolta, o il
    // percorso com'e'; vuoto se la cartella non si risolve
    static std::wstring percorsoDaAumid(const std::wstring& a) {
        if (a.empty() || a[0] != L'{') return a;
        const size_t c = a.find(L'}');
        if (c == std::wstring::npos) return L"";
        GUID g{};
        if (FAILED(CLSIDFromString(a.substr(0, c + 1).c_str(), &g))) return L"";
        PWSTR p = nullptr;
        if (FAILED(SHGetKnownFolderPath(g, KF_FLAG_DONT_VERIFY, nullptr, &p)) || !p) { CoTaskMemFree(p); return L""; }
        std::wstring r = minuscolo(std::wstring(p) + a.substr(c + 1));
        CoTaskMemFree(p);
        return r;
    }
    static bool appCorrisponde(const std::wstring& a, const std::wstring& aumidFin, const std::wstring& exe) {
        if (a.empty()) return false;
        if (!aumidFin.empty() && minuscolo(aumidFin) == a) return true;
        if (exe.empty()) return false;
        const size_t s = exe.find_last_of(L"\\/");
        std::wstring n = s == std::wstring::npos ? exe : exe.substr(s + 1);   // (exe gia' minuscolo)
        if (n == a) return true;
        // le app desktop senza AUMID registrato mandano notifiche col percorso dell'exe ("{GUID cartella}\...\x.exe" o
        // "c:\...\x.exe"): vale solo il percorso intero. Col solo nome del file due app diverse con lo stesso exe
        // (c:\a\client.exe e c:\b\client.exe) si scambiavano (R20261206-121700-S1)
        if (a.size() > 4 && a.compare(a.size() - 4, 4, L".exe") == 0 && a.find(L'\\') != std::wstring::npos) return percorsoDaAumid(a) == exe;
        if (n.size() > 4) n.resize(n.size() - 4);
        std::wstring aSenzaExe = a;
        if (aSenzaExe.size() > 4 && aSenzaExe.compare(aSenzaExe.size() - 4, 4, L".exe") == 0) aSenzaExe.resize(aSenzaExe.size() - 4);
        return n == aSenzaExe;
    }
    // porta davanti una finestra gia' aperta dell'app (AUMID, o nome come lo mostra il dock): prima le icone del dock con
    // finestre, poi le finestre aperte (anche di app nascoste dal dock), dalla piu' in alto. false se non ce n'e'
    bool portaDavantiApp(const std::wstring& aumid, const std::wstring& nome, const char* chi) {
        const std::wstring a = minuscolo(aumid);
        if (a.empty() && nome.empty()) return false;
        char t[160];
        // una finestra dell'icona del dock (per AUMID/exe o, se perNome, per nome dell'app), dalla piu' in alto
        auto dalDock = [&](bool perNome) {
            for (Voce& v : voci) {
                if (v.uscente || v.finestre.empty() || (v.avvio.size() && v.avvio[0] == L'*')) continue;
                if (perNome ? (nome.empty() || _wcsicmp(v.nome.c_str(), nome.c_str())) : !appCorrisponde(a, v.aumid, v.exe)) continue;
                HWND scelta = nullptr;
                for (HWND h = GetTopWindow(nullptr); h && !scelta; h = GetWindow(h, GW_HWNDNEXT))
                    if (std::find(v.finestre.begin(), v.finestre.end(), h) != v.finestre.end()) scelta = h;
                // nessuna delle sue finestre esiste ancora (chiusa appena prima del clic, l'evento non e' ancora
                // arrivato): si passa alle altre strade invece di chiamare un HWND scaduto (R20261121-140048-S8)
                if (!scelta) continue;
                if (registro) { snprintf(t, sizeof t, "%s: clic, app nel dock in primo piano%s", chi, perNome ? " (per nome)" : ""); scrivi(t); }
                portaDavanti(scelta);
                return true;
            }
            return false;
        };
        // prima le corrispondenze esatte (AUMID o exe: dock, poi tutte le finestre), il nome dell'app solo alla fine: una
        // corrispondenza per nome non passa davanti a una esatta (R20261206-121700-S1)
        if (!a.empty() && dalDock(false)) return true;
        if (a.empty()) return dalDock(true);
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || GetWindowTextLengthW(h) == 0) continue;
            BOOL nascosta = FALSE; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &nascosta, sizeof(nascosta));
            if (nascosta && !IsIconic(h)) continue;
            if (!appCorrisponde(a, aumidFinestra(h), exeProcesso(h))) continue;
            if (registro) { snprintf(t, sizeof t, "%s: clic, finestra aperta in primo piano", chi); scrivi(t); }
            portaDavanti(h);
            return true;
        }
        return dalDock(true);
    }
    // percorso completo di un processo in esecuzione con questo nome di file (minuscolo), vuoto se non c'e'. Se ci sono
    // processi con lo stesso nome in cartelle diverse non si sa quale suoni: vuoto anche allora, per non avviare un
    // programma diverso dal lettore (R20261121-140048-S2)
    static std::wstring exeInEsecuzione(const std::wstring& nome) {
        std::wstring r;
        const HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (s == INVALID_HANDLE_VALUE) return r;
        PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
        bool ambiguo = false;
        for (BOOL ok = Process32FirstW(s, &pe); ok && !ambiguo; ok = Process32NextW(s, &pe)) {
            if (minuscolo(pe.szExeFile) != nome) continue;
            // (un omonimo di cui non si legge il percorso, per esempio di un amministratore, potrebbe essere proprio il
            // lettore: anche quello rende la scelta incerta, R20261121-141020 conferma di S2)
            bool letto = false;
            if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID)) {
                std::wstring buf(32768, L'\0'); DWORD n = (DWORD)buf.size();
                if (QueryFullProcessImageNameW(p, 0, buf.data(), &n)) {
                    buf.resize(n); letto = true;
                    if (r.empty()) r = std::move(buf);
                    else if (minuscolo(buf) != minuscolo(r)) ambiguo = true;
                }
                CloseHandle(p);
            }
            if (!letto) ambiguo = true;
        }
        CloseHandle(s);
        return ambiguo ? std::wstring() : r;
    }

    // ---- anteprime delle finestre sopra le icone (anteprime.h; issue #24) ----
    // Mouse fermo 0,5 s su un'icona con finestre aperte: le anteprime si aprono; spostandosi su un'altra icona con
    // finestre passano a quella (0,15 s); uscendo da icona e anteprime si chiudono dopo 0,3 s. Niente anteprime con un
    // tasto premuto, un menu aperto, il launcher o il centro di controllo aperti. Il controllo gira solo mentre serve
    anteprime::Anteprime ant;
    bool anteprimeAccese = true, antTimer = false;
    int antCandidata = -1;
    double antSopraT = 0, antFuoriT = -1;

    // finestre di un'icona dalla piu' in alto (come l'elenco del menu)
    std::vector<HWND> finestreInOrdine(const Voce& v) const {
        std::vector<HWND> r;
        for (HWND h = GetTopWindow(nullptr); h && r.size() < v.finestre.size(); h = GetWindow(h, GW_HWNDNEXT))
            if (std::find(v.finestre.begin(), v.finestre.end(), h) != v.finestre.end()) r.push_back(h);
        return r;
    }

    bool anteprimaPropriaASchermoIntero(int i) const {
        if (i < 0 || i >= (int)voci.size()) return false;
        const HWND fg = GetForegroundWindow();
        if (!fg) return false;
        const auto& finestre = voci[i].finestre;
        for (HWND h : {GetAncestor(fg, GA_ROOT), GetAncestor(fg, GA_ROOTOWNER)}) {
            if (!h || std::find(finestre.begin(), finestre.end(), h) == finestre.end() || !IsWindowVisible(h) || IsIconic(h)) continue;
            if (IsZoomed(h)) return true;
            RECT r{};
            MONITORINFO mi{}; mi.cbSize = sizeof(mi);
            if (!GetWindowRect(h, &r) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONULL), &mi)) continue;
            const RECT& m = mi.rcMonitor;
            if (r.left <= m.left + 2 && r.top <= m.top + 2 && r.right >= m.right - 2 && r.bottom >= m.bottom - 2) return true;
        }
        return false;
    }

    void apriAnteprime(int i) {
        if (i < 0 || i >= (int)voci.size() || anteprimaPropriaASchermoIntero(i)) return;
        const Voce& v = voci[i];
        if (!ant.scegli) {
            ant.scegli = [this](HWND h) { if (IsWindow(h)) portaDavanti(h); };
            ant.chiudiFinestra = [this](HWND h) {
                if (!IsWindow(h)) return;
                if (preparaChiusura) preparaChiusura(h);   // (foto per l'animazione di chiusura, come "Chiudi" del menu)
                PostMessageW(h, WM_SYSCOMMAND, SC_CLOSE, 0);
            };
        }
        // Le schede escono da dietro l'icona a riposo (senza la lente: v.rett e' quella ingrandita sotto il mouse, piu'
        // alta, e il quadratino partiva sopra l'icona invece che da dietro), sotto la finestra delle icone; stanno
        // sopra il piu' alto dei due bordi, cosi' non coprono l'icona ingrandita
        const auto pos = posizioniRiposo();
        if ((size_t)i >= pos.size()) return;
        const RECT ic = aSchermo({pos[i], yBaseRiposo() - S, pos[i] + S, yBaseRiposo()});
        // bordo interno: il piu' interno fra l'icona a riposo e quella ingrandita (una y, o ai lati una x)
        const D2D1_POINT_2F pc = fis(pos[i], std::min(yBaseRiposo() - S, v.rett.top));
        const POINT o = origine();
        const LONG cima = verticale() ? o.x + std::lround(pc.x) : o.y + std::lround(pc.y);
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(MonitorFromPoint({(ic.left + ic.right) / 2, (ic.top + ic.bottom) / 2}, MONITOR_DEFAULTTONEAREST), &mi)) return;
        ant.apri(finestreInOrdine(v), ic, cima, mi.rcWork, i, icone, lato);
        antFuoriT = -1;
        if (registro) { char b[64]; snprintf(b, 64, "dock: anteprime di %zu finestre", v.finestre.size()); scrivi(b); }
    }

    void controllaAnteprime() {
        if (presaDock) return;
        const double ora = adesso();
        const bool libero = premuta < 0 && !trascinando && menu::aperti == 0 && !lAperto && nessunaScheda() && attivo;
        const int s = (mouseDentro && mouseSulDock && libero) ? sopra : -1;
        const bool conFinestre = s >= 0 && s < (int)voci.size() && !voci[s].uscente && !voci[s].finestre.empty() && !anteprimaPropriaASchermoIntero(s) &&
                                 voci[s].avvio != AVVIO_LAUNCHER && voci[s].avvio != AVVIO_CONTROLLO && voci[s].avvio != AVVIO_AI && !eWPlugin(voci[s].avvio);
        if (s != antCandidata) { antCandidata = s; antSopraT = ora; }
        if (ant.aperta()) {
            ant.riconcilia();   // (via le schede delle finestre chiuse, anche con il mouse sopra)
            if (!ant.aperta()) return;
            if (!libero || anteprimaPropriaASchermoIntero(ant.icona())) { ant.chiudi(); return; }
            if (ant.mouseSopra() || s == ant.icona()) { antFuoriT = -1; return; }
            if (conFinestre && ora - antSopraT > 0.15) { apriAnteprime(s); return; }   // un'altra icona: passa a quella
            if (antFuoriT < 0) antFuoriT = ora;
            else if (ora - antFuoriT > 0.3) { ant.chiudi(); antFuoriT = -1; }
            return;
        }
        if (anteprimeAccese && conFinestre && ora - antSopraT >= 0.5) { apriAnteprime(s); return; }
        if (!mouseDentro) { KillTimer(icone, TIMER_ANTEPRIME); antTimer = false; }   // (mouse via e niente aperto: basta controlli)
    }

    // ---- "Mostra il desktop" (issue #24: "non trovo come ridurre tutte le finestre") ----
    // Le finestre delle app del dock visibili e non ridotte, dalla piu' in alto: si riducono in quest'ordine come con
    // il clic sull'icona dell'app in primo piano (riduci: copia preparata, poi il genio), una ogni 45 ms perche' si veda una
    // cascata e non dieci animazioni insieme. desktopRidotte le ricorda per "Ripristina le finestre", che le riapre
    // dall'ultima (la piu' in fondo) alla prima, cosi' quella che era davanti torna davanti. Comandi postati: un'app
    // bloccata non ferma il dock. Le finestre di app elevate non si riducono (UIPI), come con il dock in generale
    std::vector<HWND> desktopRidotte, desktopCoda;
    bool desktopRiduce = true;

    std::vector<HWND> finestreDelDock() const {
        std::vector<HWND> tutte;
        for (const auto& v : voci) if (!v.uscente) tutte.insert(tutte.end(), v.finestre.begin(), v.finestre.end());
        // anche quelle delle app nascoste dal dock: l'icona non c'e', ma le finestre sono sullo schermo (R20261120-022133-S2)
        tutte.insert(tutte.end(), finestreNascoste.begin(), finestreNascoste.end());
        std::vector<HWND> r;   // in ordine di z, dalla piu' in alto
        for (HWND h = GetTopWindow(nullptr); h && r.size() < 200; h = GetWindow(h, GW_HWNDNEXT))
            if (std::find(tutte.begin(), tutte.end(), h) != tutte.end() && IsWindowVisible(h) && !IsIconic(h)) r.push_back(h);
        return r;
    }
    bool desktopRipristinabile() const {
        for (HWND h : desktopRidotte) if (IsWindow(h) && IsIconic(h)) return true;
        return false;
    }
    void mostraDesktop() {
        // le ridotte da un "Mostra il desktop" di prima e ancora ridotte restano nell'elenco da ripristinare (prima un
        // secondo comando le perdeva, R20261121-001416-S9)
        std::vector<HWND> nuove = finestreDelDock();
        if (nuove.empty()) return;
        std::vector<HWND> tenute;
        for (HWND h : desktopRidotte) if (IsWindow(h) && IsIconic(h) && std::find(nuove.begin(), nuove.end(), h) == nuove.end()) tenute.push_back(h);
        desktopRidotte = std::move(tenute);
        desktopRidotte.insert(desktopRidotte.end(), nuove.begin(), nuove.end());
        desktopCoda = std::move(nuove); desktopRiduce = true;
        SetTimer(icone, TIMER_DESKTOP, 45, nullptr);
        passoDesktop();   // (la prima subito)
        if (registro) { char b[64]; snprintf(b, 64, "dock: mostra il desktop, %zu finestre", desktopRidotte.size()); scrivi(b); }
    }
    void ripristinaDesktop() {
        desktopCoda.assign(desktopRidotte.rbegin(), desktopRidotte.rend());
        desktopRidotte.clear();
        desktopRiduce = false;
        if (registro) { char b[64]; snprintf(b, 64, "dock: ripristina le finestre, %zu", desktopCoda.size()); scrivi(b); }
        SetTimer(icone, TIMER_DESKTOP, 45, nullptr);
        passoDesktop();
    }
    void passoDesktop() {
        while (!desktopCoda.empty()) {
            const HWND h = desktopCoda.front();
            desktopCoda.erase(desktopCoda.begin());
            // (chiuse o gia' nello stato giusto nel frattempo: si passa alla prossima senza aspettare)
            if (!IsWindow(h) || (desktopRiduce ? IsIconic(h) : !IsIconic(h))) continue;
            // riduzione: con la copia preparata come per il clic sull'icona (riduci = riduciDalDock), altrimenti
            // SC_MINIMIZE postato arrivava senza niente di pronto e la riduzione era quella nativa, senza genio
            // (R20261119-205727-S3); se la copia non si puo' fare (genio spento, pausa), il comando normale
            if (!desktopRiduce) PostMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0);
            else if (!riduci || !riduci(h)) PostMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            break;
        }
        if (desktopCoda.empty()) KillTimer(icone, TIMER_DESKTOP);
    }

    void menu(int i, POINT pt) {
        ant.chiudi();   // (il menu prende il posto delle anteprime)
        // Spazio vuoto del dock, launcher e centro di controllo: le impostazioni di FluidWin. Prima il tasto destro li'
        // non faceva niente, e le impostazioni si aprivano solo dal centro di controllo, dalla ricerca o dall'icona
        // nell'area di notifica (nascosta con la barra di Windows): difficili da trovare
        const bool suApp = i >= 0 && i < (int)voci.size() && voci[i].avvio != AVVIO_LAUNCHER && voci[i].avvio != AVVIO_CONTROLLO;
        if (!suApp) {
            if (i >= 0 && i < (int)voci.size() && voci[i].uscente) return;
            SetForegroundWindow(icone);
            // "Mostra il desktop" con finestre da ridurre; "Ripristina le finestre" se quelle ridotte cosi' sono ancora
            // ridotte e non ce ne sono altre aperte (issue #24)
            std::vector<menu::Voce> vv = {menu::titolo(L"FluidWin")};
            // (tutte e due quando servono: una finestra rimasta aperta, per esempio elevata, toglieva il ripristino delle
            // altre, R20261121-001416-S9)
            const bool aperte = !finestreDelDock().empty();
            if (desktopRipristinabile()) vv.push_back(menu::voce(testi::t(L"Ripristina le finestre", L"Restore windows"), 3));
            if (aperte) vv.push_back(menu::voce(testi::t(L"Mostra il desktop", L"Show desktop"), 2));
            // app nascoste dal dock (PR #20): un sottomenu per rimetterle, una per una o tutte
            HMENU sub = nullptr;
            if (!appNascoste.empty()) {
                sub = CreatePopupMenu();
                for (size_t k = 0; k < appNascoste.size(); k++) {
                    std::wstring et;
                    for (wchar_t c : appNascoste[k].nome) { if (c == L'&') et += L"&&"; et += c; }
                    AppendMenuW(sub, MF_STRING, 1000 + (UINT)k, et.c_str());
                }
                if (appNascoste.size() > 1) {
                    AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(sub, MF_STRING, 999, testi::t(L"Mostra tutte", L"Show all"));
                }
                menu::Voce vn = menu::voce(testi::t(L"App nascoste", L"Hidden apps"), 0);
                vn.sotto = sub;
                vv.push_back(vn);
            }
            if (vv.size() > 1) vv.push_back(menu::separatore());
            vv.push_back(menu::voce(testi::t(L"Impostazioni di FluidWin…", L"FluidWin settings…"), 1));
            // (con la barra di Windows nascosta l'icona nell'area di notifica non si vede: qui l'uscita si trova, #16)
            if (esci) vv.push_back(menu::voce(testi::t(L"Esci da FluidWin", L"Quit FluidWin"), 4));
            const int s = (int)menu::mostra(vv, puntoMenu(pt), icone, lato == 0);
            if (sub) DestroyMenu(sub);
            if (s == 1 && impostazioni) impostazioni(nullptr);
            else if (s == 4 && esci) esci();
            else if (s == 2) mostraDesktop();
            else if (s == 3) ripristinaDesktop();
            else if (s == 999) mostraAppNascosta(L"");
            else if (s >= 1000 && s - 1000 < (int)appNascoste.size()) mostraAppNascosta(appNascoste[s - 1000].chiave);
            return;
        }
        if (voci[i].uscente) return;
        // copia: mentre il menu e' aperto (ha un suo ciclo dei messaggi) l'elenco delle app puo' essere rifatto da
        // capo, e un riferimento a voci[i] resterebbe a puntare a memoria liberata
        const Voce v = voci[i];
        if (v.avvio == AVVIO_AI) {
            const auto avviabili = ai::elencoAvviabili();
            const ai::Avviabile* cli = ai::primoTerminale(avviabili);
            std::vector<menu::Voce> vv = {
                menu::titolo(testi::t(L"Monitor AI", L"AI Monitor")),
                menu::voce(testi::t(L"Apri Monitor AI", L"Open AI Monitor"), 1),
            };
            auto nc = menu::voce(testi::t(L"Nuova chat", L"New chat"), 7);
            nc.disattivata = (cli == nullptr);
            vv.push_back(nc);
            const bool haCompletati = std::any_of(aiStato.agenti.begin(), aiStato.agenti.end(), [](const ai::Agente& a) {
                return a.stato == ai::Stato::Completato || a.stato == ai::Stato::Errore;
            });
            auto pc = menu::voce(testi::t(L"Pulisci completati", L"Clear completed"), 2);
            pc.disattivata = !haCompletati;
            vv.push_back(pc);
            vv.push_back(menu::separatore());
            auto ha = menu::voce(testi::t(L"Hook Antigravity CLI", L"Antigravity CLI hooks"), 3);
            ha.spuntata = ai::hookAntigravityInstallati();
            vv.push_back(ha);
            auto hc = menu::voce(testi::t(L"Hook Claude Code", L"Claude Code hooks"), 4);
            hc.spuntata = ai::hookClaudeInstallati();
            vv.push_back(hc);
            vv.push_back(menu::separatore());
            auto av = menu::voce(testi::t(L"Avvisi nel notch", L"Notch alerts"), 6);
            av.spuntata = aiAvvisi;
            vv.push_back(av);
            vv.push_back(menu::separatore());
            vv.push_back(menu::voce(testi::t(L"Apri cartella hook", L"Open hooks folder"), 5));
            SetForegroundWindow(icone);
            const int s = (int)menu::mostra(vv, puntoMenu(pt), icone, lato == 0);
            if (s == 1) { aiLetto = true; dirty = true; apriCentro(P_AI); }
            else if (s == 7 && cli) ai::avviaNuovaChat(*cli, ai::cartellaPredefinita(aiStato));
            else if (s == 2) {
                aiMon.pulisciCompletati();
                sincronizzaAI();
            }
            else if (s == 3) ai::installaHookAntigravity(!ai::hookAntigravityInstallati());
            else if (s == 4) ai::installaHookClaude(!ai::hookClaudeInstallati());
            else if (s == 5) {
                const std::wstring dir = ai::cartellaHook();
                if (!dir.empty()) {
                    ai::dettagli::creaCartelle(dir);
                    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            }
            else if (s == 6) impostaAIAvvisi(!aiAvvisi);
            return;
        }
        if (eWPlugin(v.avvio)) {
            const std::wstring id = idWPlugin(v.avvio);
            const std::wstring nome = v.nome;
            std::vector<menu::Voce> vv = {
                menu::titolo(nome),
                menu::voce(testi::t(L"Apri ", L"Open ") + nome, 1),
                menu::voce(testi::t(L"Nascondi widget", L"Hide widget"), 2),
                menu::separatore(),
                menu::voce(testi::t(L"Apri cartella widget", L"Open widgets folder"), 3),
            };
            SetForegroundWindow(icone);
            const int s = (int)menu::mostra(vv, puntoMenu(pt), icone, lato == 0);
            if (s == 1) {
                    if (!(pannelloTipo == P_WPLUGIN && !pChiusura && wplugIdAperto == id)) apriWPlugin(id);
            }
            else if (s == 2) impostaWPlugin(id, false);
            else if (s == 3) wplugin::apriCartellaWidget();
            return;
        }
        if (v.avvio == AVVIO_CESTINO || v.avvio == AVVIO_PILA) {   // cestino e pila: menu loro
            const bool c = v.avvio == AVVIO_CESTINO;
            std::vector<menu::Voce> vv = {menu::titolo(v.nome), menu::voce(c ? testi::t(L"Apri", L"Open") : testi::t(L"Apri la cartella", L"Open folder"), 1)};
            if (c) {
                SHQUERYRBINFO q{}; q.cbSize = sizeof(q);
                const bool pieno = SUCCEEDED(SHQueryRecycleBinW(nullptr, &q)) && q.i64NumItems > 0;
                auto x = menu::voce(testi::t(L"Svuota il cestino…", L"Empty Recycle Bin…"), 2);
                x.disattivata = !pieno;
                vv.push_back(menu::separatore()); vv.push_back(x);
            }
            vv.push_back(menu::separatore());
            vv.push_back(menu::voce(testi::t(L"Nascondi dal dock", L"Hide from dock"), 3));
            SetForegroundWindow(icone);
            const int s = (int)menu::mostra(vv, puntoMenu(pt), icone, lato == 0);
            if (s == 1) ShellExecuteW(nullptr, L"open", c ? L"shell:RecycleBinFolder" : cartellaDownload().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (s == 2) { SHEmptyRecycleBinW(icone, nullptr, 0); dirty = true; }   // (chiede conferma Windows)
            if (s == 3) nascondiApp(L"", v.avvio, v.nome);
            return;
        }
        // eseguibile vero sul disco (non quelli protetti delle app dello Store ne' ApplicationFrameHost)
        const bool appFrame = v.exe.find(L"applicationframehost") != std::wstring::npos;
        const bool exeVero = !v.exe.empty() && !appFrame && v.exe.find(L"\\windowsapps\\") == std::wstring::npos &&
                             GetFileAttributesW(v.exe.c_str()) != INVALID_FILE_ATTRIBUTES;
        const bool store = v.avvio.rfind(L"shell:", 0) == 0;
        const bool collegamento = v.fissata && v.avvio.size() > 4 && minuscolo(v.avvio.substr(v.avvio.size() - 4)) == L".lnk";
        std::vector<menu::Voce> voci = {menu::titolo(v.nome)};
        // con piu' finestre, le finestre per titolo (dalla piu' recente; spuntata quella in primo piano): una si sceglie
        // e viene davanti. Il clic sull'icona porta solo quella piu' in alto
        std::vector<HWND> elenco;
        if (v.finestre.size() > 1) {
            for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
                if (std::find(v.finestre.begin(), v.finestre.end(), h) != v.finestre.end()) elenco.push_back(h);
            const HWND fg = GetForegroundWindow();
            for (size_t k = 0; k < elenco.size(); k++) {
                wchar_t t[256] = L""; GetWindowTextW(elenco[k], t, 256);
                std::wstring s = t[0] ? t : v.nome;
                if (s.size() > 60) s = s.substr(0, 59) + L"…";
                auto x = menu::voce(s, 100 + (UINT)k);
                x.spuntata = elenco[k] == fg;
                voci.push_back(x);
            }
            voci.push_back(menu::separatore());
        }
        // Comandi dell'app (jump list), come nel tasto destro della barra di Windows: le sue categorie ("Recenti" di
        // Steam...) e poi i suoi compiti ("Nuova finestra in incognito"...). Issue #24: prima mancavano. Il file si
        // trova con l'AppUserModelID (collegamento fissato, pacchetto, finestre aperte) o, se l'app non lo espone, con
        // l'eseguibile; vedi jumplist.h. Gli id dei comandi partono da 1000
        std::vector<const jumplist::Comando*> comandi;
        jumplist::Elenco jl;   // (copia: i pixel delle icone che il menu usa restano validi fino alla fine di menu)
        {
            Cronometro cr(this, "comandi dell'app (jump list)");
            std::vector<std::wstring> ids = {v.aumid};
            if (v.pacchetto.size() > 17) ids.push_back(v.pacchetto.substr(17));   // dopo "shell:AppsFolder\"
            for (HWND h : v.finestre) if (IsWindow(h)) ids.push_back(aumidFinestra(h));
            std::vector<std::wstring> altri;
            for (const auto& x : this->voci) {
                if (x.uscente || chiave(x) == chiave(v)) continue;
                altri.push_back(x.aumid);
                if (x.pacchetto.size() > 17) altri.push_back(x.pacchetto.substr(17));
            }
            const char* come = "";
            jl = jumpList.per(ids, v.exe, altri, &come);   // (copia gia' pronta dal thread: niente file letti qui)
            jumpList.richiedi();                            // (e il thread ricontrolla, per la prossima volta)
            for (const auto& c : jl.categorie) {
                const size_t prima = voci.size();
                // (categoria senza nome, per esempio scartato perche' in rete: niente intestazione vuota, le voci restano;
                // R20261119-141543-S1)
                if (c.compiti || !c.nome.empty()) voci.push_back(menu::titolo(c.compiti ? testi::t(L"Attività", L"Tasks") : c.nome));
                else if (voci.size() > 1 && !voci.back().separatore) voci.push_back(menu::separatore());
                size_t n = 0;
                for (const auto& x : c.voci) {
                    if (x.separatore) { if (!voci.back().separatore && !voci.back().titolo) voci.push_back(menu::separatore()); continue; }
                    if (!c.compiti && ++n > 10) break;   // (le categorie come "Recenti" possono essere lunghe: come Windows, 10)
                    std::wstring t = x.titolo;
                    if (t.size() > 60) t = t.substr(0, 59) + L"…";
                    auto mv = menu::voce(t, 1000 + (UINT)comandi.size());
                    if (!x.pixel.empty()) { mv.pixel = x.pixel.data(); mv.latoPixel = jumplist::LATO_ICONA; }
                    comandi.push_back(&x);
                    voci.push_back(mv);
                }
                while (voci.size() > prima && (voci.back().separatore || voci.back().titolo)) voci.pop_back();   // categoria vuota o separatore in fondo
            }
            if (!comandi.empty()) voci.push_back(menu::separatore());
            if (registro) { char b[120]; snprintf(b, 120, "dock: %zu comandi dell'app nel menu (trovati con %s)", comandi.size(), comandi.empty() ? "niente" : come); scrivi(b); }
        }
        voci.push_back(menu::voce(testi::t(L"Apri nuova finestra", L"Open new window"), 1));
        if (!store || exeVero) voci.push_back(menu::voce(testi::t(L"Esegui come amministratore", L"Run as administrator"), 3));
        if (exeVero) voci.push_back(menu::voce(testi::t(L"Apri percorso file", L"Open file location"), 4));
        if (collegamento) { voci.push_back(menu::separatore()); voci.push_back(menu::voce(testi::t(L"Rimuovi dal dock", L"Remove from dock"), 5)); }
        else if (!v.fissata) {
            voci.push_back(menu::separatore());
            voci.push_back(menu::voce(testi::t(L"Aggiungi al dock", L"Add to dock"), 6));
            voci.push_back(menu::voce(testi::t(L"Nascondi dal dock", L"Hide from dock"), 7));
        } else if (store) {
            voci.push_back(menu::separatore());
            voci.push_back(menu::voce(testi::t(L"Nascondi dal dock", L"Hide from dock"), 7));
        }
        if (!v.finestre.empty()) {
            voci.push_back(menu::separatore());
            voci.push_back(menu::voce(v.finestre.size() > 1 ? testi::t(L"Chiudi tutte le finestre", L"Close all windows") : testi::t(L"Chiudi", L"Close"), 2));
        }
        SetForegroundWindow(icone);   // cosi' la tastiera (Esc, frecce) arriva al menu
        // processo di ogni finestra prima del menu: mentre il menu e' aperto una finestra puo' chiudersi e il suo HWND
        // passare a un'altra app, che "Chiudi" non deve toccare (R20261121-001416-S7)
        std::vector<DWORD> pidPrima;
        for (HWND h : v.finestre) { DWORD p = 0; GetWindowThreadProcessId(h, &p); pidPrima.push_back(p); }
        auto stessa = [&](size_t k) { DWORD p = 0; return IsWindow(v.finestre[k]) && GetWindowThreadProcessId(v.finestre[k], &p) && p == pidPrima[k]; };
        // sopra il dock, centrato sull'icona (il punto e' quello del clic)
        const int s = (int)menu::mostra(voci, puntoMenu(pt), icone, lato == 0);
        if (s >= 1000 && s - 1000 < (int)comandi.size()) {
            // come dalla barra di Windows; la finestra che ne nasce e' un lancio dell'app (rimbalzo, animazione d'apertura)
            segnaLancio(v);
            const bool ok = jumplist::avvia(*comandi[s - 1000]);
            if (registro) { char b[80]; snprintf(b, 80, "dock: comando dell'app %d avviato: %d", s - 1000, (int)ok); scrivi(b); }
            return;
        }
        if (s == 1) {
            // (stessa scelta del clic normale: collegamento Store vecchio -> il pacchetto, R20261121-001416-S15)
            segnaLancio(v); apriVoce(v);
            for (auto& x : this->voci) if (!x.uscente && chiave(x) == chiave(v)) x.rimbalzoT0 = ultimoT;   // la voce di adesso
            dirty = true;
        }
        else if (s == 2) {
            // come "Chiudi finestra" della barra di Windows: il comando di sistema (lo stesso del menu della finestra e di
            // Alt+F4), non WM_CLOSE diretto, che alcune app trattano diversamente
            for (size_t k = 0; k < v.finestre.size(); k++) {
                const HWND h = v.finestre[k];
                if (!stessa(k)) continue;
                wchar_t c[64] = L""; GetClassNameW(h, c, 64);
                if (registro) { char b[200]; snprintf(b, sizeof(b), "chiudi dal dock: %p (%ls)%s", (void*)h, c, IsIconic(h) ? " ridotta" : ""); registro(b); }
                if (preparaChiusura) preparaChiusura(h);   // la foto per l'animazione di chiusura (come Alt+F4)
                PostMessageW(h, WM_SYSCOMMAND, SC_CLOSE, 0);
            }
        }
        else if (s == 3) ShellExecuteW(nullptr, L"runas", (collegamento || !exeVero ? v.avvio : v.exe).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        else if (s == 4) ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + v.exe + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        else if (s == 5) { DeleteFileW(v.avvio.c_str()); appDaAggiornare = true; dirty = true; }   // come "Rimuovi dalla barra"
        else if (s == 6) aggiungiAlDock(v.nome, exeVero ? v.exe : L"", v.aumid, v.avvio);
        else if (s == 7) nascondiApp(v.exe, v.aumid, v.nome);
        else if (s >= 100 && s - 100 < (int)elenco.size() && IsWindow(elenco[s - 100])) {
            const auto it = std::find(v.finestre.begin(), v.finestre.end(), elenco[s - 100]);
            if (it == v.finestre.end() || stessa((size_t)(it - v.finestre.begin()))) portaDavanti(elenco[s - 100]);
        }
    }

    static LRESULT CALLBACK procVetro(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_PAINT) {
            PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps);
            if (!(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP))
                FillRect(d, &ps.rcPaint, (HBRUSH)GetStockObject(BLACK_BRUSH));
            EndPaint(h, &ps); return 0;
        }
        if (m == WM_NCCALCSIZE && w) return 0;
        if (m == WM_NCHITTEST) return HTTRANSPARENT;
        if (m == WM_CLOSE) return 0;   // (Alt+F4 o un programma che chiede di chiudere: le finestre del dock restano)
        return DefWindowProcW(h, m, w, l);
    }

    static LRESULT CALLBACK procIcone(HWND h, UINT m, WPARAM w, LPARAM l) {
        Motore* d = gIstanza();
        if (!d) return DefWindowProcW(h, m, w, l);
        switch (m) {
            case WM_POWERBROADCAST:
                if (w == PBT_POWERSETTINGCHANGE && l) {
                    const auto* avviso = reinterpret_cast<const POWERBROADCAST_SETTING*>(l);
                    if (avviso->PowerSetting == guidRisparmio && avviso->DataLength == sizeof(DWORD)) {
                        DWORD stato;
                        memcpy(&stato,avviso->Data,sizeof(stato));
                        d->statoRisparmio = stato != 0;
                        if (d->pannelloTipo == P_CONTROLLO) d->pDirty = true;
                    }
                }
                return TRUE;
            case WM_MOUSEMOVE: {
                if (d->presaDock) { d->aggiornaPresa(); return 0; }
                d->diagMosse++;
                if (!d->mouseDentro) { TRACKMOUSEEVENT tm{sizeof(tm), TME_LEAVE, h, 0}; TrackMouseEvent(&tm); }
                // movimenti finti (stessa posizione, per esempio dopo un cambio di regione): niente da ridisegnare
                float lx = 0, ly = 0; d->logico((float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l), lx, ly);   // (coordinate "come in basso": vedi base)
                if (d->mouseDentro && d->mouseX == lx && d->mouseY == ly) return 0;
                d->mouseDentro = true;
                d->mouseX = lx; d->mouseY = ly;
                // l'ora in fondo al dock e' parte del dock: l'ingrandimento resta attivo anche li'
                d->mouseSulDock = true;
                const bool prima = d->oraSopra;
                d->oraSopra = d->sullOra(d->mouseX, d->mouseY) && d->oraInPunto(d->mouseX, d->mouseY);
                // mouse arrivato sull'ora: le notifiche si cominciano a leggere, cosi' al clic sono quasi pronte
                if (d->oraSopra && !prima && GetTickCount64() - d->chiestaN > 3000) d->chiediNotifiche();
                // anteprime delle finestre: il controllo gira mentre il mouse e' sul dock (vedi controllaAnteprime)
                if (d->anteprimeAccese && !d->antTimer) { SetTimer(h, TIMER_ANTEPRIME, 80, nullptr); d->antTimer = true; }
                // riordino (#23): icona premuta e mouse spostato di 8 px -> la si trascina
                if (!d->trascinando && d->premuta >= 0 && (w & MK_LBUTTON) && std::abs(d->mouseX - d->premutaX) > 8 * d->dpi &&
                    d->trascinabile(d->premuta))
                    d->iniziaTrascina();
                if (d->trascinando) d->passoTrascina();
                d->dirty = true;
                return 0;
            }
            case WM_CANCELMODE:
            case WM_CAPTURECHANGED:
                if (d->presaDock) d->terminaPresa(false);
                if (d->trascinando && (HWND)l != h) d->fineTrascina();
                return 0;
            case WM_MOUSELEAVE:
                if (d->trascinando || d->presaDock) return 0;
                d->mouseDentro = false; d->mouseSulDock = false; d->sopra = -1; d->premuta = -1;
                d->oraSopra = false; d->oraPremuta = false; d->tastoPremuto = -1; d->dirty = true;
                return 0;
            case WM_LBUTTONDOWN: {
                float x = 0, y = 0; d->logico((float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l), x, y);
                const int icona = d->iconaInPunto(x, y);
                if (!d->presaDock && !d->trascinando && !d->spostamento && (GetKeyState(VK_MENU) & 0x8000) &&
                    (icona >= 0 || d->inTesta(x, y) || d->sullOra(x, y) ||
                     dentro(d->superficiePresa, GET_X_LPARAM(l), GET_Y_LPARAM(l)))) {
                    GetCursorPos(&d->puntoPresa);
                    d->origineIniziale = d->origine();
                    d->latoPresa = d->latoPrevisto = d->lato;
                    d->presaDalCentro = x - d->W * .5f; d->presaY = y;
                    d->anticipoPresa = std::clamp((d->superficiePresa.right-d->superficiePresa.left)*.30f, 120*d->dpi, 240*d->dpi);
                    d->premuta = d->tastoPremuto = -1; d->oraPremuta = false;
                    d->presaDa = adesso(); d->presaDock = true;
                    SetCapture(h);
                    d->ant.chiudi(); d->dirty = true;
                    return 0;
                }
                if (d->inTesta(x, y)) { d->tastoPremuto = d->tastoTestaIn(x, y); if (d->tastoPremuto < 0) d->tastoPremuto = -2; d->ant.chiudi(); d->dirty = true; return 0; }   // musica e timer
                if (d->sullOra(x, y)) d->oraPremuta = d->oraInPunto(x, y);
                else {
                    d->premuta = icona;
                    // (cattura: il trascinamento segue il mouse anche se esce un poco dal dock)
                    if (d->premuta >= 0) { d->premutaX = x; SetCapture(h); }
                }
                d->ant.chiudi();   // (clic su un'icona: le anteprime se ne vanno)
                d->dirty = true; return 0;
            }
            case WM_LBUTTONUP: {
                if (d->presaDock) { d->terminaPresa(true); return 0; }
                float x = 0, y = 0; d->logico((float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l), x, y);
                if (d->trascinando) { d->fineTrascina(); d->oraPremuta = false; return 0; }   // (posata: niente clic)
                if (GetCapture() == h) ReleaseCapture();
                if (d->tastoPremuto != -1) {   // testa: il tasto premuto, se il mouse e' ancora sopra
                    const int b = d->tastoPremuto;
                    d->tastoPremuto = -1;
                    if (b >= 0 && d->tastoTestaIn(x, y) == b) d->premiTastoTesta(b);
                    // sulla musica ma fuori dai tasti (copertina, titolo): l'app che sta riproducendo
                    else if (b == -2 && d->testaMusica && dentro(d->rettMus, x, y) && d->tastoTestaIn(x, y) < 0) d->apriAppMusica(d->notch.musicaOra().aumid);
                    d->premuta = -1; d->oraPremuta = false; d->dirty = true;
                    return 0;
                }
                if (d->oraPremuta) {
                    if (d->oraInPunto(x, y)) d->apriCentro(P_NOTIFICHE);
                } else {
                    const int i = d->iconaInPunto(x, y);
                    if (i >= 0 && i == d->premuta) d->clic(i);
                }
                d->premuta = -1; d->oraPremuta = false; d->dirty = true;
                return 0;
            }
            case WM_MOUSEWHEEL: {   // rotella sul volume: +-2% per scatto
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &pt);
                // (sull'icona del centro di controllo, come prima sulla pillola dell'isola)
                float x = 0, y = 0; d->logico((float)pt.x, (float)pt.y, x, y);
                const int iv = d->iconaInPunto(x, y);
                if (iv >= 0 && d->voci[iv].avvio == AVVIO_CONTROLLO) d->cambiaVolume(GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA * 0.02f);
                return 0;
            }
            case WM_TIMER:
                if (w == TIMER_BORDO) { d->controllaBordo(); return 0; }
                if (w == TIMER_DOPO) { d->suTimerDopo(); return 0; }
                if (w == TIMER_DESKTOP) { d->passoDesktop(); return 0; }
                if (w == TIMER_ANTEPRIME) { d->controllaAnteprime(); return 0; }
                if (w == TIMER_TESTA) { if (d->yNascosto < 1) d->dirty = true; return 0; }   // (dock giu': niente da ridisegnare)
                if (w == TIMER_INVIO) {
                    KillTimer(h, TIMER_INVIO);
                    // solo se il fuoco e' davvero sulla barra di Windows: l'Invio non deve finire in un'altra app
                    wchar_t c[64] = L""; GetClassNameW(GetForegroundWindow(), c, 64);
                    if (!wcscmp(c, L"Shell_TrayWnd")) {
                        INPUT in[2]{}; in[0].type = in[1].type = INPUT_KEYBOARD;
                        in[0].ki.wVk = in[1].ki.wVk = VK_RETURN; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
                        SendInput(2, in, sizeof(INPUT));
                    }
                }
                return 0;
            case WM_RBUTTONUP: {
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                float x = 0, y = 0; d->logico((float)pt.x, (float)pt.y, x, y);
                if (d->sullOra(x, y)) return 0;
                const int i = d->iconaInPunto(x, y);
                ClientToScreen(h, &pt); d->menu(i, pt); return 0;
            }
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_CLOSE: return 0;   // (le finestre del dock restano)
            case WM_ICONA_PRONTA: d->raccogliIcone(); return 0;
            case WM_NOTIFICHE_LETTE: d->notificheLette(); return 0;
            case WM_AI_AGGIORNATO: d->sincronizzaAI(); return 0;
                case WM_WPLUGIN_AGGIORNATO: d->sincronizzaWPlugin(); return 0;
            case WM_APPBAR: if (w == ABN_POSCHANGED && d->appbarOk) d->aggiornaAppbar(); return 0;   // un'altra appbar si e' spostata
            case WM_LAVORO_FATTO: { if (!consegna::riprendi(h, m, (const void*)l)) return 0; Sottofondo* s = (Sottofondo*)l; s->applica(); delete s; return 0; }
            case WM_DISPLAYCHANGE: d->cambiaSchermo(); return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }
};

} // namespace dock

// i metodi del centro di controllo e del launcher, in file a parte
#include "centro.h"
#include "launcher.h"
