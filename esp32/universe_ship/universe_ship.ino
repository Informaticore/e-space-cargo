// universe_ship.ino — ESP32-Firmware.
// Nutzt EXAKT denselben Spielkern wie der native Server (core/*).
// Lege die Dateien aus universe/core/ neben diesen Sketch (oder als lib).
//
// Verantwortlichkeiten der Firmware (alles Plattformspezifische):
//   - WLAN verbinden
//   - NTP-Zeit holen (für offline-Regeneration der Planeten)
//   - WebServer: liefert die UI (index.html aus LittleFS) + REST-API
//   - MQTT: published Presence (retained + LastWill) und Manifest
//   - Persistenz: Schiffs-Blob in LittleFS
//
// Benötigte Libraries (Arduino-IDE / PlatformIO):
//   WiFi, WebServer, PubSubClient, LittleFS, time.h (alle im ESP32-Core/Registry)
//
// WICHTIG: Der Spielkern ist plattformfrei. Hier wird er nur eingebettet.

#include <WiFi.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include <LittleFS.h>
#include <time.h>

#include "core/api.h"      // zieht ship/galaxy/registry/names mit
using namespace uni;

// ---------------- Konfiguration ----------------
static const char* WIFI_SSID = "DEIN_WLAN";
static const char* WIFI_PASS = "DEIN_PASSWORT";
static const char* MQTT_HOST = "192.168.1.50";   // Broker-IP
static const uint16_t MQTT_PORT = 1883;
static const float TIME_SCALE = 1.0f;            // >1 markiert sich als Sandbox

// ---------------- Globale Objekte ----------------
WebServer server(80);
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

Galaxy g_galaxy;
Ship   g_ship;
String g_galaxyId;
uint32_t g_lastSave = 0;
uint32_t g_lastShipPub = 0;

// Puffer für JSON (Heap, nicht Stack — ESP-Stack ist klein)
static char* g_buf = nullptr;
static const size_t BUF_N = 4096;

// ---------------- Zeit ----------------
uint32_t wallSec(){
  time_t now = time(nullptr);
  if(now < 1700000000) return 0;   // Zeit noch nicht synchron
  return (uint32_t)now;
}

// ---------------- Persistenz (LittleFS) ----------------
void saveGame(){
  uint8_t blob[SHIP_BLOB_MAX];
  size_t n = saveShip(g_ship, blob, sizeof(blob));
  if(!n) return;
  File f = LittleFS.open("/ship.sav", "w");
  if(f){ f.write(blob, n); f.close(); }
}
bool loadGame(){
  File f = LittleFS.open("/ship.sav", "r");
  if(!f) return false;
  uint8_t blob[SHIP_BLOB_MAX];
  size_t n = f.read(blob, sizeof(blob)); f.close();
  return loadShip(g_ship, blob, n);
}

// ---------------- MQTT ----------------
void mqttPublishManifest(){
  if(!mqtt.connected()) return;
  size_t n = jsonManifest(g_galaxy, 80, TIME_SCALE > 1.01f, g_buf, BUF_N);
  String topic = "universe/galaxy/" + g_galaxyId + "/manifest";
  mqtt.publish(topic.c_str(), (const uint8_t*)g_buf, n, true); // retained
}
void mqttPublishPresence(bool online){
  if(!mqtt.connected()) return;
  String topic = "universe/galaxy/" + g_galaxyId + "/presence";
  mqtt.publish(topic.c_str(), online?"online":"offline", true);
}
void mqttPublishShip(){
  if(!mqtt.connected()) return;
  const System& sys = g_galaxy.systems[g_ship.sysIndex];
  snprintf(g_buf, BUF_N,
    "{\"ver\":1,\"id\":\"%s\",\"name\":\"%s\",\"galaxy\":\"%s\",\"status\":\"%s\",\"system\":\"%s\"}",
    g_ship.id, g_ship.name, g_galaxyId.c_str(), locStatusStr(g_ship.locStatus),
    g_ship.locStatus==LOC_TRAVELING ? "" : sys.name);
  String topic = "universe/ship/" + String(g_ship.id) + "/state";
  mqtt.publish(topic.c_str(), g_buf, true);
}
void mqttReconnect(){
  if(mqtt.connected()) return;
  String cid = "galaxy-" + g_galaxyId;
  String lwt = "universe/galaxy/" + g_galaxyId + "/presence";
  if(mqtt.connect(cid.c_str(), nullptr, nullptr, lwt.c_str(), 1, true, "offline")){
    mqttPublishPresence(true);
    mqttPublishManifest();
    mqttPublishShip();
  }
}

// ---------------- HTTP Handler ----------------
void sendJson(size_t(*fn)(const Ship&,const Galaxy&,char*,size_t)){
  size_t n = fn(g_ship, g_galaxy, g_buf, BUF_N);
  server.send(200, "application/json", String(g_buf).substring(0,n));
}
void handleShip(){ sendJson(jsonShip); }
void handleSystem(){ sendJson(jsonSystem); }
void handleSystems(){ sendJson(jsonSystems); }

// einfacher Feld-Extraktor wie im nativen Server
String jfield(const String& body, const char* key){
  String k = String("\"") + key + "\"";
  int p = body.indexOf(k); if(p<0) return "";
  p = body.indexOf(':', p); if(p<0) return ""; p++;
  while(p<(int)body.length() && body[p]==' ') p++;
  if(body[p]=='"'){ int e=body.indexOf('"',p+1); return body.substring(p+1,e); }
  int e = body.indexOf(',',p); int e2=body.indexOf('}',p);
  if(e<0||(e2>=0&&e2<e)) e=e2;
  return body.substring(p,e);
}
void handleCommand(){
  String body = server.arg("plain");
  String action=jfield(body,"action"), target=jfield(body,"target"),
         resource=jfield(body,"resource"), name=jfield(body,"name"),
         device=jfield(body,"device");
  float amount = jfield(body,"amount").toFloat();

  shipTick(g_ship, g_galaxy, millis(), wallSec());
  bool ok=false;
  if(action=="travel") ok=shipTravel(g_ship,g_galaxy,target.toInt());
  else if(action=="scan") ok=shipScan(g_ship,g_galaxy,target.toInt());
  else if(action=="mine") ok=shipMine(g_ship,g_galaxy,target.toInt(),resIndex(resource.c_str()));
  else if(action=="scoop") ok=shipScoop(g_ship,g_galaxy,target.toInt());
  else if(action=="convert") ok=shipConvert(g_ship,resIndex(resource.c_str()),amount);
  else if(action=="upgrade"){ int di=-1; for(int d=0;d<DEV_COUNT_N;d++) if(device==DEVICES[d].id) di=d;
    ok=shipUpgrade(g_ship,g_galaxy,di); }
  else if(action=="rename"||action=="setup") ok=shipRename(g_ship,name.c_str());

  saveGame();
  size_t n = jsonShip(g_ship, g_galaxy, g_buf, BUF_N);
  String ship = String(g_buf).substring(0,n);
  String esc; for(size_t i=0;i<strlen(g_ship.msg);i++){ char c=g_ship.msg[i];
    if(c=='"'||c=='\\') esc+='\\'; esc+=c; }
  String out = String("{\"ok\":") + (ok?"true":"false") +
    ",\"msg\":\"" + esc + "\",\"ship\":" + ship + "}";
  server.send(200, "application/json", out);
  mqttPublishShip();
}

// ---------------- Setup ----------------
void setup(){
  Serial.begin(115200);
  g_buf = (char*)malloc(BUF_N);

  if(!LittleFS.begin(true)) Serial.println("LittleFS-Fehler");

  // WLAN
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WLAN");
  while(WiFi.status()!=WL_CONNECTED){ delay(400); Serial.print("."); }
  Serial.println(" verbunden: " + WiFi.localIP().toString());

  // NTP (für offline-Regeneration)
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");

  // Galaxie aus Chip-ID erzeugen (Hardware-Identität)
  uint32_t seed = (uint32_t)(ESP.getEfuseMac() & 0xFFFFFFFF);
  generateGalaxy(g_galaxy, seed);
  char gid[16]; snprintf(gid,sizeof(gid),"%08x",seed); g_galaxyId=gid;

  shipInit(g_ship, g_galaxy, seed, wallSec());
  g_ship.timeScale = TIME_SCALE;
  if(loadGame()){ g_ship.timeScale = TIME_SCALE; Serial.println("Spielstand geladen."); }

  // MQTT
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(512);

  // HTTP-Routen
  server.on("/api/ship", handleShip);
  server.on("/api/system/current", handleSystem);
  server.on("/api/galaxy/systems", handleSystems);
  server.on("/api/command", HTTP_POST, handleCommand);
  server.serveStatic("/", LittleFS, "/index.html");
  server.serveStatic("/index.html", LittleFS, "/index.html");
  server.begin();

  Serial.println("Boardcomputer bereit. Galaxie: " + String(g_galaxy.name));
}

void loop(){
  server.handleClient();
  if(!mqtt.connected()) mqttReconnect();
  mqtt.loop();

  uint32_t ms = millis();
  shipTick(g_ship, g_galaxy, ms, wallSec());

  if(ms - g_lastSave > 30000){ g_lastSave=ms; saveGame(); }
  if(ms - g_lastShipPub > 5000){ g_lastShipPub=ms; mqttPublishShip(); }
}
