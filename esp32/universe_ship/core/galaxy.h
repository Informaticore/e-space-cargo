// galaxy.h — Deterministische Galaxie aus einem Seed.
// Erzeugt Systeme (3D-Position), je System einen Stern und 1..5 Planeten mit
// Vorkommen. Alles aus dem Seed ableitbar -> nichts davon muss gespeichert
// werden. Gespeichert wird nur, was Spieler verändern (siehe ship.*).
#pragma once
#include <stdint.h>
#include <math.h>
#include "registry.h"
#include "names.h"

namespace uni {

constexpr int MAX_SYSTEMS = 8;
constexpr int MAX_BODIES  = 6;   // inkl. Stern an Index 0

struct Body {
  char     name[20];
  BodyType type;
  bool     scoopable;
  // Vorkommen: für jede Ressource eine Kapazität (0 = kommt hier nicht vor)
  float    capacity[RES_COUNT];  // Maximalmenge des Vorkommens
  float    regenPerSec[RES_COUNT];
  char     rateLabel[RES_COUNT][8];
};

struct System {
  char    name[20];
  int     bodyCount;             // inkl. Stern
  Body    bodies[MAX_BODIES];
  float   x, y, z;               // Position im Galaxie-Raum (normiert ~[-100,100])
  uint8_t starType;              // 0..3
};

struct Galaxy {
  uint32_t seed;
  char     name[20];
  float     gx, gy, gz;          // Position der Galaxie im Universum
  int       systemCount;
  System    systems[MAX_SYSTEMS];
  float     richness[RES_COUNT]; // Häufigkeitsprofil dieser Galaxie (0..1.5)
};

// --- interner RNG (xorshift), getrennt vom Spiel-RNG ---
inline uint32_t gx_step(uint32_t& s) {
  uint32_t x = s ? s : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5; s = x; return x;
}
inline float gx_f(uint32_t& s) { return (gx_step(s) & 0xFFFFFF) / 16777216.0f; }
inline float gx_range(uint32_t& s, float a, float b) { return a + (b - a) * gx_f(s); }

inline const char* starTypeName(uint8_t t) {
  static const char* n[] = {"red_dwarf","yellow_dwarf","blue_giant","white_dwarf"};
  return n[t & 3];
}

inline void generateGalaxy(Galaxy& g, uint32_t seed) {
  g.seed = seed;
  uint32_t s = seed;
  makeName(seed ^ 0xABCD1234u, g.name, sizeof(g.name));

  // Position im Universum: Richtung aus Hash, Distanz normiert -> immer hübsch
  float theta = gx_range(s, 0, 6.2831853f);
  float phi   = acosf(gx_range(s, -1, 1));
  float dist  = gx_range(s, 40, 100);
  g.gx = dist * sinf(phi) * cosf(theta);
  g.gy = dist * sinf(phi) * sinf(theta);
  g.gz = dist * cosf(phi);

  // Häufigkeitsprofil: jede Galaxie ist ökonomisch ein Unikat
  for (int r = 0; r < RES_COUNT; r++)
    g.richness[r] = gx_range(s, 0.3f, 1.5f);

  g.systemCount = 4 + (gx_step(s) % (MAX_SYSTEMS - 3)); // 4..MAX

  for (int i = 0; i < g.systemCount; i++) {
    System& sys = g.systems[i];
    uint32_t sysSeed = seed ^ (0x1000u * (i + 1));
    makeName(sysSeed, sys.name, sizeof(sys.name));
    sys.starType = gx_step(s) & 3;

    // Systemposition in der Galaxie (Scheibe mit etwas Höhe)
    float a = gx_range(s, 0, 6.2831853f);
    float rad = gx_range(s, 15, 100);
    sys.x = rad * cosf(a);
    sys.y = rad * sinf(a);
    sys.z = gx_range(s, -20, 20);

    // Stern an Index 0
    Body& star = sys.bodies[0];
    snprintf(star.name, sizeof(star.name), "%s", sys.name);
    star.type = BT_STAR; star.scoopable = true;
    for (int r = 0; r < RES_COUNT; r++) {
      star.capacity[r] = 0; star.regenPerSec[r] = 0; star.rateLabel[r][0] = 0;
    }
    int hy = resIndex("hydrogen");
    if (hy >= 0) { star.capacity[hy] = 1e9f; snprintf(star.rateLabel[hy], 8, "hoch"); }

    int planets = 1 + (gx_step(s) % (MAX_BODIES - 1)); // 1..MAX-1
    sys.bodyCount = 1 + planets;

    for (int b = 1; b <= planets; b++) {
      Body& p = sys.bodies[b];
      uint32_t pSeed = sysSeed ^ (0x77u * b);
      makeName(pSeed ^ 0xBEEFu, p.name, sizeof(p.name));
      // römisches Suffix für Geschwister
      static const char* roman[] = {"","I","II","III","IV","V"};
      char tmp[20]; snprintf(tmp, sizeof(tmp), "%.12s %s", p.name, roman[b]);
      snprintf(p.name, sizeof(p.name), "%s", tmp);

      // Typ wählen (ohne Stern)
      static const BodyType types[] = {BT_ROCKY,BT_GAS_GIANT,BT_ICE,BT_VOLCANIC,BT_BARREN};
      p.type = types[gx_step(s) % 5];
      p.scoopable = (p.type == BT_GAS_GIANT);

      for (int r = 0; r < RES_COUNT; r++) {
        const ResourceDef& rd = RESOURCES[r];
        p.capacity[r] = 0; p.regenPerSec[r] = 0; p.rateLabel[r][0] = 0;
        bool affine = rd.affinity & AFF(p.type);
        if (rd.id[0]=='h' && p.type==BT_GAS_GIANT) { // Wasserstoff scoopbar
          p.capacity[r] = 1e9f; snprintf(p.rateLabel[r], 8, "hoch"); continue;
        }
        if (!affine) continue;
        float roll = gx_f(s);
        float prob = rd.baseRarity * g.richness[r];
        if (roll < prob) {
          float cap = gx_range(s, 30, 120) * (0.5f + g.richness[r]);
          p.capacity[r] = cap;
          p.regenPerSec[r] = cap / gx_range(s, 1800, 7200); // voll in 0.5..2 h
          float ratio = prob;
          snprintf(p.rateLabel[r], 8, ratio > 0.9f ? "hoch" : ratio > 0.4f ? "mittel" : "niedrig");
        }
      }
    }
  }
}

} // namespace uni
