// Esegui (Win+R) di FluidWin: i comandi e la cronologia della finestra Esegui di Windows. Il pannello (vista P_ESEGUI,
// centro.h) disegna il campo e la lista; qui si legge e scrive la stessa cronologia di Windows (RunMRU, cosi' i comandi
// dati di qua e di la' si ritrovano) e si avvia il comando come fa lei.
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <objbase.h>

namespace esegui {

inline const wchar_t* CHIAVE = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU";

// Comandi recenti, dal piu' nuovo. Ogni valore ("a".."z") e' il comando con "\1" in fondo; MRUList ne da' l'ordine
inline std::vector<std::wstring> storia() {
    std::vector<std::wstring> v;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, CHIAVE, 0, KEY_READ, &k) != ERROR_SUCCESS) return v;
    wchar_t ordine[64]{}; DWORD n = sizeof(ordine) - sizeof(wchar_t);
    if (RegQueryValueExW(k, L"MRUList", nullptr, nullptr, (BYTE*)ordine, &n) == ERROR_SUCCESS) {
        for (const wchar_t* c = ordine; *c; c++) {
            const wchar_t nome[2] = {*c, 0};
            wchar_t val[1024]{}; DWORD m = sizeof(val) - sizeof(wchar_t);
            if (RegQueryValueExW(k, nome, nullptr, nullptr, (BYTE*)val, &m) != ERROR_SUCCESS) continue;
            std::wstring s = val;
            if (s.size() >= 2 && s.compare(s.size() - 2, 2, L"\\1") == 0) s.resize(s.size() - 2);
            if (!s.empty()) v.push_back(s);
        }
    }
    RegCloseKey(k);
    return v;
}

// Il comando va in cima alla cronologia (se c'era gia' sale, altrimenti prende una lettera libera o la piu' vecchia)
inline void ricorda(const std::wstring& cmd) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, CHIAVE, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    wchar_t ordine[64]{}; DWORD n = sizeof(ordine) - sizeof(wchar_t);
    std::wstring mru;
    if (RegQueryValueExW(k, L"MRUList", nullptr, nullptr, (BYTE*)ordine, &n) == ERROR_SUCCESS) mru = ordine;
    wchar_t lettera = 0;
    for (wchar_t c : mru) {
        const wchar_t nome[2] = {c, 0};
        wchar_t val[1024]{}; DWORD m = sizeof(val) - sizeof(wchar_t);
        if (RegQueryValueExW(k, nome, nullptr, nullptr, (BYTE*)val, &m) == ERROR_SUCCESS && _wcsicmp(val, (cmd + L"\\1").c_str()) == 0) { lettera = c; break; }
    }
    if (!lettera) {
        for (wchar_t c = L'a'; c <= L'z' && !lettera; c++) if (mru.find(c) == std::wstring::npos) lettera = c;
        if (!lettera) lettera = mru.back();   // (tutte e 26 usate: la piu' vecchia)
        const wchar_t nome[2] = {lettera, 0};
        const std::wstring val = cmd + L"\\1";
        RegSetValueExW(k, nome, 0, REG_SZ, (const BYTE*)val.c_str(), DWORD((val.size() + 1) * sizeof(wchar_t)));
    }
    mru.erase(std::remove(mru.begin(), mru.end(), lettera), mru.end());
    mru.insert(mru.begin(), lettera);
    RegSetValueExW(k, L"MRUList", 0, REG_SZ, (const BYTE*)mru.c_str(), DWORD((mru.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

inline DWORD prova(HWND h, const std::wstring& file, const std::wstring& argomenti, bool admin) {
    wchar_t casa[MAX_PATH]{};
    GetEnvironmentVariableW(L"USERPROFILE", casa, MAX_PATH);   // (la cartella da cui parte la Esegui di Windows)
    SHELLEXECUTEINFOW si{}; si.cbSize = sizeof(si);
    si.fMask = SEE_MASK_DOENVSUBST | SEE_MASK_FLAG_NO_UI;   // (nessun messaggio di Windows: l'errore lo scrive il pannello)
    si.hwnd = h; si.lpVerb = admin ? L"runas" : nullptr;
    si.lpFile = file.c_str(); si.lpParameters = argomenti.empty() ? nullptr : argomenti.c_str();
    si.lpDirectory = casa; si.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&si) ? 0 : GetLastError();
}

// Avvia il comando come la Esegui di Windows: prima tutto il testo come un nome (percorsi con spazi, siti), poi il primo
// pezzo (tra virgolette o fino allo spazio) come programma e il resto come argomenti. 0 riuscito, ERROR_CANCELLED se
// l'utente ha detto no al controllo dell'account, altrimenti l'errore
inline DWORD avvia(HWND h, std::wstring cmd, bool admin) {
    while (!cmd.empty() && iswspace(cmd.back())) cmd.pop_back();
    while (!cmd.empty() && iswspace(cmd.front())) cmd.erase(cmd.begin());
    if (cmd.empty()) return ERROR_FILE_NOT_FOUND;
    DWORD e = prova(h, cmd, L"", admin);
    if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND && e != ERROR_NO_ASSOCIATION && e != ERROR_INVALID_NAME) return e;
    std::wstring file, arg;
    if (cmd[0] == L'"') {
        const size_t f = cmd.find(L'"', 1);
        if (f == std::wstring::npos) return e;
        file = cmd.substr(1, f - 1); arg = cmd.substr(f + 1);
    } else {
        const size_t s = cmd.find(L' ');
        if (s == std::wstring::npos) return e;
        file = cmd.substr(0, s); arg = cmd.substr(s + 1);
    }
    while (!arg.empty() && iswspace(arg.front())) arg.erase(arg.begin());
    return prova(h, file, arg, admin);
}


// Avvio fuori dal thread principale: ShellExecuteEx puo' metterci (percorsi di rete, strumenti .msc) e con "runas"
// aspetta la risposta al controllo dell'account. Finito, manda a chi (il pannello) msg con wParam l'esito di avvia() e
// lParam il comando (new std::wstring: lo libera chi lo riceve)
struct Lavoro { HWND chi; UINT msg; std::wstring cmd; bool admin; };
inline void avviaAParte(HWND chi, UINT msg, const std::wstring& cmd, bool admin) {
    auto* l = new Lavoro{chi, msg, cmd, admin};
    HANDLE t = CreateThread(nullptr, 0, [](LPVOID a) -> DWORD {
        auto* l = (Lavoro*)a;
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);   // (la shell vuole COM)
        const DWORD e = avvia(l->chi, l->cmd, l->admin);
        if (SUCCEEDED(co)) CoUninitialize();
        auto* c = new std::wstring(l->cmd);
        if (!PostMessageW(l->chi, l->msg, e, (LPARAM)c)) delete c;
        delete l;
        return 0;
    }, l, 0, nullptr);
    if (t) { CloseHandle(t); return; }
    // (thread non creato: si avvia qui)
    const DWORD e = avvia(chi, cmd, admin);
    auto* c = new std::wstring(cmd);
    if (!PostMessageW(chi, msg, e, (LPARAM)c)) delete c;
    delete l;
}

} // namespace esegui
