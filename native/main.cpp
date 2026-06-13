// main.cpp — Nativer Lauf einer "ESP-Instanz". Gleicher Spielkern wie die
// Firmware. Stellt die REST-API für den Boardcomputer bereit und published
// Presence + Manifest per MQTT an den Broker (für die Weltkarte).
//
// Build:  make
// Start:  ./universe <port> <seed-hex> <savedir> [broker] [scale]
#include "httplib.h"
#include "../core/api.h"
#include <mosquitto.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace uni;

static Galaxy g_galaxy;
static Ship   g_ship;
static std::mutex g_mtx;
static std::atomic<bool> g_run{true};
static std::string g_saveFile;
static float g_scale = 1.0f;
static struct mosquitto* g_mosq = nullptr;
static std::string g_galaxyId;
static uint16_t g_httpPort = 8080;

static uint32_t nowMs(){
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
static uint32_t wallSec(){
  using namespace std::chrono;
  return (uint32_t)duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

static void saveGame(){
  std::vector<uint8_t> buf(SHIP_BLOB_MAX);
  size_t n; { std::lock_guard<std::mutex> lk(g_mtx); n=saveShip(g_ship,buf.data(),buf.size()); }
  if(!n) return;
  std::ofstream f(g_saveFile,std::ios::binary|std::ios::trunc);
  f.write((const char*)buf.data(),n);
}
static bool loadGame(){
  std::ifstream f(g_saveFile,std::ios::binary);
  if(!f) return false;
  std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
  std::lock_guard<std::mutex> lk(g_mtx);
  return loadShip(g_ship,buf.data(),buf.size());
}

template<size_t N> static std::string jcall(size_t(*fn)(const Ship&,const Galaxy&,char*,size_t)){
  char b[N]; std::lock_guard<std::mutex> lk(g_mtx); size_t n=fn(g_ship,g_galaxy,b,sizeof(b));
  return std::string(b,n);
}

// ---- MQTT ----
static void mqttPublishPresence(bool online){
  if(!g_mosq) return;
  std::string topic="universe/galaxy/"+g_galaxyId+"/presence";
  const char* pl=online?"online":"offline";
  mosquitto_publish(g_mosq,nullptr,topic.c_str(),(int)strlen(pl),pl,1,true);
}
static void mqttPublishManifest(){
  if(!g_mosq) return;
  char b[256]; size_t n=jsonManifest(g_galaxy,g_httpPort,g_scale>1.01f,b,sizeof(b));
  std::string topic="universe/galaxy/"+g_galaxyId+"/manifest";
  mosquitto_publish(g_mosq,nullptr,topic.c_str(),(int)n,b,1,true);
}
static void mqttPublishShip(){
  if(!g_mosq) return;
  char b[512];
  { std::lock_guard<std::mutex> lk(g_mtx);
    const System& sys=g_galaxy.systems[g_ship.sysIndex];
    snprintf(b,sizeof(b),
      "{\"ver\":1,\"id\":\"%s\",\"name\":\"%s\",\"galaxy\":\"%s\",\"status\":\"%s\",\"system\":\"%s\"}",
      g_ship.id,g_ship.name,g_galaxyId.c_str(),locStatusStr(g_ship.locStatus),
      g_ship.locStatus==LOC_TRAVELING?"":sys.name);
  }
  std::string topic="universe/ship/"+std::string(g_ship.id)+"/state";
  mosquitto_publish(g_mosq,nullptr,topic.c_str(),(int)strlen(b),b,0,true);
}

int main(int argc,char** argv){
  int port = argc>1?atoi(argv[1]):8080;
  uint32_t seed = argc>2?(uint32_t)strtoul(argv[2],nullptr,16):0xA4CF12E9u;
  g_httpPort = (uint16_t)port;
  g_saveFile = argc>3?std::string(argv[3])+"/ship.sav":"ship.sav";
  std::string broker = argc>4?argv[4]:"";
  g_scale = argc>5?(float)atof(argv[5]):1.0f;

  generateGalaxy(g_galaxy,seed);
  char gid[16]; snprintf(gid,sizeof(gid),"%08x",seed); g_galaxyId=gid;
  shipInit(g_ship,g_galaxy,seed,wallSec());
  g_ship.timeScale=g_scale;
  if(loadGame()){ g_ship.timeScale=g_scale; printf("Spielstand geladen.\n"); }

  // MQTT verbinden (optional)
  if(!broker.empty()){
    mosquitto_lib_init();
    std::string cid="galaxy-"+g_galaxyId;
    g_mosq=mosquitto_new(cid.c_str(),true,nullptr);
    std::string lwt="universe/galaxy/"+g_galaxyId+"/presence";
    mosquitto_will_set(g_mosq,lwt.c_str(),7,"offline",1,true);
    std::string host=broker; int bport=1883;
    auto cp=broker.find(':'); if(cp!=std::string::npos){host=broker.substr(0,cp);bport=atoi(broker.substr(cp+1).c_str());}
    if(mosquitto_connect(g_mosq,host.c_str(),bport,30)==MOSQ_ERR_SUCCESS){
      mosquitto_loop_start(g_mosq);
      mqttPublishPresence(true); mqttPublishManifest(); mqttPublishShip();
      printf("MQTT verbunden: %s:%d (Sonnensystem %s)\n",host.c_str(),bport,g_galaxyId.c_str());
    } else { printf("MQTT-Verbindung fehlgeschlagen.\n"); mosquitto_destroy(g_mosq); g_mosq=nullptr; }
  }

  // Tick + Autosave + periodisches Ship-Publish
  std::thread ticker([]{
    int saveC=0, pubC=0;
    while(g_run){
      { std::lock_guard<std::mutex> lk(g_mtx); shipTick(g_ship,g_galaxy,nowMs(),wallSec()); }
      if(++saveC>=120){saveC=0;saveGame();}
      if(++pubC>=8){pubC=0;mqttPublishShip();}
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  });

  httplib::Server srv;
  srv.set_mount_point("/","./web");
  srv.Get("/api/ship",[](const httplib::Request&,httplib::Response& res){
    res.set_header("Access-Control-Allow-Origin","*");
    res.set_content(jcall<4096>(jsonShip),"application/json");
  });
  srv.Get("/api/system/current",[](const httplib::Request&,httplib::Response& res){
    res.set_header("Access-Control-Allow-Origin","*");
    res.set_content(jcall<2048>(jsonSystem),"application/json");
  });
  srv.Get("/api/galaxy/systems",[](const httplib::Request&,httplib::Response& res){
    res.set_header("Access-Control-Allow-Origin","*");
    res.set_content(jcall<2048>(jsonSystems),"application/json");
  });
  srv.Post("/api/command",[](const httplib::Request& req,httplib::Response& res){
    std::string action,target,resource,name,device; float amount=0;
    // minimaler JSON-Parser für flache Objekte
    auto field=[&](const char* k)->std::string{
      std::string key=std::string("\"")+k+"\""; auto p=req.body.find(key);
      if(p==std::string::npos) return "";
      p=req.body.find(':',p); if(p==std::string::npos) return ""; p++;
      while(p<req.body.size()&&(req.body[p]==' ')) p++;
      if(req.body[p]=='"'){auto e=req.body.find('"',p+1);return req.body.substr(p+1,e-p-1);}
      auto e=req.body.find_first_of(",}",p); return req.body.substr(p,e-p);
    };
    action=field("action"); target=field("target"); resource=field("resource");
    name=field("name"); device=field("device");
    std::string am=field("amount"); if(!am.empty()) amount=(float)atof(am.c_str());

    bool ok=false; std::string msg;
    { std::lock_guard<std::mutex> lk(g_mtx);
      shipTick(g_ship,g_galaxy,nowMs(),wallSec());
      if(action=="travel") ok=shipTravel(g_ship,g_galaxy,atoi(target.c_str()));
      else if(action=="scan") ok=shipScan(g_ship,g_galaxy,atoi(target.c_str()));
      else if(action=="mine") ok=shipMine(g_ship,g_galaxy,atoi(target.c_str()),resIndex(resource.c_str()));
      else if(action=="scoop") ok=shipScoop(g_ship,g_galaxy,atoi(target.c_str()));
      else if(action=="convert") ok=shipConvert(g_ship,resIndex(resource.c_str()),amount);
      else if(action=="upgrade"){ int di=-1; for(int d=0;d<DEV_COUNT_N;d++) if(device==DEVICES[d].id) di=d;
        ok=shipUpgrade(g_ship,g_galaxy,di); }
      else if(action=="rename"||action=="setup") ok=shipRename(g_ship,name.c_str());
      else g_ship.msg[0]=0;
      msg=g_ship.msg;
    }
    saveGame();
    char b[4096]; size_t n; { std::lock_guard<std::mutex> lk(g_mtx); n=jsonShip(g_ship,g_galaxy,b,sizeof(b)); }
    std::string ship(b,n);
    // {"ok":..,"msg":..,"ship":{...}}
    std::string esc; for(char c:msg){ if(c=='"'||c=='\\') esc+='\\'; esc+=c; }
    std::string out="{\"ok\":"+std::string(ok?"true":"false")+",\"msg\":\""+esc+"\",\"ship\":"+ship+"}";
    res.set_header("Access-Control-Allow-Origin","*");
    res.set_content(out,"application/json");
    mqttPublishShip();
  });

  printf("Universe-Instanz: http://localhost:%d  Sonnensystem '%s' (seed %08x, %.0fx)\n",
         port,g_galaxy.name,seed,(double)g_scale);
  srv.listen("0.0.0.0",port);

  g_run=false; ticker.join();
  if(g_mosq){ mqttPublishPresence(false); mosquitto_disconnect(g_mosq);
    mosquitto_loop_stop(g_mosq,true); mosquitto_destroy(g_mosq); mosquitto_lib_cleanup(); }
  saveGame();
  return 0;
}
