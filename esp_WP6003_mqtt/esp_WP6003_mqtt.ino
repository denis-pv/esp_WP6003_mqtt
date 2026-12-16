// wp6003_mqtt.ino — WP6003 (BLE) -> MQTT
// Плата: ESP32-C3 Super Mini. Библиотеки: NimBLE-Arduino 2.x, PubSubClient, zConsole.

#include <WiFi.h>
#include <time.h>
#include <PubSubClient.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include "esp_wifi.h"
#include "zConsole.h"

// ---------------- настройки по умолчанию ----------------
static const char* MQTT_HOST_DEFAULT = "mqtt.k240.ru";
static const uint16_t MQTT_PORT_DEFAULT = 1883;
static const char* MQTT_USER = "";
static const char* MQTT_PASS = "";
static const char* MQTT_CLIENT_ID = "wp6003-c3";

static const uint32_t POLL_MS    = 10000;
static const uint32_t PUBLISH_MS = 10000;
static const uint32_t STALE_MS   = 30000;

static const uint16_t WARMUP_SENTINEL = 16383;
static const bool SEND_MAGIC_INIT = true;
static const bool SEND_TIME_SYNC  = true;

// ---------------- конфигурируемые переменные ----------------
zConsole con;

static String g_ssid       = "KamazX";
static String g_pass       = "woskotoku";
static String g_devMac     = "60:03:03:94:4F:33";
static String g_mqttPrefix = "ESPBLE";
static String g_mqttServer = MQTT_HOST_DEFAULT;
static int    g_mqttPort   = MQTT_PORT_DEFAULT;
static int    g_eco2Low    = 0;
static int    g_eco2High   = 900;
static int    g_log = 1;

// ---------------- топики ----------------
static char TOPIC_DATA[64];
static char TOPIC_STATUS[64];
static char TOPIC_TEMP[64];
static char TOPIC_TVOC[64];
static char TOPIC_HCHO[64];
static char TOPIC_ECO2[64];
static char TOPIC_ECO2_PRC[64];
static char TOPIC_RSSI[64];
static char TOPIC_UPTIME[64];
static char TOPIC_TEXT[64];

// ---------------- BLE ----------------
static NimBLEClient* g_client = nullptr;
static NimBLERemoteCharacteristic* g_tx = nullptr;
static NimBLERemoteCharacteristic* g_rx = nullptr;

struct Reading {
  bool valid = false;
  bool warm  = true;
  uint8_t year = 0, month = 0, day = 0, hour = 0, minute = 0;
  int16_t  temp_x10 = 0;
  uint16_t u1 = 0, u2 = 0, tvoc = 0, hcho = 0, eco2 = 0;
  uint32_t at = 0;
};

static Reading g_reading;
static portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t g_lastNotify = 0;

// --- autocal (patch.py) ---
static volatile bool g_autocalRequest = false;
static char TOPIC_AUTOCAL[64];
static char TOPIC_AUTOCAL_STATUS[64];


static void storePacket(const uint8_t* p, size_t len) {
   
    //if (g_log==1) Serial.printf("BLE: storePacket len=%d, p[0]=0x%02X\n", len, len > 0 ? p[0] : 0);
    if (len < 18 || p[0] != 0x0A) {
      //if (g_log==1) Serial.println(F("BLE: packet rejected (len или header)"));
      return;
    }

  Reading r;
  r.valid  = true;
  r.year   = 2000 + p[1];
  r.month  = p[2];
  r.day    = p[3];
  r.hour   = p[4];
  r.minute = p[5];
  r.temp_x10 = (int16_t)((p[6] << 8) | p[7]);
  r.u1       = (uint16_t)((p[8] << 8) | p[9]);
  r.tvoc     = (uint16_t)((p[10] << 8) | p[11]);
  r.hcho     = (uint16_t)((p[12] << 8) | p[13]);
  r.u2       = (uint16_t)((p[14] << 8) | p[15]);
  r.eco2     = (uint16_t)((p[16] << 8) | p[17]);
  r.warm     = (r.tvoc == WARMUP_SENTINEL || r.hcho == WARMUP_SENTINEL || r.eco2 == 0);
  r.at       = millis();
  portENTER_CRITICAL(&g_mux);
  g_reading = r;
  portEXIT_CRITICAL(&g_mux);
  g_lastNotify = r.at;
  //if (g_log==1) Serial.println(F("BLE: packet stored, g_lastNotify updated"));
}

static void onNotify(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
  //if (g_log==1) Serial.printf("BLE: notify len=%d, first=0x%02X\n", len, len > 0 ? data[0] : 0);
  storePacket(data, len);
}

static void bleDrop() {
  if (g_client) {
    if (g_client->isConnected()) g_client->disconnect();
    NimBLEDevice::deleteClient(g_client);
    g_client = nullptr;
  }
  g_tx = nullptr;
  g_rx = nullptr;
  g_lastNotify = 0;
}

static void bleSendByte(uint8_t b) {
  if (g_tx) {
    bool ok = g_tx->writeValue(&b, 1, false);
     //if (g_log==1) Serial.printf("BLE: write 0x%02X -> %s\n", b, ok ? "OK" : "FAIL");
  } else {
     //if (g_log==1) Serial.println(F("BLE: g_tx null, write skipped"));
  }
}

static void bleSendTimeSync() {
  time_t now = time(nullptr);
  struct tm tmv;
  localtime_r(&now, &tmv);
  if (tmv.tm_year + 1900 < 2024) return;
  uint8_t cmd[7] = {0xAA, (uint8_t)((tmv.tm_year + 1900) % 100), (uint8_t)(tmv.tm_mon + 1),
                    (uint8_t)tmv.tm_mday, (uint8_t)tmv.tm_hour, (uint8_t)tmv.tm_min,
                    (uint8_t)tmv.tm_sec};
  if (g_tx) g_tx->writeValue(cmd, sizeof(cmd), false);
}

static bool bleConnect() {
  if (g_devMac.length() == 0) {
     //if (g_log==1) Serial.println(F("BLE: devmac is empty"));
    return false;
  }
  NimBLEAddress addr(std::string(g_devMac.c_str()), BLE_ADDR_PUBLIC);

  g_client = NimBLEDevice::createClient();
  if (!g_client) {
     //if (g_log==1) Serial.println(F("BLE: createClient failed (лимит клиентов)"));
    return false;
  }

  g_client->setConnectTimeout(10000);
  if (!g_client->connect(addr)) {
     if (g_log==1) Serial.println(F("BLE: connect failed"));
    NimBLEDevice::deleteClient(g_client);
    g_client = nullptr;
    return false;
  }

  NimBLERemoteService* svc = g_client->getService(NimBLEUUID((uint16_t)0xFFF0));
  if (!svc) {
     if (g_log==1) Serial.println(F("BLE: service FFF0 not found"));
    bleDrop();
    return false;
  }

  g_tx = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF1));
  g_rx = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF4));
  if (!g_tx || !g_rx) {
     if (g_log==1) Serial.printf("BLE: char not found (tx=%p, rx=%p)\n", g_tx, g_rx);
    bleDrop();
    return false;
  }

  if (!g_rx->subscribe(true, onNotify)) {
    if (g_log==1)  Serial.println(F("BLE: subscribe to fff4 FAILED"));
    bleDrop();
    return false;
  }
  Serial.println(F("BLE: subscribed to fff4 OK"));

  if (SEND_MAGIC_INIT) { bleSendByte(0xEE); delay(120); }
  if (SEND_TIME_SYNC)  { bleSendTimeSync(); delay(120); }
  if (SEND_MAGIC_INIT) { const uint8_t magic[3] = {0xAE, 0x01, 0x05};
                         g_tx->writeValue(magic, 3, false); delay(120); }

  if (g_log==1) Serial.printf("BLE: connected %s\n", addr.toString().c_str());
  return true;
}

// ---------------- Wi-Fi / MQTT ----------------
static WiFiClient g_net;
static PubSubClient g_mqtt(g_net);
static uint32_t g_nextWifiTry = 0, g_nextMqttTry = 0;

static void buildTopics() {
  String mac = NimBLEDevice::getAddress().toString().c_str();
  mac.replace(":", "");
  mac.toUpperCase();

  String base = g_mqttPrefix + "/" + mac;
  snprintf(TOPIC_DATA,     sizeof(TOPIC_DATA),     "%s/data",     base.c_str());
  snprintf(TOPIC_STATUS,   sizeof(TOPIC_STATUS),   "%s/status",   base.c_str());
  snprintf(TOPIC_TEMP,     sizeof(TOPIC_TEMP),     "%s/temp",     base.c_str());
  snprintf(TOPIC_TVOC,     sizeof(TOPIC_TVOC),     "%s/tvoc",     base.c_str());
  snprintf(TOPIC_HCHO,     sizeof(TOPIC_HCHO),     "%s/hcho",     base.c_str());
  snprintf(TOPIC_ECO2,     sizeof(TOPIC_ECO2),     "%s/eco2",     base.c_str());
  snprintf(TOPIC_ECO2_PRC, sizeof(TOPIC_ECO2_PRC), "%s/eco2_prc", base.c_str());
  snprintf(TOPIC_RSSI,     sizeof(TOPIC_RSSI),     "%s/rssi",     base.c_str());
  snprintf(TOPIC_UPTIME,   sizeof(TOPIC_UPTIME),   "%s/uptime",   base.c_str());
  snprintf(TOPIC_TEXT,     sizeof(TOPIC_TEXT),     "%s/text",     base.c_str());
  snprintf(TOPIC_AUTOCAL,        sizeof(TOPIC_AUTOCAL),        "%s/autocal",        base.c_str());
  snprintf(TOPIC_AUTOCAL_STATUS, sizeof(TOPIC_AUTOCAL_STATUS), "%s/autocal/status", base.c_str());

  Serial.printf("MQTT topics base: %s\n", base.c_str());
}

static void ensureWifi(uint32_t now) {
  if (now < g_nextWifiTry) return;
  g_nextWifiTry = now + 15000;
  Serial.println(F("WiFi: connecting"));
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(g_ssid.c_str(), g_pass.c_str());
  esp_wifi_set_max_tx_power(WIFI_POWER_8_5dBm);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("WiFi: ok %s rssi %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");
  }
}

// --- autocal: колбэк MQTT (patch.py) ---
static void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, TOPIC_AUTOCAL) == 0) {
    g_autocalRequest = true;
    Serial.println(F("MQTT: autocal requested"));
  }
}

static void ensureMqtt(uint32_t now) {
  if (now < g_nextMqttTry) return;
  g_nextMqttTry = now + 5000;
  g_mqtt.setServer(g_mqttServer.c_str(), (uint16_t)g_mqttPort);
  g_mqtt.setKeepAlive(20);
  g_mqtt.setBufferSize(320);
  Serial.print(F("MQTT: connecting... "));
  if (g_mqtt.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASS,
                     TOPIC_STATUS, 0, true, "offline")) {
    g_mqtt.publish(TOPIC_STATUS, "online", true);
    g_mqtt.setCallback(onMqttMessage);
    g_mqtt.subscribe(TOPIC_AUTOCAL);
    Serial.println(F("ok"));
  } else {
    Serial.printf("fail rc=%d\n", g_mqtt.state());
  }
}

static int eco2Percent(uint16_t eco2) {
  if (g_eco2High <= g_eco2Low) return 0;
  long p = ((long)eco2 - g_eco2Low) * 100L / (g_eco2High - g_eco2Low);
  if (p < 0) p = 0;
  if (p > 100) p = 100;
  return (int)p;
}

static void publishReading(uint32_t now) {
  if (!g_mqtt.connected()) return;

  Reading r;
  portENTER_CRITICAL(&g_mux);
  r = g_reading;
  portEXIT_CRITICAL(&g_mux);

  if (!r.valid || (now - r.at) > STALE_MS) {
    g_mqtt.publish(TOPIC_STATUS, "stale", true);
    return;
  }
  if (r.warm) {
    g_mqtt.publish(TOPIC_STATUS, "warmup", true);
    return;
  }

  int prc = eco2Percent(r.eco2);

  char payload[200];
  snprintf(payload, sizeof(payload),
           "{\"temp\":%.1f,\"tvoc\":%.3f,\"hcho\":%.3f,\"eco2\":%u,"
           "\"eco2_prc\":%d,\"rssi\":%d,\"uptime\":%lu}",
           r.temp_x10 / 10.0f,
           r.tvoc / 1000.0f,
           r.hcho / 1000.0f,
           r.eco2,
           prc,
           WiFi.RSSI(),
           (unsigned long)(now / 1000));
  g_mqtt.publish(TOPIC_DATA, payload, false);

  char buf[32];

  snprintf(buf, sizeof(buf), "%.1f", r.temp_x10 / 10.0f);
  g_mqtt.publish(TOPIC_TEMP, buf, true);

  snprintf(buf, sizeof(buf), "%.3f", r.tvoc / 1000.0f);
  g_mqtt.publish(TOPIC_TVOC, buf, true);

  snprintf(buf, sizeof(buf), "%.3f", r.hcho / 1000.0f);
  g_mqtt.publish(TOPIC_HCHO, buf, true);

  snprintf(buf, sizeof(buf), "%u", r.eco2);
  g_mqtt.publish(TOPIC_ECO2, buf, true);

  snprintf(buf, sizeof(buf), "%d", prc);
  g_mqtt.publish(TOPIC_ECO2_PRC, buf, true);

  snprintf(buf, sizeof(buf), "%d", WiFi.RSSI());
  g_mqtt.publish(TOPIC_RSSI, buf, true);

  snprintf(buf, sizeof(buf), "%lu", (unsigned long)(now / 1000));
  g_mqtt.publish(TOPIC_UPTIME, buf, true);

  char text[128];
  snprintf(text, sizeof(text),
           "temp=%.1f tvoc=%.3f hcho=%.3f eco2=%u eco2_prc=%d rssi=%d uptime=%lu",
           r.temp_x10 / 10.0f,
           r.tvoc / 1000.0f,
           r.hcho / 1000.0f,
           r.eco2,
           prc,
           WiFi.RSSI(),
           (unsigned long)(now / 1000));
  g_mqtt.publish(TOPIC_TEXT, text, false);

  g_mqtt.publish(TOPIC_STATUS, "online", true);

  //if (g_log==1) Serial.printf("MQTT JSON: %s\n", payload);
  if (g_log==1) Serial.printf("MQTT TEXT: %s\n", text);
}

// ---------------- NVS ----------------
static void loadSettings() {
  Preferences prefs;
  prefs.begin("zconsole", true);
  g_ssid       = prefs.getString("ssid",     g_ssid);
  g_pass       = prefs.getString("pass",     g_pass);
  g_devMac     = prefs.getString("devmac",   g_devMac);
  g_mqttPrefix = prefs.getString("mqttp",    g_mqttPrefix);
  g_mqttServer = prefs.getString("mqttsrv",  g_mqttServer);
  g_mqttPort   = prefs.getInt("mqttport",    g_mqttPort);
  g_eco2Low    = prefs.getInt("eco2low",     g_eco2Low);
  g_eco2High   = prefs.getInt("eco2high",    g_eco2High);
  g_log        = prefs.getInt("log",         g_log);
  prefs.end();
}

static void saveSettings() {
  Preferences prefs;
  prefs.begin("zconsole", false);
  prefs.putString("ssid",     g_ssid);
  prefs.putString("pass",     g_pass);
  prefs.putString("devmac",   g_devMac);
  prefs.putString("mqttp",    g_mqttPrefix);
  prefs.putString("mqttsrv",  g_mqttServer);
  prefs.putInt("mqttport",    g_mqttPort);
  prefs.putInt("eco2low",     g_eco2Low);
  prefs.putInt("eco2high",    g_eco2High);
  prefs.putInt("log",         g_log);
  prefs.end();
  Serial.println(F("Settings saved to NVS"));
}

// ---------------- команды ----------------
static void cmdReboot(const String&) {
  Serial.println(F("Rebooting..."));
  delay(100);
  ESP.restart();
}

static void cmdScan(const String&) {
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(99);
  Serial.println(F("BLE: scanning 5s..."));
  NimBLEScanResults res = scan->getResults(5000, false);
  int count = res.getCount();
  Serial.printf("BLE: found %d devices\n", count);
  for (int i = 0; i < count; i++) {
    const NimBLEAdvertisedDevice* d = res.getDevice(i);
    if (!d) continue;
    Serial.printf("  [%d] MAC=%s RSSI=%d name='%s'\n",
                  i, d->getAddress().toString().c_str(),
                  d->getRSSI(), d->getName().c_str());
  }
}

static void cmdSave(const String&) {
  Preferences prefs;
  if (!prefs.begin("zconsole", false)) {
    Serial.println(F("NVS begin failed"));
    return;
  }
  size_t w = 0;
  w += prefs.putString("ssid",     g_ssid);
  w += prefs.putString("pass",     g_pass);
  w += prefs.putString("devmac",   g_devMac);
  w += prefs.putString("mqttp",    g_mqttPrefix);
  w += prefs.putString("mqttsrv",  g_mqttServer);
  w += prefs.putInt("mqttport",    g_mqttPort);
  w += prefs.putInt("eco2low",     g_eco2Low);
  w += prefs.putInt("eco2high",    g_eco2High);
  w += prefs.putInt("log",         g_log);
  prefs.end();
  Serial.printf("Settings saved to NVS (%u bytes)\n", (unsigned)w);
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(300);

  NimBLEDevice::init("wp6003-c3");
  NimBLEDevice::setPower(9);

  loadSettings();

  con.addString("ssid",        &g_ssid,       VP_RW, "WiFi SSID");
  con.addString("pass",        &g_pass,       VP_RW, "WiFi password");
  con.addString("devmac",      &g_devMac,     VP_RW, "BLE sensor MAC");
  con.addString("mqttp",       &g_mqttPrefix, VP_RW, "MQTT topic prefix (base)");
  con.addString("mqtt_server", &g_mqttServer, VP_RW, "MQTT broker host");
  con.addInt("mqtt_port",      &g_mqttPort,   VP_RW, 1, 65535, "MQTT broker port");
  con.addInt("eco2_low",       &g_eco2Low,    VP_RW, 0, 5000, "eco2 low limit");
  con.addInt("eco2_high",      &g_eco2High,   VP_RW, 1, 5000, "eco2 high limit");
  con.addInt("log", &g_log,VP_RW,0,1,"enable console logging");

  con.addCommand("reboot", "restart ESP32",        cmdReboot);
  con.addCommand("scan",   "scan BLE devices",     cmdScan);
  con.addCommand("save",   "save settings to NVS", cmdSave);
  con.addCommand("autocal", "send 0xAD calibration command", [](const String&) {
    g_autocalRequest = true;
    Serial.println(F("Console: autocal requested"));
  });

  buildTopics();
  Serial.println(F("zConsole ready. Type 'help'."));
}

void loop() {
  con.tick(Serial);

  // перестроить топики при изменении префикса
  static String lastPrefix = g_mqttPrefix;
  if (lastPrefix != g_mqttPrefix) {
    lastPrefix = g_mqttPrefix;
    buildTopics();
    Serial.println(F("MQTT topics rebuilt"));
  }

  // переподключиться при смене сервера/порта
  static String lastServer = g_mqttServer;
  static int    lastPort   = g_mqttPort;
  if (lastServer != g_mqttServer || lastPort != g_mqttPort) {
    lastServer = g_mqttServer;
    lastPort   = g_mqttPort;
    g_mqtt.disconnect();
    g_nextMqttTry = 0;
    Serial.println(F("MQTT server/port changed, reconnecting"));
  }

  uint32_t now = millis();

  if (WiFi.status() != WL_CONNECTED) ensureWifi(now);
  else if (!g_mqtt.connected())      ensureMqtt(now);
  else                               g_mqtt.loop();

  static uint32_t nextPoll = 0;
  if (!g_client || !g_client->isConnected() || !g_rx) {
    if (!bleConnect()) delay(5000);
    nextPoll = millis() + POLL_MS;
  } else if (g_lastNotify && (now - g_lastNotify) > STALE_MS) {
    bleDrop();
  } else if (now >= nextPoll) {
    nextPoll = now + POLL_MS;
    bleSendByte(0xAB);

  // --- autocal (patch.py): по флагу шлём 0xAD ---
  if (g_autocalRequest) {
    g_autocalRequest = false;
    if (g_client && g_client->isConnected() && g_tx) {
      Serial.println(F("BLE: sending autocal 0xAD"));
      bleSendByte(0xAD);
      if (g_mqtt.connected()) {
        g_mqtt.publish(TOPIC_AUTOCAL_STATUS, "sent", true);
      }
    } else {
      Serial.println(F("BLE: autocal skipped (not connected)"));
      if (g_mqtt.connected()) {
        g_mqtt.publish(TOPIC_AUTOCAL_STATUS, "error: not connected", true);
      }
    }
  }
  }

  static uint32_t nextPublish = 0;
  if (now >= nextPublish) {
    nextPublish = now + PUBLISH_MS;
    publishReading(now);
  }

  delay(10);
}