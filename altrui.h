// Chiamate verso finestre di altri programmi con un limite di tempo.
// ShowWindow, SetWindowPos e SetWindowLongPtr(GWL_EXSTYLE) su una finestra di un altro processo le mandano dei
// messaggi e aspettano che lei li legga, senza limite: misurato con un processo di prova fermo, ognuna delle tre e'
// rimasta ferma 29 s, cioe' finche' lui non si e' ripreso. Fatte dal thread principale, con un'app bloccata fermavano
// tutto FluidWin (dock, notch, animazioni). IsHungAppWindow non basta: dice "bloccata" solo dopo 5 s senza messaggi.
// Non aspettano invece (0 ms nella stessa prova): SetLayeredWindowAttributes, SetPropW, RedrawWindow senza
// RDW_UPDATENOW, SetForegroundWindow, SwitchToThisWindow, ShowWindowAsync, SetWindowPos con SWP_ASYNCWINDOWPOS.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#include <tlhelp32.h>

// La finestra risponde ai messaggi entro 'ms'? Con un'app che Windows da' gia' per bloccata torna subito (ABORTIFHUNG).
// Con una che risponde non costa nulla in piu': la chiamata che segue l'avrebbe aspettata comunque. (Nata per il
// guardiano: con una finestra che non legge mai i messaggi, una nascosta di nvcontainer, NVCapContext, SetWindowLongPtr
// restava bloccato per sempre, guardiano e avvio di FluidWin compresi)
static bool risponde(HWND h, UINT ms) {
    DWORD_PTR r = 0;
    return SendMessageTimeoutW(h, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, ms, &r) != 0;
}

// Richiesta di amministratore lasciata in attesa (25/12/2026). Quando chi chiede i permessi non e' in primo piano Windows non apre
// la schermata: consent.exe crea questa finestra gia' ridotta a icona, che nella barra di Windows lampeggia. Con la barra
// nascosta da FluidWin non si vedeva da nessuna parte (e il dock scarta le finestre di cui non puo' leggere l'exe: consent e'
// di sistema, OpenProcess risponde 5). Si riconosce dalla classe e dal processo: si chiama consent.exe e non si lascia aprire
// (o, con FluidWin avviato come amministratore, e' quello di System32). Un programma ostile potrebbe imitarli, ma aprirebbe solo una
// finestra sua, che puo' gia' mostrare da se'. Aprirla (SwitchToThisWindow) mostra la schermata vera di Windows; la risposta resta
// dell'utente
inline bool richiestaProva = false;   // (solo prove, con --log: vale anche una finestra finta)
static const wchar_t CLASSE_RICHIESTA[] = L"$$$Secure UAP Dummy Window Class For Interim Dialog";
static bool classeRichiesta(HWND h) { wchar_t c[64] = L""; return h && GetClassNameW(h, c, 64) && !wcscmp(c, CLASSE_RICHIESTA); }
static const std::wstring& percorsoConsent() {   // (minuscolo, come gli exe del dock)
    static const std::wstring p = [] {
        wchar_t s[MAX_PATH] = L""; const UINT n = GetSystemDirectoryW(s, MAX_PATH);
        std::wstring r = n && n < MAX_PATH ? std::wstring(s) + L"\\consent.exe" : std::wstring(L"consent.exe");
        CharLowerBuffW(r.data(), (DWORD)r.size());
        return r;
    }();
    return p;
}
static bool richiestaInAttesa(HWND h) {
    if (!classeRichiesta(h) || !IsWindowVisible(h) || !IsIconic(h)) return false;
    if (richiestaProva) return true;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t s[MAX_PATH] = L""; DWORD n = MAX_PATH;
        const bool ok = QueryFullProcessImageNameW(p, 0, s, &n) && !_wcsicmp(s, percorsoConsent().c_str());
        CloseHandle(p);
        return ok;
    }
    if (GetLastError() != ERROR_ACCESS_DENIED) return false;
    // (il nome lo da' l'elenco dei processi, senza aprirlo. Un processo per volta: si ricorda l'ultimo riconosciuto)
    static HWND nota = nullptr; static DWORD notaPid = 0;
    if (h == nota && pid == notaPid) return true;
    const HANDLE e = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (e == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe); bool si = false;
    for (BOOL ok = Process32FirstW(e, &pe); ok; ok = Process32NextW(e, &pe)) if (pe.th32ProcessID == pid) { si = !_wcsicmp(pe.szExeFile, L"consent.exe"); break; }
    CloseHandle(e);
    if (si) { nota = h; notaPid = pid; }
    return si;
}

// Ripristina una finestra ridotta a icona senza restare appesi a lei: se risponde, come sempre con ShowWindow; se no,
// la richiesta resta in coda (ShowWindowAsync) e l'app la eseguira' quando si riprende. Torna il risultato di
// ShowWindow, FALSE se messa in coda: chi la usa ripiega allora su SwitchToThisWindow (non aspetta, e funziona anche
// con le app avviate come amministratore, che ShowWindow rifiuta)
static BOOL ripristinaAltrui(HWND h) {
    if (risponde(h, 300)) return ShowWindow(h, SW_RESTORE);
    ShowWindowAsync(h, SW_RESTORE);
    return FALSE;
}
