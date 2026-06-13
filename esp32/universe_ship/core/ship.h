// ship.h — Schiffszustand und Spiellogik. Das Schiff ist das Tamagotchi.
// Persistiert wird nur, was Spieler verändern: Vitalwerte, Fracht, Geräte,
// Position, plus Abbau-/Scan-Zustand der Planeten (lazy, mit Wandzeit).
#pragma once
#include <stdint.h>
#include "galaxy.h"

namespace uni {

enum LocStatus : uint8_t {
  LOC_DEEP_SPACE = 0, LOC_ORBIT_STAR, LOC_ORBIT_PLANET, LOC_TRAVELING
};
enum ActType : uint8_t {
  ACT_IDLE = 0, ACT_SCANNING, ACT_MINING, ACT_SCOOPING, ACT_TRAVELING
};

// Veränderlicher Zustand eines Himmelskörpers (nur was vom Seed abweicht).
// Index: system * MAX_BODIES + body.
struct BodyState {
  bool  scanned;
  float fill[RES_COUNT];   // aktueller Füllstand (<0 = "noch nie angefasst" -> = capacity)
  uint32_t lastTouch;      // Unix-Sekunden des letzten Zugriffs (für lazy regen)
};

struct Ship {
  char id[12];
  char name[20];

  // Vitalwerte
  float energy, hull;
  uint8_t devLevel[DEV_COUNT_N];

  // Fracht
  float cargo[RES_COUNT];

  // Position
  LocStatus locStatus;
  int sysIndex;            // aktuelles System (-1 = nirgends)
  int bodyIndex;           // aktueller Körper im System (0=Stern), -1 = keiner
  int travelTo;            // Zielsystem bei Reise

  // Aktivität
  ActType  act;
  float    actRemaining;   // Sekunden Spielzeit
  float    actTotal;
  int      actBody;        // betroffener Körper
  int      actRes;         // betroffene Ressource (Mining/Scoop)

  // Welt-Zustand
  BodyState bodies[MAX_SYSTEMS * MAX_BODIES];

  // Buchhaltung
  uint32_t lastWallSec;    // letzte bekannte Wandzeit (Unix)
  uint32_t lastTickMs;
  float    timeScale;      // 1.0 normal; >1 nur Sandbox
  uint32_t rng;
  char     msg[96];
  char     log[5][72];     // Ringpuffer der letzten Meldungen
  uint32_t logTime[5];
  int      logHead;
};

// Lebenszyklus
void shipInit(Ship& s, const Galaxy& g, uint32_t seed, uint32_t wallSec);
void shipTick(Ship& s, const Galaxy& g, uint32_t nowMs, uint32_t wallSec);

// Aktionen. Rückgabe false + msg bei Ablehnung.
bool shipTravel (Ship& s, const Galaxy& g, int sysIndex);
bool shipScan   (Ship& s, const Galaxy& g, int bodyIndex);
bool shipMine   (Ship& s, const Galaxy& g, int bodyIndex, int resIndex);
bool shipScoop  (Ship& s, const Galaxy& g, int bodyIndex);
bool shipConvert(Ship& s, int resIndex, float amount);
bool shipUpgrade(Ship& s, const Galaxy& g, int devIndex);
bool shipRename (Ship& s, const char* name);

// Hilfen
float cargoUsed(const Ship& s);
float cargoCapacity(const Ship& s);
float energyCapacity(const Ship& s);
void  explorationPct(const Ship& s, const Galaxy& g, float& galaxyPct);

// Lazy Regeneration eines Körpervorkommens auf "jetzt" nachrechnen.
void touchBody(Ship& s, const Galaxy& g, int sysIndex, int bodyIndex, uint32_t wallSec);

} // namespace uni
