# Universe — verteiltes Weltraum-Tamagotchi

Ein Tamagotchi, das im Weltraum lebt. **Jedes Gerät (ESP32 oder native Instanz)
ist eine eigene Galaxie**, deterministisch aus einem Seed erzeugt. Dein
**Schiff** reist durch die Galaxie, scannt Planeten, fördert Rohstoffe, wandelt
sie im Reaktor in Energie um und baut seine Geräte aus — im ruhigen
Tamagotchi-Tempo, bei dem man mehrmals am Tag reinschaut.

Es gibt **keine zentrale Spielautorität**: Jede Galaxie rechnet sich selbst,
ein MQTT-Broker verteilt nur Sichtbarkeit (wer ist online, wo steht wer). Eine
3D-**Sternenkarte** zeigt alle bekannten Galaxien live.

---

## Architektur

```
        ┌────────────────┐         ┌────────────────┐
        │  ESP32 = eine  │  MQTT   │  ESP32 = eine  │
        │    Galaxie     │◄───────►│    Galaxie     │
        │  (Spielkern)   │         │  (Spielkern)   │
        └───────┬────────┘         └───────┬────────┘
        REST    │ liefert UI               │
        ┌───────▼────────┐          ┌───────▼────────┐
        │ Boardcomputer  │          │  Sternenkarte  │
        │  (index.html)  │          │   (map.html)   │
        └────────────────┘          └────────────────┘
           REST same-origin           MQTT-over-WebSocket
```

- **Spielkern** (`core/`): plattformfreies C++. Läuft identisch nativ und auf
  dem ESP32. Kennt keine Hardware, kein Netzwerk.
- **Boardcomputer** (`web/index.html`): die Schiffs-UI. Spricht **REST** mit
  ihrem Heimat-Gerät (same-origin, kein externes Skript, ~30 KB, offline-fähig).
  Zeigt das aktuelle System als Stern mit Umlaufbahnen.
- **Sternenkarte** (`web/map.html`): 3D-Karte aller Galaxien. Abonniert die
  MQTT-Manifeste per WebSocket. Läuft auf einem Rechner mit Internet (lädt
  three.js + mqtt.js per CDN).
- **Nativer Server** (`native/`): eine „Galaxie" auf dem PC zum Testen ohne
  Hardware. Gleicher Kern, REST-API, MQTT-Publish.
- **Firmware** (`esp32/`): derselbe Kern + WLAN/WebServer/MQTT/LittleFS/NTP.

### Warum REST für den Boardcomputer und MQTT nur dazwischen?
Der Boardcomputer zeigt *dein* Schiff, das auf *einem* Heimat-Gerät lebt —
dorthin per REST zu reden ist schlank und offline-robust (kein 140-KB-MQTT-
Client im Flash). MQTT ist die Sprache *zwischen* den Galaxien und zur Karte.

---

## Schnellstart (nativ, ohne ESP)

Voraussetzungen: `g++`, `make`, Docker (für den Broker). `libmosquitto-dev` ist nur nötig, wenn die native Instanz selbst MQTT publishen soll.

```bash
# 1) Broker starten (MQTT 1883 + WebSocket 9001 für die Karte)
cd infra && docker compose up -d && cd ..

# 2) Eine Galaxie starten
make
./universe 8080 A4CF12E9 ./run/g1 localhost:1883
#          ^Port ^Seed     ^Savedir ^Broker(optional) [^Zeitraffer optional]

# 3) Boardcomputer öffnen
#    http://localhost:8080
```

Beim ersten Aufruf benennst du dein Schiff. Dann: Planet scannen → Vorkommen
fördern → im Reaktor (Tab „Fracht") in Energie umwandeln → reisen → ausbauen.

### Mehrere Galaxien gleichzeitig (das eigentliche Universum)

```bash
./fleet.sh start 5 localhost:1883      # 5 Galaxien auf Ports 8080..8084
./fleet.sh status                      # laufende Instanzen
./fleet.sh add 0xCAFE1234              # eine weitere Galaxie
./fleet.sh stop                        # alle stoppen
```

Jede Instanz ist eine autonome Galaxie mit eigenem Seed/Spielstand. Optionaler
4. Parameter beim `start` ist der Broker, der 5. ein Zeitraffer-Faktor zum
Testen (z. B. `./fleet.sh start 3 localhost:1883 30` für 30× Tempo).

### Sternenkarte

`web/map.html` in einem Browser öffnen (am einfachsten über eine der Instanzen:
`http://localhost:8080/map.html`). Sie verbindet sich mit dem Broker-WebSocket
auf Port 9001 und zeigt alle Galaxien als leuchtende Knoten im 3D-Raum —
online amber, offline grau, Sandbox/Zeitraffer cyan. Ziehen dreht, Scrollen
zoomt, Klick zeigt Details.

> Läuft die Karte nicht auf demselben Host wie der Broker, in `map.html` die
> Zeile `BROKER_WS` auf die Broker-IP setzen.

---

## Spielmechanik in Kürze

- **Galaxie**: aus dem Seed erzeugt — Systeme mit 3D-Position, je System ein
  Stern und 1–5 Planeten mit typabhängigen Vorkommen. Nichts davon wird
  gespeichert; alles ist aus dem Seed reproduzierbar.
- **Gespeichert** wird nur, was du veränderst: Schiffszustand, Scan-/
  Abbauzustand der Planeten.
- **Energie** ist die Lebensader. Geht sie zur Neige, kannst du nicht mehr
  reisen — aber Wasserstoff am Stern/Gasriesen **scoopen** geht immer (kostet
  nur Zeit) und liefert über den Reaktor neue Energie. Keine Sackgasse möglich.
- **Vorkommen** erschöpfen sich beim Fördern und regenerieren über Zeit —
  **auch während das Gerät aus ist** (Wandzeit per NTP). Nur das Schiff friert
  bei ausgeschaltetem Gerät ein.
- **Ausbau** (Reaktor, Antrieb, Scanner, Minenlaser, Frachtraum, Speicher)
  kostet Rohstoffe und ist die Progression.

### Erweitern
Neue Rohstoffe oder Geräte sind je eine Zeile in `core/registry.h` — der Rest
des Codes kennt nichts namentlich.

---

## ESP32-Deployment

1. Arduino-IDE mit ESP32-Core, Libraries: `PubSubClient`, `LittleFS`
   (WiFi/WebServer/time sind im Core).
2. `esp32/universe_ship/` öffnen. In `universe_ship.ino` oben WLAN und
   Broker-IP eintragen. Der `core/`-Ordner liegt bereits daneben.
3. Die UI auf den ESP-Flash bringen: Inhalt von `esp32/universe_ship/data/`
   per „ESP32 Sketch Data Upload" (LittleFS) hochladen.
4. Sketch flashen. Im seriellen Monitor erscheint die IP — dort den
   Boardcomputer öffnen. Die Galaxie wird aus der Chip-ID erzeugt (jeder ESP
   ist eine andere Galaxie).

> **Spielstand sichern:** vor dem Neu-Flashen über die UI exportieren (Funktion
> in Stufe 2). LittleFS überlebt normales Flashen, ein Vollformat aber nicht.

---

## Projektstruktur

```
core/        plattformfreier Spielkern (C++)
  registry.h   Rohstoff- und Geräte-Tabellen
  names.h      deterministischer Namensgenerator
  galaxy.h     Galaxie aus Seed
  ship.h/.cpp  Schiffszustand + Spiellogik
  api.h        JSON-Serialisierung (REST) + Persistenz
native/      nativer Server (cpp-httplib + libmosquitto)
web/         index.html (Boardcomputer) · map.html (Sternenkarte)
esp32/       Arduino-Firmware + gespiegelter core/ + data/ (UI für LittleFS)
infra/       docker-compose.yml + mosquitto.conf (Broker mit WebSocket)
fleet.sh     mehrere native Galaxien verwalten
```

## Status
Stufe 1: eigene Galaxie vollständig spielbar, nativ und auf ESP, Mehrinstanz
lokal testbar, Karte live. Stufe 2 (geplant): fremde Galaxien besuchen,
Spielstand-Export, Handel, Piraterie als Reiseereignis.
