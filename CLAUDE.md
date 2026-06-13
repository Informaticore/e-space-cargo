# CLAUDE.md — Projektkontext für Claude Code

Diese Datei ist die Übergabe aus der vorherigen Planungs- und Bau-Session (in
der Claude-Chat-Oberfläche). Sie fasst zusammen, **was dieses Projekt ist,
welche Entscheidungen feststehen, was schon läuft und was als Nächstes ansteht**,
damit du hier ohne Wiederholung weiterarbeiten kannst.

> Kurzfassung für den Einstieg: `README.md` erklärt Schnellstart und Bedienung.
> Diese Datei erklärt das *Warum* hinter den Entscheidungen — bitte respektieren,
> nicht neu aufrollen, außer der Mensch will es ausdrücklich ändern.

---

## Was das ist

Ein verteiltes Weltraum-Tamagotchi. **Jedes Gerät (ESP32 oder native Instanz)
ist eine eigene Galaxie**, deterministisch aus einem Seed erzeugt. Der Spieler
steuert ein **Schiff** (das Tamagotchi), das durch die Galaxie reist, Planeten
scannt, Rohstoffe fördert, sie im Reaktor in Energie umwandelt und Geräte
ausbaut — im ruhigen Tamagotchi-Tempo (mehrmals täglich reinschauen).

Begonnen hat das Projekt als Wald-Tamagotchi; das ist Geschichte, irrelevant.

---

## Feste Designentscheidungen (nicht neu aufrollen)

- **Keine zentrale Spielautorität.** Jede Galaxie rechnet sich selbst und ist
  autoritativ für sich. Ein MQTT-Broker verteilt nur Sichtbarkeit. Vertrauens-
  modell (Freundeskreis), nicht kryptografisch wasserdicht.
- **ESP = Galaxie (Hardware-Identität)**, Seed aus der Chip-ID. **Schiff =
  Nutzer-Identität**, lebt auf genau einem Heimat-Gerät. Kein State-Transfer
  zwischen Geräten.
- **Boardcomputer-UI spricht REST** (same-origin) mit ihrem Heimat-Gerät —
  bewusst NICHT MQTT, um keinen ~140-KB-MQTT-Client in den ESP-Flash zu zwingen
  und offline-robust zu bleiben. **MQTT nur zwischen Galaxien und zur Karte.**
- **Prozedurale Generierung:** Galaxie wird NIE gespeichert (aus Seed jederzeit
  reproduzierbar). Gespeichert wird nur, was der Spieler verändert:
  Schiffszustand + Scan-/Abbauzustand der Planeten.
- **Anti-Sackgasse:** Energie ist die Lebensader. Wasserstoff am Stern/Gasriese
  ist immer scoopbar (auch bei Energie 0, kostet nur Zeit) und über den Reaktor
  in Energie wandelbar. Stranden ist unmöglich. Abwerfen wurde verworfen
  (Umwandeln macht auch Frachtraum frei).
- **Vorkommen regenerieren lazy** (Füllstand + Zeitstempel, beim Zugriff
  nachgerechnet) und **auch offline weiter** (Unix-Wandzeit via NTP). Nur das
  Schiff friert bei ausgeschaltetem Gerät ein (Stasis).
- **Zeitraffer-Cheat-Schutz:** Sandbox-Modus als Start-Flag (`scale > 1`),
  markiert sich im MQTT-Manifest als `"sandbox":true`. Normal ist 1×.
- **Namen:** deterministischer Silben-Generator (lesbar, aussprechbar).
- **Register als Datentabellen:** neue Ressource/neues Gerät = je eine Zeile in
  `core/registry.h`, der Rest des Codes kennt nichts namentlich.
- **Erstboot:** Galaxie automatisch aus Seed; Schiffsname einmalig über die UI.

---

## Architektur / Wo liegt was

```
core/        plattformfreier C++-Spielkern (läuft identisch nativ + auf ESP)
  registry.h   Rohstoff- + Geräte-Tabellen, Effekt-/Kostenfunktionen
  names.h      deterministischer Namensgenerator (in JS spiegeln für die Karte)
  galaxy.h     generateGalaxy(seed) -> Systeme(3D-Pos), Sterne, Planeten, Vorkommen
  ship.h/.cpp  Schiffszustand, shipTick, Aktionen, lazy touchBody-Regeneration
  api.h        JSON-Serialisierung (REST) + Persistenz-Blob + Manifest
native/      main.cpp: cpp-httplib REST-Server + Tick-Thread + libmosquitto-Publish
web/         index.html (Boardcomputer, REST, MOCK-Toggle) · map.html (3D-Karte)
esp32/       universe_ship.ino + gespiegelter core/ + data/index.html (LittleFS)
infra/       docker-compose.yml + mosquitto.conf (Broker mit WS-Port 9001)
fleet.sh     beliebig viele native Galaxien starten/stoppen/anzeigen
```

**Kernregel:** `core/` bleibt plattformfrei (keine Arduino-/Netzwerk-/OS-Abhängig-
keiten). Plattformspezifisches lebt nur in `native/main.cpp` bzw.
`esp32/universe_ship.ino`. Die `core/`-Kopie unter `esp32/` ist ein Spiegel —
bei Kern-Änderungen beide aktuell halten (oder ein Sync-Skript bauen).

---

## REST-API (Vertrag zwischen UI und Kern)

- `GET /api/ship` → kompletter Schiffszustand (vitals, cargo, location, travel,
  activity, devices[], exploration, log).
- `GET /api/system/current` → Körper des aktuellen Systems mit scan-Status und
  (falls gescannt) deposits[] mit fill 0..1.
- `GET /api/galaxy/systems` → Reiseziele mit etaSeconds, energyCost, discovered.
- `POST /api/command` → `{action,target,resource,name,device,amount}`; Aktionen:
  travel, scan, mine, scoop, convert, upgrade, rename, setup. Antwort:
  `{ok,msg,ship:{...}}`.

JSON wird im Kern von Hand serialisiert (kein Heap-Allokator nötig, ESP-tauglich).
**Achtung beim Editieren von `api.h`:** Listen-Kommas über ein `first`-Flag
steuern (es gab schon einen Bug mit führendem Komma in `jsonSystems`).

---

## Aktueller Stand (Stufe 1 — fertig & getestet)

Verifiziert in der Vorsession:
- Galaxie-Generierung deterministisch, lesbare Namen.
- Voller Spielzyklus über REST: Setup, Scannen (deckt Vorkommen auf), Mining
  (füllt Fracht), Umwandeln (Wasserstoff guter / Eisen schlechter Treibstoff),
  Reisen mit ETA, Ausbau-Ablehnung bei Materialmangel, Anti-Sackgassen-Kette.
- Persistenz überlebt Neustart (LittleFS/Datei-Blob, Magic 0x53504955).
- MQTT echt getestet: Presence (retained + LastWill), Manifest, Ship-State
  kommen am Broker an.
- Mehrinstanz: `./fleet.sh start N` startet N autonome Galaxien parallel, jede
  mit eigener Identität — lokal ohne ESP-Hardware testbar (Kernziel).
- Boardcomputer-UI visuell geprüft (Puppeteer-Screenshots gegen echtes Backend):
  orbitale Systemansicht (Stern mittig + Planeten auf Bahnen, gescannt/ungescannt
  unterscheidbar, aktueller Körper markiert), Fracht/Reaktor, Ausbau mit
  korrekter Button-Logik. UI ist ~30 KB (Ziel <80 KB für ESP-Flash).

### Build & Run
```bash
make                                   # baut ./universe
./universe 8080 A4CF12E9 ./run/g1 localhost:1883 [scale]
./fleet.sh start 3 localhost:1883      # mehrere Galaxien
cd infra && docker compose up -d       # Broker (MQTT 1883 + WS 9001)
# UI:   http://localhost:8080
# Karte http://localhost:8080/map.html
```
UI-Standalone testen ohne Backend: in `web/index.html` `const MOCK = true;`.

---

## Bekannte offene Punkte / Tuning

- **map.html nie visuell gerendert** (Sandbox hatte kein Internet für die
  three.js/mqtt.js-CDN). Code ist syntaxgeprüft und konsumiert exakt das
  verifizierte Manifest-/Presence-Format. Beim ersten echten Start ansehen.
- **Balancing:** Startsysteme können karg sein (ein Eis-Planet würfelte z. B.
  keine abbaubaren Vorkommen). Stranden ist durch Wasserstoff-Scoopen trotzdem
  ausgeschlossen, aber Distanz-/Häufigkeitsprofile (`galaxy.h`,
  `registry.h::RESOURCES.baseRarity/affinity`) nach echten Sessions nachziehen.
  Reiseziele wirkten „fern"-lastig (Distanzschwellen in `api.h::jsonSystems`).
- **core/-Spiegel** unter `esp32/` muss bei Kern-Änderungen mitgezogen werden.
- **Namensgenerator-JS-Spiegel** für die Karte (clientseitige Systemvorschau aus
  Seed) ist noch nicht gebaut — die Karte zeigt aktuell nur Galaxien-Knoten.

---

## Stufe 2 (geplant, noch nicht gebaut)

- **Fremde Galaxien besuchen** (Reise per MQTT-Request an fremdes Gerät).
- **Spielstand-Export/-Import** über die UI (gegen Verlust beim Flashen).
- **Handel:** gemeinsames Ressourcen-Vokabular, galaxie-spezifische
  Häufigkeitsprofile → Preisunterschiede. Energie als Referenzwert.
- **Piraterie als PvE-Reiseereignis** (Heimat-Gerät würfelt), Kampf-Minigame im
  Robotek-Stil. Schiff hat dafür Hülle-Felder + Ereignis-Log vorbereitet.
- **Erkundungs-% des Universums** über MQTT aggregieren (aktuell nur Galaxie-%).

---

## Stil / Konventionen

- Antworten und Code-Kommentare auf Deutsch (so lief das Projekt durchgehend).
- UI: Boardcomputer-Ästhetik (CRT/Instrumententafel, dunkel, Amber/Cyan-Akzente,
  Mono-Font). Bewusst KEIN generisches Neon-Cyan-Sci-Fi-Klischee.
- Kern klein und allokationsarm halten (läuft auf ESP32 mit wenig RAM/Stack;
  JSON-Puffer auf dem Heap, nicht auf dem Stack).
