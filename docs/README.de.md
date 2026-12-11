[![Listed on RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Sprache auswählen</summary>

[English](../README.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Français](README.fr.md) · **Deutsch** · [Português (Brasil)](README.pt-BR.md) · [العربية](README.ar.md) · [Türkçe](README.tr.md)

</details>

# FluidWin

**Windows 11, jetzt noch flüssiger.**

FluidWin ist eine kostenlose Open-Source-Erweiterung für den Desktop. Sie gestaltet neu, wie du Apps startest, Fenster verwaltest und Windows 11 bedienst. Sobald du FluidWin beendest, erscheint deine gewohnte Taskleiste wieder.

**[↓ Download für Windows 11](https://github.com/clooudfn/FluidWin/releases/latest)**

Portabel · Keine Administratorrechte nötig · Keine Änderungen an Windows-Systemdateien

[So probierst du FluidWin aus](#so-probierst-du-fluidwin-aus) · [So beendest du FluidWin](#so-beendest-du-fluidwin) · [Neu in 1.6.0](#neu-in-160)

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Ein Fenster minimiert sich ins Dock und kommt wieder daraus hervor">
</p>

**Von einer Person, aus Freude daran.** Ich wollte, dass sich Windows sanfter und lebendiger anfühlt und angenehmer bedienen lässt. Also habe ich angefangen, es Stück für Stück neu zu gestalten.

## Funktionen

### Das Dock

Das Dock ersetzt die Taskleiste. Es zeigt deine Apps an. Neue Benachrichtigungen erkennst du an einer kleinen Zahl auf
dem jeweiligen Symbol. Am Ende findest du einen **Downloads**-Stapel (ein Klick zeigt die neuesten Dateien) und den
**Papierkorb**, in den du Dateien zum Löschen ziehen kannst.

Wenn du den Mauszeiger über eine App hältst, erscheinen **Live-Vorschauen** ihrer Fenster hinter dem Symbol. Mit einem
Rechtsklick rufst du die **App-Befehle** auf, etwa für ein neues Fenster oder zuletzt verwendete Dateien. Es sind
dieselben Befehle wie in Windows. Ziehe die Symbole, um sie **neu anzuordnen**, oder blende Apps aus, die du nicht
sehen möchtest. Das Dock kann **unten, oben, links oder rechts** am Bildschirm sitzen. Halte **Alt** gedrückt und
ziehe es an einen anderen Rand. Über zwei Schaltflächen kannst du den Desktop anzeigen und deine Fenster zurückholen.

Bei mehreren Bildschirmen reicht es, den Mauszeiger an den Rand eines anderen Bildschirms zu bewegen: Das Dock wechselt dorthin.

### Die Notch

Oben am Bildschirm zeigt eine kleine Notch die Uhrzeit. Sobald etwas passiert, wird sie größer und zeigt, was los ist:
die Lautstärke beim Ändern, eingehende Benachrichtigungen, den laufenden Titel mit Wiedergabesteuerung oder einen Timer.

<table>
  <tr>
    <td><img src="gif/notch-volume.gif" width="400" alt="Lautstärke in der Notch"></td>
    <td><img src="gif/notch-notifica.gif" width="400" alt="Eine Benachrichtigung in der Notch"></td>
  </tr>
  <tr>
    <td><img src="gif/notch-musica.gif" width="400" alt="Musik in der Notch"></td>
    <td><img src="gif/notch-timer.gif" width="400" alt="Ein Timer in der Notch"></td>
  </tr>
</table>

Die Notch hat auch eine **Ablage**: Ziehe Dateien hinein, um sie zwischenzuparken, und von dort wieder an den gewünschten
Ort. Ein kleiner Punkt leuchtet auf, wenn eine App das Mikrofon oder die Kamera verwendet. Ein kurzer Hinweis erscheint,
wenn du Kopfhörer anschließt oder der Akkustand niedrig ist. Ein Klick auf den laufenden Titel bringt dich direkt zur
App, die ihn abspielt. Wenn du einen aufgeräumten Bildschirm bevorzugst, kann die Notch ausgeblendet bleiben, bis es etwas
anzuzeigen gibt.

### Das Kontrollzentrum

Das letzte Symbol im Dock öffnet das Kontrollzentrum. Alles öffnet sich in derselben Glasfläche: WLAN, Bluetooth,
dunkles Design, Wachhalten, Lautlosmodus (auch für einen festgelegten Zeitraum), Timer, Mikrofon, Benachrichtigungen,
Kalender, Wetter und Nachrichten. Stadt, Nachrichtenquelle und Temperatureinheit (°C oder °F) kannst du selbst wählen.
Du kannst dort direkt ein **WLAN** auswählen. Der Kalender verwendet das in Windows eingestellte Kalendersystem, auch
wenn es nicht der gregorianische Kalender ist. Auf Laptops werden außerdem der Akkustand und die Restlaufzeit angezeigt.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="Das Kontrollzentrum öffnet sich aus dem Dock">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="Der Lautstärkemixer im Kontrollzentrum">
</p>

Von hier aus öffnest du auch den **Lautstärkemixer**: Oben stellst du die Lautstärke für jeden Audioausgang ein,
darunter separat für jede App, die gerade Ton abspielt. Daneben findest du den **Zwischenablageverlauf** mit den zuletzt
kopierten Inhalten.

### Fenster in Bewegung

Fenster **minimieren sich mit einem Genie-Effekt ins Dock** und kommen wieder daraus hervor. Beim **Öffnen und Schließen**
federn sie leicht nach. Beim Ziehen wackeln sie ein bisschen wie Wackelpudding, während ihr Inhalt live bleibt.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Ein Fenster wackelt beim Ziehen">
</p>

### Das Kontextmenü

Auf dem Desktop und im Datei-Explorer bündelt das Kontextmenü alles an einem Ort. »Weitere Optionen anzeigen« ist nicht
mehr nötig. Die Einträge sind dieselben wie im Windows-Menü, ergänzt um kleine Symbole und einen direkten Zugriff auf
**Als Administrator ausführen**. Wenn du den Mauszeiger unten auf den Pfeil hältst, erscheinen die übrigen Einträge.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="Das Kontextmenü im Datei-Explorer">
</p>

### Suche und Fensterübersicht

**Win+Tab** öffnet die Suche nach Apps, Dateien und Ordnern (über den Windows-Suchindex), Einstellungen und schnellen
Berechnungen. Dabei läuft eine Farbwelle um die Bildschirmränder. **Alt+Tab** öffnet eine Übersicht aller offenen Fenster.
Die Bedienung ist wie in Windows: Alt gedrückt halten, mit Tab weitergehen und Alt loslassen, um zum gewählten Fenster zu
wechseln.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="Die Suche mit farbig leuchtenden Bildschirmrändern">
</p>

### Fenster anordnen

Ziehe ein Fenster an den oberen Bildschirmrand, um es zu maximieren, an den linken oder rechten Rand für eine
Bildschirmhälfte oder in eine Ecke für ein Viertel. Eine Glasvorschau zeigt die Zielposition, dann gleitet das Fenster
an seinen Platz. **Win+Pfeil links** und **Win+Pfeil rechts** erledigen das per Tastatur. Halte den Mauszeiger über die
Maximieren-Schaltfläche oder drücke **Win+Z**, um ein Layout zu wählen: zwei Hälften, zwei Drittel und ein Drittel, drei
Spalten oder vier Viertel. Ziehe ein maximiertes Fenster an seiner Titelleiste weg oder doppelklicke auf die Titelleiste,
um die frühere Größe wiederherzustellen. Die Fensteranordnung von FluidWin ersetzt die von Windows nur, solange FluidWin
läuft. Unter **Animationen** in den Einstellungen kannst du wieder zur Windows-Funktion wechseln. Als Administrator
gestartete Apps lassen sich mit FluidWin nicht auf diese Weise anordnen.

### Eigene Mauszeiger

Ziehe ein Mauszeiger-Paket (eine `.zip`, `.rar` oder `.7z`, etwa von DeviantArt) in den Bereich **Mauszeiger**
der Einstellungen. FluidWin erkennt, welcher Zeiger wofür gedacht ist, und verwendet ihn, solange es läuft. Beim
Beenden kommen deine Windows-Mauszeiger zurück. Das klappt auch bei Windows-Versionen, deren Einstellungen eigene
Mauszeiger nicht übernehmen.

### Einstellungen

Jede Funktion lässt sich in den übersichtlich gegliederten Einstellungen ein- oder ausschalten. Du kannst außerdem
zwischen acht Sprachen wählen, die Form der Ecken und die Glasoptik des Docks einstellen und eines der eigenen
FluidWin-Hintergrundbilder auswählen.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="Das Einstellungsfenster">
</p>

… und vieles mehr.

## Neu in 1.6.0

Vor allem Fehlerbehebungen und Feinschliff, dazu eine Spielebibliothek und neue Designs für Menüs und Vorschauen.

- **Spielebibliothek** (PR #25 von @CJKaufman): Eine Spieleansicht findet deine Spiele von Steam, Epic, GOG, Xbox,
  EA app, Ubisoft und Battle.net samt Covergrafiken. Unter **Einstellungen > Spiele** kannst du ihr Dock-Symbol
  einschalten. Standardmäßig ist es deaktiviert.
- **Bessere Erkennung von Spielen im Vollbild** (aus PR #34 von @CJKaufman): FluidWin erkennt Fenster von Unreal,
  Unity, Source und anderen Engines sowie Spiele aus deiner Bibliothek, damit das Dock ihnen nicht im Weg steht.
- **Die Notch macht Platz** (#57): Wenn ein App-Fenster unter ihr liegt, schrumpft sie zu einer schmalen Linie.
  So kannst du die Browser-Tabs darunter sehen und anklicken. Halte den Mauszeiger am oberen Bildschirmrand,
  um die Notch zu öffnen.
- **Menüs und Vorschauen im Liquid-Glass-Stil:** Unter **Einstellungen > Allgemein** gibt es neue Stile für
  Kontextmenüs (Droplet, Capsules, Island) und für die Fenstervorschauen im Dock (Pedestal, Fan, List).
- **12-Stunden-Uhr** (#60).
- **Hintergrund-Apps** lassen sich im Kontrollzentrum **schließen**. Versuche es zuerst mit dem normalen Schließen.
  Reagiert die App nicht, kannst du das Beenden erzwingen.
- **Fehlerbehebungen:** Apps, die nach einem Update in einem neuen Ordner liegen, lassen sich wieder zum Dock
  hinzufügen (#61). Lateinischer Text wird auf Arabisch nicht mehr rückwärts angezeigt. Das Herausziehen einer
  Datei aus dem Downloads-Stapel lässt FluidWin nicht mehr einfrieren. Der Zwischenablageverlauf kopiert einen
  Eintrag beim Wiederverwenden nicht erneut. Fenster mit Glasoptik werden nach einem Reset des Grafiktreibers neu
  gezeichnet. Dazu kommen viele kleine Korrekturen aus einer gründlichen Codeprüfung.
- **Türkisch:** Zwei Texte wurden verbessert und die türkische README aktualisiert (PR #52 von @bugycugy).

## Tastenkürzel

| Tasten | Funktion |
|--------|----------|
| Alt+Tab | Übersicht der offenen Fenster |
| Win+Tab | Suche |
| Ctrl+Win+T | Aktives Fenster im Vordergrund halten oder wieder freigeben |
| Win+Links/Rechts | Aktives Fenster in einer Bildschirmhälfte anordnen |
| Win+Z | Anordnung für das aktive Fenster auswählen |
| Ctrl+Alt+Shift+F12 | Notausstieg: FluidWin beenden und den vorherigen Windows-Zustand wiederherstellen, auch wenn FluidWin nicht reagiert |

## So probierst du FluidWin aus

1. Öffne die **[neueste Version](https://github.com/clooudfn/FluidWin/releases/latest)** und lade unter **Assets** die Datei
   `FluidWin-x.y.z.zip` herunter.
2. Entpacke sie an einem beliebigen Ort und öffne `FluidWin.exe`.

Das war’s. Du musst nichts installieren und nichts weiter herunterladen.

> Windows zeigt möglicherweise »Der Computer wurde durch Windows geschützt« an. Das kann bei neuen Apps ohne
> digitale Signatur passieren. Klicke auf **Weitere Informationen** und dann auf **Trotzdem ausführen**.

Du brauchst **Windows 11**.

## So beendest du FluidWin

Du kannst FluidWin auf verschiedenen Wegen beenden:

- Klicke mit der rechten Maustaste auf eine freie Stelle im Dock und wähle **FluidWin beenden**.
- Gehe zu **Einstellungen**, **Allgemein**, **FluidWin beenden**.
- Öffne das **Kontrollzentrum** über das letzte Symbol rechts im Dock und wähle **Im Hintergrund**, **FluidWin**,
  **Beenden**.
- Drücke **Ctrl+Alt+Shift+F12** für den Notausstieg. Ein kleiner, separater FluidWin-Prozess fängt das Tastenkürzel
  ab. Falls FluidWin hängt, wird es zwangsweise beendet und der vorherige Windows-Zustand trotzdem wiederhergestellt.

Wenn du FluidWin beendest, es abstürzt oder im Task-Manager geschlossen wird, kehrt Windows in seinen vorherigen
Zustand zurück: Die Taskleiste erscheint wieder, die Fenster sind wieder sichtbar und undurchsichtig, die Windows-eigenen
Animationen, die Fensteranordnung (Snap), die Mauszeiger und »Immer im Vordergrund« werden wiederhergestellt, und
der für das Dock reservierte Platz wird freigegeben. FluidWin verändert keine Windows-Systemdateien.

Eine Ausnahme: Hast du **FluidWin-Benachrichtigungen** eingeschaltet, bleiben die Windows-Benachrichtigungsbanner
aus, bis du die Option wieder ausschaltest. Windows liest diese Einstellung nur bei der Anmeldung ein.

In den Einstellungen kannst du außerdem jede Funktion einzeln ein- oder ausschalten. Um FluidWin vollständig zu
entfernen, beende es und lösche seinen Ordner.

## Updates

Sobald hier eine neue Version erscheint, weist dich FluidWin beim nächsten Start mit einer kleinen Karte oben
rechts darauf hin. Wenn du auf **Herunterladen** klickst, lädt FluidWin die neue Version von dieser Seite, prüft,
ob die Datei exakt der veröffentlichten entspricht, ersetzt sich selbst und startet neu. Ohne deinen Klick passiert
nichts. Die Prüfung kannst du unter **Einstellungen**, **Allgemein**, **Nach Updates suchen** abschalten.

## Wie FluidWin entsteht

FluidWin ist ein KI-unterstütztes Projekt, das mit Claude Code entwickelt wird.

Ich schreibe nicht jede Codezeile selbst. Meine Aufgabe ist es, die Vision und das Bedienerlebnis zu gestalten,
Architekturentscheidungen zu treffen, Anforderungen an die Entwicklung festzulegen, die Umsetzung zu prüfen, die
Ergebnisse zu testen und jede Iteration zu begleiten, bis die Software sich wie beabsichtigt verhält.

KI ist das Werkzeug für die Umsetzung. Die Verantwortung für das Projekt liegt bei mir.

Eines meiner wichtigsten Gestaltungsprinzipien ist, FluidWin so wenig wie möglich in das System eingreifen zu lassen.
Es baut auf Windows auf, anstatt das Betriebssystem ersetzen oder tiefgehend verändern zu wollen.

Ich glaube, dass KI-unterstützte Entwicklung sinnvolle Software hervorbringen kann, wenn sie mit klarer Ausrichtung,
sorgfältiger Kontrolle, Tests und persönlicher Verantwortung verbunden ist.

Der Quellcode ist öffentlich. Alle können nachsehen, wie FluidWin funktioniert, und sich selbst ein Urteil bilden.

## Gut zu wissen

- Dies ist noch eine **frühe Version**. Ich habe sie gründlich auf meinem PC getestet, aber nicht auf jedem PC der Welt.
  Wenn etwas nicht funktioniert, melde es unter [Issues](https://github.com/clooudfn/FluidWin/issues). In den Einstellungen unter **Allgemein**,
  **Diagnose**, **Kopieren** bekommst du einen kurzen Bericht ohne personenbezogene Daten, den du dort einfügen kannst.
- Die Oberfläche gibt es auf **Italienisch, Englisch, Spanisch, Französisch, Deutsch, Portugiesisch, Arabisch und
  Türkisch**. Die Sprache kannst du in den Einstellungen wechseln. Außer Italienisch und Englisch sind die
  Übersetzungen noch neu. Wenn sich etwas merkwürdig liest, sag mir Bescheid.
- FluidWin verlangt keine Administratorrechte, fasst keine Windows-Dateien an und schleust keinen Code in andere Apps ein.
- FluidWin geht nur für das Wetter und die Stadtsuche ([Open-Meteo](https://open-meteo.com)), für Nachrichten über die
  öffentlichen Feeds von ANSA, BBC News, The Guardian oder Al Jazeera und beim Start zur Update-Prüfung bei GitHub
  online. Es werden keine personenbezogenen Daten gesendet.

## Für alle, die sich den Code ansehen möchten

Der gesamte Code steht hier und ist in C++ geschrieben. Zum Kompilieren brauchst du [MSYS2](https://www.msys2.org) mit
`mingw-w64-ucrt-x86_64-gcc`. Führe anschließend `compila.ps1` aus.

## Übersetzungen

Vielen Dank an alle, die FluidWin übersetzt haben: Türkisch von @bugycugy und Arabisch von @ahmdmusa.

## Lizenz

[MIT](../LICENSE): Du darfst FluidWin frei nutzen, verändern und weitergeben. (c) 2026 Clooudy.

FluidWin ist ein unabhängiges Projekt und steht in keiner Verbindung zu Microsoft.
