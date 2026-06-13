// registry.h — Stammdaten als Tabellen. Neue Ressource oder neues Gerät =
// neue Zeile, sonst nichts. Der Code kennt keine Ressource namentlich.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace uni {

// ---------------- Ressourcen ----------------
// rarity 0..1 (1 = überall), affinity = Bitmaske der Planetentypen, in denen
// die Ressource bevorzugt vorkommt. energyValue = Energie pro Einheit beim
// Umwandeln im Reaktor (Reaktor-Effizienz kommt obendrauf).
enum BodyType : uint8_t {
  BT_STAR = 0, BT_ROCKY, BT_GAS_GIANT, BT_ICE, BT_VOLCANIC, BT_BARREN,
  BT_COUNT
};
constexpr uint8_t AFF(BodyType t) { return (uint8_t)(1u << t); }

struct ResourceDef {
  const char* id;
  const char* name;
  float    baseRarity;   // 0..1
  uint8_t  affinity;     // Bitmaske AFF(...)
  float    energyValue;  // Energie/Einheit beim Umwandeln
  bool     scoopable;    // an Stern/Gasriese ohne Mining einsammelbar
};

// Reihenfolge frei; "hydrogen" muss existieren (Notfall-Treibstoff).
static const ResourceDef RESOURCES[] = {
  // id          name         rarity affinity                                   eVal  scoop
  { "hydrogen",  "Wasserstoff", 1.00f, AFF(BT_GAS_GIANT)|AFF(BT_STAR),           4.0f, true  },
  { "iron",      "Eisen",       0.85f, AFF(BT_ROCKY)|AFF(BT_BARREN)|AFF(BT_VOLCANIC)|AFF(BT_ICE), 1.5f, false },
  { "titanium",  "Titan",       0.50f, AFF(BT_ROCKY)|AFF(BT_VOLCANIC)|AFF(BT_BARREN), 0.8f, false },
  { "iridium",   "Iridium",     0.30f, AFF(BT_VOLCANIC)|AFF(BT_ICE),            0.3f, false },
};
constexpr int RES_COUNT = sizeof(RESOURCES) / sizeof(RESOURCES[0]);

inline int resIndex(const char* id) {
  for (int i = 0; i < RES_COUNT; i++)
    if (strcmp(RESOURCES[i].id, id) == 0) return i;
  return -1;
}

// ---------------- Geräte ----------------
// Jedes Gerät hat Stufen. levelValue(stufe) liefert den Effekt-Kennwert,
// upgradeCost(stufe) die Kosten für den Schritt auf die nächste Stufe.
enum DeviceId : uint8_t {
  DEV_REACTOR = 0, DEV_DRIVE, DEV_SCANNER, DEV_MINER, DEV_CARGO, DEV_BATTERY,
  DEV_COUNT
};

struct DeviceCost { const char* resId; uint16_t amount; };

struct DeviceDef {
  const char* id;
  const char* name;
  uint8_t maxLevel;
};
static const DeviceDef DEVICES[] = {
  { "reactor",  "Reaktor",         5 },
  { "drive",    "Antrieb",         5 },
  { "scanner",  "Scanner",         5 },
  { "miner",    "Minenlaser",      5 },
  { "cargobay", "Frachtraum",      5 },
  { "battery",  "Energiespeicher", 5 },
};
constexpr int DEV_COUNT_N = sizeof(DEVICES) / sizeof(DEVICES[0]);

// Effekt-Kennwerte je Stufe (Stufe 1..5)
inline float reactorEff(uint8_t lvl)  { return 0.45f + 0.13f * (lvl - 1); }   // 45%..97%
inline float driveSpeed(uint8_t lvl)  { return 1.0f + 0.35f * (lvl - 1); }    // x-Faktor Reisetempo
inline float scannerSec(uint8_t lvl)  { return 30.0f - 4.0f * (lvl - 1); }    // Sekunden Spielzeit
inline float minerRate(uint8_t lvl)   { return 1.0f + 0.5f * (lvl - 1); }     // Einheiten/Tick-Faktor
inline uint16_t cargoCap(uint8_t lvl) { return (uint16_t)(50 + 30 * (lvl - 1)); }
inline uint16_t energyMax(uint8_t lvl){ return (uint16_t)(500 + 250 * (lvl - 1)); }

// Ausbaukosten: skalieren mit Zielstufe. Rückgabe: Anzahl Posten (max 2).
inline int upgradeCost(DeviceId d, uint8_t curLvl, DeviceCost out[2]) {
  uint8_t to = curLvl + 1;
  switch (d) {
    case DEV_REACTOR: out[0] = {"titanium", (uint16_t)(6 * to)};  return 1;
    case DEV_DRIVE:   out[0] = {"iron", (uint16_t)(10 * to)};
                      out[1] = {"titanium", (uint16_t)(3 * to)};  return 2;
    case DEV_SCANNER: out[0] = {"iron", (uint16_t)(8 * to)};      return 1;
    case DEV_MINER:   out[0] = {"titanium", (uint16_t)(5 * to)};  return 1;
    case DEV_CARGO:   out[0] = {"iron", (uint16_t)(15 * to)};     return 1;
    case DEV_BATTERY: out[0] = {"iridium", (uint16_t)(2 * to)};   return 1;
    default: return 0;
  }
}

// Effekt-Text fürs UI
inline void deviceEffect(DeviceId d, uint8_t lvl, char* buf, int n) {
  switch (d) {
    case DEV_REACTOR: snprintf(buf, n, "Umwandlung %d %%", (int)(reactorEff(lvl)*100)); break;
    case DEV_DRIVE:   snprintf(buf, n, "Reisetempo %.2f\xC3\x97", driveSpeed(lvl)); break;
    case DEV_SCANNER: snprintf(buf, n, "Scandauer %d s", (int)scannerSec(lvl)); break;
    case DEV_MINER:   snprintf(buf, n, "Abbaurate %.1f\xC3\x97", minerRate(lvl)); break;
    case DEV_CARGO:   snprintf(buf, n, "Kapazit\xC3\xA4t %d", cargoCap(lvl)); break;
    case DEV_BATTERY: snprintf(buf, n, "Maximum %d", energyMax(lvl)); break;
    default: buf[0] = 0;
  }
}

} // namespace uni
