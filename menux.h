// Win+X: il menu di FluidWin al posto di quello di Windows. Con la barra di Windows nascosta Explorer apre il suo
// menu sopra il tasto Start che non si vede (in basso a sinistra, senza tema). Qui le stesse voci, in una vista del
// centro di controllo (P_MENUX, centro.h): nasce dal vetro del dock come lui, centrata sul dock.
// Questo file ha solo le voci e i comandi; il disegno e i clic sono del dock.
#pragma once
#include <windows.h>
#include <shellapi.h>
#include "testi.h"
#include <objbase.h>
#include <functional>

namespace menux {

enum : int { APP = 1, ENERGIA_OPZ, EVENTI, SISTEMA, DISPOSITIVI, RETE, DISCHI, GESTIONE,
             TERMINALE, TERMINALE_ADMIN, ATTIVITA, IMPOSTAZIONI, ESPLORA, CERCA, ESEGUI, DESKTOP,
             DISCONNETTI, SOSPENDI, RIAVVIA, ARRESTA };
inline constexpr int COLONNA = 8;     // voci per colonna (strumenti di sistema, poi app e comandi)
inline constexpr int VOCI = 16;       // voci delle due colonne (1..16)
inline constexpr int ENERGIA = 4;     // pulsanti in fondo (17..20)

inline const wchar_t* testo(int id) {
    using testi::t;
    switch (id) {
        case APP:             return t(L"App installate", L"Installed apps");
        case ENERGIA_OPZ:     return t(L"Risparmio energia", L"Power options");
        case EVENTI:          return t(L"Visualizzatore eventi", L"Event Viewer");
        case SISTEMA:         return t(L"Sistema", L"System");
        case DISPOSITIVI:     return t(L"Gestione dispositivi", L"Device Manager");
        case RETE:            return t(L"Connessioni di rete", L"Network connections");
        case DISCHI:          return t(L"Gestione disco", L"Disk Management");
        case GESTIONE:        return t(L"Gestione computer", L"Computer Management");
        case TERMINALE:       return t(L"Terminale", L"Terminal");
        case TERMINALE_ADMIN: return t(L"Terminale (amministratore)", L"Terminal (Admin)");
        case ATTIVITA:        return t(L"Gestione attività", L"Task Manager");
        case IMPOSTAZIONI:    return t(L"Impostazioni", L"Settings");
        case ESPLORA:         return t(L"Esplora file", L"File Explorer");
        case CERCA:           return t(L"Cerca", L"Search");
        case ESEGUI:          return t(L"Esegui", L"Run");
        case DESKTOP:         return t(L"Desktop", L"Desktop");
        case DISCONNETTI:     return t(L"Disconnetti", L"Sign out");
        case SOSPENDI:        return t(L"Sospendi", L"Sleep");
        case RIAVVIA:         return t(L"Riavvia", L"Restart");
        case ARRESTA:         return t(L"Arresta il sistema", L"Shut down");
    }
    return L"";
}

// la ricerca di FluidWin (la imposta fluidwin.cpp)
inline void (*ricerca)() = nullptr;

// Avvio fuori dal thread principale: ShellExecute puo' metterci (strumenti .msc) e con "runas" aspetta la risposta al
// controllo dell'account; nel thread principale fermava il dock e la chiusura del pannello per tutto quel tempo
inline void aParte(std::function<void()> f) {
    auto* p = new std::function<void()>(std::move(f));
    HANDLE t = CreateThread(nullptr, 0, [](LPVOID a) -> DWORD {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);   // (la shell vuole COM)
        auto* f = (std::function<void()>*)a; (*f)(); delete f;
        if (SUCCEEDED(co)) CoUninitialize();
        return 0;
    }, p, 0, nullptr);
    if (t) CloseHandle(t); else { (*p)(); delete p; }   // (thread non creato: si avvia qui)
}

inline void apri(const wchar_t* cosa) { aParte([cosa] { ShellExecuteW(nullptr, nullptr, cosa, nullptr, nullptr, SW_SHOWNORMAL); }); }

// Terminale di Windows se c'e' (alias wt.exe), altrimenti PowerShell
inline void terminale(bool admin) {
    aParte([admin] {
        const wchar_t* verbo = admin ? L"runas" : nullptr;
        const INT_PTR r = (INT_PTR)ShellExecuteW(nullptr, verbo, L"wt.exe", nullptr, nullptr, SW_SHOWNORMAL);
        // (no al controllo dell'account: niente PowerShell al suo posto)
        if (r <= 32 && GetLastError() != ERROR_CANCELLED) ShellExecuteW(nullptr, verbo, L"powershell.exe", nullptr, nullptr, SW_SHOWNORMAL);
    });
}

// Win+tasto a Windows (Esegui, Desktop): il gancio di FluidWin lascia passare i tasti iniettati
inline void tastiWin(WORD vk) {
    INPUT in[4]{};
    for (auto& i : in) i.type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_LWIN; in[1].ki.wVk = vk;
    in[2].ki.wVk = vk; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].ki.wVk = VK_LWIN; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
}

// energia(s): 1 sospendi, 2 riavvia, 3 arresta, 5 disconnetti (dock::Motore::energia)
template <class F> inline void esegui(int id, F energia) {
    switch (id) {
        case APP:             apri(L"ms-settings:appsfeatures"); break;
        case ENERGIA_OPZ:     apri(L"ms-settings:powersleep"); break;
        case EVENTI:          apri(L"eventvwr.msc"); break;
        case SISTEMA:         apri(L"ms-settings:about"); break;
        case DISPOSITIVI:     apri(L"devmgmt.msc"); break;
        case RETE:            apri(L"ms-settings:network"); break;
        case DISCHI:          apri(L"diskmgmt.msc"); break;
        case GESTIONE:        apri(L"compmgmt.msc"); break;
        case TERMINALE:       terminale(false); break;
        case TERMINALE_ADMIN: terminale(true); break;
        case ATTIVITA:        apri(L"taskmgr.exe"); break;
        case IMPOSTAZIONI:    apri(L"ms-settings:"); break;
        case ESPLORA:         apri(L"explorer.exe"); break;
        case CERCA:           if (ricerca) ricerca(); break;
        case ESEGUI:          tastiWin('R'); break;
        case DESKTOP:         tastiWin('D'); break;
        case DISCONNETTI:     energia(5); break;
        case SOSPENDI:        energia(1); break;
        case RIAVVIA:         energia(2); break;
        case ARRESTA:         energia(3); break;
    }
}

} // namespace menux
