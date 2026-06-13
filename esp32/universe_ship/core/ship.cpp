// ship.cpp — Implementierung der Schiffslogik.
#include "ship.h"
#include <string.h>
#include <math.h>
#include <stdio.h>

namespace uni {

// ---------- Tuning (Sekunden Spielzeit, ausgelegt für Variante B) ----------
static const float HULL_WEAR_TRAVEL = 0.6f / 60.0f;   // Verschleiß je s Reise
static const float SCOOP_PER_SEC    = 0.8f;           // Wasserstoff/s beim Scoopen
static const float MINE_PER_SEC     = 0.5f;           // Basis-Abbau/s (× minerRate)
static const float TRAVEL_BASE_SEC  = 600.0f;         // Referenz-Reisezeit (Skala)
static const float TRAVEL_E_PER_DIST= 0.4f;           // Energie je Distanzeinheit

static uint32_t rnd(Ship& s){uint32_t x=s.rng?s.rng:0x9E3779B9u;x^=x<<13;x^=x>>17;x^=x<<5;s.rng=x;return x;}
static float rnd01(Ship& s){return (rnd(s)&0xFFFFFF)/16777216.0f;}
static float clampf(float v,float a,float b){return v<a?a:(v>b?b:v);}

static void logMsg(Ship& s, const char* m, uint32_t wallSec) {
  strncpy(s.msg, m, sizeof(s.msg)-1); s.msg[sizeof(s.msg)-1]=0;
  s.logHead = (s.logHead + 1) % 5;
  strncpy(s.log[s.logHead], m, 71); s.log[s.logHead][71]=0;
  s.logTime[s.logHead] = wallSec;
}

static int bsIdx(int sys,int body){return sys*MAX_BODIES+body;}

float cargoUsed(const Ship& s){float u=0;for(int r=0;r<RES_COUNT;r++)u+=s.cargo[r];return u;}
float cargoCapacity(const Ship& s){return cargoCap(s.devLevel[DEV_CARGO]);}
float energyCapacity(const Ship& s){return energyMax(s.devLevel[DEV_BATTERY]);}

static float sysDistance(const Galaxy& g,int a,int b){
  const System&A=g.systems[a];const System&B=g.systems[b];
  float dx=A.x-B.x,dy=A.y-B.y,dz=A.z-B.z;return sqrtf(dx*dx+dy*dy+dz*dz);
}
static float travelSeconds(const Ship& s,const Galaxy& g,int from,int to){
  float d=sysDistance(g,from,to);
  return (TRAVEL_BASE_SEC*(d/120.0f))/driveSpeed(s.devLevel[DEV_DRIVE]);
}
static float travelEnergy(const Galaxy& g,int from,int to){
  return TRAVEL_E_PER_DIST*sysDistance(g,from,to)+10.0f;
}

void touchBody(Ship& s,const Galaxy& g,int sys,int body,uint32_t wallSec){
  BodyState& bs=s.bodies[bsIdx(sys,body)];
  const Body& bd=g.systems[sys].bodies[body];
  if(bs.lastTouch==0){ // erstmalige Berührung -> auf Kapazität setzen
    for(int r=0;r<RES_COUNT;r++) bs.fill[r]=bd.capacity[r];
    bs.lastTouch=wallSec; return;
  }
  uint32_t dt = wallSec>bs.lastTouch ? wallSec-bs.lastTouch : 0;
  if(dt>0){
    for(int r=0;r<RES_COUNT;r++){
      if(bd.capacity[r]>0 && bd.regenPerSec[r]>0)
        bs.fill[r]=clampf(bs.fill[r]+bd.regenPerSec[r]*dt,0,bd.capacity[r]);
    }
    bs.lastTouch=wallSec;
  }
}

void shipInit(Ship& s,const Galaxy& g,uint32_t seed,uint32_t wallSec){
  memset(&s,0,sizeof(s));
  snprintf(s.id,sizeof(s.id),"%08x",seed);
  s.name[0]=0; // leer => Setup-Screen
  s.energy=300; s.hull=100;
  for(int d=0;d<DEV_COUNT_N;d++) s.devLevel[d]=1;
  s.locStatus=LOC_ORBIT_STAR; s.sysIndex=0; s.bodyIndex=0; s.travelTo=-1;
  s.act=ACT_IDLE; s.actBody=-1; s.actRes=-1;
  s.timeScale=1.0f; s.rng=seed|1; s.lastWallSec=wallSec;
  s.logHead=0;
  logMsg(s,"Systeme online. Boardcomputer bereit.",wallSec);
}

bool shipRename(Ship& s,const char* name){
  if(!name||!name[0]) return false;
  snprintf(s.name,sizeof(s.name),"%.19s",name);
  return true;
}

// ---------- Tick ----------
void shipTick(Ship& s,const Galaxy& g,uint32_t nowMs,uint32_t wallSec){
  if(s.lastTickMs==0){s.lastTickMs=nowMs;s.lastWallSec=wallSec;return;}
  uint32_t el=nowMs-s.lastTickMs; if(el<100) return; s.lastTickMs=nowMs;
  float dt=(el/1000.0f)*s.timeScale; if(dt>60)dt=60;
  s.lastWallSec=wallSec;

  // Energie passiv im Sternorbit auffüllen (Sonnensegel)
  if(s.locStatus==LOC_ORBIT_STAR && s.act==ACT_IDLE)
    s.energy=clampf(s.energy+0.5f*dt,0,energyCapacity(s));

  switch(s.act){
    case ACT_TRAVELING:{
      s.actRemaining-=dt;
      s.hull=clampf(s.hull-HULL_WEAR_TRAVEL*dt,0,100);
      if(s.actRemaining<=0){
        s.sysIndex=s.travelTo; s.bodyIndex=0; s.locStatus=LOC_ORBIT_STAR;
        s.act=ACT_IDLE; s.travelTo=-1;
        char b[72]; snprintf(b,sizeof(b),"Ankunft im System %s.",g.systems[s.sysIndex].name);
        logMsg(s,b,wallSec);
      }
      break;
    }
    case ACT_SCANNING:{
      s.actRemaining-=dt;
      if(s.actRemaining<=0){
        s.bodies[bsIdx(s.sysIndex,s.actBody)].scanned=true;
        touchBody(s,g,s.sysIndex,s.actBody,wallSec);
        char b[72]; snprintf(b,sizeof(b),"Scan abgeschlossen: %s.",
          g.systems[s.sysIndex].bodies[s.actBody].name);
        logMsg(s,b,wallSec); s.act=ACT_IDLE;
      }
      break;
    }
    case ACT_MINING:{
      touchBody(s,g,s.sysIndex,s.actBody,wallSec);
      BodyState& bs=s.bodies[bsIdx(s.sysIndex,s.actBody)];
      float rate=MINE_PER_SEC*minerRate(s.devLevel[DEV_MINER]);
      float room=cargoCapacity(s)-cargoUsed(s);
      float got=rate*dt;
      if(got>bs.fill[s.actRes]) got=bs.fill[s.actRes];
      if(got>room) got=room;
      if(got<=0.0001f){ // erschöpft oder voll
        s.act=ACT_IDLE;
        logMsg(s, room<=0.01f?"Frachtraum voll.":"Vorkommen ersch\xC3\xB6pft.",wallSec);
        break;
      }
      bs.fill[s.actRes]-=got; s.cargo[s.actRes]+=got;
      s.actRemaining-=dt;
      if(s.actRemaining<=0){
        char b[72]; snprintf(b,sizeof(b),"%s gef\xC3\xB6rdert: +%d",
          RESOURCES[s.actRes].name,(int)(s.cargo[s.actRes]+0.5f));
        logMsg(s,b,wallSec); s.act=ACT_IDLE;
      }
      break;
    }
    case ACT_SCOOPING:{
      int hy=resIndex("hydrogen");
      float room=cargoCapacity(s)-cargoUsed(s);
      float got=SCOOP_PER_SEC*dt; if(got>room)got=room;
      if(got<=0.0001f){s.act=ACT_IDLE;logMsg(s,"Frachtraum voll.",wallSec);break;}
      s.cargo[hy]+=got; s.actRemaining-=dt;
      if(s.actRemaining<=0){
        char b[72];snprintf(b,sizeof(b),"Wasserstoff gesammelt: +%d",(int)(s.cargo[hy]+0.5f));
        logMsg(s,b,wallSec); s.act=ACT_IDLE;
      }
      break;
    }
    default: break;
  }
}

// ---------- Aktionen ----------
static bool busy(Ship& s){return s.act!=ACT_IDLE;}

bool shipTravel(Ship& s,const Galaxy& g,int to){
  if(busy(s)){strcpy(s.msg,"Erst die laufende Aktion beenden.");return false;}
  if(to<0||to>=g.systemCount||to==s.sysIndex){strcpy(s.msg,"Ung\xC3\xBCltiges Ziel.");return false;}
  float need=travelEnergy(g,s.sysIndex,to);
  if(s.energy<need){snprintf(s.msg,sizeof(s.msg),"Zu wenig Energie: %d n\xC3\xB6tig.",(int)need);return false;}
  s.energy-=need;
  s.act=ACT_TRAVELING; s.locStatus=LOC_TRAVELING; s.travelTo=to;
  s.actTotal=s.actRemaining=travelSeconds(s,g,s.sysIndex,to);
  char b[72];snprintf(b,sizeof(b),"Kurs auf %s gesetzt.",g.systems[to].name);
  strcpy(s.msg,b);
  return true;
}

bool shipScan(Ship& s,const Galaxy& g,int body){
  if(busy(s)){strcpy(s.msg,"Erst die laufende Aktion beenden.");return false;}
  const System& sys=g.systems[s.sysIndex];
  if(body<1||body>=sys.bodyCount){strcpy(s.msg,"Kein scannbarer K\xC3\xB6rper.");return false;}
  if(s.bodies[bsIdx(s.sysIndex,body)].scanned){strcpy(s.msg,"Bereits gescannt.");return false;}
  s.act=ACT_SCANNING; s.actBody=body; s.locStatus=LOC_ORBIT_PLANET; s.bodyIndex=body;
  s.actTotal=s.actRemaining=scannerSec(s.devLevel[DEV_SCANNER]);
  strcpy(s.msg,"Scan l\xC3\xA4uft \xE2\x80\xA6");
  return true;
}

bool shipMine(Ship& s,const Galaxy& g,int body,int res){
  if(busy(s)){strcpy(s.msg,"Erst die laufende Aktion beenden.");return false;}
  const System& sys=g.systems[s.sysIndex];
  if(body<1||body>=sys.bodyCount||res<0||res>=RES_COUNT){strcpy(s.msg,"Ung\xC3\xBCltig.");return false;}
  if(!s.bodies[bsIdx(s.sysIndex,body)].scanned){strcpy(s.msg,"Erst scannen.");return false;}
  if(sys.bodies[body].capacity[res]<=0){strcpy(s.msg,"Hier nicht vorhanden.");return false;}
  if(cargoUsed(s)>=cargoCapacity(s)){strcpy(s.msg,"Frachtraum voll.");return false;}
  s.act=ACT_MINING; s.actBody=body; s.actRes=res;
  s.locStatus=LOC_ORBIT_PLANET; s.bodyIndex=body;
  s.actTotal=s.actRemaining=90.0f;
  snprintf(s.msg,sizeof(s.msg),"F\xC3\xB6rdert %s \xE2\x80\xA6",RESOURCES[res].name);
  return true;
}

bool shipScoop(Ship& s,const Galaxy& g,int body){
  if(busy(s)){strcpy(s.msg,"Erst die laufende Aktion beenden.");return false;}
  const System& sys=g.systems[s.sysIndex];
  if(body<0||body>=sys.bodyCount||!sys.bodies[body].scoopable){
    strcpy(s.msg,"Hier l\xC3\xA4sst sich kein Wasserstoff sammeln.");return false;}
  if(cargoUsed(s)>=cargoCapacity(s)){strcpy(s.msg,"Frachtraum voll.");return false;}
  s.act=ACT_SCOOPING; s.actBody=body;
  s.locStatus=(body==0?LOC_ORBIT_STAR:LOC_ORBIT_PLANET); s.bodyIndex=body;
  s.actTotal=s.actRemaining=60.0f;
  strcpy(s.msg,"Sammle Wasserstoff \xE2\x80\xA6");
  return true;
}

bool shipConvert(Ship& s,int res,float amount){
  if(res<0||res>=RES_COUNT){strcpy(s.msg,"Ung\xC3\xBCltige Ressource.");return false;}
  if(amount<=0||s.cargo[res]<amount-0.001f){strcpy(s.msg,"Nicht genug an Bord.");return false;}
  float eff=reactorEff(s.devLevel[DEV_REACTOR]);
  float gained=amount*RESOURCES[res].energyValue*eff;
  float cap=energyCapacity(s);
  if(s.energy+gained>cap) gained=cap-s.energy;
  s.cargo[res]-=amount; s.energy=clampf(s.energy+gained,0,cap);
  snprintf(s.msg,sizeof(s.msg),"Umgewandelt: +%d Energie.",(int)(gained+0.5f));
  return true;
}

bool shipUpgrade(Ship& s,const Galaxy& g,int dev){
  (void)g;
  if(dev<0||dev>=DEV_COUNT_N){strcpy(s.msg,"Unbekanntes Ger\xC3\xA4t.");return false;}
  uint8_t lvl=s.devLevel[dev];
  if(lvl>=DEVICES[dev].maxLevel){strcpy(s.msg,"Maximale Stufe erreicht.");return false;}
  DeviceCost c[2]; int n=upgradeCost((DeviceId)dev,lvl,c);
  for(int i=0;i<n;i++){int ri=resIndex(c[i].resId);
    if(ri<0||s.cargo[ri]<c[i].amount){strcpy(s.msg,"Nicht genug Material.");return false;}}
  for(int i=0;i<n;i++){int ri=resIndex(c[i].resId); s.cargo[ri]-=c[i].amount;}
  s.devLevel[dev]++;
  snprintf(s.msg,sizeof(s.msg),"%s auf Stufe %d ausgebaut.",DEVICES[dev].name,s.devLevel[dev]);
  return true;
}

void explorationPct(const Ship& s,const Galaxy& g,float& gp){
  int total=0,scanned=0;
  for(int i=0;i<g.systemCount;i++)
    for(int b=1;b<g.systems[i].bodyCount;b++){
      total++; if(s.bodies[bsIdx(i,b)].scanned) scanned++;
    }
  gp = total? (100.0f*scanned/total):0;
}

} // namespace uni
