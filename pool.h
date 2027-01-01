// Lavori brevi nel pool di thread di Windows invece di un thread nuovo ogni volta (foto delle finestre, finestre
// appena nate, lavori del dock): prima a riposo c'erano ~150 thread. Un lavoro che puo' restare fermo a lungo (una
// foto di un'app che non risponde) lo dice al pool, che ne aggiunge altri se servono.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace pool {

// f(p) nel pool, con la priorita' indicata (rimessa com'era alla fine). false = non partito (allora niente f)
inline bool lancia(DWORD (WINAPI* f)(LPVOID), void* p, int priorita = THREAD_PRIORITY_NORMAL, bool lungo = false) {
    struct Lavoro { DWORD (WINAPI* f)(LPVOID); void* p; int priorita; bool lungo; };
    Lavoro* l = new Lavoro{f, p, priorita, lungo};
    const BOOL ok = TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE ist, PVOID x) {
        Lavoro* l = (Lavoro*)x;
        if (l->lungo) CallbackMayRunLong(ist);
        const HANDLE t = GetCurrentThread();
        const int prima = GetThreadPriority(t);
        if (l->priorita != prima) SetThreadPriority(t, l->priorita);
        l->f(l->p);
        if (l->priorita != prima) SetThreadPriority(t, prima);
        delete l;
    }, l, nullptr);
    if (!ok) delete l;
    return ok != FALSE;
}

}  // namespace pool

// Avvio di un'app (icona del dock, Win+numero, launcher) con ShellExecute in un thread del pool. Nel thread principale
// teneva fermi dock e animazioni finche' la shell non aveva finito: 176 ms il primo avvio dello Store dal dock, ~20 ms
// i successivi (misurato, 2.0.0, capitolo sfarfallii), di piu' con app da cercare e per tutta la richiesta di
// amministratore ("runas" del launcher). Il permesso di portarsi in primo piano e' del processo che ha ricevuto
// l'ultimo input (il dock, il launcher), non del thread: l'app aperta viene davanti come prima. COM in STA come vuole
// ShellExecute; SEE_MASK_NOASYNC perche' COM si chiude subito dopo. SEE_MASK_FLAG_NO_UI come ShellExecuteW prima:
// un exe che non c'e' piu' falliva in silenzio (codice 2 in 8 ms, provato), senza flag Windows mostrava una finestra
// d'errore nuova (revisione della voce 303); l'esito va nel registro. Pool non disponibile: qui, come prima
#include <memory>
#include <string>
#include <objbase.h>
#include <atomic>
#include <shellapi.h>
namespace pool {
inline std::atomic<int> avvii{0};   // avvii in corso: l'uscita li aspetta un po'
inline void apri(const wchar_t* verbo, std::wstring file, std::wstring arg, std::wstring dir, void (*registro)(const char*) = nullptr, const char* da = nullptr, std::wstring nome = L"") {
    struct Lavoro { std::wstring verbo, file, arg, dir; void (*registro)(const char*); const char* da; std::wstring nome; };
    auto* l = new Lavoro{verbo ? verbo : L"open", std::move(file), std::move(arg), std::move(dir), registro, da, std::move(nome)};
    auto fai = [](LPVOID p) -> DWORD {
        std::unique_ptr<Lavoro> l((Lavoro*)p);
        LARGE_INTEGER f{}, t0{}, t1{}; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW se{}; se.cbSize = sizeof(se);
        se.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        se.lpVerb = l->verbo.c_str(); se.lpFile = l->file.c_str();
        se.lpParameters = l->arg.empty() ? nullptr : l->arg.c_str();
        se.lpDirectory = l->dir.empty() ? nullptr : l->dir.c_str();
        se.nShow = SW_SHOWNORMAL;
        const BOOL ok = ShellExecuteExW(&se);
        const DWORD err = ok ? 0 : GetLastError();
        if (SUCCEEDED(co)) CoUninitialize();
        QueryPerformanceCounter(&t1);
        if (l->registro) {
            // (il nome solo per le app, quando chi chiama dice da dove (issue #81): dei file dell'utente mai. Senza percorso, che
            // contiene spesso il nome dell'utente; in UTF-8, con %ls un nome cirillico poteva troncare la riga)
            char n8[200] = "";
            if (l->da) {
                const std::wstring& cosa = l->nome.empty() ? l->file : l->nome;   // (nome: l'exe, quando si apre un collegamento)
                const std::wstring nome = cosa.substr(cosa.find_last_of(L'\\') + 1);
                WideCharToMultiByte(CP_UTF8, 0, nome.data(), (int)std::min<size_t>(nome.size(), 60), n8, sizeof n8 - 1, nullptr, nullptr);
            }
            char b[340]; snprintf(b, sizeof b, "avvio di un'app: %s in %.1f ms (errore %lu)%s%s%s%s", ok ? "fatto" : "non riuscito", (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart, err,
                                  l->da ? ", " : "", l->da ? l->da : "", l->da ? ", nome dell'app: " : "", n8);
            l->registro(b);
        }
        avvii--;
        return 0;
    };
    avvii++;
    if (!lancia(fai, l, THREAD_PRIORITY_NORMAL, true)) fai(l);
}
}  // namespace pool

// Oggetti consegnati da un thread di lavoro alla UI con PostMessage(..., lParam = puntatore). Chi posta li registra,
// chi riceve li riprende: un messaggio con un puntatore mai consegnato (un altro programma che posta lo stesso numero
// di messaggio, o un duplicato) viene ignorato invece di usare e liberare un indirizzo qualsiasi (R20261121-001416-S1,
// R20261121-002419-S2, R20261121-002818-S1 e S2)
// Ogni puntatore e' legato alla finestra e al numero di messaggio con cui e' partito: un oggetto in viaggio verso un
// altro destinatario (o con un altro tipo) non passa il controllo di chi lo riceve (R20261121-115814-S1 conferma).
#include <mutex>
#include <new>
#include <unordered_map>
namespace consegna {
struct Destino { HWND h; UINT msg; };
struct Registro { std::mutex m; std::unordered_map<const void*, Destino> s; };
inline Registro& registro() { static Registro* r = new Registro; return *r; }   // (mai distrutto: thread tardivi)
// nel destinatario: true se p era stato consegnato davvero a h con msg (e da ora non lo e' piu')
inline bool riprendi(HWND h, UINT msg, const void* p) {
    if (!p) return false;
    std::lock_guard<std::mutex> g(registro().m);
    auto it = registro().s.find(p);
    if (it == registro().s.end() || it->second.h != h || it->second.msg != msg) return false;
    registro().s.erase(it);
    return true;
}
// false = non consegnato (PostMessage fallito o memoria finita per il registro): allora libera chi posta
inline bool posta(HWND h, UINT msg, WPARAM w, const void* p) {
    if (!p) return false;
    try { std::lock_guard<std::mutex> g(registro().m); registro().s[p] = Destino{h, msg}; }
    catch (const std::bad_alloc&) { return false; }   // (R20261121-115445-S5)
    if (PostMessageW(h, msg, w, (LPARAM)p)) return true;
    riprendi(h, msg, p);
    return false;
}
}  // namespace consegna
