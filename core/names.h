// names.h — Deterministischer, aussprechbarer Namensgenerator.
// Aus einem 32-bit-Schlüssel entsteht immer derselbe lesbare Name.
// Muss in JS identisch nachgebaut werden (siehe web/shared-gen.js).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace uni {

static const char* NM_ON[] = {
  "ve","ka","ro","ly","ta","mir","sol","ne","dra","el","kor","za","fen",
  "thal","ori","va","sy","gal","nyx","aur","bel","cir","dor","eos","hel"
};
static const char* NM_VOW[] = {"a","e","i","o","u","ae","ia","or","yr","an"};
static const char* NM_END[] = {
  "an","is","ar","os","ix","um","ea","on","yr","ix","ara","eth","ux","el"
};
#define NM_N(a) (int)(sizeof(a)/sizeof(a[0]))

// einfache, stabile Hash->Stream-Funktion (xorshift)
inline uint32_t nm_step(uint32_t& s) {
  uint32_t x = s ? s : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5; s = x; return x;
}

// key -> Name in buf. syllables 2..3 ergeben hübsche Längen.
inline void makeName(uint32_t key, char* buf, int n) {
  uint32_t s = key ^ 0x5bd1e995u;
  int syl = 2 + (nm_step(s) % 2);
  int pos = 0;
  for (int i = 0; i < syl && pos < n - 6; i++) {
    const char* on = NM_ON[nm_step(s) % NM_N(NM_ON)];
    pos += snprintf(buf + pos, n - pos, "%s", on);
    if (i < syl - 1)
      pos += snprintf(buf + pos, n - pos, "%s", NM_VOW[nm_step(s) % NM_N(NM_VOW)]);
  }
  pos += snprintf(buf + pos, n - pos, "%s", NM_END[nm_step(s) % NM_N(NM_END)]);
  // Erstbuchstabe groß
  if (buf[0] >= 'a' && buf[0] <= 'z') buf[0] -= 32;
}

// Sternklasse + Planetenname mit römischem Suffix erzeugen oft Varianten;
// dafür reicht makeName mit unterschiedlichem key (z. B. galaxySeed ^ index).

} // namespace uni
