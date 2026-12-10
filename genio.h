// Effetto "genio" in stile macOS: l'immagine della finestra viene disegnata dalla GPU come una griglia
// che si deforma verso la barra delle applicazioni. Overlay trasparente con Direct3D 11 + DirectComposition.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <cmath>
#include <cstring>
#include <vector>
#include <algorithm>
#include <wincodec.h>
#include "stampa.h"
#include "gpu.h"
#include "fabbriche.h"

namespace genio {

// Immagine della finestra catturata, gia' ritagliata alla parte visibile (senza bordi invisibili)
struct Immagine {
    ID3D11ShaderResourceView* srv = nullptr;
    ID3D11Texture2D* tex = nullptr;
    int w = 0, h = 0;
    // colore principale della finestra (0..1), letto dalla foto quando nasce: la tavola della gelatina senza diretta.
    // < 0: non letto (si usa un colore del tema)
    float tinta[3] = {-1, -1, -1};
    void libera() { if (srv) srv->Release(); if (tex) tex->Release(); srv = nullptr; tex = nullptr; }
};

// Colore principale di una foto (BGRA, w x h): il piu' frequente, non la media (la media di una pagina bianca con del
// testo nero e' un grigio sporco). Istogramma a 5 bit per canale su circa 40.000 pixel campionati, poi la media vera
// dei pixel di quella casella
inline void coloreFoto(const UINT* px, int w, int h, float out[3]) {
    out[0] = out[1] = out[2] = -1;
    if (!px || w <= 0 || h <= 0) return;
    const int passo = std::max(1, (int)std::sqrt((double)w * h / 40000.0));
    // (contatori a 32 bit: con il passo intero i campioni arrivano a ~160.000, e a 16 bit si saturavano perdendo
    // l'ordine delle frequenze, R20261204-220029-S4)
    std::vector<UINT> conta(32768, 0);
    for (int y = 0; y < h; y += passo) for (int x = 0; x < w; x += passo) {
        const UINT c = px[(size_t)y * w + x];
        conta[((c >> 19) & 31) << 10 | ((c >> 11) & 31) << 5 | ((c >> 3) & 31)]++;
    }
    const UINT migliore = (UINT)(std::max_element(conta.begin(), conta.end()) - conta.begin());
    double r = 0, g = 0, b = 0; size_t n = 0;
    for (int y = 0; y < h; y += passo) for (int x = 0; x < w; x += passo) {
        const UINT c = px[(size_t)y * w + x];
        if ((((c >> 19) & 31) << 10 | ((c >> 11) & 31) << 5 | ((c >> 3) & 31)) != migliore) continue;
        r += (c >> 16) & 0xFF; g += (c >> 8) & 0xFF; b += c & 0xFF; n++;
    }
    if (!n) return;
    out[0] = (float)(r / n / 255); out[1] = (float)(g / n / 255); out[2] = (float)(b / n / 255);
}

struct Vertice { float x, y, u, v; };

// Il dock puo' stare su ogni bordo (impostazione "Posizione"). Le curve verso il dock (genio, caduta) si calcolano
// sempre con il dock in basso, in un sistema "canonico" girato: lato 0 in basso (uguale allo schermo), 1 in alto
// (capovolto), 2 a sinistra, 3 a destra (girati di un quarto); poi i punti tornano sullo schermo
struct P2 { double x, y; };
inline P2 canonico(int lato, double x, double y) {
    switch (lato) {
        case 1: return {x, -y};
        case 2: return {y, -x};
        case 3: return {y, x};
        default: return {x, y};
    }
}
inline P2 dalCanonico(int lato, double x, double y) {   // l'inversa
    switch (lato) {
        case 1: return {x, -y};
        case 2: return {-y, x};
        case 3: return {y, x};
        default: return {x, y};
    }
}
inline RECT rettCanonico(int lato, const RECT& r) {
    const P2 a = canonico(lato, r.left, r.top), b = canonico(lato, r.right, r.bottom);
    return {(LONG)std::lround(std::min(a.x, b.x)), (LONG)std::lround(std::min(a.y, b.y)), (LONG)std::lround(std::max(a.x, b.x)), (LONG)std::lround(std::max(a.y, b.y))};
}
// frazioni (a da sinistra a destra, b dall'alto in basso) del sistema canonico -> coordinate della foto vera
inline void uvDalCanonico(int lato, float a, float b, float& u, float& v) {
    switch (lato) {
        case 1: u = a; v = 1 - b; break;
        case 2: u = 1 - b; v = a; break;
        case 3: u = b; v = a; break;
        default: u = a; v = b;
    }
}

// Cosa disegnare in un fotogramma
struct Elemento {
    const Immagine* img;
    RECT finestra;     // rettangolo visibile della finestra a schermo (coordinate schermo)
    RECT icona;        // dove entra nella barra (coordinate schermo)
    double p;          // 0 = finestra intera, 1 = dentro la barra
    double alfa;       // opacita' complessiva
    // in alternativa alla curva del genio: una griglia gia' deformata (finestre gelatinose), colonne x righe vertici
    const Vertice* maglia = nullptr;
    int colonne = 0, righe = 0;
    bool ombra = false;   // disegna solo l'ombra morbida attorno al rettangolo della foto (uv fuori da 0..1)
    double alza = 0;      // ombra: 0 = finestra posata (come l'ombra di Windows), 1 = sollevata (piu' morbida e raccolta)
    // ombra: misura a schermo del rettangolo, se la foto non e' alla sua misura (0: quella della foto). Lo shader misura
    // l'ombra in pixel di questa misura; con la foto, nello zoom l'ombra seguiva quale foto c'era sotto e all'arrivo
    // della nuova (la finestra ingrandita) si stringeva di colpo a un terzo (misurato, audit 1.5.0 G-01)
    double ombraW = 0, ombraH = 0;
    double raggio = -1;   // angoli in pixel della foto (< 0: raggioAngoli)
    double raggioY = -1;  // ... in verticale, se la foto e' stirata diversamente nei due versi (< 0: come raggio)
    // parte della foto usata dalla griglia (uv da 0 a questi valori): la foto ritagliata invece che stirata. Gli angoli
    // arrotondati vanno sul bordo della parte usata, non su quello della foto
    double finU = 1, finV = 1;
    double sfumaX = 0, sfumaY = 0;   // pixel della foto su cui sfuma il suo bordo destro/basso, se finisce prima della griglia
    int lato = 0;         // bordo della barra (del dock) per la curva del genio: 0 in basso, 1 in alto, 2 a sinistra, 3 a destra
    // tavola (gelatina senza diretta): 0 la foto, 1 una tavola del colore tinta col logo di FluidWin incavato al centro,
    // largo logo pixel della foto (0: senza logo). In mezzo la foto sfuma nella tavola
    double vuoto = 0;
    float tinta[3] = {0, 0, 0};
    double logo = 0;
};

static const int RIGHE = 160;   // righe della griglia: piu' righe = curve piu' morbide

struct Costanti { float origine[2]; float dimensione[2]; float alfa; float raggio; float texDim[2]; float ombra; float pad[3]; float estensione[2]; float sfumaBordo[2]; float tinta[4]; float logo[4]; };

static const char* SHADER = R"(
cbuffer C : register(b0) { float2 origine; float2 dimensione; float alfa; float raggio; float2 texDim; float ombra; float alza; float raggioY; float2 estensione; float2 sfumaBordo; float4 tinta; float4 logo; };
Texture2D tex : register(t0);
Texture2D logoTex : register(t1);   // maschera del logo di FluidWin (alfa), quadrata
SamplerState camp : register(s0);
// tavola della gelatina senza diretta: il colore della finestra e, al centro, il logo incavato (un po' piu' scuro,
// con un filo d'ombra sul bordo in alto e un filo di luce su quello in basso, come inciso). Su colori molto scuri
// "piu' scuro" non si vedrebbe: li' il logo e' un po' piu' chiaro
float3 tavola(float2 px, float2 E) {
    float3 t = tinta.rgb;
    if (logo.x <= 0) return t;
    float2 luv = (px - E * 0.5) / logo.x + 0.5;
    if (any(luv < 0) || any(luv > 1)) return t;
    float d = 1.2 / logo.x;   // ~1 pixel a schermo
    float m = logoTex.Sample(camp, luv).a;
    float su = logoTex.Sample(camp, luv - float2(0, d)).a, giu = logoTex.Sample(camp, luv + float2(0, d)).a;
    float lum = dot(t, float3(0.299, 0.587, 0.114));
    float3 pieno = lum > 0.16 ? t * 0.86 : t + 0.07;
    float3 c = lerp(t, pieno, m);
    c = lerp(c, c * 0.72, saturate(m - su) * 0.9);         // ombra in alto, dentro l'incavo
    c = lerp(c, min(c + 0.18, 1), saturate(m - giu) * 0.7);   // luce in basso
    return c;
}
struct VO { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
VO vs(float2 p : POSITION, float2 uv : TEXCOORD0) {
    VO o;
    o.pos = float4((p.x - origine.x) / dimensione.x * 2.0 - 1.0, 1.0 - (p.y - origine.y) / dimensione.y * 2.0, 0, 1);
    o.uv = uv;
    return o;
}
float4 ps(VO i) : SV_TARGET {
    float4 c = tex.Sample(camp, i.uv);
    float2 px = i.uv * texDim;
    if (ombra > 0.5) {
        // ombra attorno al rettangolo arrotondato della foto. Posata somiglia a quella di Windows 11 (piu' scura e
        // lunga sotto); sollevata si fa piu' chiara, piu' sfumata e quasi uguale su tutti i lati
        float a0 = lerp(0.20, 0.13, alza), tau = lerp(10.0, 16.0, alza), giu = lerp(7.0, 3.0, alza);
        float2 c = texDim * 0.5;
        float r = min(raggio, min(c.x, c.y));   // (un rettangolo piu' piccolo di due raggi: angoli non rovesciati)
        float2 q = abs(px - float2(0, giu) - c) - (c - r);
        float d = length(max(q, 0)) + min(max(q.x, q.y), 0) - r;
        float s = alfa * a0 * exp(-max(d, 0) / tau);
        return float4(0, 0, 0, s);
    }
    // angoli arrotondati come le finestre di Windows 11 (ellittici nella foto se e' stirata: tondi sullo schermo)
    float2 E = texDim * estensione;   // (parte della foto usata: ritagliata, gli angoli vanno sul suo bordo)
    float2 q = min(px, E - px);
    float2 r2 = float2(raggio, raggioY > 0 ? raggioY : raggio);
    float m = 1.0;
    if (q.x < r2.x && q.y < r2.y) {
        float2 d = (r2 - q) / max(r2, 0.001);
        // distanza dal bordo dell'ellisse, in pixel a schermo circa (il raggio piu' piccolo fa da scala)
        m = saturate((1.0 - length(d)) * min(r2.x, r2.y) + 0.5);
    }
    // le foto sono opache (alfa 1); le immagini vive di Windows.Graphics.Capture sono premoltiplicate, con il bordo
    // sottile di DWM semitrasparente e gli angoli gia' tondi: si rispetta la loro trasparenza
    // fuori dalla foto (uv oltre 1: una foto che sfuma sopra l'altra non si ingrandisce, vedi elementiZoom) non c'e'
    // niente; il bordo dove finisce sfuma su sfumaBordo pixel (mezzo pixel se 0), cosi' sulla foto di sotto non
    // resta un taglio netto
    float2 fb = max(sfumaBordo, 0.5);
    m *= saturate((texDim.x - px.x) / fb.x + 0.5 / fb.x) * saturate((texDim.y - px.y) / fb.y + 0.5 / fb.y);
    if (tinta.a > 0) c = lerp(c, float4(tavola(px, E), 1), tinta.a);   // (foto opaca: c.rgb e' anche premoltiplicato)
    float a = m * alfa;
    return float4(c.rgb * a, c.a * a);
}
)";

class Motore {
public:
    HWND finestra = nullptr;
    POINT origine{};
    int W = 0, H = 0;
    bool visibile = false;
    // ritocco della foto prima di caricarla (FluidWin ci disegna sopra la capsula dei tasti): px = BGRA w x h
    void (*ritocco)(HWND, const RECT& visibile, int w, int h, unsigned int* px) = nullptr;
    HWND sotto = nullptr;   // finestra (topmost) sotto cui mettere l'overlay: la piu' bassa del dock
    float raggioAngoli = 8;  // px: angoli arrotondati delle foto (come le finestre)
    // la parte visibile della finestra si vede tutta sullo schermo, senza nulla sopra (deciso da FluidWin)
    bool (*scoperta)(HWND, const RECT& visibile) = nullptr;
    bool fotoDaSchermo = false;  // l'ultima foto e' stata presa dallo schermo (non da PrintWindow)

    bool inizializza(HINSTANCE inst) {
        WNDCLASSW wc{}; wc.hInstance = inst; wc.lpszClassName = L"FluidWin.Genio";
        wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            if (m == WM_CLOSE) return 0;   // mai distrutta da WM_CLOSE
            if (m == WM_TIMER && w == 1) {
                KillTimer(h, 1);
                if (auto* g = reinterpret_cast<Motore*>(GetWindowLongPtrW(h, GWLP_USERDATA))) g->riduciSuperficieRiposo();
                return 0;
            }
            return DefWindowProcW(h, m, w, l);
        };
        RegisterClassW(&wc);
        origine = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
        W = GetSystemMetrics(SM_CXVIRTUALSCREEN); H = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        finestra = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                   WS_EX_TRANSPARENT | WS_EX_LAYERED,
                                   wc.lpszClassName, L"", WS_POPUP, -32000, -32000, 1, 1, nullptr, nullptr, inst, nullptr);
        if (!finestra) return false;
        SetWindowLongPtrW(finestra, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetLayeredWindowAttributes(finestra, 0, 255, LWA_ALPHA);
        BOOL niente = TRUE;   // nessuna animazione nativa di comparsa per l'overlay
        DwmSetWindowAttribute(finestra, DWMWA_TRANSITIONS_FORCEDISABLED, &niente, sizeof(niente));
        ShowWindow(finestra, SW_SHOWNOACTIVATE);   // sempre mostrata, ma 1x1 fuori schermo

        // la device di Direct3D condivisa con il dock (gpu.h): una sola per tutto FluidWin
        dev = gpu::condivisa().dev; ctx = gpu::condivisa().ctx;
        if (!dev) return false;
        dev->AddRef(); ctx->AddRef();
        // Ogni passo puo' fallire (memoria video finita, driver che si riavvia): un errore qui deve dare false (il
        // chiamante ripiega sull'animazione a molla), mai un puntatore nullo usato alla riga dopo (audit FW-AUDIT-004).
        // Quelli locali si rilasciano qui; quelli gia' salvati nei membri restano fino all'uscita (succede una volta,
        // all'avvio, e senza genio non si riprova)
        IDXGIDevice* dd = nullptr;
        if (FAILED(dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd)) || !dd) return false;
        { IDXGIDevice1* d1 = nullptr; if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice1), (void**)&d1))) { d1->SetMaximumFrameLatency(1); d1->Release(); } }   // latenza minima: un solo fotogramma in coda
        IDXGIFactory2* fab = nullptr;
        if (FAILED(CreateDXGIFactory2(0, __uuidof(IDXGIFactory2), (void**)&fab))) { dd->Release(); return false; }
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = W; sd.Height = H; sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        const HRESULT hsc = fab->CreateSwapChainForComposition(dev, &sd, nullptr, &sc);
        fab->Release();
        if (FAILED(hsc)) { dd->Release(); return false; }
        const HRESULT hdc = DCompositionCreateDevice(dd, __uuidof(IDCompositionDevice), (void**)&dcomp);
        dd->Release();
        if (FAILED(hdc)) return false;
        if (FAILED(dcomp->CreateTargetForHwnd(finestra, TRUE, &target)) || FAILED(dcomp->CreateVisual(&visual))) return false;
        visual->SetContent(sc);
        target->SetRoot(visual);
        dcomp->Commit();

        ID3D11Texture2D* bb = nullptr;
        if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) || !bb) return false;
        const HRESULT hrt = dev->CreateRenderTargetView(bb, nullptr, &rtv); bb->Release();
        if (FAILED(hrt)) return false;
        SetTimer(finestra, 1, 15000, nullptr);   // se resta inattivo per 15 s riduce i buffer a 64x64

        ID3DBlob *bvs = nullptr, *bps = nullptr, *err = nullptr;
        if (FAILED(D3DCompile(SHADER, strlen(SHADER), nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &bvs, &err))) { if (err) err->Release(); return false; }
        if (FAILED(D3DCompile(SHADER, strlen(SHADER), nullptr, nullptr, nullptr, "ps", "ps_4_0", 0, 0, &bps, &err))) { if (err) err->Release(); bvs->Release(); return false; }
        dev->CreateVertexShader(bvs->GetBufferPointer(), bvs->GetBufferSize(), nullptr, &vs);
        dev->CreatePixelShader(bps->GetBufferPointer(), bps->GetBufferSize(), nullptr, &ps);
        D3D11_INPUT_ELEMENT_DESC el[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        };
        dev->CreateInputLayout(el, 2, bvs->GetBufferPointer(), bvs->GetBufferSize(), &layout);
        bvs->Release(); bps->Release();

        D3D11_BUFFER_DESC vb{}; vb.ByteWidth = sizeof(Vertice) * RIGHE * 2; vb.Usage = D3D11_USAGE_DYNAMIC;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER; vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        dev->CreateBuffer(&vb, nullptr, &vbuf);
        D3D11_BUFFER_DESC cb{}; cb.ByteWidth = sizeof(Costanti); cb.Usage = D3D11_USAGE_DYNAMIC;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER; cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        dev->CreateBuffer(&cb, nullptr, &cbuf);
        D3D11_SAMPLER_DESC sm{}; sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sm.MaxLOD = D3D11_FLOAT32_MAX;
        dev->CreateSamplerState(&sm, &camp);
        D3D11_BLEND_DESC bd{}; bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD; bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        dev->CreateBlendState(&bd, &blend);
        D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE;
        dev->CreateRasterizerState(&rd, &rast);
        // (le Create* qui sopra lasciano nullptr se falliscono: il disegno li usa tutti senza altri controlli)
        return vs && ps && layout && vbuf && cbuf && camp && blend && rast;
    }

    // Fotografa la finestra (anche app DirectX/Chromium) e la carica sulla GPU, ritagliata alla parte visibile
    // daSchermo: se la finestra si vede intera e scoperta la foto si prende dallo schermo, senza PrintWindow
    // (che la fa ridisegnare tutta: su Chromium e simili si vede un lampo)
    bool cattura(HWND h, const RECT& visibile, Immagine& out, bool daSchermo = false) {
        RECT wr; if (!GetWindowRect(h, &wr)) return false;
        const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        if (ww <= 0 || wh <= 0) return false;
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = ww; bi.bmiHeader.biHeight = -wh;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC scr = GetDC(nullptr);
        HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) { if (dib) DeleteObject(dib); ReleaseDC(nullptr, scr); return false; }   // finestra enorme o memoria finita
        HDC mem = CreateCompatibleDC(scr);
        HGDIOBJ vecchio = SelectObject(mem, dib);
        BOOL ok = FALSE;
        if (daSchermo && scoperta && scoperta(h, visibile) && BitBlt(mem, 0, 0, ww, wh, scr, wr.left, wr.top, SRCCOPY)) { ok = TRUE; fotoDaSchermo = true; }
        else {
            // PrintWindow con un limite di tempo (un'app bloccata non deve fermare FluidWin)
            std::vector<UINT> st;
            if (stampa::finestra(h, ww, wh, st)) { memcpy(bits, st.data(), st.size() * sizeof(UINT)); ok = TRUE; }
        }
        GdiFlush();
        // foto nera o non riuscita (alcune app non si lasciano fotografare): se la finestra e' davvero visibile in
        // primo piano la si copia dallo schermo, com'e' adesso
        auto quasiNera = [&]() {
            size_t c = 0, n = 0;
            for (int y = 0; y < wh; y += 16) for (int x = 0; x < ww; x += 16) { n++; c += (((const UINT*)bits)[(size_t)y * ww + x] & 0xFFFFFF) != 0; }
            return c * 200 < n * 1 + 1 || !ok;
        };
        if (quasiNera()) {
            const POINT centro = {(visibile.left + visibile.right) / 2, (visibile.top + visibile.bottom) / 2};
            HWND sopra = WindowFromPoint(centro);
            // (solo se e' davvero opaca: una finestra resa quasi trasparente da FluidWin mentre la anima e' ancora
            // "sotto il punto", ma sullo schermo si vede la foto o lo sfondo, non lei: R20261114-022427-S8)
            COLORREF k = 0; BYTE alfa = 255; DWORD fl = 0;
            const bool opaca = !(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) || (GetLayeredWindowAttributes(h, &k, &alfa, &fl) && (!(fl & LWA_ALPHA) || alfa == 255));
            // (e scoperta per intero, non solo al centro: con un'altra app sopra un angolo, i suoi pixel finivano nella
            // foto e ricomparivano durante l'animazione, R20261121-003154-S4)
            if (opaca && sopra && GetAncestor(sopra, GA_ROOT) == h && (!scoperta || scoperta(h, visibile)) && BitBlt(mem, 0, 0, ww, wh, scr, wr.left, wr.top, SRCCOPY)) { GdiFlush(); ok = TRUE; fotoDaSchermo = true; }
        }
        const bool fatto = ok && carica(h, visibile, wr, (const UINT*)bits, out);
        SelectObject(mem, vecchio); DeleteDC(mem); DeleteObject(dib); ReleaseDC(nullptr, scr);
        return fatto;
    }

    // Pixel di tutta la finestra (rettangolo wr, BGRA riga per riga) -> foto della parte visibile sulla GPU, con il
    // ritocco (la capsula). false se e' quasi tutta nera (la finestra non era ancora disegnata)
    // conMip = false: una foto che si disegna solo a misura piena (lo schermo dietro una finestra che nasce): niente
    // catena di mipmap, che costava un terzo di memoria video in piu' e un GenerateMips a ogni finestra nata
    bool carica(HWND h, const RECT& visibile, const RECT& wr, const UINT* bits, Immagine& out, bool conMip = true) {
        const int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        const int sx = std::clamp((int)(visibile.left - wr.left), 0, ww), sy = std::clamp((int)(visibile.top - wr.top), 0, wh);
        const int vw = std::min((int)(visibile.right - visibile.left), ww - sx), vh = std::min((int)(visibile.bottom - visibile.top), wh - sy);
        if (!bits || vw <= 0 || vh <= 0) return false;
        std::vector<UINT> px((size_t)vw * vh);
        size_t colorati = 0;
        for (int y = 0; y < vh; y++) {
            const UINT* riga = bits + (size_t)(sy + y) * ww + sx;
            for (int x = 0; x < vw; x++) { px[(size_t)y * vw + x] = riga[x] | 0xFF000000u; colorati += (riga[x] & 0xFFFFFF) != 0; }   // opaca
        }
        // foto tutta nera: la finestra non era ancora disegnata, meglio l'animazione a molla
        if (colorati * 200 < px.size()) return false;
        // il bordo di 1 pixel lo disegna DWM: nella foto resta nero, e animando si vedeva una riga scura attorno
        // alla finestra. Diventa il colore appena dentro, un po' piu' scuro (come il bordo vero, grigio)
        if (vw > 2 && vh > 2) {
            auto bordo = [&](size_t i, size_t dentro) {
                if ((px[i] & 0xF8F8F8u) != 0) return;   // non nero: lo ha disegnato l'app
                const UINT c = px[dentro];
                px[i] = 0xFF000000u | ((((c >> 16) & 0xFF) * 13 / 16) << 16) | ((((c >> 8) & 0xFF) * 13 / 16) << 8) | ((c & 0xFF) * 13 / 16);
            };
            for (int x = 0; x < vw; x++) {
                bordo((size_t)x, (size_t)vw + x);
                bordo((size_t)(vh - 1) * vw + x, (size_t)(vh - 2) * vw + x);
            }
            for (int y = 0; y < vh; y++) {
                bordo((size_t)y * vw, (size_t)y * vw + 1);
                bordo((size_t)y * vw + vw - 1, (size_t)y * vw + vw - 2);
            }
        }
        float tinta[3];
        coloreFoto(px.data(), vw, vh, tinta);   // (prima della capsula dei tasti, che non e' della finestra; ~0,2 ms)
        if (ritocco) ritocco(h, visibile, vw, vh, (unsigned int*)px.data());
        if (!creaImmagine(vw, vh, out, conMip)) return false;
        std::copy(tinta, tinta + 3, out.tinta);
        ctx->UpdateSubresource(out.tex, 0, nullptr, px.data(), vw * 4, 0);
        if (conMip) ctx->GenerateMips(out.srv);   // rimpicciolita resta morbida, senza sfarfallio
        return true;
    }

    // Superficie per una foto che verra' riempita dal chiamante, anche direttamente dalla cattura GPU.
    // (conMip = false: un livello solo, e niente rifaiMips su questa immagine)
    bool creaImmagine(int larghezza, int altezza, Immagine& out, bool conMip = true) {
        out.libera();
        out.tinta[0] = out.tinta[1] = out.tinta[2] = -1;
        D3D11_TEXTURE2D_DESC td{}; td.Width = larghezza; td.Height = altezza; td.MipLevels = conMip ? 0 : 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (conMip ? D3D11_BIND_RENDER_TARGET : 0);
        td.MiscFlags = conMip ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
        if (FAILED(dev->CreateTexture2D(&td, nullptr, &out.tex))) return false;
        // (senza vista la foto non c'e': prima una vista nulla andava a GenerateMips e la foto risultava pronta, S5)
        if (FAILED(dev->CreateShaderResourceView(out.tex, nullptr, &out.srv)) || !out.srv) { out.libera(); return false; }
        out.w = larghezza; out.h = altezza;
        return true;
    }

    // Texture di un solo colore (LATO_TINTA x LATO_TINTA), per disegnare riquadri pieni con lo stesso shader delle
    // foto (angoli arrotondati compresi): il "chip" della riduzione a icona. r, g, b, a da 0 a 1; si salva
    // premoltiplicata, come lo shader si aspetta
    static const int LATO_TINTA = 64;
    bool tinta(float r, float g, float b, float a, Immagine& out) {
        out.libera();
        const UINT c = ((UINT)std::lround(a * 255) << 24) | ((UINT)std::lround(r * a * 255) << 16) | ((UINT)std::lround(g * a * 255) << 8) | (UINT)std::lround(b * a * 255);
        std::vector<UINT> px((size_t)LATO_TINTA * LATO_TINTA, c);
        D3D11_TEXTURE2D_DESC td{}; td.Width = LATO_TINTA; td.Height = LATO_TINTA; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd{px.data(), (UINT)(LATO_TINTA * 4), 0};
        if (FAILED(dev->CreateTexture2D(&td, &sd, &out.tex))) return false;
        if (FAILED(dev->CreateShaderResourceView(out.tex, nullptr, &out.srv))) { out.libera(); return false; }
        out.w = out.h = LATO_TINTA;
        return true;
    }

    // Fuori dalle animazioni la finestra e' 1x1 e fuori schermo: una finestra in primo piano grande quanto lo schermo
    // farebbe credere a Windows che sia aperta un'app a schermo intero (e per esempio silenzierebbe le notifiche).
    // Resta pero' sempre "mostrata": cosi' per attivarla basta allargarla, senza il ritardo di una nuova comparsa.
    // Dopo 15 s di inattivita' anche la swap chain scende a 64x64 (un colpo solo, 0 Hz dopo), liberando la VRAM.
    void mostra(bool si) {
        if (si == visibile) return;
        visibile = si;
        if (si) {
            KillTimer(finestra, 1);
            ripristinaSuperficie();
            // sotto al dock (se la finestra e' ancora valida; altrimenti ripiega su HWND_TOPMOST)
            posizionaSopra(SWP_NOACTIVATE | SWP_SHOWWINDOW);
        } else {
            SetWindowPos(finestra, nullptr, -32000, -32000, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER);
            SetTimer(finestra, 1, 15000, nullptr);
        }
    }

    // Schermi cambiati (risoluzione, monitor collegato o tolto, rotazione): l'overlay torna a coprire tutto lo schermo
    // virtuale, con una superficie della misura nuova (prima restava quella vecchia e il genio usciva deformato)
    void aggiornaSchermo() {
        origine = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
        const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), hh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (ridotta && !visibile) {
            if (w > 0 && hh > 0) { W = w; H = hh; }
            return;
        }
        if ((w != W || hh != H) && sc && w > 0 && hh > 0) {
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            if (rtv) { rtv->Release(); rtv = nullptr; }
            ctx->Flush();
            if (SUCCEEDED(sc->ResizeBuffers(0, (UINT)w, (UINT)hh, DXGI_FORMAT_UNKNOWN, 0))) { W = w; H = hh; ridotta = false; tuttoSporco = true; }
        }
        // la vista si rifa' anche a misura invariata se manca (prima, fallita una volta, il genio restava senza
        // superficie per sempre a quella risoluzione, R20261121-003154-S6)
        if (!rtv && sc) {
            ID3D11Texture2D* bb = nullptr;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb) { if (FAILED(dev->CreateRenderTargetView(bb, nullptr, &rtv))) rtv = nullptr; bb->Release(); }
        }
        if (visibile) posizionaSopra(SWP_NOACTIVATE);
    }

    // la GPU e' stata persa (driver aggiornato o riavviato, errore della scheda video): niente si disegna piu' finche'
    // il motore non si ricrea da capo (FluidWin si riavvia da solo)
    bool perso = false;
    UINT intervallo = 1;   // Present: 1 = aspetta il vblank di DWM; 0 quando il ritmo lo da' gia' uno schermo piu' lento (ritmo.h)
    void controllaPresent(HRESULT hr) { if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) perso = true; }
    bool gpuPersa() { if (!perso && dev && dev->GetDeviceRemovedReason() != S_OK) perso = true; return perso; }

    // Disegna un fotogramma con tutti gli elementi e lo presenta (attende il vblank)
    void disegna(const std::vector<Elemento>& el) {
        if (perso || (!rtv && !ripristinaSuperficie())) return;
        const float zero[4] = {0, 0, 0, 0};
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->ClearRenderTargetView(rtv, zero);
        D3D11_VIEWPORT vp{0, 0, (float)W, (float)H, 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->RSSetState(rast);
        ctx->IASetInputLayout(layout);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        UINT passo = sizeof(Vertice), off = 0;
        ctx->IASetVertexBuffers(0, 1, &vbuf, &passo, &off);
        ctx->VSSetShader(vs, nullptr, 0);
        ctx->PSSetShader(ps, nullptr, 0);
        ctx->PSSetSamplers(0, 1, &camp);
        ctx->VSSetConstantBuffers(0, 1, &cbuf);
        ctx->PSSetConstantBuffers(0, 1, &cbuf);
        const float bf[4] = {0, 0, 0, 0};
        ctx->OMSetBlendState(blend, bf, 0xFFFFFFFF);
        if (!logoProvato) { logoProvato = true; creaLogo(); }   // (una volta; se non riesce la tavola resta senza logo)
        ctx->PSSetShaderResources(1, 1, &logoMaschera.srv);
        // zona disegnata in questo fotogramma (coordinate schermo), per i rettangoli sporchi del Present (vedi sotto)
        float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
        const auto conta = [&](const Vertice& v) { bx0 = std::min(bx0, v.x); by0 = std::min(by0, v.y); bx1 = std::max(bx1, v.x); by1 = std::max(by1, v.y); };
        for (const Elemento& e : el) {
            if (!e.img || !e.img->srv || e.alfa <= 0.0) continue;
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(ctx->Map(cbuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
                Costanti* c = (Costanti*)m.pData;
                c->origine[0] = (float)origine.x; c->origine[1] = (float)origine.y;
                c->dimensione[0] = (float)W; c->dimensione[1] = (float)H;
                c->alfa = (float)e.alfa; c->raggio = e.raggio >= 0 ? (float)e.raggio : raggioAngoli;
                const bool misuraOmbra = e.ombra && e.ombraW > 0 && e.ombraH > 0;
                c->texDim[0] = misuraOmbra ? (float)e.ombraW : (float)e.img->w; c->texDim[1] = misuraOmbra ? (float)e.ombraH : (float)e.img->h;
                c->ombra = e.ombra ? 1.0f : 0.0f;
                c->pad[0] = (float)e.alza;
                c->pad[1] = (float)e.raggioY;
                c->estensione[0] = (float)e.finU; c->estensione[1] = (float)e.finV;
                c->sfumaBordo[0] = (float)e.sfumaX; c->sfumaBordo[1] = (float)e.sfumaY;
                c->tinta[0] = e.tinta[0]; c->tinta[1] = e.tinta[1]; c->tinta[2] = e.tinta[2];
                c->tinta[3] = e.ombra ? 0.0f : (float)std::clamp(e.vuoto, 0.0, 1.0);
                c->logo[0] = logoMaschera.srv ? (float)e.logo : 0.0f; c->logo[1] = c->logo[2] = c->logo[3] = 0;
                ctx->Unmap(cbuf, 0);
            }
            ctx->PSSetShaderResources(0, 1, &e.img->srv);
            if (e.maglia) {
                if (e.colonne * 2 > RIGHE * 2) continue;   // il buffer dei vertici ha posto per RIGHE * 2 vertici per striscia
                for (int k = 0; k < e.righe * e.colonne; k++) conta(e.maglia[k]);
                // una striscia di triangoli per ogni coppia di righe della griglia
                for (int r = 0; r + 1 < e.righe; r++) {
                    if (FAILED(ctx->Map(vbuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) break;
                    Vertice* o = (Vertice*)m.pData;
                    for (int c = 0; c < e.colonne; c++) { o[c * 2] = e.maglia[r * e.colonne + c]; o[c * 2 + 1] = e.maglia[(r + 1) * e.colonne + c]; }
                    ctx->Unmap(vbuf, 0);
                    ctx->Draw(e.colonne * 2, 0);
                }
                continue;
            }
            static Vertice v[RIGHE * 2];   // (la memoria mappata non si rilegge: si prepara qui, si conta, si copia)
            griglia(e, v);
            for (const Vertice& x : v) conta(x);
            if (FAILED(ctx->Map(vbuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) continue;
            memcpy(m.pData, v, sizeof(v));
            ctx->Unmap(vbuf, 0);
            ctx->Draw(RIGHE * 2, 0);
        }
        // Rettangoli sporchi (audit sul doppio schermo, P2): la superficie e' grande quanto tutti gli schermi insieme,
        // e senza indicazioni DWM ricomponeva ogni schermo a ogni fotogramma, anche quelli dove non si muove niente (e
        // con due schede video copiava la superficie intera dall'una all'altra). Il contenuto resta intero e corretto
        // (si pulisce e si ridisegna tutto): si dice solo cosa e' cambiato, cioe' la zona di adesso piu' quella del
        // fotogramma prima (dove c'era qualcosa che ora non c'e'). Dopo un ResizeBuffers si presenta tutto
        RECT ora{};
        if (bx1 >= bx0) ora = {(LONG)std::floor(bx0) - origine.x - 2, (LONG)std::floor(by0) - origine.y - 2,
                               (LONG)std::ceil(bx1) - origine.x + 2, (LONG)std::ceil(by1) - origine.y + 2};
        RECT sporco{}; UnionRect(&sporco, &ora, &zonaPrima);
        const RECT tutta{0, 0, W, H};
        IntersectRect(&sporco, &sporco, &tutta);
        zonaPrima = ora;
        DXGI_PRESENT_PARAMETERS pp{};
        if (!tuttoSporco) {
            if (IsRectEmpty(&sporco)) sporco = {0, 0, 1, 1};   // (niente cambiato: un pixel trasparente com'era)
            pp.DirtyRectsCount = 1; pp.pDirtyRects = &sporco;
        }
        tuttoSporco = false;
        controllaPresent(sc->Present1(intervallo, 0, &pp));
    }

    // GPU e contesto del genio (le immagini vive della gelatina arrivano qui, senza passare dal processore)
    ID3D11Device* dispositivo() const { return dev; }
    ID3D11DeviceContext* contesto() const { return ctx; }

    // dst diventa una copia di src (stessa misura, stessi livelli di dettaglio), pronta a ricevere le immagini vive
    bool copia(const Immagine& src, Immagine& dst) {
        dst.libera();
        if (!src.tex) return false;
        D3D11_TEXTURE2D_DESC td{}; src.tex->GetDesc(&td);
        if (FAILED(dev->CreateTexture2D(&td, nullptr, &dst.tex))) return false;
        ctx->CopyResource(dst.tex, src.tex);
        if (FAILED(dev->CreateShaderResourceView(dst.tex, nullptr, &dst.srv))) { dst.libera(); return false; }
        dst.w = src.w; dst.h = src.h;
        return true;
    }

    // dopo aver cambiato il livello principale di un'immagine: si rifanno quelli piu' piccoli (rimpicciolita resta morbida)
    void rifaiMips(Immagine& i) { if (i.srv) ctx->GenerateMips(i.srv); }

    // Copia del solo livello principale in un'immagine nuova, con o senza mipmap (vedi creaImmagine). Per il contenuto
    // vivo della gelatina: senza mipmap durante il trascinamento (si disegna a grandezza naturale: rifarle a ogni
    // immagine era lavoro della GPU sprecato), con le mipmap una volta sola se poi la rimpicciolisce il genio
    bool copiaLivello0(const Immagine& src, Immagine& dst, bool conMip) {
        dst.libera();
        if (!src.tex || !creaImmagine(src.w, src.h, dst, conMip)) return false;
        ctx->CopySubresourceRegion(dst.tex, 0, 0, 0, 0, src.tex, 0, nullptr);
        std::copy(src.tinta, src.tinta + 3, dst.tinta);
        if (conMip) ctx->GenerateMips(dst.srv);
        return true;
    }

    // Pulisce l'overlay (nessun contenuto) senza nasconderlo
    void svuota() {
        if (perso || (!visibile && ridotta) || (!rtv && !ripristinaSuperficie())) return;
        const float zero[4] = {0, 0, 0, 0};
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->ClearRenderTargetView(rtv, zero);
        zonaPrima = RECT{}; tuttoSporco = true;   // (presentato per intero: il prossimo fotogramma riparte da zero)
        controllaPresent(sc->Present(intervallo, 0));
    }

private:
    bool ridotta = false;
    RECT zonaPrima{};          // zona disegnata nel fotogramma prima (coordinate della superficie)
    bool tuttoSporco = true;   // il prossimo Present e' per intero (superficie nuova o ridimensionata)
    Immagine logoMaschera;      // logo di FluidWin per la tavola della gelatina (bianco su trasparente, con mipmap)
    bool logoProvato = false;

    // Percorso SVG con soli comandi assoluti M L A C Z (quelli di icona.svg) -> figura di Direct2D
    static void percorsoSvg(ID2D1GeometrySink* s, const char* p) {
        auto num = [&p]() { while (*p == ' ' || *p == ',') p++; char* f = nullptr; const float v = std::strtof(p, &f); p = f; return v; };
        bool aperta = false;
        while (*p) {
            while (*p == ' ') p++;
            const char c = *p ? *p++ : 0;
            if (c == 'M') { const float x = num(), y = num(); if (aperta) s->EndFigure(D2D1_FIGURE_END_CLOSED); s->BeginFigure({x, y}, D2D1_FIGURE_BEGIN_FILLED); aperta = true; }
            else if (c == 'L') { const float x = num(), y = num(); s->AddLine({x, y}); }
            else if (c == 'A') {
                const float rx = num(), ry = num(), rot = num(), grande = num(), verso = num(), x = num(), y = num();
                s->AddArc({{x, y}, {rx, ry}, rot, verso != 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                           grande != 0 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
            }
            else if (c == 'C') { const float a = num(), b = num(), cc = num(), d = num(), e = num(), f = num(); s->AddBezier({{a, b}, {cc, d}, {e, f}}); }
            else if (c == 'Z') { if (aperta) s->EndFigure(D2D1_FIGURE_END_CLOSED); aperta = false; }
            else if (!c) break;
        }
        if (aperta) s->EndFigure(D2D1_FIGURE_END_CLOSED);
    }

    // Il logo di FluidWin (le quattro forme bianche di icona.svg, senza il quadrato blu) disegnato una volta da
    // Direct2D in una maschera 256x256 sul processore, poi caricato con le mipmap (la tavola lo mostra a 40-150 px)
    void creaLogo() {
        const int L = 256;
        IWICImagingFactory* wic = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) return;
        IWICBitmap* bmp = nullptr; ID2D1RenderTarget* rt = nullptr; ID2D1PathGeometry* geo = nullptr; ID2D1SolidColorBrush* pen = nullptr;
        std::vector<UINT> px((size_t)L * L, 0);
        bool ok = SUCCEEDED(wic->CreateBitmap(L, L, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)) && bmp &&
                  SUCCEEDED(fabbriche::d2d()->CreateWicBitmapRenderTarget(bmp, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &rt)) && rt &&
                  SUCCEEDED(fabbriche::d2d()->CreatePathGeometry(&geo)) && geo &&
                  SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &pen)) && pen;
        if (ok) {
            ID2D1GeometrySink* s = nullptr;
            ok = SUCCEEDED(geo->Open(&s)) && s;
            if (ok) {
                s->SetFillMode(D2D1_FILL_MODE_WINDING);
                percorsoSvg(s, "M 59 50 L 74 50 A 7 7 0 0 1 81 57 A 6 6 0 0 0 87 63 L 108 63 A 8 8 0 0 1 116 71 L 116 96 A 8 8 0 0 1 108 104 L 72 104 A 8 8 0 0 1 64 96 L 64 87 A 6 6 0 0 0 58 81 L 59 81 A 7 7 0 0 1 52 74 L 52 57 A 7 7 0 0 1 59 50 Z");
                percorsoSvg(s, "M 118 56 A 3 3 0 0 1 118 50 L 210 50 A 3 3 0 0 1 210 56 A 7 7 0 0 0 203 63 L 203 90 A 14 14 0 0 1 189 104 L 139 104 A 14 14 0 0 1 125 90 L 125 63 A 7 7 0 0 0 118 56 Z");
                percorsoSvg(s, "M 122 112 L 152 112 A 8 8 0 0 1 160 120 L 160 126 C 160 150 180 162 204 162 L 208 162 A 8 8 0 0 1 216 170 L 216 214 A 8 8 0 0 1 208 222 L 184 222 A 8 8 0 0 1 176 214 L 176 200 C 176 180 160 170 136 170 L 122 170 A 8 8 0 0 1 114 162 L 114 120 A 8 8 0 0 1 122 112 Z");
                ok = SUCCEEDED(s->Close());
                s->Release();
            }
        }
        if (ok) {
            // forme dell'SVG (gruppo spostato di -6,-8) tra x 46..210 e y 42..214: centrate nella maschera, con un
            // margine di 8 pixel (le mipmap non mangiano i bordi)
            const float sc = (L - 16) / 172.0f;
            rt->BeginDraw();
            rt->Clear(D2D1::ColorF(0, 0, 0, 0));
            rt->SetTransform(D2D1::Matrix3x2F::Translation(-6 - 128, -8 - 128) * D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(L / 2.0f, L / 2.0f));
            rt->FillGeometry(geo, pen);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(62, 112, 106, 204), 12, 12), pen);   // il dock
            ok = SUCCEEDED(rt->EndDraw()) && SUCCEEDED(bmp->CopyPixels(nullptr, L * 4, (UINT)(px.size() * 4), (BYTE*)px.data()));
        }
        if (pen) pen->Release();
        if (geo) geo->Release();
        if (rt) rt->Release();
        if (bmp) bmp->Release();
        wic->Release();
        if (!ok || !creaImmagine(L, L, logoMaschera, true)) { logoMaschera.libera(); return; }
        ctx->UpdateSubresource(logoMaschera.tex, 0, nullptr, px.data(), L * 4, 0);
        ctx->GenerateMips(logoMaschera.srv);
    }

    void posizionaSopra(UINT bandiere) {
        if (sotto && !IsWindow(sotto)) sotto = nullptr;
        if (!SetWindowPos(finestra, sotto ? sotto : HWND_TOPMOST, origine.x, origine.y, W, H, bandiere) && sotto) {
            sotto = nullptr;
            SetWindowPos(finestra, HWND_TOPMOST, origine.x, origine.y, W, H, bandiere);
        }
    }

    void riduciSuperficieRiposo() {
        if (visibile || ridotta || !sc || !ctx || perso) return;
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (rtv) { rtv->Release(); rtv = nullptr; }
        ctx->Flush();
        if (SUCCEEDED(sc->ResizeBuffers(0, 64, 64, DXGI_FORMAT_UNKNOWN, 0))) { ridotta = true; tuttoSporco = true; }
        else ripristinaSuperficie();
    }

    bool ripristinaSuperficie() {
        if (!sc || !dev || !ctx || perso || W <= 0 || H <= 0) return false;
        if (!ridotta && rtv) return true;
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (rtv) { rtv->Release(); rtv = nullptr; }
        ctx->Flush();
        const HRESULT hr = sc->ResizeBuffers(0, (UINT)W, (UINT)H, DXGI_FORMAT_UNKNOWN, 0);
        controllaPresent(hr);
        if (FAILED(hr)) return false;
        ridotta = false; tuttoSporco = true;
        ID3D11Texture2D* bb = nullptr;
        if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb) {
            if (FAILED(dev->CreateRenderTargetView(bb, nullptr, &rtv))) rtv = nullptr;
            bb->Release();
        }
        return rtv != nullptr;
    }

    static double morbido(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3.0 - 2.0 * x); }

    // La curva del genio. Due movimenti che si sovrappongono:
    //  - i lati si piegano verso l'icona, di piu' quanto piu' la riga e' vicina alla barra
    //  - la finestra scivola verso la barra; le righe che la raggiungono si schiacciano nell'icona
    // Si calcola sempre con la barra in basso: col dock in alto o ai lati (e.lato) finestra e icona passano prima in un
    // sistema girato in cui il dock e' in basso (canonico), e i vertici tornano indietro; u e v seguono la foto vera
    static void griglia(const Elemento& e, Vertice* out) {
        const int lato = std::clamp(e.lato, 0, 3);
        const RECT fc = rettCanonico(lato, e.finestra), icc = rettCanonico(lato, e.icona);   // (vedi canonico)
        const double L = fc.left, T = fc.top, R = fc.right, B = fc.bottom;
        // la "bocca" e' meta' dell'icona: la finestra si stringe piu' a punta prima di entrarci
        const double ic = (icc.left + icc.right) / 2.0, mezza = (icc.right - icc.left) * 0.25;
        const double il = ic - mezza, ir = ic + mezza;
        double ty = icc.top;
        if (ty < B + 1) ty = B + 1;                         // la finestra tocca gia' la barra: la "bocca" e' appena sotto
        const double piega = morbido(e.p / 0.45);           // i lati si curvano
        const double scivola = morbido((e.p - 0.22) / 0.78); // poi la finestra scende nella barra
        const double D = ty - T;
        for (int k = 0; k < RIGHE; k++) {
            const double v = (double)k / (RIGHE - 1);
            const double y0 = T + v * (B - T);
            const double y = std::min(y0 + scivola * D, ty);
            const double f = morbido((y - T) / std::max(1.0, D));   // 0 in alto, 1 alla barra
            const double s = f * piega;
            const double xl = L + (il - L) * s, xr = R + (ir - R) * s;
            const P2 pl = dalCanonico(lato, xl, y), pr = dalCanonico(lato, xr, y);
            float ul, vl, ur, vr;   // (u e v della foto vera: vedi uvDalCanonico)
            uvDalCanonico(lato, 0.0f, (float)v, ul, vl); uvDalCanonico(lato, 1.0f, (float)v, ur, vr);
            out[k * 2 + 0] = {(float)pl.x, (float)pl.y, ul, vl};
            out[k * 2 + 1] = {(float)pr.x, (float)pr.y, ur, vr};
        }
    }

    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain1* sc = nullptr;
    IDCompositionDevice* dcomp = nullptr;
    IDCompositionTarget* target = nullptr;
    IDCompositionVisual* visual = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11InputLayout* layout = nullptr;
    ID3D11Buffer* vbuf = nullptr;
    ID3D11Buffer* cbuf = nullptr;
    ID3D11SamplerState* camp = nullptr;
    ID3D11BlendState* blend = nullptr;
    ID3D11RasterizerState* rast = nullptr;
};

} // namespace genio
