// Menu del tasto destro di FluidWin sul desktop e nell'elenco dei file di Esplora file, al posto di quello di Windows:
// le stesse voci del menu compatto di Windows 11 (in cima la riga di icone Taglia, Copia, Rinomina, Condividi, Elimina;
// sotto Apri, Apri con, Copia come percorso... e Proprieta'), nello stile di FluidWin; in fondo una freccia che, al
// solo passaggio del mouse, gira e allunga il menu con tutte le altre voci (quelle di "Mostra altre opzioni", anche
// delle altre app: 7-Zip, WinRAR, Git...). Tutto in un posto solo.
// Niente iniezione in Esplora file: un gancio del mouse (fluidwin.cpp) trattiene il tasto destro solo sopra quelle
// viste; qui si trova l'elemento sotto il mouse (desktop: dalle posizioni delle icone, IFolderView::GetItemPosition;
// Esplora file: UI Automation), lo si seleziona come farebbe Windows (IFolderView2) e si prende il menu vero della
// shell (IShellView::GetItemObject -> IContextMenu).
// Se qualcosa non torna FluidWin rimanda il clic a Windows. Maiusc+clic destro: quello di Windows.
// Ogni chiamata qui dentro aspetta Explorer, senza limite: per certi file la shell impiega 20-40 s a preparare il menu.
// Percio' ogni clic ha un thread suo (Sessione), che tiene gli oggetti COM dall'inizio alla fine; al thread principale
// arrivano solo le voci pronte. Prima si faceva tutto li', e intanto dock, tasti e animazioni restavano fermi (voce 374)
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <exdisp.h>
#include <shlguid.h>
#include <uiautomation.h>
#include <oleacc.h>   // (solo i tipi: AccessibleObjectFromPoint si carica da oleacc.dll al primo uso, vedi mostra)
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <cwctype>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include "menu.h"
#include "testi.h"
#include "condividi.h"
#include "pool.h"

namespace destro {

// la finestra sotto il punto e' una vista di file della shell (desktop o Esplora file)? Veloce: la usa il gancio
inline bool vistaShell(POINT pt) {
    HWND h = WindowFromPoint(pt);
    if (!h) return false;
    wchar_t c[64] = L"", p[64] = L"", r[64] = L"";
    GetClassNameW(h, c, 64);
    // icone del desktop nascoste (Visualizza > Mostra icone del desktop spento): Explorer nasconde la lista delle icone
    // (SysListView32) e sotto il punto resta la vista stessa, SHELLDLL_DefView in Progman (misurato con
    // ChildWindowFromPointEx). Prima qui non si riconosceva e il clic andava al menu di Windows (segnalato dall'utente)
    if (!wcscmp(c, L"SHELLDLL_DefView")) {
        GetClassNameW(GetAncestor(h, GA_ROOT), r, 64);
        return !wcscmp(r, L"Progman") || !wcscmp(r, L"WorkerW");
    }
    HWND padre = GetParent(h);
    if (!padre) return false;
    GetClassNameW(padre, p, 64);
    if (wcscmp(p, L"SHELLDLL_DefView")) return false;
    GetClassNameW(GetAncestor(h, GA_ROOT), r, 64);
    if (!wcscmp(c, L"DirectUIHWND") && !wcscmp(r, L"CabinetWClass")) return true;                                  // Esplora file
    if (!wcscmp(c, L"SysListView32") && (!wcscmp(r, L"Progman") || !wcscmp(r, L"WorkerW"))) return true;          // desktop
    return false;
}

namespace dettagli {

// (CharLowerBuffW e non towlower: towlower dell'UCRT, nel locale "C", lascia maiuscole le lettere accentate, provato:
// "Ö", "É", "Ç" restavano tali, e "Öffnen mit" o "Özellikler" non si sarebbero mai riconosciuti)
inline std::wstring minuscolo(std::wstring s) { if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size()); return s; }

// la vista della shell (IShellView) della finestra sotto il punto
inline IShellView* vistaDi(HWND sotto, bool desktop) {
    IShellWindows* sw = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&sw))) || !sw) return nullptr;
    IShellView* trovata = nullptr;
    auto daDispatch = [&](IDispatch* d) {
        IServiceProvider* sp = nullptr; IShellBrowser* sb = nullptr; IShellView* sv = nullptr;
        if (d && SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&sp))) && sp &&
            SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&sb))) && sb &&
            SUCCEEDED(sb->QueryActiveShellView(&sv)) && sv) {
            HWND hv = nullptr; sv->GetWindow(&hv);
            // (con le schede di Esplora file piu' viste hanno la stessa finestra: vale quella che contiene il punto)
            if (hv && IsWindowVisible(hv) && (hv == sotto || IsChild(hv, sotto))) { trovata = sv; sv = nullptr; }
        }
        if (sv) sv->Release();
        if (sb) sb->Release();
        if (sp) sp->Release();
    };
    if (desktop) {
        VARIANT vd; VariantInit(&vd); vd.vt = VT_I4; vd.lVal = CSIDL_DESKTOP;
        VARIANT vv; VariantInit(&vv);
        long hw = 0; IDispatch* d = nullptr;
        if (SUCCEEDED(sw->FindWindowSW(&vd, &vv, SWC_DESKTOP, &hw, SWFO_NEEDDISPATCH, &d)) && d) { daDispatch(d); d->Release(); }
    } else {
        long n = 0; sw->get_Count(&n);
        for (long i = 0; i < n && !trovata; i++) {
            VARIANT vi; VariantInit(&vi); vi.vt = VT_I4; vi.lVal = i;
            IDispatch* d = nullptr;
            if (SUCCEEDED(sw->Item(vi, &d)) && d) { daDispatch(d); d->Release(); }
        }
    }
    sw->Release();
    return trovata;
}

// cosa c'e' sotto il punto, secondo UI Automation: 1 un elemento dell'elenco (nome), 0 lo sfondo, -1 altro (intestazioni...)
// sel: per un elemento, il suo modo di selezionarlo (da liberare), se UI Automation lo da'
inline int sottoIlPunto(POINT pt, std::wstring& nome, IUIAutomationSelectionItemPattern** sel = nullptr) {
    if (sel) *sel = nullptr;
    // (non conservata: e' del thread di questo clic, che poi finisce)
    IUIAutomation* ua = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), (void**)&ua)) || !ua) return -1;
    IUIAutomationElement* e = nullptr;
    if (FAILED(ua->ElementFromPoint(pt, &e)) || !e) { ua->Release(); return -1; }
    IUIAutomationTreeWalker* tw = nullptr; ua->get_ControlViewWalker(&tw);
    ua->Release();
    int r = 0;
    for (int livello = 0; livello < 7 && e; livello++) {
        CONTROLTYPEID t = 0; e->get_CurrentControlType(&t);
        if (t == UIA_ListItemControlTypeId || t == UIA_DataItemControlTypeId) {
            BSTR b = nullptr;
            if (SUCCEEDED(e->get_CurrentName(&b)) && b) { nome = b; SysFreeString(b); }
            r = nome.empty() ? -1 : 1;
            if (sel && r == 1) e->GetCurrentPatternAs(UIA_SelectionItemPatternId, __uuidof(IUIAutomationSelectionItemPattern), (void**)sel);
            break;
        }
        // (il nome di un file e' un campo di testo dentro l'elemento: si risale fino all'elemento)
        if (t == UIA_HeaderControlTypeId || t == UIA_HeaderItemControlTypeId || t == UIA_ScrollBarControlTypeId) { r = -1; break; }
        if (t == UIA_ListControlTypeId || t == UIA_PaneControlTypeId || t == UIA_WindowControlTypeId) { r = 0; break; }
        IUIAutomationElement* su = nullptr;
        if (!tw || FAILED(tw->GetParentElement(e, &su))) su = nullptr;
        e->Release(); e = su;
    }
    if (e) e->Release();
    if (tw) tw->Release();
    return r;
}

// testo senza "&" (lettere sottolineate) e senza "..." in fondo, minuscolo
inline std::wstring pulito(const std::wstring& testo) {
    std::wstring t;
    for (wchar_t ch : minuscolo(testo)) if (ch != L'&') t.push_back(ch);
    while (!t.empty() && (t.back() == L'.' || t.back() == L'…' || t.back() == L' ')) t.pop_back();
    return t;
}

// Testi delle voci di Windows 11 nelle lingue di FluidWin (it, en, es, fr, de, pt del Brasile e del Portogallo, tr,
// ar, pl), gia' minuscoli: servono dove la voce non ha un verbo inglese (lo sfondo di desktop e cartelle non ne ha
// nessuno, provato con sviluppo\prove\prova_sottomenu.cpp; i sottomenu nemmeno). Prima solo italiano e inglese: con
// Windows in un'altra lingua Visualizza, Ordina per, Nuovo, Incolla... finivano tutte sotto "Altre opzioni" (revisione
// di Gemini 2.1b, audit B-02). Un testo che non corrisponde lascia la voce dov'era prima, sotto la freccia
inline bool uguale(const std::wstring& t, std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t == x) return true; return false; }
inline bool iniziaCon(const std::wstring& t, std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t.rfind(x, 0) == 0) return true; return false; }
#define FW_TAGLIA     L"taglia", L"cut", L"cortar", L"couper", L"ausschneiden", L"recortar", L"kes", L"قص", L"wytnij"
#define FW_COPIA      L"copia", L"copy", L"copiar", L"copier", L"kopieren", L"kopyala", L"نسخ", L"kopiuj"
#define FW_INCOLLA    L"incolla", L"paste", L"pegar", L"coller", L"einfügen", L"colar", L"yapıştır", L"لصق", L"wklej"
#define FW_RINOMINA   L"rinomina", L"rename", L"cambiar nombre", L"renommer", L"umbenennen", L"renomear", L"mudar o nome", L"yeniden adlandır", L"إعادة تسمية", L"zmień nazwę"
#define FW_CONDIVIDI  L"condividi", L"share", L"compartir", L"partager", L"teilen", L"compartilhar", L"partilhar", L"paylaş", L"مشاركة", L"udostępnij"
#define FW_ELIMINA    L"elimina", L"delete", L"eliminar", L"supprimer", L"löschen", L"excluir", L"sil", L"حذف", L"usuń"
#define FW_PROPRIETA  L"proprietà", L"properties", L"propiedades", L"propriétés", L"eigenschaften", L"propriedades", L"özellikler", L"خصائص", L"właściwości"
#define FW_VISTA      L"visualizza", L"view", L"ver", L"affichage", L"ansicht", L"exibir", L"görünüm", L"عرض", L"widok"
#define FW_ORDINA     L"ordina per", L"sort by", L"ordenar por", L"trier par", L"sortieren nach", L"classificar por", L"sıralama ölçütü", L"فرز حسب", L"sortuj według"
#define FW_GRUPPI     L"raggruppa per", L"group by", L"agrupar por", L"regrouper par", L"gruppieren nach", L"gruplama ölçütü", L"gruplandırma ölçütü", L"تجميع حسب", L"grupuj według"
#define FW_AGGIORNA   L"aggiorna", L"refresh", L"actualizar", L"actualiser", L"aktualisieren", L"atualizar", L"yenile", L"تحديث", L"odśwież"
#define FW_NUOVO      L"nuovo", L"new", L"nuevo", L"nouveau", L"neu", L"novo", L"yeni", L"جديد", L"nowy"
#define FW_ANNULLA    L"annulla", L"ripeti", L"undo", L"redo", L"deshacer", L"rehacer", L"annuler", L"rétablir", L"rückgängig", L"wiederholen", L"desfazer", L"refazer", L"anular", L"geri al", L"yinele", L"تراجع", L"cofnij", L"ponów"
#define FW_SCHERMO    L"impostazioni schermo", L"display settings", L"configuración de pantalla", L"paramètres d’affichage", L"paramètres d'affichage", L"anzeigeeinstellungen", L"configurações de exibição", L"definições de ecrã", L"görüntü ayarları", L"إعدادات العرض", L"ustawienia ekranu", L"ustawienia wyświetlania"
#define FW_PERSONAL   L"personalizza", L"personalize", L"personalizar", L"personnaliser", L"anpassen", L"kişiselleştir", L"تخصيص", L"personalizuj"
#define FW_APRI_CON   L"apri con", L"open with", L"abrir con", L"ouvrir avec", L"öffnen mit", L"abrir com", L"birlikte aç", L"فتح باستخدام", L"otwórz za pomocą"
#define FW_TERMINALE  L"apri nel terminale", L"open in terminal", L"abrir en terminal", L"ouvrir dans le terminal", L"in terminal öffnen", L"abrir no terminal", L"terminalde aç", L"otwórz w terminalu"

// pulsante della riga in cima (Taglia, Copia, Incolla, Rinomina, Condividi, Elimina), 0 se non lo e'
inline int pulsante(const std::wstring& verbo, const std::wstring& testo) {
    const std::wstring v = minuscolo(verbo), t = pulito(testo);
    if (v == L"cut" || uguale(t, {FW_TAGLIA})) return menu::I_TAGLIA;
    if (v == L"copy" || uguale(t, {FW_COPIA})) return menu::I_COPIA;
    if (v == L"paste" || uguale(t, {FW_INCOLLA})) return menu::I_INCOLLA;
    if (v == L"rename" || uguale(t, {FW_RINOMINA})) return menu::I_RINOMINA;
    if (v.find(L"modernshare") != std::wstring::npos || uguale(t, {FW_CONDIVIDI})) return menu::I_CONDIVIDI;
    if (v == L"delete" || uguale(t, {FW_ELIMINA})) return menu::I_ELIMINA;
    return 0;
}

// icona piccola della voce (menu::Icona), dal verbo o dal testo
inline int simbolo(const std::wstring& verbo, const std::wstring& testo) {
    const std::wstring v = minuscolo(verbo), t = pulito(testo);
    auto inizia = [&](std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t.rfind(x, 0) == 0) return true; return false; };
    auto contiene = [&](std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t.find(x) != std::wstring::npos) return true; return false; };
    if (v == L"properties" || uguale(t, {FW_PROPRIETA})) return menu::I_PROPRIETA;
    if (v == L"runas" || v == L"runasuser" || inizia({L"esegui come", L"run as"})) return menu::I_ADMIN;
    if (iniziaCon(t, {FW_TERMINALE})) return menu::I_TERMINALE;
    if (iniziaCon(t, {FW_APRI_CON})) return menu::I_APRI_CON;
    if (inizia({L"apri percorso", L"open file location", L"apri cartella", L"open folder"})) return menu::I_CARTELLA;
    if (v == L"open" || v == L"opennew" || v == L"explore" || inizia({L"apri", L"open"})) return menu::I_APRI;
    if (inizia({L"aggiungi a preferiti", L"add to favorites", L"rimuovi da preferiti", L"remove from favorites", L"aggiungi ad accesso rapido", L"pin to quick access"})) return menu::I_PREFERITI;
    if (inizia({L"aggiungi a start", L"pin to start", L"rimuovi da start", L"unpin from start"})) return menu::I_START;
    if (inizia({L"aggiungi alla barra", L"pin to taskbar", L"rimuovi dalla barra", L"unpin from taskbar"})) return menu::I_BARRA;
    if (v == L"copyaspath" || inizia({L"copia come percorso", L"copy as path"})) return menu::I_PERCORSO;
    if (contiene({L"copilot"})) return menu::I_COPILOT;
    if (v == L"edit" || inizia({L"modifica", L"edit"})) return menu::I_MODIFICA;
    if (contiene({L"zip", L"comprimi", L"compress", L"estrai", L"extract", L"winrar", L"7-zip"})) return menu::I_ZIP;
    if (v == L"view" || inizia({L"visualizza", L"view"}) || uguale(t, {FW_VISTA})) return menu::I_VISTA;
    if (v == L"arrange" || inizia({L"ordina", L"sort"}) || uguale(t, {FW_ORDINA})) return menu::I_ORDINA;
    if (v == L"groupby" || inizia({L"raggruppa", L"group"}) || uguale(t, {FW_GRUPPI})) return menu::I_GRUPPI;
    if (v == L"refresh" || inizia({L"aggiorna", L"refresh"}) || uguale(t, {FW_AGGIORNA})) return menu::I_AGGIORNA;
    if (v == L"undo" || v == L"redo" || iniziaCon(t, {FW_ANNULLA})) return menu::I_ANNULLA;
    if (inizia({L"nuovo", L"new"}) || uguale(t, {FW_NUOVO})) return menu::I_NUOVO;
    if (iniziaCon(t, {FW_SCHERMO})) return menu::I_SCHERMO;
    if (iniziaCon(t, {FW_PERSONAL})) return menu::I_PERSONALIZZA;
    if (inizia({L"invia a", L"send to", L"dare accesso", L"concedi accesso", L"give access"})) return menu::I_INVIA;
    if (v == L"link" || inizia({L"crea collegamento", L"create shortcut"})) return menu::I_COLLEGAMENTO;
    if (v == L"print" || inizia({L"stampa", L"print"})) return menu::I_STAMPA;
    if (contiene({L"defender", L"analizza", L"scan"})) return menu::I_SCUDO;
    if (inizia({L"imposta come sfondo", L"set as desktop background"})) return menu::I_SCHERMO;
    if (inizia({L"ripristina versioni", L"restore previous"})) return menu::I_ANNULLA;
    return 0;
}

// percorso del file selezionato, se e' uno solo. Dalla selezione presa col menu, non da quella di adesso: "Esegui come
// amministratore" non deve partire su un file scelto mentre la shell preparava il menu
inline std::wstring percorsoSelezionato(IShellItemArray* a) {
    std::wstring r;
    DWORD n = 0;
    if (a && SUCCEEDED(a->GetCount(&n)) && n == 1) {
        IShellItem* it = nullptr; LPWSTR s = nullptr;
        if (SUCCEEDED(a->GetItemAt(0, &it)) && it && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &s)) && s) { r = s; CoTaskMemFree(s); }
        if (it) it->Release();
    }
    return r;
}

// tutti i file selezionati (percorsi del file system; gli elementi virtuali, come "Questo PC", si saltano)
// Dalla selezione presa all'apertura del menu (a, vedi mostra): i percorsi si leggono solo scegliendo Condividi, non a
// ogni menu (prima fino a 500 letture anche per premere Esc, R20261121-120822-S3). Tutti o nessuno: oltre 500, o un
// elemento che non si legge, niente lista (Condividi ne riceveva una parte come se fosse tutto, R20261121-002818-S12)
inline std::vector<std::wstring> percorsiSelezionati(IShellItemArray* a) {
    std::vector<std::wstring> r;
    DWORD n = 0;
    if (!a || FAILED(a->GetCount(&n)) || n > 500) return r;
    for (DWORD i = 0; i < n; i++) {
        IShellItem* it = nullptr; LPWSTR s = nullptr;
        const bool letto = SUCCEEDED(a->GetItemAt(i, &it)) && it && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &s)) && s;
        if (letto) r.emplace_back(s);
        CoTaskMemFree(s);
        if (it) it->Release();
        if (!letto) { r.clear(); break; }
    }
    return r;
}

// indice dell'elemento con quel nome visualizzato, se e' uno solo (-1 se manca o se i nomi sono doppi)
inline int indiceUnico(IFolderView2* fv, const std::wstring& nome) {
    int indice = -1, quanti = 0, n = 0;
    if (!fv || nome.empty() || FAILED(fv->ItemCount(SVGIO_ALLVIEW, &n))) return -1;
    for (int i = 0; i < n && n < 20000 && quanti < 2; i++) {
        IShellItem* it = nullptr; LPWSTR s = nullptr;
        if (FAILED(fv->GetItem(i, IID_PPV_ARGS(&it))) || !it) continue;
        if (SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s) { if (nome == s) { indice = i; quanti++; } CoTaskMemFree(s); }
        it->Release();
    }
    return quanti == 1 ? indice : -1;
}

// Rinomina: l'elemento cliccato col tasto destro entra nella modifica del nome, nella vista (desktop o Esplora file).
// La voce "Rinomina" del menu della vista e' un comando interno di Esplora file: chiamata da qui risponde E_NOTIMPL e
// non fa niente. cliccato: l'indice dell'elemento del clic (-1 se non si sa). Prima si usava sempre quello col fuoco:
// con piu' elementi selezionati e il clic su uno gia' selezionato, FluidWin non sposta il fuoco, e la casella si apriva
// su un altro (provato: clic su Alfa, casella su Beta; Windows nelle stesse condizioni rinomina Alfa). Solo se non si
// sa quale e' stato cliccato si usa ancora il fuoco
inline bool rinomina(IFolderView2* fv, HWND radice, int cliccato) {
    int i = cliccato;
    if (!fv) return false;
    if (i < 0 && (FAILED(fv->GetFocusedItem(&i)) || i < 0) && (FAILED(fv->GetSelectedItem(-1, &i)) || i < 0)) return false;
    SetForegroundWindow(radice);   // (la casella del nome si apre solo nella finestra in primo piano)
    // (SVSI_EDIT da solo apre la casella sull'elemento col fuoco, qualunque sia i: provato. Prima il fuoco va
    // sull'elemento, come fa Windows al clic destro; la selezione resta com'e')
    if (cliccato >= 0) fv->SelectItem(i, SVSI_FOCUSED);
    return SUCCEEDED(fv->SelectItem(i, SVSI_EDIT));
}

// voce del menu compatto di Windows 11? (file: Apri, Apri con, Copia come percorso, Aggiungi a Preferiti, Modifica con,
// Apri nel Terminale...; sfondo: Visualizza, Ordina per, Raggruppa per, Aggiorna, Annulla, Nuovo, Impostazioni
// schermo, Personalizza...). Il resto va sotto la freccia
inline bool principale(const std::wstring& verbo, const std::wstring& testo, bool file) {
    const std::wstring v = minuscolo(verbo), t = pulito(testo);
    auto inizia = [&](std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t.rfind(x, 0) == 0) return true; return false; };
    auto uguale = [&](std::initializer_list<const wchar_t*> l) { for (auto x : l) if (t == x) return true; return false; };
    if (v == L"properties" || dettagli::uguale(t, {FW_PROPRIETA})) return true;
    if (iniziaCon(t, {FW_TERMINALE})) return true;
    if (file) {
        for (auto x : {L"open", L"opennew", L"openas", L"runas", L"openinnewtab", L"openinnewwindow", L"opennewwindow", L"opennewtab",
                       L"setdesktopwallpaper", L"copyaspath", L"pintohome", L"pintostartscreen", L"unpinfromstartscreen", L"taskbarpin", L"taskbarunpin",
                       L"opencontaining", L"play", L"preview"}) if (v == x) return true;
        if (uguale({L"apri", L"open", L"esegui come amministratore", L"run as administrator", L"copia come percorso", L"copy as path",
                    L"aggiungi a preferiti", L"add to favorites", L"rimuovi da preferiti", L"remove from favorites", L"riproduci", L"play"})) return true;
        if (iniziaCon(t, {FW_APRI_CON})) return true;
        if (inizia({L"apri con", L"open with", L"apri in ", L"open in ", L"apri percorso", L"open file location", L"imposta come sfondo", L"set as desktop background",
                    L"comprimi in", L"compress to", L"estrai tutto", L"extract all", L"aggiungi ad accesso rapido", L"pin to quick access", L"aggiungi a start", L"pin to start",
                    L"rimuovi da start", L"unpin from start", L"aggiungi alla barra", L"pin to taskbar", L"rimuovi dalla barra", L"unpin from taskbar",
                    L"modifica con", L"modifica nel", L"modifica in", L"edit with", L"edit in", L"chiedi a copilot", L"ask copilot", L"ruota", L"rotate"})) return true;
        return false;
    }
    for (auto x : {L"view", L"arrange", L"groupby", L"refresh", L"undo", L"redo", L"pastelink", L"display", L"personalize"}) if (v == x) return true;
    if (uguale({L"incolla collegamento", L"paste shortcut"})) return true;
    if (dettagli::uguale(t, {FW_VISTA}) || dettagli::uguale(t, {FW_ORDINA}) || dettagli::uguale(t, {FW_GRUPPI}) ||
        dettagli::uguale(t, {FW_AGGIORNA}) || dettagli::uguale(t, {FW_NUOVO})) return true;
    if (iniziaCon(t, {FW_SCHERMO}) || iniziaCon(t, {FW_PERSONAL}) || iniziaCon(t, {FW_ANNULLA})) return true;
    return false;
}

}  // namespace dettagli

// Un menu contestuale di Windows aperto adesso: su Windows 11 un ospite XAML in primo piano con i suoi pezzi (il menu e
// la barra dei pulsanti) in finestre che possiede, prima e altrove una finestra #32768
inline HWND menuWindowsAperto() {
    const HWND fg = GetForegroundWindow();
    wchar_t c[64] = L"";
    if (fg) GetClassNameW(fg, c, 64);
    struct Cerca { HWND ospite, trovato; } cerca{!wcsncmp(c, L"XamlExplorerHostIslandWindow", 28) ? fg : nullptr, nullptr};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        Cerca& q = *(Cerca*)l;
        if (!IsWindowVisible(h)) return TRUE;
        wchar_t k[16] = L""; GetClassNameW(h, k, 16);
        if ((q.ospite && GetWindow(h, GW_OWNER) == q.ospite) || !wcscmp(k, L"#32768")) { q.trovato = h; return FALSE; }
        return TRUE;
    }, (LPARAM)&cerca);
    return cerca.trovato;
}

// Un clic destro, dall'inizio alla fine. Il suo thread (corri) parla con Explorer; il thread principale mostra il menu e
// gli da' gli ordini. Dopo ogni avviso arrivato il principale deve rispondere con un ordine, o il thread resta in attesa
enum Avviso { A_FALLITO, A_MENU, A_CONDIVIDI, A_FATTO };   // wParam del messaggio al thread principale (A_FATTO: comando eseguito, solo dall'elenco delle app)
enum Ordine { O_NIENTE, O_SOTTOMENU, O_COMANDO, O_SENZA_CONDIVIDI, O_CHIUDI };
inline std::atomic<int> vive{0};        // thread aperti adesso
inline std::atomic<int> comandi{0};     // comandi in corso dentro FluidWin (non in Explorer): l'uscita li aspetta un po'
inline std::atomic<int> provaLenta{0};  // prove (--log): millisecondi di attesa in piu' nelle chiamate alla shell
inline std::atomic<int> provaPrima{0};  // prove (--log): attesa prima della selezione, solo per il prossimo clic
// Selezionare l'elemento e prendere il suo menu sono piu' chiamate a Explorer: due clic vicini sulla stessa finestra si
// potevano alternare, e il menu di un file finiva sull'altro (revisione della voce 374). Uno alla volta per finestra
// (due finestre con lo stesso posto si aspettano soltanto)
inline std::mutex& turno(HWND radice) { static std::array<std::mutex, 32> t; return t[((UINT_PTR)radice >> 1) % t.size()]; }
// L'app cliccata nell'elenco delle app: nome, avvio e giochi (con la voce "Sposta nei giochi") li scrive chi chiede il
// menu, il resto (eseguibile, AppUserModelID e argomenti del collegamento) il thread
struct App { std::wstring nome, avvio, exe, id, argomenti; bool giochi = false; };
static const UINT ID_APP_DOCK = 0x7F00, ID_APP_GIOCHI = 0x7EFF;   // voci nostre nel menu di un'app
struct Sessione {
    POINT pt{};
    std::unique_ptr<App> app;   // clic nell'elenco delle app di FluidWin, non in Explorer
    bool risposto = false;      // (solo del thread principale) il menu di quell'app e' arrivato, o non arrivera'
    std::atomic<bool> annullato{false};   // chiesto un altro menu: quello di quell'app non serve piu'
    std::function<void(const char*)> registro;
    HWND destinatario = nullptr; UINT messaggio = 0;
    // del thread principale: com'era il PC al momento del clic, per non aprire il menu quando non serve piu'
    ULONGLONG da = 0, azione = 0; unsigned pressioni = 0; HWND davanti = nullptr;
    // si e' fatto altro dopo questo clic? (da qualunque thread). Un clic superato non deve piu' toccare la selezione
    bool (*superato)(const Sessione&) = nullptr;
    bool vecchio() const { return superato && superato(*this); }
    // scritti dal thread prima dell'avviso, letti dal principale dopo
    std::vector<menu::Voce> voci; std::vector<std::wstring> condivisi; HWND radice = nullptr;

    HANDLE sveglia = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Sessione() = default;
    Sessione(const Sessione&) = delete;
    Sessione& operator=(const Sessione&) = delete;
    ~Sessione() { if (sveglia) CloseHandle(sveglia); }

    // dal thread principale
    void ordina(Ordine o, UINT cmd = 0) {
        { std::lock_guard<std::mutex> g(m); ordine = o; comando = cmd; ordinato = GetTickCount64(); }
        SetEvent(sveglia);
    }
    // Un sottomenu della shell si riempie prima di aprirlo. true: riempito. false: chiesto (uno alla volta), e quando e'
    // pronto un messaggio sveglia il ciclo del menu, che richiede. Non aspetta mai
    bool riempi(HMENU s) {
        {
            std::lock_guard<std::mutex> g(m);
            if (std::find(pronti.begin(), pronti.end(), s) != pronti.end()) return true;
            if (sotto) return false;
            ordine = O_SOTTOMENU; sotto = s;
        }
        SetEvent(sveglia);
        return false;
    }

    // dal thread del clic
    Ordine aspetta(UINT& cmd, HMENU& s) {
        for (;;) {
            {
                std::lock_guard<std::mutex> g(m);
                if (ordine != O_NIENTE) {
                    Ordine o = ordine; ordine = O_NIENTE; cmd = comando; s = sotto;
                    // scelto mentre Explorer era fermo su un sottomenu: molto dopo non si esegue piu', chi non ha visto
                    // succedere niente ha gia' fatto altro
                    if (o == O_COMANDO && GetTickCount64() - ordinato > 5000) { o = O_CHIUDI; if (registro) registro("tasto destro: comando arrivato troppo tardi, non eseguito"); }
                    return o;
                }
            }
            // (thread STA: intanto i messaggi di COM devono passare)
            if (MsgWaitForMultipleObjectsEx(1, &sveglia, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) return O_CHIUDI;
            MSG x; while (PeekMessageW(&x, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&x);
        }
    }
    void sottomenuFatto() { { std::lock_guard<std::mutex> g(m); pronti.push_back(sotto); sotto = nullptr; } PostMessageW(destinatario, WM_NULL, 0, 0); }
private:
    std::mutex m; Ordine ordine = O_NIENTE; UINT comando = 0; HMENU sotto = nullptr; ULONGLONG ordinato = 0;
    std::vector<HMENU> pronti;   // sottomenu gia' riempiti (sotto: quello che si sta riempiendo)
};
using Presa = std::shared_ptr<Sessione>;
inline bool avvisa(const Presa& s, Avviso a) {
    auto* p = new Presa(s);
    if (consegna::posta(s->destinatario, s->messaggio, a, p)) return true;
    delete p;
    return false;
}

// Un comando puo' tornare prima di aver finito: una finestra non modale sua, o un lavoro che tiene il riferimento di
// questo thread (SHGetThreadRef, vedi comincia). Senza messaggi, o a thread finito, si perderebbe. prima: il conto del
// riferimento prima del comando (il menu stesso puo' tenerne uno). nostra: la proprietaria invisibile, se c'e'
struct Trattenuto { LONG conto = 0; IUnknown* rif = nullptr; LONG adesso() { return InterlockedCompareExchange(&conto, 0, 0); } };
inline Trattenuto*& trattenuto() { static thread_local Trattenuto* t = nullptr; return t; }
inline void attendiComando(HWND nostra, LONG prima, const std::function<void(const char*)>& registro) {
    struct Cerca { HWND nostra; DWORD thread; bool altra; };
    Trattenuto* const t = trattenuto();
    const ULONGLONG t0 = GetTickCount64();
    bool finestra = false, lavoro = false;
    for (;;) {
        MSG x; while (PeekMessageW(&x, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&x); DispatchMessageW(&x); }
        // finestre del comando: di questo thread, o di un altro nostro (la shell apre cosi' certe finestre) ma con la
        // nostra come proprietaria
        Cerca c{nostra, GetCurrentThreadId(), false};
        EnumWindows([](HWND h, LPARAM l) -> BOOL {
            Cerca* c = (Cerca*)l;
            DWORD pid = 0;
            const DWORD th = GetWindowThreadProcessId(h, &pid);
            if (h == c->nostra || pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
            bool sua = th == c->thread;
            for (HWND p = GetWindow(h, GW_OWNER); p && c->nostra && !sua; p = GetWindow(p, GW_OWNER)) sua = p == c->nostra;
            if (sua) { c->altra = true; return FALSE; }
            return TRUE;
        }, (LPARAM)&c);
        // (una finestra la chiude l'utente, quando vuole; un lavoro ha un minuto)
        const bool lav = t && t->rif && t->adesso() > prima && GetTickCount64() - t0 < 60000;
        finestra = finestra || c.altra; lavoro = lavoro || lav;
        // senza finestre la nostra non deve restare davanti: quello che si scrive andrebbe perso
        if (!c.altra && nostra && IsWindowVisible(nostra)) ShowWindow(nostra, SW_HIDE);
        if (!c.altra && !lav) break;
        MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    if ((finestra || lavoro) && registro) {
        char b[140]; snprintf(b, 140, "tasto destro: comando finito dopo altri %llu ms (finestra %d, lavoro %d)", (unsigned long long)(GetTickCount64() - t0), finestra, lavoro);
        registro(b);
    }
}

// Esegue la voce cmd del menu della shell (dal thread del clic)
inline HRESULT esegui(IContextMenu* cm, UINT cmd, HWND radice, POINT pt, const std::function<void(const char*)>& registro, HWND nostra = nullptr) {
    CMINVOKECOMMANDINFOEX ci{}; ci.cbSize = sizeof(ci); ci.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    ci.hwnd = radice; ci.lpVerb = MAKEINTRESOURCEA(cmd - 1); ci.lpVerbW = MAKEINTRESOURCEW(cmd - 1);
    ci.nShow = SW_SHOWNORMAL; ci.ptInvoke = pt;
    // Il menu di una vista vive in Explorer (cm e' un collegamento: solo quelli hanno IClientSecurity), e li' gira anche
    // il comando. Se girasse qui, l'uscita lo aspetta e gli appunti devono restare dopo il thread
    IClientSecurity* lontano = nullptr;
    const bool qui = FAILED(cm->QueryInterface(IID_PPV_ARGS(&lontano))) || !lontano;
    if (lontano) lontano->Release();
    if (qui) { comandi++; ci.fMask |= CMIC_MASK_NOASYNC; }   // (in Explorer no: fermerebbe la sua finestra fino all'avvio finito)
    const LONG prima = trattenuto() ? trattenuto()->adesso() : 0;
    const HRESULT hr = cm->InvokeCommand((CMINVOKECOMMANDINFO*)&ci);
    if (qui) { OleFlushClipboard(); attendiComando(nostra, prima, registro); comandi--; if (registro) registro("tasto destro: comando eseguito dentro FluidWin"); }
    return hr;
}

// Il menu di una vista vive in Explorer: Windows ne fa una copia qui, con le icone delle voci, e quelle non le libera piu'
// nessuno (misurato: +12 oggetti GDI in QueryContextMenu, ancora li' dopo DestroyMenu e l'ultimo Release; il limite di un
// processo e' 10000). FluidWin disegna icone sue: a menu finito si liberano. Solo per un menu di un altro processo: in
// uno di questo le icone sono delle estensioni, che le riusano
inline void iconeDi(HMENU m, std::vector<HBITMAP>& icone, int livello = 0) {
    for (int i = 0, n = GetMenuItemCount(m); i < n && livello < 6; i++) {
        MENUITEMINFOW v{}; v.cbSize = sizeof(v); v.fMask = MIIM_BITMAP | MIIM_SUBMENU | MIIM_CHECKMARKS;
        if (!GetMenuItemInfoW(m, i, TRUE, &v)) continue;
        for (HBITMAP b : {v.hbmpItem, v.hbmpChecked, v.hbmpUnchecked})
            if ((UINT_PTR)b > (UINT_PTR)HBMMENU_POPUP_MINIMIZE && b != HBMMENU_CALLBACK && std::find(icone.begin(), icone.end(), b) == icone.end()) icone.push_back(b);   // (sotto: icone di sistema)
        if (v.hSubMenu) iconeDi(v.hSubMenu, icone, livello + 1);
    }
}

// Un sottomenu della shell ("Invia a", "Apri con", "Nuovo") si riempie solo quando sta per aprirsi
inline void riempiSotto(IContextMenu2* cm2, IContextMenu3* cm3, HMENU s) {
    if (const int p = provaLenta) Sleep((DWORD)p);
    if (cm3) { LRESULT r = 0; cm3->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)s, 0, &r); }
    else if (cm2) cm2->HandleMenuMsg(WM_INITMENUPOPUP, (WPARAM)s, 0);
}

// Proprietaria per le finestre aperte da un comando dell'elenco delle app: nostra, invisibile, del thread del clic. Con
// l'elenco stesso, che e' del thread principale, una domanda ("Crea collegamento") lo lasciava disabilitato anche dopo
// averlo riaperto, e Windows univa l'input dei due thread: un comando fermo poteva fermare anche il principale. Sta
// davanti, perche' una richiesta di amministratore di chi non e' davanti si apre ridotta a icona (voce 373)
inline HWND proprietaria(HWND elenco) {
    RECT r{}; GetWindowRect(elenco, &r);   // (al centro dell'elenco: li' si aprono le domande)
    const HWND h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"STATIC", L"", WS_POPUP, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 1, 1,
                                   nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!h) return nullptr;
    SetLayeredWindowAttributes(h, 0, 0, LWA_ALPHA);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    return h;
}

// Il menu di un'app dell'elenco delle app (dock::Motore::menuApp): quello di Windows, con in cima le voci di FluidWin.
// false: Windows non lo da'
inline bool corriApp(const Presa& presa) {
    Sessione& s = *presa;
    App& a = *s.app;
    IShellItem* it = nullptr;
    if (FAILED(SHCreateItemFromParsingName(a.avvio.c_str(), nullptr, IID_PPV_ARGS(&it)))) return false;
    IContextMenu* cm = nullptr;
    it->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&cm));
    // eseguibile e AppUserModelID dell'app, per il collegamento nel dock
    IShellItem2* it2 = nullptr;
    if (SUCCEEDED(it->QueryInterface(IID_PPV_ARGS(&it2)))) {
        const auto leggi = [it2](const PROPERTYKEY& k, std::wstring& dove) {
            LPWSTR t = nullptr;
            if (SUCCEEDED(it2->GetString(k, &t)) && t) { dove = t; CoTaskMemFree(t); }
        };
        leggi(PKEY_Link_TargetParsingPath, a.exe); leggi(PKEY_AppUserModel_ID, a.id); leggi(PKEY_Link_Arguments, a.argomenti);
        it2->Release();
    }
    it->Release();
    if (!cm) return false;
    bool ok = false;
    HMENU m = CreatePopupMenu();
    if (const int p = provaLenta) Sleep((DWORD)p);
    const HRESULT hrQ = s.annullato ? E_ABORT : cm->QueryContextMenu(m, 0, 1, ID_APP_GIOCHI - 1, CMF_NORMAL);
    // (come in corri: con un errore di una sola estensione le voci ci sono lo stesso)
    if (FAILED(hrQ) && s.registro) { char b[100]; snprintf(b, 100, "menu dell'app: la shell risponde 0x%08lx, voci %d", (unsigned long)hrQ, GetMenuItemCount(m)); s.registro(b); }
    if (SUCCEEDED(hrQ) || GetMenuItemCount(m) > 0) {
        IContextMenu2* cm2 = nullptr; IContextMenu3* cm3 = nullptr;
        cm->QueryInterface(IID_PPV_ARGS(&cm2)); cm->QueryInterface(IID_PPV_ARGS(&cm3));
        // le voci di Windows, disegnate da noi; in cima il nome dell'app e "Aggiungi al dock"
        s.voci = {menu::titolo(a.nome), menu::voce(testi::t(L"Aggiungi al dock", L"Add to dock"), ID_APP_DOCK)};
        if (a.giochi) s.voci.push_back(menu::voce(testi::t(L"Sposta nei giochi", L"Move to Games"), ID_APP_GIOCHI));
        // "Disinstalla" (la voce di Windows, per le app dello Store e per le altre) in cima, subito visibile
        UINT idDisinstalla = 0;
        for (int i = 0; i < GetMenuItemCount(m) && !idDisinstalla; i++) {
            const UINT id = GetMenuItemID(m, i);
            if (id == (UINT)-1 || id == 0) continue;
            wchar_t v[64] = L"";
            if (SUCCEEDED(cm->GetCommandString(id - 1, GCS_VERBW, nullptr, (LPSTR)v, 64)) && !_wcsicmp(v, L"Uninstall")) idDisinstalla = id;
        }
        if (idDisinstalla) s.voci.push_back(menu::voce(testi::t(L"Disinstalla…", L"Uninstall…"), idDisinstalla));
        s.voci.push_back(menu::separatore());
        for (auto& v : menu::daHmenu(m)) if (v.id != idDisinstalla || v.separatore) s.voci.push_back(v);
        ok = true;
        UINT cmd = 0; HMENU daRiempire = nullptr;
        if (avvisa(presa, A_MENU)) {
            Ordine o;
            while ((o = s.aspetta(cmd, daRiempire)) == O_SOTTOMENU) { riempiSotto(cm2, cm3, daRiempire); s.sottomenuFatto(); }
            if (o == O_COMANDO && cmd > 0) {
                const HWND padrona = proprietaria(s.radice);
                const HRESULT hr = esegui(cm, cmd, padrona, s.pt, s.registro, padrona);
                if (FAILED(hr) && s.registro) { char b[80]; snprintf(b, 80, "menu dell'app: comando non eseguito (0x%08lx)", (unsigned long)hr); s.registro(b); }
                avvisa(presa, A_FATTO);
                if (padrona) DestroyWindow(padrona);
            }
        }
        if (cm3) cm3->Release();
        if (cm2) cm2->Release();
    }
    DestroyMenu(m);
    cm->Release();
    return ok;
}

// Prepara il menu di FluidWin per il clic di s, lo consegna e fa quello che si e' scelto.
// false: non si e' potuto (FluidWin rimanda il clic a Windows)
inline bool corri(const Presa& presa) {
    using namespace dettagli;
    Sessione& s = *presa;
    const POINT pt = s.pt;
    const auto& registro = s.registro;
    // tempi delle parti lente (nel registro): trovare la vista, l'elemento, il menu della shell (estensioni delle app)
    LARGE_INTEGER fq, c0; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&c0);
    auto ms = [&]() { LARGE_INTEGER c; QueryPerformanceCounter(&c); return (int)((c.QuadPart - c0.QuadPart) * 1000 / fq.QuadPart); };
    int tVista = 0, tElemento = 0, tShell = 0;
    HWND sotto = WindowFromPoint(pt);
    if (!sotto || !vistaShell(pt)) {
        if (registro) {
            wchar_t c[64] = L"", p[64] = L"", r[64] = L"";
            if (sotto) { GetClassNameW(sotto, c, 64); GetClassNameW(GetParent(sotto), p, 64); GetClassNameW(GetAncestor(sotto, GA_ROOT), r, 64); }
            char b[260]; snprintf(b, 260, "tasto destro: %ld,%ld non e' una vista di file (%ls in %ls, finestra %ls)", pt.x, pt.y, c, p, r); registro(b);
        }
        return false;
    }
    HWND radice = GetAncestor(sotto, GA_ROOT);
    s.radice = radice;
    if (const HWND aperto = menuWindowsAperto()) {
        // Un menu di Windows ancora aperto (le voci classiche, un'altra app): il clic se l'e' preso il gancio, quindi
        // Windows non sa di doverlo chiudere. Restava sotto il nostro, che lo mostrava riflesso nel vetro. Si chiude da
        // solo quando la finestra sotto torna davanti (misurato 13-15 ms); quelli classici con WM_CANCELMODE
        GUITHREADINFO g{}; g.cbSize = sizeof(g);
        // (il thread del menu, non quello in primo piano: un menu dell'area di notifica puo' essere di un'app dietro)
        if (GetGUIThreadInfo(GetWindowThreadProcessId(aperto, nullptr), &g) && (g.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE)) && g.hwndMenuOwner) PostMessageW(g.hwndMenuOwner, WM_CANCELMODE, 0, 0);
        SetForegroundWindow(radice);
        const int t0 = ms();
        bool chiuso = false;
        while (!(chiuso = !menuWindowsAperto()) && ms() - t0 < 200) Sleep(5);
        if (chiuso) DwmFlush();   // (via anche dallo schermo, che il vetro sta per copiare)
        if (registro) { char b[120]; snprintf(b, 120, "tasto destro: menu di Windows aperto, %s in %d ms", chiuso ? "chiuso" : "NON chiuso", ms() - t0); registro(b); }
    }
    wchar_t rc[64] = L""; GetClassNameW(radice, rc, 64);
    const bool desktop = wcscmp(rc, L"CabinetWClass") != 0;
    IShellView* sv = vistaDi(sotto, desktop);
    if (!sv) { if (registro) registro("tasto destro: vista della shell non trovata, menu di Windows"); return false; }
    tVista = ms();
    if (const int p = provaPrima.exchange(0)) Sleep((DWORD)p);
    // (a passi brevi: con Explorer fermo sul clic di prima, uno superato non resta qui ad aspettare)
    std::unique_lock<std::mutex> mioTurno(turno(radice), std::try_to_lock);
    while (!mioTurno.owns_lock() && !s.vecchio()) { Sleep(10); (void)mioTurno.try_lock(); }
    if (s.vecchio()) { sv->Release(); if (registro) registro("tasto destro: clic superato, la selezione non si tocca"); return false; }
    bool ok = false;
    IFolderView2* fv = nullptr;
    sv->QueryInterface(IID_PPV_ARGS(&fv));
    std::wstring nome;
    int cosa = 0, indiceDesktop = -1;
    // l'elemento del clic per UI Automation (Esplora file), tenuto fino alla fine: con due nomi uguali (estensioni
    // nascoste) e' l'unico modo di sapere quale e' stato cliccato (vedi Rinomina). Rilasciato a ogni uscita
    struct ElementoClic { IUIAutomationSelectionItemPattern* p = nullptr; ~ElementoClic() { if (p) p->Release(); } } selClic;
    bool msaaRisposto = false;
    if (desktop) {
        // desktop: UI Automation non vede le icone come elementi. Si chiede a Windows quale icona c'e' sotto il punto
        // (MSAA, AccessibleObjectFromPoint: la forma vera di icona e nome). Prima si confrontava il punto con il
        // rettangolo GetItemPosition + GetSpacing, che non e' quello dell'icona: misurato su un'icona del desktop
        // (sviluppo\prove\prova_icone_desktop.cpp), su 1295 punti 96 erano dell'icona ma FluidWin dava il menu dello
        // sfondo, e 298 erano vuoti ma davano il menu del file (audit 1.5.0, B-01). L'indice di MSAA (da 1) e' quello
        // della lista; si controlla col nome. Se MSAA non risponde (o il nome non torna) resta il rettangolo di prima.
        // Icone nascoste (sotto il punto la vista stessa, vedi vistaShell): nessuna icona si vede, quindi e' sempre lo
        // sfondo, anche dove un'icona nascosta ha ancora la sua posizione (il rettangolo avrebbe dato il menu del file)
        wchar_t sc[64] = L""; GetClassNameW(sotto, sc, 64);
        const bool iconeNascoste = !wcscmp(sc, L"SHELLDLL_DefView");
        if (iconeNascoste) { msaaRisposto = true; if (registro) registro("tasto destro: desktop con le icone nascoste, menu dello sfondo"); }
        if (fv && !iconeNascoste) {
            using FnPunto = HRESULT (WINAPI*)(POINT, IAccessible**, VARIANT*);
            using FnFinestra = HRESULT (WINAPI*)(IAccessible*, HWND*);
            static const HMODULE oleacc = LoadLibraryExW(L"oleacc.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);   // (solo da System32, non dalla cartella dell'exe; sempre in Windows; mai liberata: vive quanto FluidWin)
            static const auto daPunto = oleacc ? reinterpret_cast<FnPunto>(GetProcAddress(oleacc, "AccessibleObjectFromPoint")) : nullptr;
            static const auto finestraDi = oleacc ? reinterpret_cast<FnFinestra>(GetProcAddress(oleacc, "WindowFromAccessibleObject")) : nullptr;
            IAccessible* acc = nullptr; VARIANT figlio; VariantInit(&figlio);
            const HRESULT hrPunto = daPunto && finestraDi ? daPunto(pt, &acc, &figlio) : E_NOTIMPL;
            if (registro) {
                HWND di = nullptr; if (acc) finestraDi(acc, &di);
                char b[160]; snprintf(b, 160, "tasto destro: desktop, MSAA 0x%08lx, finestra %s, figlio vt %d valore %ld", (unsigned long)hrPunto,
                                     di == sotto ? "giusta" : "un'altra", (int)figlio.vt, figlio.vt == VT_I4 ? (long)figlio.lVal : -1L);
                registro(b);
            }
            if (SUCCEEDED(hrPunto) && acc) {
                HWND di = nullptr; finestraDi(acc, &di);
                if (di == sotto) {
                    if (figlio.vt == VT_I4 && figlio.lVal > 0) {
                        BSTR b = nullptr; int n = 0;
                        IShellItem* it = nullptr; LPWSTR s = nullptr;
                        const int i = figlio.lVal - 1;
                        if (SUCCEEDED(acc->get_accName(figlio, &b)) && b && SUCCEEDED(fv->ItemCount(SVGIO_ALLVIEW, &n)) && i < n &&
                            SUCCEEDED(fv->GetItem(i, IID_PPV_ARGS(&it))) && it && SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s && !wcscmp(s, b)) {
                            indiceDesktop = i; msaaRisposto = true;
                        }
                        CoTaskMemFree(s); if (it) it->Release(); SysFreeString(b);
                    } else if (figlio.vt == VT_I4 && figlio.lVal == CHILDID_SELF) msaaRisposto = true;   // lo sfondo, fra le icone
                }
                VariantClear(&figlio); acc->Release();
            }
        }
        POINT pc = pt; ScreenToClient(sotto, &pc);
        POINT passo{}; if (fv && !msaaRisposto) fv->GetSpacing(&passo);
        int n = 0; if (fv && !msaaRisposto) fv->ItemCount(SVGIO_ALLVIEW, &n);
        for (int i = 0; i < n && i < 5000 && passo.x > 0; i++) {
            PITEMID_CHILD pid = nullptr; POINT pos{};
            if (FAILED(fv->Item(i, &pid)) || !pid) continue;
            const bool c = SUCCEEDED(fv->GetItemPosition(pid, &pos));
            CoTaskMemFree(pid);
            if (c && pc.x >= pos.x && pc.x < pos.x + passo.x && pc.y >= pos.y && pc.y < pos.y + passo.y) { indiceDesktop = i; break; }
        }
        cosa = indiceDesktop >= 0 ? 1 : 0;
    } else {
        IUIAutomationSelectionItemPattern* sel = nullptr;
        cosa = sottoIlPunto(pt, nome, &sel);
        // (UI Automation guarda lo schermo di adesso: se intanto un'altra finestra ha coperto il punto, l'elemento e' suo)
        if (cosa >= 0 && (WindowFromPoint(pt) != sotto || s.vecchio())) cosa = -1;
        if (cosa < 0) { if (sel) sel->Release(); if (fv) fv->Release(); sv->Release(); if (registro) registro("tasto destro: punto non riconosciuto, menu di Windows"); return false; }
        // Esplora file: l'elemento lo seleziona direttamente UI Automation, come un clic (gia' selezionato: resta la
        // selezione com'e', anche di piu' file). Prima si cercava il nome fra tutti gli elementi della cartella, uno per
        // uno attraverso Esplora file: con migliaia di file passava piu' di un secondo
        if (cosa == 1 && sel) {
            BOOL gia = FALSE;
            if (SUCCEEDED(sel->get_CurrentIsSelected(&gia)) && (gia || SUCCEEDED(sel->Select()))) cosa = 2;   // 2: selezionato
        }
        selClic.p = sel;   // (lo rilascia selClic)
    }
    int indiceClic = indiceDesktop;   // l'elemento del clic nella vista, quando lo si conosce
    if (cosa == 2) cosa = 1;
    else if (cosa == 1 && indiceDesktop >= 0) {
        DWORD stato = 0; PITEMID_CHILD pid = nullptr;
        if (SUCCEEDED(fv->Item(indiceDesktop, &pid)) && pid) { fv->GetSelectionState(pid, &stato); CoTaskMemFree(pid); }
        if (!(stato & SVSI_SELECT) && (s.vecchio() || FAILED(fv->SelectItem(indiceDesktop, SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_FOCUSED)))) {
            fv->Release(); sv->Release();   // (come sotto: niente menu su una selezione che non e' quella del clic, S3)
            if (registro) registro("tasto destro: selezione sul desktop non riuscita, menu di Windows");
            return false;
        }
    } else if (cosa == 1) {
        // l'elemento col nome visto da UI Automation; se non e' gia' fra i selezionati diventa l'unico selezionato
        int indice = -1, quanti = 0;
        if (fv) {
            int n = 0; fv->ItemCount(SVGIO_ALLVIEW, &n);
            for (int i = 0; i < n && n < 20000; i++) {
                IShellItem* it = nullptr;
                if (FAILED(fv->GetItem(i, IID_PPV_ARGS(&it))) || !it) continue;
                LPWSTR s = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &s)) && s) { if (nome == s) { indice = i; quanti++; } CoTaskMemFree(s); }
                it->Release();
            }
        }
        if (indice < 0 || quanti != 1) {   // nomi doppi (estensioni nascoste) o non trovato: meglio il menu di Windows
            if (fv) fv->Release();
            sv->Release();
            if (registro) registro(quanti > 1 ? "tasto destro: piu' file con lo stesso nome, menu di Windows" : "tasto destro: file non trovato, menu di Windows");
            return false;
        }
        DWORD stato = 0;
        PITEMID_CHILD pid = nullptr;
        if (SUCCEEDED(fv->Item(indice, &pid)) && pid) { fv->GetSelectionState(pid, &stato); CoTaskMemFree(pid); }
        // selezione non riuscita (il file e' sparito intanto): il menu di Windows. Prima il menu di FluidWin restava sul
        // file selezionato prima, e "Elimina" poteva colpire quello (R20261121-002818-S3)
        indiceClic = indice;
        if (!(stato & SVSI_SELECT) && (s.vecchio() || FAILED(fv->SelectItem(indice, SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_FOCUSED)))) {
            fv->Release(); sv->Release();
            if (registro) registro("tasto destro: selezione non riuscita, menu di Windows");
            return false;
        }
    }
    tElemento = ms();
    IContextMenu* cm = nullptr;
    const HRESULT hrMenu = sv->GetItemObject(cosa == 1 ? SVGIO_SELECTION : SVGIO_BACKGROUND, IID_PPV_ARGS(&cm));
    // (le tre uscite verso il menu di Windows che prima non lasciavano traccia: menu della shell non dato, non riempito,
    // vuoto. Viste provando Rinomina con piu' elementi selezionati in Esplora file)
    if ((FAILED(hrMenu) || !cm) && registro) { char b[120]; snprintf(b, 120, "tasto destro: menu della shell non ottenuto (0x%08lx), menu di Windows", (unsigned long)hrMenu); registro(b); }
    // la selezione per Condividi presa insieme al menu della shell (non dopo: Explorer puo' cambiarla intanto, e il menu
    // restava di A con Condividi su B, R20261121-120822 su S4). Solo l'elenco degli elementi: i percorsi dopo
    IShellItemArray* selezione = nullptr;
    if (cm && cosa == 1 && fv && FAILED(fv->GetSelection(FALSE, &selezione))) selezione = nullptr;
    // il menu e' davvero quello del file cliccato? Se intanto la selezione e' cambiata (una freccia, un altro programma)
    // l'elemento del clic non e' piu' selezionato: niente menu, o "Elimina" colpirebbe un altro file
    if (cm && cosa == 1) {
        bool suo = false;
        if (indiceClic >= 0) {
            DWORD stato = 0; PITEMID_CHILD pid = nullptr;
            if (fv && SUCCEEDED(fv->Item(indiceClic, &pid)) && pid) { suo = SUCCEEDED(fv->GetSelectionState(pid, &stato)) && (stato & SVSI_SELECT); CoTaskMemFree(pid); }
        } else if (selClic.p) { BOOL si = FALSE; suo = SUCCEEDED(selClic.p->get_CurrentIsSelected(&si)) && si; }
        if (!suo || s.vecchio()) {
            if (registro) registro("tasto destro: la selezione e' cambiata mentre si preparava il menu, non si apre");
            cm->Release(); cm = nullptr;
        }
    }
    mioTurno.unlock();
    if (cm) {
        HMENU m = CreatePopupMenu();
        if (const int p = provaLenta) Sleep((DWORD)p);
        const HRESULT hrQ = cm->QueryContextMenu(m, 0, 1, 0x7EFF, CMF_NORMAL | CMF_CANRENAME);
        // Riempito ma con un errore: succede quando si lamenta una delle estensioni (0x80070057, un'icona del desktop
        // su undici sempre e altre due ogni tanto). Le voci sono le stesse, con gli stessi numeri, di quando risponde
        // bene (confrontate): vale il menu, non il codice. Prima il clic tornava a Windows
        const bool pieno = GetMenuItemCount(m) > 0;
        if (FAILED(hrQ) && registro) { char b[140]; snprintf(b, 140, "tasto destro: la shell risponde 0x%08lx, %s", (unsigned long)hrQ, pieno ? "ma il menu c'e': si usa" : "menu vuoto, menu di Windows"); registro(b); }
        if (SUCCEEDED(hrQ) || pieno) {
            tShell = ms();
            IContextMenu2* cm2 = nullptr; IContextMenu3* cm3 = nullptr;
            cm->QueryInterface(IID_PPV_ARGS(&cm2)); cm->QueryInterface(IID_PPV_ARGS(&cm3));
            // come il menu di Windows 11: pulsanti in cima, voci principali (Proprieta' per ultima), poi sotto la
            // freccia tutte le altre, nell'ordine di Windows (i sottomenu restano sottomenu)
            std::vector<menu::Voce> pulsanti, principali, proprieta, altre;
            for (auto& v : menu::daHmenu(m)) {
                if (v.titolo) continue;
                if (v.separatore) { if (!altre.empty() && !altre.back().separatore) altre.push_back(v); continue; }
                wchar_t verbo[128] = L"";
                if (v.id > 0 && !v.sotto && FAILED(cm->GetCommandString(v.id - 1, GCS_VERBW, nullptr, (LPSTR)verbo, 128))) verbo[0] = 0;
                if (const int q = pulsante(verbo, v.testo)) { v.pulsante = q; pulsanti.push_back(v); continue; }
                v.simbolo = simbolo(verbo, v.testo);
                if (!wcscmp(verbo, L"properties") || dettagli::uguale(pulito(v.testo), {FW_PROPRIETA})) { proprieta.push_back(v); continue; }
                if (principale(verbo, v.testo, cosa == 1)) principali.push_back(v);
                else { v.extra = true; altre.push_back(v); }
            }
            while (!altre.empty() && altre.back().separatore) altre.pop_back();
            // "Esegui come amministratore" sempre, per programmi, script e collegamenti (Windows a volte lo mette solo
            // fra le altre opzioni, a volte per niente): se c'e' sotto la freccia sale fra le principali, se manca lo
            // aggiunge FluidWin (ShellExecute "runas" sul file)
            const UINT ID_ADMIN = 0x7F00;
            std::wstring file = cosa == 1 ? percorsoSelezionato(selezione) : L"";
            if (!file.empty()) {
                std::wstring est = file.substr(file.find_last_of(L'.') == std::wstring::npos ? file.size() : file.find_last_of(L'.'));
                est = minuscolo(est);
                const bool programma = est == L".exe" || est == L".lnk" || est == L".bat" || est == L".cmd" || est == L".msi" || est == L".com";
                bool c = false;
                for (auto& x : principali) if (x.simbolo == menu::I_ADMIN) c = true;
                for (size_t k = 0; k < altre.size() && !c; k++) if (altre[k].simbolo == menu::I_ADMIN) {
                    menu::Voce x = altre[k]; x.extra = false; altre.erase(altre.begin() + k); c = true;
                    principali.insert(principali.begin() + std::min<size_t>(1, principali.size()), x);
                }
                if (programma && !c) {
                    menu::Voce x = menu::voce(testi::t(L"Esegui come amministratore", L"Run as administrator"), ID_ADMIN);
                    x.simbolo = menu::I_ADMIN;
                    principali.insert(principali.begin() + std::min<size_t>(1, principali.size()), x);
                }
            } else file.clear();
            for (auto& x : altre) x.extra = true;
            // l'ordine dei pulsanti come in Windows 11
            std::stable_sort(pulsanti.begin(), pulsanti.end(), [](const menu::Voce& x, const menu::Voce& y) {
                static const int ordine[] = {0, 1, 2, 3, 4, 5, 6};   // I_TAGLIA, I_COPIA, I_INCOLLA, I_RINOMINA, I_CONDIVIDI, I_ELIMINA
                return ordine[x.pulsante] < ordine[y.pulsante];
            });
            std::vector<menu::Voce> voci = pulsanti;
            for (auto& v : principali) voci.push_back(v);
            if (!proprieta.empty()) { if (!principali.empty()) voci.push_back(menu::separatore()); for (auto& v : proprieta) voci.push_back(v); }
            for (auto& v : altre) voci.push_back(v);
            if (voci.empty() && registro) registro("tasto destro: menu della shell senza voci, menu di Windows");
            if (!voci.empty()) {
                ok = true;
                if (registro) {
                    char b[200];
                    snprintf(b, 200, "tasto destro: menu di FluidWin (%s) in %d ms: vista %d, elemento %d, menu della shell %d, voci %d",
                             cosa == 1 ? "file" : "sfondo", ms(), tVista, tElemento - tVista, tShell - tElemento, ms() - tShell);
                    registro(b);
                }
                // il menu lo mostra il thread principale; qui si aspetta che cosa si e' scelto
                s.voci = voci;
                UINT cmd = 0; HMENU daRiempire = nullptr;
                if (avvisa(presa, A_MENU)) {
                    Ordine o;
                    while ((o = s.aspetta(cmd, daRiempire)) == O_SOTTOMENU) { riempiSotto(cm2, cm3, daRiempire); s.sottomenuFatto(); }
                    if (o != O_COMANDO) cmd = 0;
                }
                // Rinomina e Condividi: comandi interni di Esplora file, che chiamati da un altro processo non fanno
                // niente (provato: Rinomina E_NOTIMPL, Condividi nessuna finestra). Li fa FluidWin (vedi rinomina e
                // condividi.h); se non riesce prova comunque il comando del menu
                int quale = 0;
                for (const auto& x : voci) if (x.id == cmd && cmd > 0) { quale = x.pulsante; break; }
                bool fatto = false;
                if (quale == menu::I_RINOMINA) {
                    // l'elemento del clic: sul desktop gia' noto; in Esplora file cercato per nome solo ora (nomi doppi
                    // o non trovato: -1, e vale il fuoco come prima)
                    int cliccato = cosa != 1 ? -1 : indiceDesktop >= 0 ? indiceDesktop : indiceUnico(fv, nome);
                    // nomi doppi (estensioni nascoste: "relazione" .docx e .pdf, tutti e due selezionati): prima valeva il
                    // fuoco, che poteva essere l'altro file (revisione di Gemini 2.1a). L'elemento del clic lo sa UI
                    // Automation: diventa l'unico selezionato (come fa Windows rinominando) e il suo indice e' la selezione
                    if (cliccato < 0 && cosa == 1 && indiceDesktop < 0 && selClic.p && fv && SUCCEEDED(selClic.p->Select())) {
                        int quanti = 0, i = -1;
                        if (SUCCEEDED(fv->ItemCount(SVGIO_SELECTION, &quanti)) && quanti == 1 && SUCCEEDED(fv->GetSelectedItem(-1, &i)) && i >= 0) cliccato = i;
                        if (registro) registro(cliccato >= 0 ? "tasto destro: rinomina, nomi doppi: l'elemento del clic da UI Automation" : "tasto destro: rinomina, nomi doppi: elemento del clic non ritrovato, vale il fuoco");
                    }
                    fatto = rinomina(fv, radice, cliccato);
                    if (registro) registro(fatto ? "tasto destro: rinomina (casella del nome nella vista)" : "tasto destro: rinomina non riuscita, comando del menu");
                } else if (quale == menu::I_CONDIVIDI) {
                    // (la finestra di condivisione e' del thread principale: da qui solo i percorsi)
                    s.condivisi = percorsiSelezionati(selezione);
                    UINT nc = 0; HMENU ns = nullptr;
                    fatto = !avvisa(presa, A_CONDIVIDI) || s.aspetta(nc, ns) != O_SENZA_CONDIVIDI;
                }
                // (NOASYNC: finito il comando il thread chiude COM, un avvio lasciato a meta' si perderebbe. Vedi pool::apri)
                if (cmd == ID_ADMIN) {
                    SHELLEXECUTEINFOW se{}; se.cbSize = sizeof(se); se.fMask = SEE_MASK_NOASYNC; se.hwnd = radice;
                    se.lpVerb = L"runas"; se.lpFile = file.c_str(); se.nShow = SW_SHOWNORMAL;
                    comandi++; ShellExecuteExW(&se); comandi--;
                }
                else if (cmd > 0 && !fatto) {
                    SetForegroundWindow(radice);   // (incolla, annulla... agiscono sulla vista)
                    const HRESULT hr = esegui(cm, cmd, radice, pt, registro);
                    if (FAILED(hr) && registro) {   // (altri comandi interni come questi si vedono qui)
                        char b[200]; snprintf(b, 200, "tasto destro: comando '%ls' non eseguito (0x%08lx)", cmd ? std::wstring([&] { for (const auto& x : voci) if (x.id == cmd) return x.testo; return std::wstring(); }()).c_str() : L"", (unsigned long)hr);
                        registro(b);
                    }
                }
            }
            if (cm3) cm3->Release();
            if (cm2) cm2->Release();
        }
        std::vector<HBITMAP> icone;
        IClientSecurity* lontano = nullptr;
        if (SUCCEEDED(cm->QueryInterface(IID_PPV_ARGS(&lontano))) && lontano) { lontano->Release(); iconeDi(m, icone); }
        DestroyMenu(m);
        cm->Release();
        size_t liberate = 0;
        for (HBITMAP b : icone) if (GetObjectType(b) == OBJ_BITMAP && DeleteObject(b)) liberate++;
        if (registro && !icone.empty()) { char b[80]; snprintf(b, 80, "tasto destro: icone del menu %d, liberate %d", (int)icone.size(), (int)liberate); registro(b); }
    }
    if (selezione) selezione->Release();
    if (fv) fv->Release();
    sv->Release();
    return ok;
}

// Comincia il lavoro di un clic (dal thread principale; s con i suoi dati gia' scritti). false: non partito, il clic
// torna a Windows. Un comando con una finestra sua (conferma di Elimina) tiene vivo il thread finche' non si chiude;
// il limite e' per un Explorer bloccato su cui si insiste a cliccare
inline bool comincia(const Presa& s) {
    // (quelli che eseguono un comando non contano: una finestra lasciata aperta non e' una shell ferma)
    if (!s->sveglia || vive - comandi >= 8) return false;
    auto* p = new Presa(s);
    vive++;
    const HANDLE t = CreateThread(nullptr, 0, [](LPVOID x) -> DWORD {
        {
            const std::unique_ptr<Presa> p((Presa*)x);
            const HRESULT ole = OleInitialize(nullptr);
            auto* tr = new Trattenuto;
            if (SUCCEEDED(SHCreateThreadRef(&tr->conto, &tr->rif)) && tr->rif) { SHSetThreadRef(tr->rif); trattenuto() = tr; }
            if (FAILED(ole) || !((*p)->app ? corriApp(*p) : corri(*p))) avvisa(*p, A_FALLITO);
            // (chi tiene ancora il riferimento scrivera' nel conto: allora non si libera)
            if (tr->rif) { SHSetThreadRef(nullptr); trattenuto() = nullptr; tr->rif->Release(); }
            if (tr->adesso() <= 0) delete tr;
            if (SUCCEEDED(ole)) OleUninitialize();
        }
        vive--;
        return 0;
    }, p, 0, nullptr);
    if (!t) { vive--; delete p; return false; }
    CloseHandle(t);
    return true;
}

}  // namespace destro
