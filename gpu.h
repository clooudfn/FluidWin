// Il motore Direct3D condiviso: una sola "device" per dock (con i suoi pannelli e il launcher), genio, gelatina e
// contenuto vivo. Ogni device avvia ~20 thread del driver video e la sua memoria: prima dock e genio ne avevano una a
// testa. Tutti la usano dal thread principale; il contenuto vivo (Windows.Graphics.Capture) anche dai suoi thread,
// per questo e' protetta per l'uso da piu' thread (ID3D10Multithread). L'onda della ricerca resta a parte: disegna in
// un thread suo mentre Direct2D del dock disegna su questa, e i due si pesterebbero lo stato della pipeline.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <dxgi1_3.h>
#include <vector>
#ifdef FLUIDWIN_D3D_DEBUG
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#endif

namespace gpu {

struct Condivisa { ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; };

// Creata alla prima richiesta; mai liberata (vive quanto FluidWin; se la GPU si perde FluidWin si riavvia da capo)
inline const Condivisa& condivisa() {
    static Condivisa g = [] {
        Condivisa c;
        D3D_FEATURE_LEVEL fl;
#ifdef FLUIDWIN_D3D_DEBUG
        // (solo build di debug: livello di debug di D3D11, serve la funzione "Strumenti grafici" di Windows; senza, si va avanti normali)
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_DEBUG,
                                        nullptr, 0, D3D11_SDK_VERSION, &c.dev, &fl, &c.ctx))) {
            ID3D11InfoQueue* q = nullptr;
            if (SUCCEEDED(c.dev->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&q))) { q->SetMessageCountLimit(4096); q->Release(); }
        } else
#endif
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr, 0, D3D11_SDK_VERSION, &c.dev, &fl, &c.ctx))) return Condivisa{};
        // latenza minima: un solo fotogramma in coda (come facevano dock e genio)
        IDXGIDevice1* d1 = nullptr;
        if (SUCCEEDED(c.dev->QueryInterface(__uuidof(IDXGIDevice1), (void**)&d1))) { d1->SetMaximumFrameLatency(1); d1->Release(); }
        ID3D10Multithread* mt = nullptr;
        if (SUCCEEDED(c.ctx->QueryInterface(__uuidof(ID3D10Multithread), (void**)&mt))) { mt->SetMultithreadProtected(TRUE); mt->Release(); }
        return c;
    }();
    return g;
}

// la scheda (LUID) di una device
inline bool schedaDi(ID3D11Device* d, LUID& out) {
    if (!d) return false;
    IDXGIDevice* dd = nullptr; IDXGIAdapter* ad = nullptr; DXGI_ADAPTER_DESC ds{};
    bool ok = SUCCEEDED(d->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd)) && SUCCEEDED(dd->GetAdapter(&ad)) && SUCCEEDED(ad->GetDesc(&ds));
    if (ok) out = ds.AdapterLuid;
    if (ad) ad->Release();
    if (dd) dd->Release();
    return ok;
}

// Device sulla scheda 'l' per il dock (audit sul doppio schermo, causa A): sui portatili con due schede senza MUX il
// monitor esterno e' collegato alla NVIDIA e lo schermo del portatile alla Intel; disegnando tutto sulla scheda
// predefinita, cio' che stava sull'altro schermo veniva copiato da una scheda all'altra a ogni fotogramma. Se 'l' e' la
// scheda di condivisa() torna quella. 'variante' diversa da 0 (solo prove con --prova-gpu) da' una device separata
// anche sulla stessa scheda, per provare il passaggio su un PC con una scheda sola. Create su richiesta, mai liberate
// (come condivisa); se la creazione non riesce torna condivisa()
inline const Condivisa& per(const LUID& l, int variante = 0) {
    LUID base{};
    if (!variante && schedaDi(condivisa().dev, base) && base.LowPart == l.LowPart && base.HighPart == l.HighPart) return condivisa();
    struct Voce { LUID l; int v; Condivisa c; };
    static std::vector<Voce>* elenco = new std::vector<Voce>;   // (mai distrutto: le device vivono quanto FluidWin)
    for (const Voce& x : *elenco) if (x.l.LowPart == l.LowPart && x.l.HighPart == l.HighPart && x.v == variante) return x.c.dev ? x.c : condivisa();
    Voce n{l, variante, {}};
    IDXGIFactory1* f = nullptr; IDXGIAdapter1* ad = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) {
        for (UINT i = 0; !ad && f->EnumAdapters1(i, &ad) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_ADAPTER_DESC1 d{};
            if (FAILED(ad->GetDesc1(&d)) || d.AdapterLuid.LowPart != l.LowPart || d.AdapterLuid.HighPart != l.HighPart || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) { ad->Release(); ad = nullptr; }
        }
        f->Release();
    }
    // Stessa scheda fisica con un altro LUID: gli schermi virtuali e USB (Parsec, Meta, DisplayLink: driver "indiretti")
    // compaiono come copie della scheda che li rende, con lo stesso modello e un LUID loro. Una device li' sarebbe una
    // seconda device sulla stessa GPU, con copie in piu' invece che in meno (misurato con lo schermo virtuale di Parsec:
    // tre voci "NVIDIA GeForce RTX 5080"). Si cambia solo per una scheda davvero diversa (Intel e NVIDIA)
    if (ad && !variante) {
        DXGI_ADAPTER_DESC1 d{}; ad->GetDesc1(&d);
        IDXGIDevice* dd = nullptr; IDXGIAdapter* ab = nullptr; DXGI_ADAPTER_DESC db{};
        if (condivisa().dev && SUCCEEDED(condivisa().dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd)) && SUCCEEDED(dd->GetAdapter(&ab)) &&
            SUCCEEDED(ab->GetDesc(&db)) && db.VendorId == d.VendorId && db.DeviceId == d.DeviceId && db.SubSysId == d.SubSysId && db.Revision == d.Revision) {
            ad->Release(); ad = nullptr;
        }
        if (ab) ab->Release();
        if (dd) dd->Release();
        if (!ad) { elenco->push_back({l, variante, condivisa()}); return condivisa(); }
    }
    if (ad) {
        D3D_FEATURE_LEVEL fl;
        // (con una scheda esplicita il tipo di driver dev'essere UNKNOWN)
        if (SUCCEEDED(D3D11CreateDevice(ad, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                        D3D11_SDK_VERSION, &n.c.dev, &fl, &n.c.ctx))) {
            IDXGIDevice1* d1 = nullptr;
            if (SUCCEEDED(n.c.dev->QueryInterface(__uuidof(IDXGIDevice1), (void**)&d1))) { d1->SetMaximumFrameLatency(1); d1->Release(); }
            ID3D10Multithread* mt = nullptr;
            if (SUCCEEDED(n.c.ctx->QueryInterface(__uuidof(ID3D10Multithread), (void**)&mt))) { mt->SetMultithreadProtected(TRUE); mt->Release(); }
        }
        ad->Release();
    }
    elenco->push_back(n);   // (anche se non e' riuscita: non si riprova a ogni passaggio di schermo)
    return n.c.dev ? elenco->back().c : condivisa();
}

#ifdef FLUIDWIN_D3D_DEBUG
// (solo build di debug) Oggetti ancora vivi della device condivisa, una riga per oggetto, nel file f; torna il riassunto
// per tipo ("Texture2D 41, Buffer 12, ..."), oppure vuoto se il livello di debug non c'e'
inline std::string oggettiVivi(const wchar_t* f) {
    const Condivisa& c = condivisa();
    if (!c.dev) return {};
    ID3D11Debug* d = nullptr; ID3D11InfoQueue* q = nullptr;
    if (FAILED(c.dev->QueryInterface(__uuidof(ID3D11Debug), (void**)&d))) return {};
    if (FAILED(c.dev->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&q))) { d->Release(); return {}; }
    q->ClearStoredMessages(); q->SetMessageCountLimit(1000000);
    d->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL);   // (anche gli oggetti interni di Direct2D e DirectComposition)
    std::map<std::string, int> conta;
    FILE* out = _wfopen(f, L"w");
    const UINT64 n = q->GetNumStoredMessages();
    for (UINT64 i = 0; i < n; i++) {
        SIZE_T l = 0;
        if (FAILED(q->GetMessage(i, nullptr, &l)) || !l) continue;
        std::vector<char> b(l);
        D3D11_MESSAGE* m = reinterpret_cast<D3D11_MESSAGE*>(b.data());
        if (FAILED(q->GetMessage(i, m, &l))) continue;
        const std::string s(m->pDescription, m->DescriptionByteLength ? m->DescriptionByteLength - 1 : 0);
        if (out) fprintf(out, "%s\n", s.c_str());
        const size_t p = s.find("Live ");
        if (p != std::string::npos) { const size_t e = s.find(' ', p + 5); conta[s.substr(p + 5, e == std::string::npos ? std::string::npos : e - p - 5)]++; }
    }
    if (out) fclose(out);
    q->ClearStoredMessages(); q->SetMessageCountLimit(4096);
    q->Release(); d->Release();
    std::string r;
    for (const auto& [t, k] : conta) r += t + " " + std::to_string(k) + ", ";
    return r;
}
#endif

}  // namespace gpu
