// Il vetro del dock campiona le finestre retrostanti nel compositor di Windows (BackdropBrush)
// e vi sovrappone la lente ottica Liquid Glass + maschera SDF (divisione gelatinosa a goccia).
#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <roapi.h>
#include <windows.ui.composition.h>
#include <windows.ui.composition.interop.h>
#include <windows.foundation.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include "vetro_liquido.h"

namespace vetrodock {

namespace abi {
namespace c = ABI::Windows::UI::Composition;
namespace e = ABI::Windows::Graphics::Effects;
namespace f = ABI::Windows::Foundation;
using f::Numerics::Vector2;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

struct DesktopInterop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateDesktopWindowTarget(HWND, BOOL, IInspectable**) = 0;
};
constexpr IID iidDesktop{0x29e691fa,0x4567,0x4dca,{0xb3,0x19,0xd0,0xf2,0x07,0xeb,0x68,0x07}};
struct Compositor2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateAmbientLight(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateAnimationGroup(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBackdropBrush(IInspectable**) = 0;
};
constexpr IID iidCompositor2{0x735081dc,0x5e24,0x45da,{0xa3,0x8f,0xe3,0x2c,0xc3,0x49,0xa9,0xa0}};
struct RectangleClip : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Bottom(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Bottom(float) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_BottomLeftRadius(Vector2*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_BottomLeftRadius(Vector2) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_BottomRightRadius(Vector2*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_BottomRightRadius(Vector2) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Left(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Left(float) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Right(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Right(float) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Top(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Top(float) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TopLeftRadius(Vector2*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_TopLeftRadius(Vector2) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TopRightRadius(Vector2*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_TopRightRadius(Vector2) = 0;
};
struct Compositor7 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DispatcherQueue(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateAnimationPropertyInfo(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateRectangleClip(RectangleClip**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateRectangleClipWithSides(float,float,float,float,RectangleClip**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateRectangleClipWithSidesAndRadius(float,float,float,float,Vector2,Vector2,Vector2,Vector2,RectangleClip**) = 0;
};
constexpr IID iidCompositor7{0xd3483fad,0x9a12,0x53ba,{0xbf,0xc8,0x88,0xb7,0xff,0x79,0x77,0xc6}};
struct SourceFactory : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Create(HSTRING, IInspectable**) = 0;
};
constexpr IID iidSourceFactory{0xb3d9f276,0xaba3,0x4724,{0xac,0xf3,0xd0,0x39,0x74,0x64,0xdb,0x1c}};
struct EffectInterop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetEffectId(GUID*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR, UINT*, INT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProperty(UINT, f::IPropertyValue**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSource(UINT, e::IGraphicsEffectSource**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSourceCount(UINT*) = 0;
};
constexpr IID iidEffect{0x2fc57384,0xa068,0x44d7,{0xa3,0x31,0x30,0x98,0x2f,0xcf,0x71,0x77}};

// Nodo del grafo effetti per Windows.UI.Composition: Sfocatura, Saturazione o Maschera SDF (Composite DESTINATION_IN).
class Filtro final : public e::IGraphicsEffect, public e::IGraphicsEffectSource, public EffectInterop {
public:
    enum Tipo { Sfocatura, Saturazione, Maschera };
    Filtro(Tipo t, float v, f::IPropertyValueStatics* box, e::IGraphicsEffectSource* in0, e::IGraphicsEffectSource* in1 = nullptr)
        : tipo(t), valore(v), valori(box), sorgente0(in0), sorgente1(in1) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IInspectable) || iid == __uuidof(e::IGraphicsEffect) || iid == __uuidof(IAgileObject))
            *out = static_cast<e::IGraphicsEffect*>(this);
        else if (iid == __uuidof(e::IGraphicsEffectSource)) *out = static_cast<e::IGraphicsEffectSource*>(this);
        else if (iid == iidEffect) *out = static_cast<EffectInterop*>(this);
        else return E_NOINTERFACE;
        AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++riferimenti; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --riferimenti; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG* n, IID** ids) override {
        if (!n || !ids) return E_POINTER;
        *n = 0; *ids = static_cast<IID*>(CoTaskMemAlloc(2 * sizeof(IID)));
        if (!*ids) return E_OUTOFMEMORY;
        (*ids)[0] = __uuidof(e::IGraphicsEffect); (*ids)[1] = __uuidof(e::IGraphicsEffectSource); *n = 2; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING* out) override { return get_Name(out); }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel* out) override { if (!out) return E_POINTER; *out = BaseTrust; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Name(HSTRING* out) override {
        if (!out) return E_POINTER;
        const wchar_t* nome = tipo == Sfocatura ? L"Blur" : tipo == Saturazione ? L"Color" : L"Mask";
        return HStringReference(nome).CopyTo(out);
    }
    HRESULT STDMETHODCALLTYPE put_Name(HSTRING) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* out) override {
        if (!out) return E_POINTER;
        *out = tipo == Sfocatura ? CLSID_D2D1GaussianBlur : tipo == Saturazione ? CLSID_D2D1ColorMatrix : CLSID_D2D1Composite;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(LPCWSTR,UINT*,INT*) override { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* n) override {
        if (!n) return E_POINTER;
        *n = (tipo == Maschera) ? 1 : 3;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetProperty(UINT i, f::IPropertyValue** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        ComPtr<IInspectable> p;
        HRESULT hr = E_BOUNDS;
        if (tipo == Maschera) {
            if (i == D2D1_COMPOSITE_PROP_MODE) hr = valori->CreateUInt32(D2D1_COMPOSITE_MODE_DESTINATION_IN, &p);
        } else if (i <= 2) {
            if (tipo == Sfocatura) {
                if (i == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION) hr = valori->CreateSingle(valore, &p);
                else if (i == D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION) hr = valori->CreateUInt32(1 /* BALANCED */, &p);
                else hr = valori->CreateUInt32(D2D1_BORDER_MODE_HARD, &p);
            } else if (i == D2D1_COLORMATRIX_PROP_COLOR_MATRIX) {
                const float k = 1 - valore, r = 0.213f*k, g = 0.715f*k, b = 0.072f*k;
                float matrice[]{r+valore,r,r,0, g,g+valore,g,0, b,b,b+valore,0, 0,0,0,1, 0,0,0,0};
                hr = valori->CreateSingleArray(20, matrice, &p);
            } else if (i == D2D1_COLORMATRIX_PROP_ALPHA_MODE) hr = valori->CreateUInt32(D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED, &p);
            else hr = valori->CreateBoolean(true, &p);
        }
        return FAILED(hr) ? hr : p.CopyTo(out);
    }
    HRESULT STDMETHODCALLTYPE GetSource(UINT i, e::IGraphicsEffectSource** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (i == 0) return sorgente0.CopyTo(out);
        if (i == 1 && tipo == Maschera) return sorgente1.CopyTo(out);
        return E_BOUNDS;
    }
    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* n) override {
        if (!n) return E_POINTER;
        *n = (tipo == Maschera) ? 2 : 1;
        return S_OK;
    }
private:
    std::atomic<ULONG> riferimenti{1};
    Tipo tipo;
    float valore;
    ComPtr<f::IPropertyValueStatics> valori;
    ComPtr<e::IGraphicsEffectSource> sorgente0, sorgente1;
};
} // namespace abi

class Sfondo {
public:
    gpu::Condivisa dispositivo{};   // device su cui disegnare il vetro liquido (vuota: quella condivisa)
    bool avvia(HWND h) {
        chiudi();
        ultimo = inizializza(h);
        if (FAILED(ultimo)) chiudi();
        return SUCCEEDED(ultimo);
    }
    HRESULT ultimoErrore() const { return ultimo; }

    // Cattura i pixel reali dello schermo prima o intorno al dock/centro per alimentare la rifrazione fisica di Snell.
    void catturaSfondoLente(const RECT& area, const RECT& escludiDock = {}) {
        associaGpu();
        liquido.catturaSchermo(area, escludiDock);
        forzaRidisegno = true;
    }
    void svuotaSfondoLente() { liquido.svuotaSfondo(); forzaRidisegno = true; }
    bool haSfondoLente() const { return liquido.haSfondo(); }

    // Modalita' Liquid Glass completa (usata sia per la divisione gelatinosa in 6 fasi sia per la lente sui bordi):
    // disegna maschera SDF + lente di Snell su (scMaschera, scLente) e ritaglia il BackdropBrush vivo di DWM.
    bool impostaLiquido(const vetroliquido::Scena& scena, POINT origineFinestraSchermo,
                        int offsetX = 0, int offsetY = 0, vetroliquido::CostantiGpu* outCostanti = nullptr) {
        using namespace abi;
        if (!radiceVis || scena.larghezza <= 0 || scena.altezza <= 0 || scena.dpi <= 0) return false;
        if (!associaGpu()) return false;

        bool ricreate = false;
        if (!liquido.assicuraSuperfici(scena.larghezza, scena.altezza, ricreate)) return false;
        if (ricreate || !brushLente || !brushMaschera) {
            if (!collegaSwapChainComposizione()) return false;
            ultimoBlur = -1;   // ricostruisce il pennello effetto con la nuova superficie maschera
            forzaRidisegno = true;
        }

        if (!usaMascheraSdf) {
            // Toglie il RectangleClip rigido e passa al ritaglio analitico SDF
            visual->put_Clip(nullptr);
            if (visualLente) visualLente->put_IsVisible(TRUE);
            if (velo) velo->put_Opacity(0);
            veloVisibile = false;
            usaMascheraSdf = true;
            ultimoBlur = -1;
            forzaRidisegno = true;
        }

        const float deviazione = std::clamp(scena.sfocatura, 0.0f, 40.0f) * scena.dpi;
        const float sat = std::clamp(ultimaSatRichiesta, 0.5f, 2.0f);
        if (deviazione != ultimoBlur || sat != ultimaSat) {
            ultimo = filtri(deviazione, sat, true);
            if (FAILED(ultimo)) return false;
            ultimoBlur = deviazione; ultimaSat = sat;
        }

        auto ok = [this](HRESULT r) { ultimo = r; return SUCCEEDED(r); };
        if (scena.larghezza != ultimoW || scena.altezza != ultimoH) {
            if (!ok(radiceVis->put_Size({float(scena.larghezza), float(scena.altezza)})) ||
                !ok(visual->put_Size({float(scena.larghezza), float(scena.altezza)})) ||
                (visualLente && !ok(visualLente->put_Size({float(scena.larghezza), float(scena.altezza)})))) return false;
            ultimoW = scena.larghezza; ultimoH = scena.altezza;
            forzaRidisegno = true;
        }
        if (offsetX != ultimoX || offsetY != ultimoY) {
            if (!ok(radiceVis->put_Offset({float(offsetX), float(offsetY), 0}))) return false;
            ultimoX = offsetX; ultimoY = offsetY;
        }

        // Evita di rieseguire lo shader a PC completamente fermo (0% GPU/CPU a riposo!)
        if (!forzaRidisegno && vetroliquido::stessaScena(scena, ultimaScena) &&
            origineFinestraSchermo.x == ultimaOrigine.x && origineFinestraSchermo.y == ultimaOrigine.y) {
            if (outCostanti) *outCostanti = ultimeCostanti;
            return true;
        }

        vetroliquido::CostantiGpu costanti{};
        if (!liquido.disegna(scena, origineFinestraSchermo, &costanti)) return false;
        ultimaScena = scena;
        ultimaOrigine = origineFinestraSchermo;
        ultimeCostanti = costanti;
        forzaRidisegno = false;
        if (outCostanti) *outCostanti = costanti;
        return true;
    }

    void impostaSaturazione(float sat) { ultimaSatRichiesta = std::clamp(sat, 0.5f, 2.0f); }
    bool modalitaLiquidaAttiva() const { return usaMascheraSdf; }

    // Modalita' rettangolare semplice (fallback o dock senza shader).
    bool imposta(float blur, float sat, float dpi, float raggio, int w, int h, int x = 0, int y = 0) {
        if (!radiceVis || !visual || w <= 0 || h <= 0 || dpi <= 0) return false;
        ultimaSatRichiesta = std::clamp(sat, 0.5f, 2.0f);
        if (usaMascheraSdf) {
            abi::ComPtr<abi::c::ICompositionClip> forma;
            if (SUCCEEDED(clip.As(&forma))) visual->put_Clip(forma.Get());
            if (visualLente) visualLente->put_IsVisible(FALSE);
            usaMascheraSdf = false;
            ultimoBlur = -1;
            ultimoRaggio = -1;
        }
        const float deviazione = std::clamp(blur, 0.0f, 40.0f) * dpi;
        sat = ultimaSatRichiesta;
        if (deviazione != ultimoBlur || sat != ultimaSat) {
            ultimo = filtri(deviazione, sat, false);
            if (FAILED(ultimo)) return false;
            ultimoBlur = deviazione; ultimaSat = sat;
        }
        auto ok = [this](HRESULT r) { ultimo = r; return SUCCEEDED(r); };
        if (w != ultimoW || h != ultimoH) {
            if (!ok(radiceVis->put_Size({float(w),float(h)})) ||
                !ok(visual->put_Size({float(w),float(h)})) ||
                !ok(clip->put_Right(float(w))) || !ok(clip->put_Bottom(float(h)))) return false;
            ultimoW = w; ultimoH = h;
        }
        if (x != ultimoX || y != ultimoY) {
            if (!ok(radiceVis->put_Offset({float(x),float(y),0}))) return false;
            ultimoX = x; ultimoY = y;
        }
        raggio = std::clamp(raggio, 0.f, std::min(w,h)*0.5f);
        if (raggio != ultimoRaggio) {
            const abi::Vector2 rr{raggio,raggio};
            if (!ok(clip->put_TopLeftRadius(rr)) || !ok(clip->put_TopRightRadius(rr)) ||
                !ok(clip->put_BottomLeftRadius(rr)) || !ok(clip->put_BottomRightRadius(rr))) return false;
            ultimoRaggio = raggio;
        }
        return true;
    }

    void tintaCentro(bool attiva, D2D1_COLOR_F tinta, float opacita, int w, int h) {
        using namespace abi;
        if (usaMascheraSdf) {
            // Nella modalita' liquida la tinta e il riflesso sono gia' composti dentro lo shader sulla sagoma SDF esatta!
            if (velo && veloVisibile) { velo->put_Opacity(0); veloVisibile = false; }
            return;
        }
        if (!attiva && !velo) return;
        if (!velo) {
            ComPtr<c::IContainerVisual> contenitore;
            ComPtr<c::IVisualCollection> figli;
            ComPtr<c::ISpriteVisual> strato;
            ComPtr<c::ICompositionBrush> brush;
            ComPtr<c::IVisual> v;
            if (FAILED(sprite.As(&contenitore)) || FAILED(contenitore->get_Children(&figli)) ||
                FAILED(compositor->CreateSpriteVisual(&strato)) || FAILED(strato.As(&v)) ||
                FAILED(compositor->CreateColorBrush(&coloreVelo)) || FAILED(coloreVelo.As(&brush)) ||
                FAILED(strato->put_Brush(brush.Get())) || FAILED(figli->InsertAtTop(v.Get()))) return;
            velo = std::move(v);
        }
        if (!attiva) { if (veloVisibile) velo->put_Opacity(0); veloVisibile = false; return; }
        auto byte = [](float f) { return BYTE(std::lround(255*std::clamp(f,0.f,1.f))); };
        coloreVelo->put_Color({byte(.12f+.88f*opacita), byte(tinta.r), byte(tinta.g), byte(tinta.b)});
        velo->put_Size({float(w),float(h)});
        if (!veloVisibile) velo->put_Opacity(1);
        veloVisibile = true;
    }

    void chiudi() {
        if (target) target->put_Root(nullptr);
        if (sprite) sprite->put_Brush(nullptr);
        if (spriteLente) spriteLente->put_Brush(nullptr);
        velo.Reset(); coloreVelo.Reset(); veloVisibile = false;
        brushLente.Reset(); brushMaschera.Reset();
        visualLente.Reset(); spriteLente.Reset();
        target.Reset(); radiceVis.Reset(); radiceCont.Reset();
        visual.Reset(); sprite.Reset(); clip.Reset();
        sfondo.Reset(); sorgente.Reset(); sorgenteMaschera.Reset();
        box.Reset(); interop.Reset(); compositor.Reset();
        liquido.chiudi();
        usaMascheraSdf = false; forzaRidisegno = true;
        ultimoBlur = ultimaSat = ultimoRaggio = -1;
        ultimoW = ultimoH = ultimoX = ultimoY = 0;
        ultimaScena = {};
    }

private:
    bool veloVisibile = false;
    bool usaMascheraSdf = false;
    bool forzaRidisegno = true;
    float ultimaSatRichiesta = 1.2f;
    abi::ComPtr<abi::c::IVisual> velo;
    abi::ComPtr<abi::c::ICompositionColorBrush> coloreVelo;
    abi::ComPtr<abi::c::ICompositor> compositor;
    abi::ComPtr<abi::c::ICompositorInterop> interop;
    abi::ComPtr<abi::c::ICompositionTarget> target;
    abi::ComPtr<abi::c::IContainerVisual> radiceCont;
    abi::ComPtr<abi::c::IVisual> radiceVis;
    abi::ComPtr<abi::c::ISpriteVisual> sprite;
    abi::ComPtr<abi::c::IVisual> visual;
    abi::ComPtr<abi::c::ISpriteVisual> spriteLente;
    abi::ComPtr<abi::c::IVisual> visualLente;
    abi::ComPtr<abi::c::ICompositionBrush> brushLente;
    abi::ComPtr<abi::c::ICompositionBrush> brushMaschera;
    abi::ComPtr<abi::RectangleClip> clip;
    abi::ComPtr<abi::c::ICompositionBrush> sfondo;
    abi::ComPtr<abi::e::IGraphicsEffectSource> sorgente;
    abi::ComPtr<abi::e::IGraphicsEffectSource> sorgenteMaschera;
    abi::ComPtr<abi::f::IPropertyValueStatics> box;
    vetroliquido::Motore liquido;
    vetroliquido::Scena ultimaScena{};
    POINT ultimaOrigine{};
    vetroliquido::CostantiGpu ultimeCostanti{};
    HRESULT ultimo = S_OK;
    float ultimoBlur = -1, ultimaSat = -1, ultimoRaggio = -1;
    int ultimoW = 0, ultimoH = 0, ultimoX = 0, ultimoY = 0;

    bool associaGpu() {
        // (la device del dock: puo' essere quella della scheda del suo schermo, vedi gpu::per)
        const gpu::Condivisa& g = dispositivo.dev ? dispositivo : gpu::condivisa();
        return g.dev && g.ctx && liquido.inizializza(g.dev, g.ctx);
    }

    bool collegaSwapChainComposizione() {
        using namespace abi;
        if (!compositor || !interop || !liquido.swapChainLente() || !liquido.swapChainMaschera()) return false;
        ComPtr<c::ICompositionSurface> surfL, surfM;
        ComPtr<c::ICompositionSurfaceBrush> sbL, sbM;
        if (FAILED(interop->CreateCompositionSurfaceForSwapChain(liquido.swapChainLente(), &surfL)) ||
            FAILED(interop->CreateCompositionSurfaceForSwapChain(liquido.swapChainMaschera(), &surfM)) ||
            FAILED(compositor->CreateSurfaceBrushWithSurface(surfL.Get(), &sbL)) ||
            FAILED(compositor->CreateSurfaceBrushWithSurface(surfM.Get(), &sbM))) return false;

        for (auto* sb : {sbL.Get(), sbM.Get()}) {
            sb->put_Stretch(c::CompositionStretch_None);
            sb->put_HorizontalAlignmentRatio(0.0f);
            sb->put_VerticalAlignmentRatio(0.0f);
        }
        brushLente.Reset(); brushMaschera.Reset();
        if (FAILED(sbL.As(&brushLente)) || FAILED(sbM.As(&brushMaschera))) return false;
        if (spriteLente) spriteLente->put_Brush(brushLente.Get());
        return true;
    }

    HRESULT inizializza(HWND h) {
        using namespace abi;
        ComPtr<IInspectable> obj;
        const HStringReference classe(L"Windows.UI.Composition.Compositor");
        HRESULT hr = RoActivateInstance(classe.Get(), &obj);
        if (FAILED(hr)) {
            struct OpzioniCoda { DWORD size; int thread, apartment; };
            using CreaCoda = HRESULT (WINAPI*)(OpzioniCoda, IUnknown**);
            static HMODULE lib = LoadLibraryExW(L"CoreMessaging.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            static auto crea = lib ? reinterpret_cast<CreaCoda>(GetProcAddress(lib, "CreateDispatcherQueueController")) : nullptr;
            static thread_local ComPtr<IUnknown> coda;
            if (!crea || coda) return hr;
            hr = crea({sizeof(OpzioniCoda),2,0}, &coda);
            if (FAILED(hr)) return hr;
            hr = RoActivateInstance(classe.Get(), &obj);
            if (FAILED(hr)) return hr;
        }
        auto ok = [&hr](HRESULT r) { hr = r; return SUCCEEDED(r); };
        ComPtr<DesktopInterop> desktop;
        ComPtr<Compositor2> pennelli;
        ComPtr<Compositor7> geometria;
        ComPtr<IInspectable> destinazione, pennello;
        ComPtr<c::ICompositionClip> forma;
        ComPtr<c::IVisualCollection> figli;
        ComPtr<SourceFactory> parametri;
        ComPtr<IInspectable> parametro, parametroM;
        if (!ok(obj.As(&compositor)) || !ok(obj.As(&interop)) ||
            !ok(obj->QueryInterface(iidDesktop, reinterpret_cast<void**>(desktop.GetAddressOf()))) ||
            !ok(obj->QueryInterface(iidCompositor2, reinterpret_cast<void**>(pennelli.GetAddressOf()))) ||
            !ok(obj->QueryInterface(iidCompositor7, reinterpret_cast<void**>(geometria.GetAddressOf()))) ||
            !ok(desktop->CreateDesktopWindowTarget(h, TRUE, &destinazione)) ||
            !ok(destinazione.As(&target)) || !ok(pennelli->CreateBackdropBrush(&pennello)) ||
            !ok(pennello.As(&sfondo)) ||
            !ok(compositor->CreateContainerVisual(&radiceCont)) || !ok(radiceCont.As(&radiceVis)) ||
            !ok(radiceCont->get_Children(&figli)) ||
            !ok(compositor->CreateSpriteVisual(&sprite)) || !ok(sprite.As(&visual)) ||
            !ok(compositor->CreateSpriteVisual(&spriteLente)) || !ok(spriteLente.As(&visualLente)) ||
            !ok(visualLente->put_IsVisible(FALSE)) ||
            !ok(geometria->CreateRectangleClip(&clip)) || !ok(clip.As(&forma)) ||
            !ok(visual->put_Clip(forma.Get())) ||
            !ok(figli->InsertAtBottom(visual.Get())) ||
            !ok(figli->InsertAtTop(visualLente.Get())) ||
            !ok(target->put_Root(radiceVis.Get()))) return hr;
        if (!ok(RoGetActivationFactory(HStringReference(L"Windows.Foundation.PropertyValue").Get(),
                             __uuidof(f::IPropertyValueStatics), reinterpret_cast<void**>(box.GetAddressOf()))) ||
            !ok(RoGetActivationFactory(HStringReference(L"Windows.UI.Composition.CompositionEffectSourceParameter").Get(),
                             iidSourceFactory, reinterpret_cast<void**>(parametri.GetAddressOf()))) ||
            !ok(parametri->Create(HStringReference(L"Desktop").Get(), &parametro)) ||
            !ok(parametri->Create(HStringReference(L"Maschera").Get(), &parametroM)) ||
            !ok(parametro.As(&sorgente)) ||
            !ok(parametroM.As(&sorgenteMaschera))) return hr;
        return S_OK;
    }

    HRESULT filtri(float blur, float sat, bool conMaschera) {
        using namespace abi;
        ComPtr<e::IGraphicsEffectSource> input = sorgente;
        ComPtr<e::IGraphicsEffect> effetto;
        auto aggiungi = [&](Filtro::Tipo tipo, float v, e::IGraphicsEffectSource* extra = nullptr) -> HRESULT {
            auto* nodo = new(std::nothrow) Filtro(tipo, v, box.Get(), input.Get(), extra);
            if (!nodo) return E_OUTOFMEMORY;
            effetto.Attach(static_cast<e::IGraphicsEffect*>(nodo));
            input = static_cast<e::IGraphicsEffectSource*>(nodo);
            return S_OK;
        };
        HRESULT hr = S_OK;
        auto ok = [&hr](HRESULT r) { hr = r; return SUCCEEDED(r); };
        if (blur > 0 && !ok(aggiungi(Filtro::Sfocatura, blur))) return hr;
        if (sat != 1 && !ok(aggiungi(Filtro::Saturazione, sat))) return hr;
        if (conMaschera && brushMaschera && !ok(aggiungi(Filtro::Maschera, 0.0f, sorgenteMaschera.Get()))) return hr;
        if (!effetto) return sprite->put_Brush(nullptr);
        ComPtr<c::ICompositionEffectFactory> fabbrica;
        ComPtr<c::ICompositionEffectBrush> pennello;
        ComPtr<c::ICompositionBrush> pronto;
        if (!ok(compositor->CreateEffectFactory(effetto.Get(), &fabbrica)) ||
            !ok(fabbrica->CreateBrush(&pennello)) ||
            !ok(pennello->SetSourceParameter(HStringReference(L"Desktop").Get(), sfondo.Get()))) return hr;
        if (conMaschera && brushMaschera &&
            !ok(pennello->SetSourceParameter(HStringReference(L"Maschera").Get(), brushMaschera.Get()))) return hr;
        if (!ok(pennello.As(&pronto))) return hr;
        return sprite->put_Brush(pronto.Get());
    }
};
} // namespace vetrodock
