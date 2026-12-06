// Piccole comodita' del centro di controllo che valgono per tutto FluidWin:
//  - Tieni sveglio: il PC non va in sospensione e lo schermo non si spegne (SetThreadExecutionState, la stessa cosa
//    che fa un lettore video), per un'ora, due o finche' non lo si spegne;
//  - Timer: conto alla rovescia (lo mostra il notch); alla fine suona la sveglia di Windows (Media\Alarm01.wav) per al
//    massimo 30 s o finche' non lo si ferma con un clic sul notch o dal centro di controllo;
//  - Non disturbare: le notifiche non compaiono (ne' nel notch ne' col banner di vetro) ma restano nel centro
//    notifiche; per un'ora, tre o fino a domani mattina. Le notifiche di sistema (Defender...) le mostra sempre Windows.
// Lo stato non si salva: al riavvio di FluidWin e' tutto spento. Si usa solo dal thread principale.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#include <cwchar>
#include <mmsystem.h>
#include "testi.h"

namespace comodita {

constexpr ULONGLONG SEMPRE = ~0ULL;   // finche' non lo si spegne

struct Stato {
    ULONGLONG svegliaFino = 0, silenzioFino = 0;   // GetTickCount64 di fine; 0 spento
    // l'ora di fine da mostrare (FILETIME UTC), fissata all'accensione: ricalcolata a ogni disegno da "adesso + quanto
    // manca" oscillava di qualche ms fra due orologi diversi, e "fino alle 8:00" tremolava con "7:59" (segnalato
    // dall'utente sul portatile)
    ULONGLONG svegliaOra = 0, silenzioOra = 0;
    bool sveglioApplicato = false;
    ULONGLONG timerFino = 0, timerDurata = 0;      // timer in corso
    bool timerInPausa = false; ULONGLONG timerPausa = 0;   // timer fermo in pausa: il resto congelato
    bool timerSuona = false; ULONGLONG suonaFino = 0;   // timer finito: suona
    bool senzaSuono = false;                             // (solo per le prove: finisce senza la sveglia)
};
inline Stato& stato() { static Stato s; return s; }

inline bool sveglio() { return stato().svegliaFino != 0; }
inline bool silenzio() { return stato().silenzioFino != 0; }

// millisecondi da adesso fino a domani alle 'ora' (ora locale). Le 'ora' di domani si convertono in UTC con le regole
// del fuso di quel giorno: prima si contava un giorno di 24 ore, e la sera prima del cambio dell'ora legale il silenzio
// finiva alle 9 o alle 7 (R20261121-001738-S18)
inline ULONGLONG finoADomani(int ora) {
    SYSTEMTIME oggi; GetLocalTime(&oggi);
    const int adesso = oggi.wHour * 3600 + oggi.wMinute * 60 + oggi.wSecond;
    const ULONGLONG ripiego = (ULONGLONG)(24 * 3600 - adesso + ora * 3600) * 1000;
    // domani a mezzanotte (locale), poi alle 'ora': data del giorno dopo con FILETIME (giorni di 24 ore esatti in UTC
    // non servono: si somma un giorno di calendario sulla data locale)
    SYSTEMTIME d = oggi; d.wHour = d.wMinute = d.wSecond = d.wMilliseconds = 0;
    FILETIME f; if (!SystemTimeToFileTime(&d, &f)) return ripiego;
    ULARGE_INTEGER u; u.LowPart = f.dwLowDateTime; u.HighPart = f.dwHighDateTime;
    u.QuadPart += 864000000000ULL;   // + 1 giorno (data locale come se fosse UTC: solo per avere la data di domani)
    f.dwLowDateTime = u.LowPart; f.dwHighDateTime = u.HighPart;
    SYSTEMTIME domaniLoc; if (!FileTimeToSystemTime(&f, &domaniLoc)) return ripiego;
    domaniLoc.wHour = (WORD)ora;
    SYSTEMTIME domaniUtc, oraUtc;
    if (!TzSpecificLocalTimeToSystemTime(nullptr, &domaniLoc, &domaniUtc)) return ripiego;
    GetSystemTime(&oraUtc);
    FILETIME a, b;
    if (!SystemTimeToFileTime(&domaniUtc, &a) || !SystemTimeToFileTime(&oraUtc, &b)) return ripiego;
    const ULONGLONG ta = ((ULONGLONG)a.dwHighDateTime << 32) | a.dwLowDateTime, tb = ((ULONGLONG)b.dwHighDateTime << 32) | b.dwLowDateTime;
    return ta > tb ? (ta - tb) / 10000 : ripiego;
}

// applica la sveglia a Windows (solo quando cambia)
inline void applica() {
    Stato& s = stato();
    const bool si = s.svegliaFino != 0;
    if (si == s.sveglioApplicato) return;
    s.sveglioApplicato = si;
    SetThreadExecutionState(si ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) : ES_CONTINUOUS);
}

// adesso + ms, come FILETIME UTC (per l'ora di fine da mostrare)
inline ULONGLONG oraFra(ULONGLONG ms) {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return (((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) + ms * 10000;
}
// durata in ms (0 spegne, SEMPRE finche' non lo si spegne)
inline void tieniSveglio(ULONGLONG ms) {
    stato().svegliaFino = ms == 0 ? 0 : ms == SEMPRE ? SEMPRE : GetTickCount64() + ms;
    stato().svegliaOra = ms == 0 || ms == SEMPRE ? 0 : oraFra(ms);
    applica();
}
inline void nonDisturbare(ULONGLONG ms) {
    stato().silenzioFino = ms == 0 ? 0 : ms == SEMPRE ? SEMPRE : GetTickCount64() + ms;
    stato().silenzioOra = ms == 0 || ms == SEMPRE ? 0 : oraFra(ms);
}
// +ms a "tieni sveglio" / "non disturbare" (solo se sono accesi e non "finche' non lo spengo")
inline void aggiungiSveglia(ULONGLONG ms) {
    Stato& s = stato();
    if (!s.svegliaFino || s.svegliaFino == SEMPRE) return;
    s.svegliaFino += ms;
    s.svegliaOra = oraFra(s.svegliaFino - GetTickCount64());
}
inline void aggiungiSilenzio(ULONGLONG ms) {
    Stato& s = stato();
    if (!s.silenzioFino || s.silenzioFino == SEMPRE) return;
    s.silenzioFino += ms;
    s.silenzioOra = oraFra(s.silenzioFino - GetTickCount64());
}

inline bool timerAttivo() { return stato().timerFino != 0 || stato().timerInPausa; }
inline bool timerInPausa() { return stato().timerInPausa; }
inline bool timerSuona() { return stato().timerSuona; }
inline ULONGLONG timerResto() {
    const Stato& s = stato();
    if (s.timerInPausa) return s.timerPausa;
    const ULONGLONG t = GetTickCount64(), f = s.timerFino;
    return f > t ? f - t : 0;
}
inline double timerAvanzamento() { const Stato& s = stato(); return s.timerDurata ? 1.0 - (double)timerResto() / s.timerDurata : 0; }

inline void silenziaTimer() {
    if (!stato().timerSuona) return;
    stato().timerSuona = false;
    PlaySoundW(nullptr, nullptr, 0);
}
inline void avviaTimer(ULONGLONG ms) { silenziaTimer(); stato().timerInPausa = false; stato().timerDurata = ms; stato().timerFino = ms ? GetTickCount64() + ms : 0; }
inline void fermaTimer() { stato().timerFino = 0; stato().timerInPausa = false; silenziaTimer(); }
inline void aggiungiTimer(ULONGLONG ms) {
    Stato& s = stato();
    if (s.timerInPausa) { s.timerPausa += ms; s.timerDurata += ms; }
    else if (s.timerFino) { s.timerFino += ms; s.timerDurata += ms; }
}
// pausa e ripresa (il resto si congela e riparte da li')
inline void pausaTimer() {
    Stato& s = stato();
    if (!s.timerFino || s.timerInPausa) return;
    s.timerPausa = timerResto();
    s.timerFino = 0;
    s.timerInPausa = true;
}
inline void riprendiTimer() {
    Stato& s = stato();
    if (!s.timerInPausa) return;
    s.timerFino = GetTickCount64() + s.timerPausa;
    s.timerInPausa = false;
}

// "4:32" o "1:04:32"
inline std::wstring durata(ULONGLONG ms) {
    const ULONGLONG s = (ms + 999) / 1000;
    wchar_t b[32];
    if (s >= 3600) swprintf(b, 32, L"%llu:%02llu:%02llu", s / 3600, s / 60 % 60, s % 60);
    else swprintf(b, 32, L"%llu:%02llu", s / 60, s % 60);
    return b;
}

// a ogni giro del timer principale: spegne quello che e' scaduto
inline void controlla() {
    Stato& s = stato();
    const ULONGLONG t = GetTickCount64();
    if (s.timerFino && t >= s.timerFino) {   // fine del timer: suona
        s.timerFino = 0; s.timerSuona = true; s.suonaFino = t + 30000;
        wchar_t p[MAX_PATH]; GetWindowsDirectoryW(p, MAX_PATH); wcscat(p, L"\\Media\\Alarm01.wav");
        if (s.senzaSuono) s.senzaSuono = false;
        else if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES || !PlaySoundW(p, nullptr, SND_FILENAME | SND_ASYNC | SND_LOOP | SND_NODEFAULT))
            MessageBeep(MB_ICONASTERISK);
    }
    if (s.timerSuona && t >= s.suonaFino) silenziaTimer();
    if (s.svegliaFino && s.svegliaFino != SEMPRE && t >= s.svegliaFino) s.svegliaFino = 0;
    if (s.silenzioFino && s.silenzioFino != SEMPRE && t >= s.silenzioFino) s.silenzioFino = 0;
    applica();
}

// "Fino alle 15:30", "Finche' non lo spegni" o "Spento". fino: la scadenza (GetTickCount64); oraFine: l'ora di fine
// fissata all'accensione (FILETIME UTC). Mezzo secondo in piu' prima di togliere i secondi: "domani alle 8" calcolato
// un istante prima non diventa "7:59"
inline std::wstring descrivi(ULONGLONG fino, ULONGLONG oraFine) {
    if (!fino) return testi::t(L"Spento", L"Off");
    if (fino == SEMPRE) return testi::t(L"Finché non lo spegni", L"Until turned off");
    ULARGE_INTEGER u; u.QuadPart = oraFine + 5000000;   // + 0,5 s (unita' da 100 ns)
    FILETIME ft; ft.dwLowDateTime = u.LowPart; ft.dwHighDateTime = u.HighPart;
    SYSTEMTIME su, sl; FileTimeToSystemTime(&ft, &su); SystemTimeToTzSpecificLocalTime(nullptr, &su, &sl);
    wchar_t b[64];
    swprintf(b, 64, testi::t(L"Fino alle %d:%02d", L"Until %d:%02d"), sl.wHour, sl.wMinute);
    return b;
}

}  // namespace comodita
