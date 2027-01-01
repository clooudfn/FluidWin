// Cose del PC che il notch e il centro di controllo mostrano (letti dal thread principale, a giri leggeri):
//  - microfono in uso: le sessioni audio attive sui dispositivi di registrazione (WASAPI, API documentata), con il
//    nome dell'app dall'istantanea dei processi (senza aprirli); muto del microfono predefinito;
//  - webcam in uso: il registro della privacy di Windows (ConsentStore\webcam, LastUsedTimeStart > LastUsedTimeStop).
//    Non tutte le versioni di Windows lo scrivono: se non c'e', la webcam semplicemente non risulta mai in uso;
//  - batteria (portatili): alimentatore attaccato o staccato, batteria scarica (20% e 10%);
//  - cuffie Bluetooth collegate: un'uscita audio nuova il cui dispositivo (stesso "contenitore") e' Bluetooth; la
//    batteria se Windows la conosce (proprieta' {104EA319-...},2 del dispositivo Bluetooth).
// Gli avvisi (batteria, cuffie) li manda 'avviso'.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <setupapi.h>
#include <devpropdef.h>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>
#include <functional>
#include <algorithm>
#include <cwctype>
#include <mutex>
#include <atomic>
#include <memory>
#include "pool.h"
#include "testi.h"

namespace sensori {

enum Simbolo { S_PUNTINA, S_BATTERIA, S_CUFFIE, S_ALIMENTAZIONE, S_LINGUA };

class Sensori {
public:
    static Sensori& io() { static Sensori s; return s; }

    ~Sensori() {
        if (chiaveCam) { RegCloseKey(chiaveCam); chiaveCam = nullptr; }
        if (eventoCam) { CloseHandle(eventoCam); eventoCam = nullptr; }
    }

    std::vector<std::wstring> micApp, camApp;   // app che usano microfono e webcam
    bool micMuto = false, micC = false;          // muto; c'e' un microfono
    int batteria = -1;                           // percentuale, -1 senza batteria
    bool inCarica = false;                       // alimentatore collegato
    bool caricando = false;                      // ... e la batteria si sta davvero caricando (non gia' piena)
    int minutiRestanti = -1;                     // a batteria: quanto manca secondo Windows, -1 se non si sa
    UINT versione = 0;                           // cambia quando cambia qualcosa di quanto sopra (tranne minutiRestanti)
    // cambia con minutiRestanti: la stima di Windows si muove quasi a ogni lettura (2 s) e la mostra solo il centro di
    // controllo; con versione si ridisegnerebbe anche il notch ogni volta, a batteria
    UINT versioneTempo = 0;
    // avviso per il notch: testo, simbolo, valore (batteria %, -1 se non si sa), acceso (in carica)
    std::function<void(const std::wstring&, int, int, bool)> avviso;

    // dal timer principale (500 ms): ogni cosa al suo ritmo
    void controlla() {
        consegnaCuffie();
        giro++;
        if (giro % 2 == 0) { microfono(); webcam(); }
        if (giro % 4 == 1) batteriaPC();
        if (giro % 4 == 3) uscite();
    }

    void muta(bool si) {
        IAudioEndpointVolume* v = volumeMic();
        if (!v) return;
        v->SetMute(si, nullptr); v->Release();
        micMuto = si; versione++;
    }

private:
    struct AscoltoUscite final : IMMNotificationClient {
        std::atomic<ULONG> ref{1};
        std::atomic<bool> cambiate{true};
        std::atomic<bool> micCambiati{true};   // per microfono(): microfoni aggiunti, tolti o predefinito cambiato
        virtual ~AscoltoUscite() = default;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (!ppv) return E_POINTER;
            if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
                *ppv = static_cast<IMMNotificationClient*>(this); AddRef(); return S_OK;
            }
            *ppv = nullptr; return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ref.fetch_add(1, std::memory_order_relaxed) + 1; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG r = ref.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (r == 0) delete this;
            return r;
        }
        void segna() { cambiate.store(true, std::memory_order_relaxed); micCambiati.store(true, std::memory_order_relaxed); }
        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { segna(); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { segna(); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { segna(); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow f, ERole, LPCWSTR) override { if (f == eCapture) micCambiati.store(true, std::memory_order_relaxed); return S_OK; }
        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
    };

    struct AvvisoCuffia { std::wstring testo; int bat = -1; };
    struct CodaCuffie {
        std::mutex mx;
        std::vector<AvvisoCuffia> lista;
        std::atomic<bool> pronti{false};
    };
    struct LavoroCuffie {
        std::shared_ptr<CodaCuffie> coda;
        GUID contenitore{};
        std::wstring nome;
    };

    unsigned giro = 0;
    IMMDeviceEnumerator* en = nullptr;
    AscoltoUscite* ascolto = nullptr;
    std::set<std::wstring> usciteViste;
    bool primaUscite = true, primaBatteria = true;
    bool caricaPrima = false; int sogliaAvvisata = 101;
    std::unordered_map<DWORD, std::pair<ULONGLONG, std::wstring>> nomiPid;
    HKEY chiaveCam = nullptr;
    HANDLE eventoCam = nullptr;
    bool camPrimaVolta = true;
    std::shared_ptr<CodaCuffie> codaCuffie = std::make_shared<CodaCuffie>();

    IMMDeviceEnumerator* enumeratore() {
        if (!en && SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&en))) && en) {
            ascolto = new AscoltoUscite();
            if (FAILED(en->RegisterEndpointNotificationCallback(ascolto))) { ascolto->Release(); ascolto = nullptr; }
        }
        return en;
    }

    IAudioEndpointVolume* volumeMic() {
        IMMDeviceEnumerator* e = enumeratore();
        IMMDevice* d = nullptr; IAudioEndpointVolume* v = nullptr;
        if (e && SUCCEEDED(e->GetDefaultAudioEndpoint(eCapture, eConsole, &d)) && d) {
            d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, (void**)&v);
            d->Release();
        }
        return v;
    }

    // legge il nome dell'eseguibile del solo processo interessato (senza istantanee di tutti i processi del sistema)
    // e lo conserva finche' il processo resta lo stesso (data di creazione per non confondere un PID riusato)
    std::wstring nomeProcesso(DWORD pid) {
        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hp) return L"";
        FILETIME creazione{}, uscita{}, kernel{}, utente{};
        ULONGLONG tCreazione = 0;
        if (GetProcessTimes(hp, &creazione, &uscita, &kernel, &utente))
            tCreazione = ((ULONGLONG)creazione.dwHighDateTime << 32) | creazione.dwLowDateTime;
        if (tCreazione) {
            const auto it = nomiPid.find(pid);
            if (it != nomiPid.end() && it->second.first == tCreazione) {
                CloseHandle(hp);
                return it->second.second;
            }
        }
        wchar_t percorso[1024];
        DWORD n = 1024;
        std::wstring nome;
        if (QueryFullProcessImageNameW(hp, 0, percorso, &n) && n > 0) {
            std::wstring p(percorso, n);
            const size_t barra = p.find_last_of(L"\\/");
            if (barra != std::wstring::npos) p = p.substr(barra + 1);
            nome = bello(std::move(p));
        }
        CloseHandle(hp);
        if (!nome.empty() && tCreazione) {
            if (nomiPid.size() > 128) nomiPid.clear();
            nomiPid[pid] = {tCreazione, nome};
        }
        return nome;
    }

    // "discord.exe" -> "Discord"
    static std::wstring bello(std::wstring s) {
        const size_t p = s.rfind(L'.'); if (p != std::wstring::npos && p > 0) s.resize(p);
        if (!s.empty()) s[0] = (wchar_t)towupper(s[0]);
        return s;
    }

    // Gestori delle sessioni dei microfoni e volume di quello predefinito: si rifanno solo quando Windows avvisa che i
    // dispositivi sono cambiati (o a ogni giro, se l'avviso non si e' potuto registrare). Rifatti ogni secondo costavano
    // ~5 ms nel thread principale (misura del 29/11: un elenco dei dispositivi e un Activate per microfono a ogni giro)
    std::vector<IAudioSessionManager2*> gestoriMic;
    IAudioEndpointVolume* volMic = nullptr;
    void liberaMic() {
        for (auto* m : gestoriMic) m->Release();
        gestoriMic.clear();
        if (volMic) { volMic->Release(); volMic = nullptr; }
    }
    // false: qualcosa non si e' potuto preparare (elenco, un gestore, il volume): si rifa' al giro dopo, come prima della
    // copia, invece di restare ciechi fino al prossimo cambio di dispositivi (R20261129-175809-S2)
    bool rifaiMic(IMMDeviceEnumerator* e) {
        liberaMic();
        bool tutto = true;
        UINT n = 0;
        IMMDeviceCollection* col = nullptr;
        if (e && SUCCEEDED(e->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col)) && col) {
            if (FAILED(col->GetCount(&n))) { n = 0; tutto = false; }
            for (UINT i = 0; i < n; i++) {
                IMMDevice* d = nullptr; if (FAILED(col->Item(i, &d)) || !d) { tutto = false; continue; }
                IAudioSessionManager2* m = nullptr;
                if (SUCCEEDED(d->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, (void**)&m)) && m) gestoriMic.push_back(m);
                else tutto = false;
                d->Release();
            }
            col->Release();
        } else tutto = false;
        micC = n > 0;   // (un microfono senza gestore conta comunque: c'e')
        volMic = volumeMic();
        if (n > 0 && !volMic) tutto = false;   // (nessun microfono: nessun predefinito, ed e' giusto)
        return tutto;
    }

    void microfono() {
        std::vector<std::wstring> app;
        const bool cPrima = micC;
        IMMDeviceEnumerator* e = enumeratore();
        bool rotto = false;   // un gestore non risponde (dispositivo invalidato) o non si e' preparato: si rifanno al giro dopo
        if (!ascolto || ascolto->micCambiati.exchange(false, std::memory_order_relaxed)) rotto = !rifaiMic(e);
        for (IAudioSessionManager2* m : gestoriMic) {
            IAudioSessionEnumerator* se = nullptr;
            if (FAILED(m->GetSessionEnumerator(&se)) || !se) { rotto = true; continue; }
            int k = 0; se->GetCount(&k);
            for (int j = 0; j < k; j++) {
                IAudioSessionControl* sc = nullptr; if (FAILED(se->GetSession(j, &sc)) || !sc) continue;
                AudioSessionState st = AudioSessionStateInactive; sc->GetState(&st);
                IAudioSessionControl2* s2 = nullptr;
                if (st == AudioSessionStateActive && SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&s2))) && s2) {
                    DWORD pid = 0; s2->GetProcessId(&pid);
                    if (pid && pid != GetCurrentProcessId() && s2->IsSystemSoundsSession() != S_OK) {
                        std::wstring nome = nomeProcesso(pid);
                        if (nome.empty()) nome = testi::t(L"Un'app", L"An app");
                        if (std::find(app.begin(), app.end(), nome) == app.end()) app.push_back(nome);
                    }
                    s2->Release();
                }
                sc->Release();
            }
            se->Release();
        }
        bool muto = false;
        if (volMic) { BOOL b = FALSE; if (SUCCEEDED(volMic->GetMute(&b))) muto = b != FALSE; else rotto = true; }
        if (rotto && ascolto) ascolto->micCambiati.store(true, std::memory_order_relaxed);
        if (app != micApp || micC != cPrima || muto != micMuto) { micApp = std::move(app); micMuto = muto; versione++; }
    }

    // registro della privacy: un'app usa la webcam se l'ultimo inizio e' dopo l'ultima fine
    static void inUso(HKEY radice, const wchar_t* chiave, bool nonPacchetto, std::vector<std::wstring>& out) {
        HKEY k = nullptr;
        if (RegOpenKeyExW(radice, chiave, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
        for (DWORD i = 0; i < 500; i++) {
            wchar_t n[512]; DWORD ln = 512;
            if (RegEnumKeyExW(k, i, n, &ln, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            ULONGLONG a = 0, b = 0; DWORD s = sizeof(a);
            if (RegGetValueW(k, n, L"LastUsedTimeStart", RRF_RT_REG_QWORD, nullptr, &a, &s) != ERROR_SUCCESS) continue;
            s = sizeof(b); RegGetValueW(k, n, L"LastUsedTimeStop", RRF_RT_REG_QWORD, nullptr, &b, &s);
            if (a && a > b) {
                std::wstring x = n;
                if (nonPacchetto) { const size_t p = x.rfind(L'#'); if (p != std::wstring::npos) x = x.substr(p + 1); x = bello(x); }
                else { const size_t u = x.find(L'_'); if (u != std::wstring::npos) x.resize(u); const size_t p = x.rfind(L'.'); if (p != std::wstring::npos) x = x.substr(p + 1); }
                if (std::find(out.begin(), out.end(), x) == out.end()) out.push_back(x);
            }
        }
        RegCloseKey(k);
    }

    // legge ConsentStore\webcam solo alla prima esecuzione e poi quando il kernel segnala una modifica sull'albero
    void webcam() {
        const wchar_t* base = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\webcam";
        if (!chiaveCam && (camPrimaVolta || giro % 20 == 2)) {
            if (RegOpenKeyExW(HKEY_CURRENT_USER, base, 0, KEY_NOTIFY | KEY_READ, &chiaveCam) == ERROR_SUCCESS) {
                if (!eventoCam) eventoCam = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                // (registrazione controllata: senza, il sensore restava cieco fino al riavvio. Fallita: chiave chiusa e
                // nuovo tentativo al giro di ripiego, R20261129-012511-S3)
                if (eventoCam && RegNotifyChangeKeyValue(chiaveCam, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, eventoCam, TRUE) == ERROR_SUCCESS) {
                    camPrimaVolta = true;
                } else {
                    RegCloseKey(chiaveCam); chiaveCam = nullptr;
                }
            }
        }
        if (!chiaveCam || !eventoCam) {
            if (!camPrimaVolta) return;
            camPrimaVolta = false;
        } else {
            // si rinnova solo dopo un avviso consumato (prima anche alla prima lettura: due registrazioni insieme) e si
            // controlla: un rinnovo fallito chiude la chiave e si riprova al giro di ripiego (R20261129-012511-S3)
            const bool avviso = WaitForSingleObject(eventoCam, 0) == WAIT_OBJECT_0;
            if (!camPrimaVolta && !avviso) return;
            camPrimaVolta = false;
            if (avviso && RegNotifyChangeKeyValue(chiaveCam, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, eventoCam, TRUE) != ERROR_SUCCESS) {
                RegCloseKey(chiaveCam); chiaveCam = nullptr;
            }
        }
        std::vector<std::wstring> app;
        inUso(HKEY_CURRENT_USER, base, false, app);
        inUso(HKEY_CURRENT_USER, (std::wstring(base) + L"\\NonPackaged").c_str(), true, app);
        if (app != camApp) { camApp = std::move(app); versione++; }
    }

    void batteriaPC() {
        SYSTEM_POWER_STATUS ps{};
        if (!GetSystemPowerStatus(&ps)) return;
        const bool c = !(ps.BatteryFlag & 128) && ps.BatteryFlag != 255 && ps.BatteryLifePercent <= 100;
        const int pc = c ? ps.BatteryLifePercent : -1;
        const bool carica = ps.ACLineStatus == 1;
        const bool sta = c && carica && (ps.BatteryFlag & 8);   // 8: in carica
        const int minuti = c && !carica && ps.BatteryLifeTime != (DWORD)-1 ? (int)(ps.BatteryLifeTime / 60) : -1;
        if (pc != batteria || carica != inCarica || sta != caricando) { batteria = pc; inCarica = carica; caricando = sta; versione++; }
        if (minuti != minutiRestanti) { minutiRestanti = minuti; versioneTempo++; }
        if (!c) return;
        if (primaBatteria) { primaBatteria = false; caricaPrima = carica; sogliaAvvisata = pc <= 10 ? 10 : pc <= 20 ? 20 : 101; return; }
        wchar_t b[96];
        if (carica != caricaPrima) {
            caricaPrima = carica;
            swprintf(b, 96, carica ? testi::t(L"In carica · %d%%", L"Charging · %d%%") : testi::t(L"Alimentatore scollegato · %d%%", L"Unplugged · %d%%"), pc);
            if (avviso) avviso(b, S_ALIMENTAZIONE, pc, carica);
            if (carica) sogliaAvvisata = 101;
        }
        if (!carica && pc <= 20 && sogliaAvvisata > (pc <= 10 ? 10 : 20)) {
            sogliaAvvisata = pc <= 10 ? 10 : 20;
            swprintf(b, 96, testi::t(L"Batteria scarica · %d%%", L"Low battery · %d%%"), pc);
            if (avviso) avviso(b, S_BATTERIA, pc, false);
        }
    }

    void consegnaCuffie() {
        if (!codaCuffie || !codaCuffie->pronti.exchange(false, std::memory_order_acquire)) return;
        std::vector<AvvisoCuffia> pronte;
        {
            std::lock_guard<std::mutex> g(codaCuffie->mx);
            pronte.swap(codaCuffie->lista);
        }
        if (!avviso) return;
        for (const auto& x : pronte) avviso(x.testo, S_CUFFIE, x.bat, false);
    }

    static DWORD WINAPI threadCuffie(LPVOID p) {
        std::unique_ptr<LavoroCuffie> lv(static_cast<LavoroCuffie*>(p));
        bool bt = false; int bat = -1;
        static const DEVPROPKEY BATTERIA = {{0x104EA319, 0x6EE2, 0x4701, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}}, 2};
        static const DEVPROPKEY CONT_DEV = {{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};
        HDEVINFO h = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        if (h == INVALID_HANDLE_VALUE) return 0;
        SP_DEVINFO_DATA di{}; di.cbSize = sizeof(di);
        for (DWORD i = 0; SetupDiEnumDeviceInfo(h, i, &di) && i < 5000; i++) {
            DEVPROPTYPE t = 0; GUID g{};
            if (!SetupDiGetDevicePropertyW(h, &di, &CONT_DEV, &t, (BYTE*)&g, sizeof(g), nullptr, 0) || t != DEVPROP_TYPE_GUID || g != lv->contenitore) continue;
            wchar_t ist[512] = L"";
            SetupDiGetDeviceInstanceIdW(h, &di, ist, 512, nullptr);
            if (!_wcsnicmp(ist, L"BTHENUM", 7) || !_wcsnicmp(ist, L"BTHLE", 5) || !_wcsnicmp(ist, L"BTHHFENUM", 9)) bt = true;
            BYTE b8 = 0;
            if (SetupDiGetDevicePropertyW(h, &di, &BATTERIA, &t, &b8, sizeof(b8), nullptr, 0) && t == DEVPROP_TYPE_BYTE && b8 <= 100) bat = b8;
        }
        SetupDiDestroyDeviceInfoList(h);
        if (!bt || !lv->coda) return 0;
        wchar_t t[160];
        if (bat >= 0) swprintf(t, 160, L"%ls · %d%%", lv->nome.c_str(), bat);
        else swprintf(t, 160, testi::t(L"%ls · connesse", L"%ls · connected"), lv->nome.c_str());
        {
            std::lock_guard<std::mutex> g(lv->coda->mx);
            lv->coda->lista.push_back({t, bat});
        }
        lv->coda->pronti.store(true, std::memory_order_release);
        return 0;
    }

    // uscite audio: una nuova che e' Bluetooth = cuffie collegate (enumera solo quando MMDevAPI segnala un cambio)
    void uscite() {
        IMMDeviceEnumerator* e = enumeratore();
        if (!e) return;
        if (!primaUscite && ascolto && !ascolto->cambiate.exchange(false, std::memory_order_relaxed)) return;
        IMMDeviceCollection* col = nullptr;
        if (FAILED(e->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) || !col) return;
        std::set<std::wstring> ora;
        std::vector<IMMDevice*> nuove;
        UINT n = 0; col->GetCount(&n);
        for (UINT i = 0; i < n; i++) {
            IMMDevice* d = nullptr; if (FAILED(col->Item(i, &d)) || !d) continue;
            LPWSTR id = nullptr;
            if (SUCCEEDED(d->GetId(&id)) && id) {
                ora.insert(id);
                if (!primaUscite && !usciteViste.count(id)) { nuove.push_back(d); d = nullptr; }
                CoTaskMemFree(id);
            }
            if (d) d->Release();
        }
        col->Release();
        usciteViste = std::move(ora);
        primaUscite = false;
        for (IMMDevice* d : nuove) { cuffie(d); d->Release(); }
    }

    // la scansione di tutti i dispositivi presenti (SetupDiGetClassDevsW) gira nel pool di thread, mai sul thread UI
    void cuffie(IMMDevice* d) {
        if (!avviso) return;
        IPropertyStore* ps = nullptr;
        if (FAILED(d->OpenPropertyStore(STGM_READ, &ps)) || !ps) return;
        GUID contenitore{}; bool cc = false;
        std::wstring nome;
        static const PROPERTYKEY CONTENITORE = {{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(CONTENITORE, &v)) && v.vt == VT_CLSID && v.puuid) { contenitore = *v.puuid; cc = true; }
        PropVariantClear(&v);
        static const PROPERTYKEY NOME = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
        if (SUCCEEDED(ps->GetValue(NOME, &v)) && v.vt == VT_LPWSTR && v.pwszVal) nome = v.pwszVal;
        PropVariantClear(&v);
        ps->Release();
        if (!cc) return;
        // "Cuffie (AirPods Pro)" -> "AirPods Pro"
        const size_t a = nome.find(L'('), b = nome.rfind(L')');
        if (a != std::wstring::npos && b != std::wstring::npos && b > a + 1) nome = nome.substr(a + 1, b - a - 1);
        auto* lv = new LavoroCuffie{codaCuffie, contenitore, std::move(nome)};
        if (!pool::lancia(threadCuffie, lv, THREAD_PRIORITY_BELOW_NORMAL, true)) {
            threadCuffie(lv);
            consegnaCuffie();
        }
    }
};

}  // namespace sensori
