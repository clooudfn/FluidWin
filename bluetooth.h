// Dispositivi Bluetooth per il centro di controllo: l'elenco di quelli gia' associati (collegati o solo ricordati) e
// il loro stato. API classiche di Windows (bthprops.cpl, le stesse della finestra "Dispositivi e stampanti").
// L'elenco si legge in meno di 2 ms (misurato), quindi si legge sul thread dell'interfaccia: nessun thread a parte.
// Collegare o associare un dispositivo non ha un'API pubblica su Windows: la riga apre le impostazioni di Windows,
// dove c'e' il menu Connect/Disconnect/Remove (e "Aggiungi un dispositivo" per i nuovi: PIN e conferme restano li').
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bluetoothapis.h>
#include <algorithm>
#include <string>
#include <vector>

namespace bt {

struct Dispositivo {
    std::wstring nome;
    unsigned long long indirizzo = 0;   // BLUETOOTH_ADDRESS.ullLong
    bool connesso = false;
};

inline bool operator==(const Dispositivo& a, const Dispositivo& b) {
    return a.indirizzo == b.indirizzo && a.connesso == b.connesso && a.nome == b.nome;
}

// elenco dei dispositivi associati (collegati per primi). false: nessuna radio (Bluetooth spento o assente)
inline bool leggi(std::vector<Dispositivo>& out) {
    out.clear();
    BLUETOOTH_FIND_RADIO_PARAMS rp{sizeof rp};
    HANDLE radio = nullptr;
    HBLUETOOTH_RADIO_FIND fr = BluetoothFindFirstRadio(&rp, &radio);
    if (!fr) return false;
    BluetoothFindRadioClose(fr);   // (la radio resta aperta: si chiude qui sotto)
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp{};
    sp.dwSize = sizeof sp;
    sp.fReturnConnected = TRUE;
    sp.fReturnRemembered = TRUE;
    sp.fReturnAuthenticated = TRUE;
    sp.hRadio = radio;
    BLUETOOTH_DEVICE_INFO di{};
    di.dwSize = sizeof di;
    HBLUETOOTH_DEVICE_FIND fd = BluetoothFindFirstDevice(&sp, &di);
    if (fd) {
        do {
            if (di.szName[0]) {
                Dispositivo d;
                d.nome = di.szName;
                d.indirizzo = di.Address.ullLong;
                d.connesso = di.fConnected != FALSE;
                out.push_back(std::move(d));
            }
            di.dwSize = sizeof di;
        } while (BluetoothFindNextDevice(fd, &di));
        BluetoothFindDeviceClose(fd);
    }
    CloseHandle(radio);
    std::stable_sort(out.begin(), out.end(), [](const Dispositivo& a, const Dispositivo& b) {
        if (a.connesso != b.connesso) return a.connesso;   // collegati in cima
        return a.nome < b.nome;
    });
    if (out.size() > 30) out.resize(30);
    return true;
}

// nome del primo dispositivo collegato e quanti sono (per la piastrella del centro di controllo)
inline void connessi(std::wstring& nome, int& quanti) {
    nome.clear(); quanti = 0;
    std::vector<Dispositivo> v;
    if (!leggi(v)) return;
    for (const auto& d : v) {
        if (!d.connesso) continue;
        if (!quanti) nome = d.nome;
        quanti++;
    }
}

}  // namespace bt
