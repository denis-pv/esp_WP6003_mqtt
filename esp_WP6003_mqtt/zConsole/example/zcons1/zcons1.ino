#include <WiFi.h>
#include "zConsole.h"

zConsole con;

int    interval  = 1000;
float  threshold = 25.5f;
String ssid      = "MyWiFi";
String pass      = "secret";
String ipStr     = "192.168.1.50";
String maskStr   = "255.255.255.0";
String gwStr     = "192.168.1.1";
String dnsStr    = "8.8.8.8";
bool   ledOn     = false;
int    counter   = 0;          // read-only

void applyNetwork() {
  IPAddress ip, mask, gw, dns;
  if (!ip.fromString(ipStr) || !mask.fromString(maskStr) ||
      !gw.fromString(gwStr) || !dns.fromString(dnsStr)) {
    Serial.println("ERROR: bad IP format");
    return;
  }
  WiFi.config(ip, gw, mask, dns);
  Serial.println("Network config applied");
}

void cmdReboot(const String&) {
  Serial.println("Rebooting...");
  delay(100);
  ESP.restart();
}

void cmdLed(const String& args) {
  if (args == "on")       { ledOn = true;  Serial.println("LED on"); }
  else if (args == "off") { ledOn = false; Serial.println("LED off"); }
  else Serial.println("usage: led on|off");
}

void cmdNet(const String&) { applyNetwork(); }

void setup() {
  Serial.begin(115200);

  con.addInt("ut", &interval, VP_RW, 100, 60000, "update interval ms");
  con.addFloat("thr", &threshold, VP_RW, 0.0f, 100.0f, "temperature threshold");
  con.addString("ssid", &ssid, VP_RW, "WiFi SSID");
  con.addString("pass", &pass, VP_RW, "WiFi password");
  con.addString("ip",   &ipStr,   VP_RW, "static IP");
  con.addString("mask", &maskStr, VP_RW, "subnet mask");
  con.addString("gw",   &gwStr,   VP_RW, "gateway");
  con.addString("dns",  &dnsStr,  VP_RW, "DNS server");
  con.addBool("led", &ledOn, VP_RW, "LED state");
  con.addInt("cnt", &counter, VP_RO, 0, 0, "packet counter");

  con.addCommand("reboot", "restart ESP32", cmdReboot);
  con.addCommand("led",    "led on|off", cmdLed);
  con.addCommand("net",    "apply network config", cmdNet);

  Serial.println("zConsole ready. Type 'help'.");
}

void loop() {
  con.tick(Serial);

  // если поменяли сетевые переменные — применить автоматически
  // (простой способ: применять при каждом изменении через флаг)
}