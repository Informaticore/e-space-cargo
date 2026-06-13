// api.h — JSON-Serialisierung (REST) und Persistenz. Header-only, plattformfrei.
#pragma once
#include "ship.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

namespace uni {

// kleiner String-Append-Helfer
struct Buf {
  char* p; size_t n; size_t used=0;
  Buf(char* b,size_t cap):p(b),n(cap){}
  void add(const char* fmt,...){
    va_list a; va_start(a,fmt);
    int w=vsnprintf(p+used,used<n?n-used:0,fmt,a); va_end(a);
    if(w>0) used+= (size_t)w<(n-used)?(size_t)w:(n-used-1);
  }
};

inline const char* locStatusStr(LocStatus s){
  switch(s){case LOC_ORBIT_STAR:return "orbit_star";
    case LOC_ORBIT_PLANET:return "orbit_planet";
    case LOC_TRAVELING:return "traveling";default:return "deep_space";}
}
inline const char* actStr(ActType a){
  switch(a){case ACT_SCANNING:return "scanning";case ACT_MINING:return "mining";
    case ACT_SCOOPING:return "scooping";case ACT_TRAVELING:return "traveling";
    default:return "idle";}
}
inline const char* bodyTypeStr(BodyType t){
  switch(t){case BT_STAR:return "star";case BT_ROCKY:return "rocky";
    case BT_GAS_GIANT:return "gas_giant";case BT_ICE:return "ice";
    case BT_VOLCANIC:return "volcanic";default:return "barren";}
}

// ---- GET /api/ship ----
inline size_t jsonShip(const Ship& s,const Galaxy& g,char* out,size_t cap){
  Buf b(out,cap);
  const System& sys=g.systems[s.sysIndex];
  float gp; explorationPct(s,g,gp);
  b.add("{\"ver\":1,\"ship\":{\"id\":\"%s\",\"name\":\"%s\",",s.id,s.name);
  b.add("\"vitals\":{\"energy\":%d,\"energyMax\":%d,\"hull\":%d,\"hullMax\":100},",
    (int)(s.energy+0.5f),(int)energyCapacity(s),(int)(s.hull+0.5f));
  // cargo
  b.add("\"cargo\":{\"used\":%d,\"capacity\":%d,\"items\":[",
    (int)(cargoUsed(s)+0.5f),(int)cargoCapacity(s));
  bool first=true;
  for(int r=0;r<RES_COUNT;r++) if(s.cargo[r]>=0.5f){
    b.add("%s{\"id\":\"%s\",\"name\":\"%s\",\"amount\":%d}",first?"":",",
      RESOURCES[r].id,RESOURCES[r].name,(int)(s.cargo[r]+0.5f)); first=false;
  }
  b.add("]},");
  // location
  b.add("\"location\":{\"status\":\"%s\",\"galaxyName\":\"%s\",",
    locStatusStr(s.locStatus),g.name);
  if(s.locStatus==LOC_TRAVELING) b.add("\"systemName\":\"\",\"bodyName\":\"\",\"bodyType\":\"\"},");
  else{
    const Body& bd=sys.bodies[s.bodyIndex<0?0:s.bodyIndex];
    b.add("\"systemName\":\"%s\",\"bodyName\":\"%s\",\"bodyType\":\"%s\"},",
      sys.name,bd.name,bodyTypeStr(bd.type));
  }
  // travel
  if(s.locStatus==LOC_TRAVELING&&s.travelTo>=0)
    b.add("\"travel\":{\"toName\":\"%s\",\"etaSeconds\":%d,\"totalSeconds\":%d},",
      g.systems[s.travelTo].name,(int)(s.actRemaining+0.99f),(int)s.actTotal);
  else b.add("\"travel\":null,");
  // activity
  b.add("\"activity\":{\"type\":\"%s\",\"label\":\"%s\",\"remainingSeconds\":%d,\"totalSeconds\":%d},",
    actStr(s.act), s.act==ACT_IDLE?"":s.msg,
    s.act==ACT_IDLE?0:(int)(s.actRemaining+0.99f), s.act==ACT_IDLE?0:(int)s.actTotal);
  // devices
  b.add("\"devices\":[");
  for(int d=0;d<DEV_COUNT_N;d++){
    char eff[40]; deviceEffect((DeviceId)d,s.devLevel[d],eff,sizeof(eff));
    b.add("%s{\"id\":\"%s\",\"name\":\"%s\",\"level\":%d,\"effect\":\"%s\",\"nextCost\":[",
      d?",":"",DEVICES[d].id,DEVICES[d].name,s.devLevel[d],eff);
    if(s.devLevel[d]<DEVICES[d].maxLevel){
      DeviceCost c[2]; int n=upgradeCost((DeviceId)d,s.devLevel[d],c);
      for(int i=0;i<n;i++){int ri=resIndex(c[i].resId);
        b.add("%s{\"id\":\"%s\",\"name\":\"%s\",\"amount\":%d}",i?",":"",
          c[i].resId,ri>=0?RESOURCES[ri].name:c[i].resId,c[i].amount);}
    }
    b.add("]}");
  }
  b.add("],");
  b.add("\"exploration\":{\"galaxyPct\":%.1f,\"universePct\":0.0}},",gp);
  // log (neueste zuerst)
  b.add("\"log\":[");
  for(int i=0;i<5;i++){int idx=(s.logHead-i+5)%5; if(!s.log[idx][0])continue;
    b.add("%s{\"t\":%u,\"msg\":\"%s\"}",i?",":"",s.logTime[idx],s.log[idx]);}
  b.add("]}");
  return b.used;
}

// ---- GET /api/system/current ----
inline size_t jsonSystem(const Ship& s,const Galaxy& g,char* out,size_t cap){
  Buf b(out,cap);
  const System& sys=g.systems[s.sysIndex];
  b.add("{\"ver\":1,\"system\":{\"name\":\"%s\",\"starType\":\"%s\"},\"bodies\":[",
    sys.name,starTypeName(sys.starType));
  for(int i=0;i<sys.bodyCount;i++){
    const Body& bd=sys.bodies[i];
    const BodyState& bsr=s.bodies[i+s.sysIndex*MAX_BODIES];
    bool scanned=(i==0)||bsr.scanned;
    b.add("%s{\"id\":\"%d\",\"name\":\"%s\",\"type\":\"%s\",\"scoopable\":%s,\"scanned\":%s",
      i?",":"",i,bd.name,bodyTypeStr(bd.type),bd.scoopable?"true":"false",scanned?"true":"false");
    if(i>0&&scanned){
      b.add(",\"deposits\":[");bool f=true;
      for(int r=0;r<RES_COUNT;r++) if(bd.capacity[r]>0&&RESOURCES[r].id[0]!='h'){
        float fill=bsr.fill[r]; if(bsr.lastTouch==0) fill=bd.capacity[r];
        b.add("%s{\"id\":\"%s\",\"name\":\"%s\",\"fill\":%.2f,\"rate\":\"%s\"}",
          f?"":",",RESOURCES[r].id,RESOURCES[r].name,
          bd.capacity[r]>0?fill/bd.capacity[r]:0.0f,bd.rateLabel[r]); f=false;
      }
      b.add("]");
    }
    b.add("}");
  }
  b.add("]}");
  return b.used;
}

// ---- GET /api/galaxy/systems ----
inline size_t jsonSystems(const Ship& s,const Galaxy& g,char* out,size_t cap){
  Buf b(out,cap);
  b.add("{\"ver\":1,\"currentSystemId\":\"%d\",\"systems\":[",s.sysIndex);
  bool first=true;
  for(int i=0;i<g.systemCount;i++){
    if(i==s.sysIndex) continue;
    float dx=g.systems[i].x-g.systems[s.sysIndex].x;
    float dy=g.systems[i].y-g.systems[s.sysIndex].y;
    float dz=g.systems[i].z-g.systems[s.sysIndex].z;
    float dist=sqrtf(dx*dx+dy*dy+dz*dz);
    float eta=(600.0f*(dist/120.0f))/driveSpeed(s.devLevel[DEV_DRIVE]);
    float ecost=0.4f*dist+10.0f;
    const char* dl = dist<60?"nah":dist<110?"mittel":"fern";
    bool disc=false; for(int bb=1;bb<g.systems[i].bodyCount;bb++)
      if(s.bodies[i*MAX_BODIES+bb].scanned){disc=true;break;}
    b.add("%s{\"id\":\"%d\",\"name\":\"%s\",\"distance\":\"%s\",\"etaSeconds\":%d,\"energyCost\":%d,\"discovered\":%s}",
      first?"":",",i,disc?g.systems[i].name:"???",dl,(int)eta,(int)ecost,disc?"true":"false");
    first=false;
  }
  b.add("]}");
  return b.used;
}

// ---------- Persistenz (kompakter Blob) ----------
inline size_t saveShip(const Ship& s,uint8_t* buf,size_t cap){
  if(cap<sizeof(Ship)+8) return 0;
  uint32_t magic=0x53504955u; // 'UIPS'
  memcpy(buf,&magic,4); memcpy(buf+4,&s,sizeof(Ship));
  return 4+sizeof(Ship);
}
inline bool loadShip(Ship& s,const uint8_t* buf,size_t n){
  if(n<4+sizeof(Ship)) return false;
  uint32_t magic; memcpy(&magic,buf,4);
  if(magic!=0x53504955u) return false;
  memcpy(&s,buf+4,sizeof(Ship)); return true;
}
constexpr size_t SHIP_BLOB_MAX = sizeof(Ship)+16;

// ---------- Manifest fürs MQTT (kompakt) ----------
inline size_t jsonManifest(const Galaxy& g,uint16_t port,bool sandbox,char* out,size_t cap){
  Buf b(out,cap);
  b.add("{\"ver\":1,\"id\":\"%08x\",\"name\":\"%s\",\"seed\":%u,",g.seed,g.name,g.seed);
  b.add("\"port\":%u,\"pos\":[%.1f,%.1f,%.1f],\"systems\":%d,\"sandbox\":%s}",
    (unsigned)port,g.gx,g.gy,g.gz,g.systemCount,sandbox?"true":"false");
  return b.used;
}

} // namespace uni
