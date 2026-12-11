[![Listed on RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Scegli la lingua</summary>

[English](../README.md) · **Italiano** · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Português (Brasil)](README.pt-BR.md) · [العربية](README.ar.md) · [Türkçe](README.tr.md)

</details>

# FluidWin

**Windows 11, più fluido.**

FluidWin è un'app gratuita e open source che si sovrappone al desktop di Windows 11 e ripensa il modo in cui apri le app, gestisci le finestre e interagisci con il sistema. Quando esci, torna la barra delle applicazioni originale.

**[↓ Scarica per Windows 11](https://github.com/clooudfn/FluidWin/releases/latest)**

Portatile · Nessun diritto di amministratore · Nessuna modifica ai file di sistema di Windows

[Come provarlo](#come-provarlo) · [Come chiuderlo](#come-chiuderlo) · [Novità della 1.6.0](#novità-della-160)

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Una finestra si minimizza nel dock e poi ne riemerge">
</p>

**Fatto da una sola persona, per passione.** Volevo un Windows più morbido, più vivo e più piacevole da usare, così ho cominciato a ridisegnarlo un pezzo alla volta.

## Cosa fa

### Il dock

Il dock prende il posto della barra delle applicazioni. Mostra le tue app e, quando arrivano nuove notifiche, un numerino compare sulla loro icona. In fondo trovi la pila dei **Download** (cliccala per vedere gli ultimi file) e il **Cestino**, su cui puoi trascinare i file per eliminarli.

Tieni il puntatore su un'app per vedere le **anteprime in tempo reale** delle sue finestre spuntare da dietro l'icona. Fai clic destro per accedere ai suoi **comandi** (nuova finestra, file recenti e così via, gli stessi che mostra Windows), trascina le icone per **riordinarle** e nascondi le app che non vuoi vedere. Il dock può stare **in basso, in alto, a sinistra o a destra** dello schermo: tieni premuto **Alt** e trascinalo su un altro bordo. Ha anche i pulsanti per mostrare il desktop e ripristinare le finestre.

Se usi più schermi, porta il puntatore sul bordo dell'altro schermo e il dock si sposta lì.

### Il notch

In alto c'è un piccolo notch che mostra l'ora. Quando succede qualcosa, si allarga per mostrartela: il volume quando lo cambi, le notifiche quando arrivano, il brano in riproduzione con i suoi controlli e un timer.

<table>
  <tr>
    <td><img src="gif/notch-volume.gif" width="400" alt="Il volume nel notch"></td>
    <td><img src="gif/notch-notifica.gif" width="400" alt="Una notifica nel notch"></td>
  </tr>
  <tr>
    <td><img src="gif/notch-musica.gif" width="400" alt="La musica nel notch"></td>
    <td><img src="gif/notch-timer.gif" width="400" alt="Un timer nel notch"></td>
  </tr>
</table>

C'è anche uno **scaffale**: trascina i file sul notch per appoggiarli lì, poi trascinali dove ti servono. Si accende un puntino quando un'app usa il microfono o la fotocamera e compare un breve avviso quando colleghi le cuffie o la batteria è quasi scarica. Clicca sul brano in riproduzione per passare all'app che lo sta riproducendo. Se preferisci uno schermo pulito, il notch può restare nascosto finché non ha qualcosa da mostrare.

### Il centro di controllo

L'ultima icona del dock apre il centro di controllo. Tutto si apre nello stesso pannello di vetro: Wi-Fi, Bluetooth, tema scuro, mantieni attivo, modalità silenziosa (anche a tempo), timer, microfono, notifiche, calendario, meteo e notizie. Puoi scegliere la città, la fonte delle notizie e °C o °F. Da lì puoi selezionare una **rete Wi-Fi**, e il calendario segue quello di Windows, anche se non è gregoriano. Sui portatili mostra anche la batteria e l'autonomia residua.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="Il centro di controllo si apre dal dock">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="Il mixer del volume nel centro di controllo">
</p>

Da qui puoi aprire anche il **mixer del volume**, con il volume di ogni uscita audio e, sotto, quello di ogni app che sta riproducendo qualcosa. Accanto c'è la **cronologia degli appunti**, con le ultime cose che hai copiato.

### Finestre che si muovono

Le finestre **si minimizzano nel dock** con l'effetto Genie e ne riemergono. **Si aprono e si chiudono** con un piccolo rimbalzo, e quando le trascini si muovono come gelatina, con il contenuto ancora in tempo reale.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Una finestra ondeggia mentre la trascini">
</p>

### Il menu del tasto destro

Sul desktop e in Esplora file, il menu del tasto destro riunisce tutto in un posto: niente più «Mostra altre opzioni». Ha le stesse voci del menu di Windows, con piccole icone, un comando rapido **Esegui come amministratore** e una freccia in fondo che mostra le altre voci quando ci passi sopra.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="Il menu del tasto destro in Esplora file">
</p>

### Ricerca e panoramica

**Win+Tab** apre la ricerca: app, file e cartelle (dall'indice di Windows), impostazioni e calcoli veloci, mentre un'onda di colore illumina i bordi dello schermo. **Alt+Tab** apre una panoramica delle finestre aperte e funziona come in Windows: tieni premuto Alt, premi Tab per spostarti e rilascia per cambiare finestra.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="La ricerca con i bordi colorati">
</p>

### Affiancamento delle finestre

Trascina una finestra sul bordo superiore per ingrandirla, sul bordo sinistro o destro per occupare metà schermo, o in un angolo per occuparne un quarto. Un'anteprima di vetro mostra dove andrà e la finestra scivola al suo posto. Da tastiera puoi fare lo stesso con **Win+Freccia sinistra** e **Win+Freccia destra**. Tieni il puntatore sul pulsante di ingrandimento (o premi **Win+Z**) per scegliere una disposizione: due metà, due terzi e un terzo, tre colonne o quattro riquadri. Trascina una finestra ingrandita dalla barra del titolo per staccarla o fai doppio clic sulla barra per ripristinarla. L'affiancamento di FluidWin sostituisce quello di Windows solo mentre FluidWin è aperto; puoi tornare a quello di Windows nelle impostazioni, alla voce **Animazioni**. FluidWin non può affiancare le app avviate come amministratore.

### Cursori personalizzati

Trascina un pacchetto di cursori (un file `.zip`, `.rar` o `.7z`, come quelli su DeviantArt) nella sezione **Cursore** delle impostazioni: FluidWin riconosce dove va ogni cursore e lo usa finché rimane aperto. Quando esci, tornano i cursori di Windows. Funziona anche sulle versioni di Windows in cui le impostazioni di sistema non applicano i cursori personalizzati.

### Impostazioni

Puoi attivare o disattivare ogni funzione dalle impostazioni, suddivise in semplici sezioni. Puoi anche scegliere la lingua (ce ne sono otto), la forma degli angoli, l'aspetto del vetro del dock e uno degli sfondi di FluidWin.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="La finestra delle impostazioni">
</p>

…e molto altro.

## Novità della 1.6.0

Soprattutto correzioni e rifiniture, più una libreria di giochi e nuovi stili per menu e anteprime.

- **Libreria di giochi** (PR #25 di @CJKaufman): una vista Giochi che trova i titoli di Steam, Epic, GOG, Xbox, EA app, Ubisoft e Battle.net con le loro copertine. Il pulsante nel dock è disattivato di default; puoi abilitarlo in Impostazioni > **Giochi**.
- **Rilevamento migliore dei giochi a schermo intero** (dalla PR #34 di @CJKaufman): FluidWin riconosce le finestre di Unreal, Unity, Source e altri motori, oltre ai giochi della tua libreria, così il dock non intralcia.
- **Il notch si fa da parte** (#57): quando sotto c'è una finestra, si stringe fino a diventare una linea sottile, così puoi vedere e cliccare le schede del browser. Tieni il puntatore sul bordo superiore per riaprirlo.
- **Menu e anteprime in vetro liquido**: nuovi stili per il menu del tasto destro (Droplet, Capsules, Island) e per le anteprime delle finestre nel dock (Pedestal, Fan, List), in Impostazioni > Generale.
- **Orologio a 12 ore** (#60).
- **Chiusura delle app in background dal centro di controllo**: prima prova **Chiudi**, poi **Uscita forzata** se l'app non risponde.
- **Correzioni**: un'app spostata in una nuova cartella dopo un aggiornamento si può aggiungere di nuovo al dock (#61); i testi in caratteri latini non si invertono più in arabo; trascinare un file fuori dalla pila dei Download non blocca più FluidWin; riusare una voce della cronologia degli appunti non la copia di nuovo; gli elementi in vetro vengono ridisegnati dopo un ripristino del driver grafico; e tante piccole correzioni emerse da una revisione approfondita del codice.
- **Turco**: ritoccate due stringhe e aggiornato il README turco (PR #52 di @bugycugy).

## Scorciatoie da tastiera

| Tasti | Funzione |
|---|---|
| Alt+Tab | Panoramica delle finestre aperte |
| Win+Tab | Ricerca |
| Ctrl+Win+T | Attiva o disattiva «Sempre in primo piano» per la finestra attiva |
| Win+Freccia sinistra/destra | Affianca la finestra attiva su metà schermo |
| Win+Z | Scegli una disposizione per la finestra attiva |
| Ctrl+Alt+Shift+F12 | Uscita d'emergenza: chiude FluidWin e ripristina Windows, anche se FluidWin non risponde |

## Come provarlo

1. Vai all'**[ultima release](https://github.com/clooudfn/FluidWin/releases/latest)** e scarica il file `FluidWin-x.y.z.zip` dalla sezione **Assets**.
2. Estrai i file dove preferisci e apri `FluidWin.exe`.

Non c'è nulla da installare né altro da scaricare.

> Windows potrebbe mostrare «PC protetto da Windows»: succede con le app nuove senza firma digitale. Clicca **Ulteriori informazioni**, poi **Esegui comunque**.

Serve **Windows 11**.

## Come chiuderlo

Puoi chiudere FluidWin in uno di questi modi:

- fai clic destro su uno spazio vuoto del dock e scegli **Esci da FluidWin**;
- apri **Impostazioni**, poi **Generale**, **Esci da FluidWin**;
- apri il **centro di controllo** (ultima icona a destra nel dock), poi **In background**, **FluidWin**, **Esci**;
- premi **Ctrl+Alt+Shift+F12** per l'uscita d'emergenza. A gestirla è un piccolo processo separato: se FluidWin si blocca e non risponde, viene chiuso forzatamente e Windows viene comunque ripristinato.

Quando FluidWin si chiude (anche se va in crash o lo chiudi da Gestione attività), Windows torna com'era: ricompare la barra delle applicazioni, le finestre tornano visibili e opache, vengono ripristinati animazioni, Snap, cursori e «Sempre in primo piano» di Windows e viene liberato lo spazio riservato al dock. FluidWin non modifica mai i file di sistema di Windows.

Una sola eccezione: se hai attivato le **notifiche di FluidWin**, i banner di Windows rimangono disattivati finché non spegni quell'opzione, perché Windows legge quell'impostazione soltanto quando accedi.

Dalle impostazioni puoi anche attivare o disattivare ogni funzione. Per rimuovere completamente FluidWin, chiudilo ed elimina la sua cartella.

## Aggiornamenti

Quando qui esce una nuova versione, al prossimo avvio FluidWin te lo segnala con una piccola scheda in alto a destra. Se clicchi **Scarica**, scarica la nuova versione da questa pagina, verifica che il file corrisponda esattamente a quello pubblicato, si sostituisce e si riavvia. Finché non clicchi non succede nulla. Puoi disattivare il controllo in **Impostazioni > Generale > Controlla aggiornamenti**.

## Come nasce FluidWin

FluidWin è un progetto sviluppato con l'aiuto dell'IA, usando Claude Code.

Non scrivo ogni riga di codice da solo. Il mio ruolo è definire la visione, progettare l'esperienza, prendere le decisioni sull'architettura, stabilire i vincoli di sviluppo, rivedere l'implementazione, verificare i risultati e guidare ogni iterazione finché il software non si comporta come voglio.

L'IA è lo strumento con cui lo realizzo, non la proprietaria del progetto.

Uno dei miei principi è rendere FluidWin il meno invasivo possibile: si sovrappone a Windows senza cercare di sostituire o modificare in profondità il sistema operativo.

Credo che sviluppare con l'aiuto dell'IA possa produrre software che vale la pena usare, con una direzione chiara, una supervisione attenta, test e responsabilità personale.

Il codice sorgente è pubblico: chiunque può vedere come funziona FluidWin e giudicare il risultato da sé.

## Da sapere

- È ancora una **versione iniziale**. L'ho provata a fondo sul mio PC, ma non su tutti i PC del mondo. Se qualcosa non funziona, scrivimi nelle [Issues](https://github.com/clooudfn/FluidWin/issues). In **Impostazioni > Generale > Diagnostica > Copia** trovi un breve report, senza dati personali, da incollare lì.
- L'interfaccia è in **italiano, inglese, spagnolo, francese, tedesco, portoghese brasiliano, arabo e turco**. Puoi cambiare lingua dalle impostazioni. Le traduzioni diverse da italiano e inglese sono recenti: se qualcosa ti suona strano, segnalamelo.
- FluidWin non chiede diritti di amministratore, non tocca i file di Windows e non inietta codice in altre app.
- Si connette a Internet solo per il meteo e la ricerca delle città ([Open-Meteo](https://open-meteo.com)), le notizie (i feed pubblici di ANSA, BBC News, The Guardian o Al Jazeera) e, all'avvio, per chiedere a GitHub se c'è una nuova versione. Non invia dati personali.

## Per chi vuole guardare il codice

È tutto qui, in C++. Per compilare serve [MSYS2](https://www.msys2.org) con `mingw-w64-ucrt-x86_64-gcc`; poi esegui `compila.ps1`.

## Traduzioni

Grazie a chi ha tradotto FluidWin: turco di @bugycugy, arabo di @ahmdmusa.

## Licenza

[MIT](../LICENSE): puoi usarlo, modificarlo e condividerlo liberamente. (c) 2026 Clooudy.

FluidWin è un progetto indipendente, non affiliato a Microsoft.
