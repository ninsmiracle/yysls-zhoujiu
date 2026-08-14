/*
  XIAO ESP32-S3 mechanical bird: dual MG90S wing control and Wi-Fi web UI.

  Servo wiring:
    - XIAO D3 (GPIO 4) -> MG90S #1 signal
    - XIAO D9 (GPIO 8) -> MG90S #2 signal

  First boot (or a failed Wi-Fi reconnect) starts an AP named
  WoodBird-Setup-xxxxxx. Connect a phone to it and open 192.168.4.1 to save
  2.4 GHz Wi-Fi credentials. Credentials are stored only in ESP32 NVS.
*/

#include <Arduino.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "bird_web_pages.h"

const uint8_t SERVO_1_PIN = D3;  // XIAO ESP32-S3 D3 = GPIO 4
const uint8_t SERVO_2_PIN = D9;  // XIAO ESP32-S3 D9 = GPIO 8

const unsigned long BAUD_RATE = 115200;
const unsigned int SERVO_FREQUENCY_HZ = 50;
const unsigned int SERVO_PERIOD_US = 20000;
const uint8_t SERVO_PWM_RESOLUTION_BITS = 14;  // ESP32-S3 LEDC maximum.
const uint32_t SERVO_PWM_MAX_DUTY = (1UL << SERVO_PWM_RESOLUTION_BITS) - 1;

const unsigned int SAFE_MIN_US = 1000;
const unsigned int SAFE_MAX_US = 2000;
const unsigned int CENTER_US = 1500;

unsigned int wingUpUs = 1400;
unsigned int wingDownUs = 1600;
unsigned int moveMs = 360;
unsigned int returnMs = 420;
unsigned int holdMs = 80;

unsigned int currentServo1Us = CENTER_US;
unsigned int currentServo2Us = CENTER_US;
bool servoSignalsEnabled = false;
bool servo2Reversed = true;

const char *const WIFI_NAMESPACE = "woodbird";
const char *const WIFI_SSID_KEY = "ssid";
const char *const WIFI_PASSWORD_KEY = "password";
const char *const MDNS_HOSTNAME = "wood-bird";
const unsigned long WIFI_CONNECT_TIMEOUT_MS = 20000;
const unsigned long PROVISION_AP_GRACE_MS = 120000;
const byte DNS_PORT = 53;

WebServer webServer(80);
DNSServer dnsServer;
Preferences preferences;

enum class NetworkMode { Connecting, Station, Provisioning };
NetworkMode networkMode = NetworkMode::Connecting;
bool webServerStarted = false;
bool provisioningApActive = false;
String provisionApName;
String savedSsid;
String savedPassword;
unsigned long wifiConnectStartedMs = 0;
unsigned long provisionApGraceEndsMs = 0;
volatile uint8_t lastWifiDisconnectReason = 0;

void startProvisioningAccessPoint();
void beginStationConnection(bool retainProvisioningAp = false);
void beginWebServer();
void handleSerialCommand(String command);

const char *wifiDisconnectReasonText(uint8_t reason) {
  switch (reason) {
    case 2: return "authentication expired";
    case 5: return "router association limit reached";
    case 15: return "Wi-Fi password handshake timed out";
    case 200: return "beacon timeout / weak signal";
    case 201: return "Wi-Fi name not found";
    case 202: return "authentication failed (check password)";
    case 203: return "router rejected association";
    case 204: return "Wi-Fi password handshake failed";
    case 205: return "connection failed";
    case 210: return "incompatible router security";
    case 211: return "router authentication threshold";
    case 212: return "router RSSI threshold";
    default: return "router did not provide a specific reason";
  }
}

void recordWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    lastWifiDisconnectReason = info.wifi_sta_disconnected.reason;
  }
}

unsigned int clampPulse(unsigned int pulseWidthUs) {
  return constrain(pulseWidthUs, SAFE_MIN_US, SAFE_MAX_US);
}

unsigned int servo2OutputPulse(unsigned int logicalPulseUs) {
  logicalPulseUs = clampPulse(logicalPulseUs);
  return servo2Reversed ? clampPulse((CENTER_US * 2) - logicalPulseUs) : logicalPulseUs;
}

uint32_t dutyForPulse(unsigned int pulseWidthUs) {
  pulseWidthUs = clampPulse(pulseWidthUs);
  return ((uint32_t)pulseWidthUs * SERVO_PWM_MAX_DUTY + (SERVO_PERIOD_US / 2)) / SERVO_PERIOD_US;
}

void releaseServoPin(uint8_t pin) {
  pinMode(pin, INPUT);
}

bool enableServoSignals() {
  if (servoSignalsEnabled) {
    return true;
  }

  const bool servo1Attached = ledcAttach(SERVO_1_PIN, SERVO_FREQUENCY_HZ, SERVO_PWM_RESOLUTION_BITS);
  const bool servo2Attached = ledcAttach(SERVO_2_PIN, SERVO_FREQUENCY_HZ, SERVO_PWM_RESOLUTION_BITS);
  if (!servo1Attached || !servo2Attached) {
    if (servo1Attached) {
      ledcWrite(SERVO_1_PIN, 0);
      ledcDetach(SERVO_1_PIN);
    }
    if (servo2Attached) {
      ledcWrite(SERVO_2_PIN, 0);
      ledcDetach(SERVO_2_PIN);
    }
    releaseServoPin(SERVO_1_PIN);
    releaseServoPin(SERVO_2_PIN);
    Serial.println("ERROR: could not attach LEDC PWM to both servo pins");
    return false;
  }
  servoSignalsEnabled = true;
  return true;
}

void stopServoSignals() {
  if (servoSignalsEnabled) {
    ledcWrite(SERVO_1_PIN, 0);
    ledcWrite(SERVO_2_PIN, 0);
    ledcDetach(SERVO_1_PIN);
    ledcDetach(SERVO_2_PIN);
    servoSignalsEnabled = false;
  }
  releaseServoPin(SERVO_1_PIN);
  releaseServoPin(SERVO_2_PIN);
}

bool writeServoPulses(unsigned int servo1PulseUs, unsigned int servo2PulseUs) {
  if (!enableServoSignals()) {
    return false;
  }
  currentServo1Us = clampPulse(servo1PulseUs);
  currentServo2Us = clampPulse(servo2PulseUs);
  ledcWrite(SERVO_1_PIN, dutyForPulse(currentServo1Us));
  ledcWrite(SERVO_2_PIN, dutyForPulse(servo2OutputPulse(currentServo2Us)));
  return true;
}

unsigned int interpolatePulse(unsigned int startUs, unsigned int endUs, float eased) {
  return startUs + (int)(((int)endUs - (int)startUs) * eased);
}

bool smoothMoveServos(unsigned int servo1TargetUs, unsigned int servo2TargetUs, unsigned int durationMs) {
  if (!enableServoSignals()) {
    return false;
  }
  const unsigned int frames = max(1U, durationMs / 20);
  const unsigned int servo1StartUs = currentServo1Us;
  const unsigned int servo2StartUs = currentServo2Us;
  for (unsigned int i = 1; i <= frames; i++) {
    const float t = (float)i / (float)frames;
    const float eased = t * t * (3.0 - 2.0 * t);
    if (!writeServoPulses(interpolatePulse(servo1StartUs, servo1TargetUs, eased),
                          interpolatePulse(servo2StartUs, servo2TargetUs, eased))) {
      return false;
    }
    delay(20);
  }
  return writeServoPulses(servo1TargetUs, servo2TargetUs);
}

void holdCurrentPosition(unsigned int durationMs) {
  if (enableServoSignals()) {
    delay(durationMs);
  }
}

unsigned int scaledPulse(unsigned int pulseWidthUs, int scalePercent) {
  scalePercent = constrain(scalePercent, 0, 100);
  return clampPulse(CENTER_US + (((int)pulseWidthUs - (int)CENTER_US) * scalePercent) / 100);
}

bool flapBothServos(int scalePercent) {
  const unsigned int downUs = scaledPulse(wingDownUs, scalePercent);
  const unsigned int upUs = scaledPulse(wingUpUs, scalePercent);
  return smoothMoveServos(downUs, downUs, moveMs) &&
         (holdCurrentPosition(holdMs), true) &&
         smoothMoveServos(upUs, upUs, returnMs) &&
         (holdCurrentPosition(holdMs), true) &&
         smoothMoveServos(CENTER_US, CENTER_US, returnMs);
}

void printStatus() {
  Serial.print("Pins D3/GPIO");
  Serial.print(SERVO_1_PIN);
  Serial.print(" D9/GPIO");
  Serial.println(SERVO_2_PIN);
  Serial.print("PWM=");
  Serial.print(servoSignalsEnabled ? "enabled" : "released");
  Serial.print(" current=");
  Serial.print(currentServo1Us);
  Serial.print(",");
  Serial.print(currentServo2Us);
  Serial.print(" rev2=");
  Serial.println(servo2Reversed ? 1 : 0);
  const wl_status_t wifiStatus = WiFi.status();
  Serial.print("Wi-Fi status=");
  Serial.println((int)wifiStatus);
  if (networkMode == NetworkMode::Station && wifiStatus == WL_CONNECTED) {
    Serial.print("Web control: http://");
    Serial.println(WiFi.localIP());
  } else if (networkMode == NetworkMode::Station) {
    Serial.println("Wi-Fi dropped; reconnecting automatically.");
  } else if (networkMode == NetworkMode::Provisioning) {
    if (provisioningApActive) {
      Serial.print("Wi-Fi setup: connect ");
      Serial.print(provisionApName);
      Serial.println(" then open http://192.168.4.1");
    } else {
      Serial.println("ERROR: Wi-Fi setup AP is not running; restart the S3 and inspect the log.");
    }
  }
  if (lastWifiDisconnectReason != 0) {
    Serial.print("Last Wi-Fi disconnect: ");
    Serial.print(lastWifiDisconnectReason);
    Serial.print(" (");
    Serial.print(wifiDisconnectReasonText(lastWifiDisconnectReason));
    Serial.println(")");
  }
}

bool parseBoundedArgument(const String &name, int minimum, int maximum, int &value) {
  if (!webServer.hasArg(name)) {
    return false;
  }
  const String raw = webServer.arg(name);
  if (raw.length() == 0 || raw.length() > 10) {
    return false;
  }
  char *end = nullptr;
  const long parsed = strtol(raw.c_str(), &end, 10);
  if (*end != '\0' || parsed < minimum || parsed > maximum) {
    return false;
  }
  value = (int)parsed;
  return true;
}

void sendJson(bool ok, const String &message, int statusCode = 200) {
  String body = "{\"ok\":";
  body += ok ? "true" : "false";
  body += ",\"message\":\"";
  body += message;
  body += "\"}";
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(statusCode, "application/json", body);
}

String escapeJson(const String &value) {
  String escaped;
  escaped.reserve(value.length() + 8);
  for (size_t i = 0; i < value.length(); i++) {
    const char character = value[i];
    if (character == '"' || character == '\\') {
      escaped += '\\';
    }
    if (character == '\n') {
      escaped += "\\n";
    } else if (character == '\r') {
      escaped += "\\r";
    } else if (character == '\t') {
      escaped += "\\t";
    } else if ((unsigned char)character >= 0x20) {
      escaped += character;
    }
  }
  return escaped;
}

void handleStatusRequest() {
  const wl_status_t wifiStatus = WiFi.status();
  const bool stationConnected = wifiStatus == WL_CONNECTED;
  String mode = "provisioning";
  if (networkMode == NetworkMode::Station && stationConnected) {
    mode = "station";
  } else if (networkMode == NetworkMode::Connecting || networkMode == NetworkMode::Station) {
    mode = "connecting";
  }
  String body = "{\"ok\":true,\"mode\":\"";
  body += mode;
  body += "\",\"pwm\":\"";
  body += servoSignalsEnabled ? "enabled" : "released";
  body += "\",\"servo1\":";
  body += String(currentServo1Us);
  body += ",\"servo2\":";
  body += String(currentServo2Us);
  body += ",\"rev2\":";
  body += String(servo2Reversed ? 1 : 0);
  body += ",\"wifiStatus\":";
  body += String((int)wifiStatus);
  if (stationConnected) {
    body += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  }
  if (provisioningApActive) {
    body += ",\"ap\":\"" + provisionApName + "\"";
    body += ",\"apIp\":\"" + WiFi.softAPIP().toString() + "\"";
  }
  if (lastWifiDisconnectReason != 0) {
    body += ",\"wifiReason\":";
    body += String(lastWifiDisconnectReason);
    body += ",\"wifiReasonText\":\"";
    body += wifiDisconnectReasonText(lastWifiDisconnectReason);
    body += "\"";
  }
  body += "}";
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(200, "application/json", body);
}

void handleRootRequest() {
  webServer.sendHeader("Cache-Control", "no-store");
  if (networkMode == NetworkMode::Provisioning ||
      (networkMode == NetworkMode::Connecting && provisioningApActive)) {
    webServer.send_P(200, "text/html; charset=utf-8", PROVISION_PAGE);
  } else {
    webServer.send_P(200, "text/html; charset=utf-8", CONTROL_PAGE);
  }
}

void handleNetworkScanRequest() {
  if (networkMode != NetworkMode::Provisioning) {
    sendJson(false, "Wi-Fi scanning is available only during provisioning", 409);
    return;
  }

  const int found = WiFi.scanNetworks();
  if (found < 0) {
    sendJson(false, "Wi-Fi scan failed", 500);
    return;
  }

  String body = "{\"ok\":true,\"networks\":[";
  bool first = true;
  for (int index = 0; index < found; index++) {
    const String ssid = WiFi.SSID(index);
    if (ssid.length() == 0) {
      continue;
    }
    if (!first) {
      body += ",";
    }
    first = false;
    body += "{\"ssid\":\"";
    body += escapeJson(ssid);
    body += "\",\"rssi\":";
    body += String(WiFi.RSSI(index));
    body += "}";
  }
  body += "]}";
  WiFi.scanDelete();
  webServer.sendHeader("Cache-Control", "no-store");
  webServer.send(200, "application/json", body);
}

void handleMotionRequest() {
  const String action = webServer.arg("action");
  if (action == "stop") {
    stopServoSignals();
    sendJson(true, "PWM released");
    return;
  }
  if (action == "center") {
    const bool ok = smoothMoveServos(CENTER_US, CENTER_US, returnMs);
    sendJson(ok, ok ? "Centered" : "PWM setup failed", ok ? 200 : 500);
    return;
  }
  if (action == "flap") {
    int scale = 0;
    if (!parseBoundedArgument("scale", 0, 100, scale)) {
      sendJson(false, "scale must be 0..100", 400);
      return;
    }
    const bool ok = flapBothServos(scale);
    sendJson(ok, ok ? "Flap complete" : "PWM setup failed", ok ? 200 : 500);
    return;
  }
  if (action == "pulse") {
    int servo1 = 0;
    int servo2 = 0;
    if (!parseBoundedArgument("servo1", SAFE_MIN_US, SAFE_MAX_US, servo1) ||
        !parseBoundedArgument("servo2", SAFE_MIN_US, SAFE_MAX_US, servo2)) {
      sendJson(false, "servo pulses must be 1000..2000", 400);
      return;
    }
    const bool ok = writeServoPulses((unsigned int)servo1, (unsigned int)servo2);
    sendJson(ok, ok ? "Position applied" : "PWM setup failed", ok ? 200 : 500);
    return;
  }
  sendJson(false, "unknown action", 400);
}

void handleProvisionRequest() {
  const String ssid = webServer.arg("ssid");
  const String password = webServer.arg("password");
  if (ssid.length() == 0 || ssid.length() > 32 || password.length() > 63) {
    sendJson(false, "invalid Wi-Fi credentials", 400);
    return;
  }
  preferences.putString(WIFI_SSID_KEY, ssid);
  preferences.putString(WIFI_PASSWORD_KEY, password);
  savedSsid = ssid;
  savedPassword = password;
  beginStationConnection(true);
  sendJson(true, "credentials saved; connecting");
}

void handleNotFoundRequest() {
  if (provisioningApActive) {
    webServer.sendHeader("Location", "http://192.168.4.1/", true);
    webServer.send(302, "text/plain", "Redirecting to setup");
  } else {
    sendJson(false, "not found", 404);
  }
}

void beginWebServer() {
  if (webServerStarted) {
    return;
  }
  webServer.on("/", HTTP_GET, handleRootRequest);
  webServer.on("/api/status", HTTP_GET, handleStatusRequest);
  webServer.on("/api/networks", HTTP_GET, handleNetworkScanRequest);
  webServer.on("/api/motion", HTTP_POST, handleMotionRequest);
  webServer.on("/api/provision", HTTP_POST, handleProvisionRequest);
  webServer.on("/generate_204", HTTP_GET, handleRootRequest);       // Android captive portal probe
  webServer.on("/hotspot-detect.html", HTTP_GET, handleRootRequest); // Apple captive portal probe
  webServer.on("/connecttest.txt", HTTP_GET, handleRootRequest);     // Windows captive portal probe
  webServer.onNotFound(handleNotFoundRequest);
  webServer.begin();
  webServerStarted = true;
}

void startProvisioningAccessPoint() {
  dnsServer.stop();
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  provisionApName = "WoodBird-Setup-" + String((uint32_t)(ESP.getEfuseMac() & 0xFFFFFF), HEX);
  bool apStarted = WiFi.softAP(provisionApName.c_str());
  if (!apStarted) {
    Serial.println("Setup AP failed in AP+STA mode; retrying AP-only mode.");
    WiFi.mode(WIFI_AP);
    apStarted = WiFi.softAP(provisionApName.c_str());
  }
  provisioningApActive = apStarted;
  if (provisioningApActive) {
    dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
  }
  provisionApGraceEndsMs = 0;
  networkMode = NetworkMode::Provisioning;
  beginWebServer();
  Serial.println();
  if (provisioningApActive) {
    Serial.print("Wi-Fi setup AP: ");
    Serial.println(provisionApName);
    Serial.print("Open http://");
    Serial.print(WiFi.softAPIP());
    Serial.println(" and enter 2.4 GHz Wi-Fi credentials.");
  } else {
    Serial.println("ERROR: setup AP did not start; Wi-Fi radio will be retried after restart.");
  }
}

void beginStationConnection(bool retainProvisioningAp) {
  if (retainProvisioningAp) {
    WiFi.mode(WIFI_AP_STA);
  } else {
    dnsServer.stop();
    WiFi.softAPdisconnect(true);
    provisioningApActive = false;
    WiFi.mode(WIFI_STA);
  }
  WiFi.setHostname(MDNS_HOSTNAME);
  lastWifiDisconnectReason = 0;
  WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  networkMode = NetworkMode::Connecting;
  wifiConnectStartedMs = millis();
  provisionApGraceEndsMs = 0;
  Serial.println("Connecting to saved Wi-Fi (credentials hidden)...");
}

void startNetwork() {
  WiFi.persistent(false);
  preferences.begin(WIFI_NAMESPACE, false);
  savedSsid = preferences.getString(WIFI_SSID_KEY, "");
  savedPassword = preferences.getString(WIFI_PASSWORD_KEY, "");
  if (savedSsid.length() == 0) {
    startProvisioningAccessPoint();
  } else {
    beginStationConnection();
  }
}

void updateNetwork() {
  if (webServerStarted) {
    webServer.handleClient();
  }
  if (networkMode == NetworkMode::Connecting) {
    if (WiFi.status() == WL_CONNECTED) {
      networkMode = NetworkMode::Station;
      beginWebServer();
      MDNS.begin(MDNS_HOSTNAME);
      if (provisioningApActive) {
        provisionApGraceEndsMs = millis() + PROVISION_AP_GRACE_MS;
      }
      Serial.print("Wi-Fi connected. Open http://");
      Serial.println(WiFi.localIP());
      Serial.println("Use the numeric IP above; mDNS is optional and may be unavailable on some routers.");
    } else if (millis() - wifiConnectStartedMs >= WIFI_CONNECT_TIMEOUT_MS) {
      Serial.print("Saved Wi-Fi unavailable");
      if (lastWifiDisconnectReason != 0) {
        Serial.print("; reason=");
        Serial.print(lastWifiDisconnectReason);
        Serial.print(" (");
        Serial.print(wifiDisconnectReasonText(lastWifiDisconnectReason));
        Serial.print(")");
      }
      Serial.println("; starting setup AP.");
      startProvisioningAccessPoint();
    }
  } else if (networkMode == NetworkMode::Station && WiFi.status() != WL_CONNECTED) {
    Serial.print("Wi-Fi disconnected after connection");
    if (lastWifiDisconnectReason != 0) {
      Serial.print("; reason=");
      Serial.print(lastWifiDisconnectReason);
      Serial.print(" (");
      Serial.print(wifiDisconnectReasonText(lastWifiDisconnectReason));
      Serial.print(")");
    }
    Serial.println("; reconnecting.");
    MDNS.end();
    beginStationConnection(provisioningApActive);
  }
  if (networkMode == NetworkMode::Provisioning || provisioningApActive) {
    dnsServer.processNextRequest();
  }
  if (networkMode == NetworkMode::Station && provisioningApActive &&
      provisionApGraceEndsMs != 0 && millis() >= provisionApGraceEndsMs) {
    dnsServer.stop();
    WiFi.softAPdisconnect(true);
    provisioningApActive = false;
    provisionApGraceEndsMs = 0;
    Serial.println("Provisioning AP closed; web control remains on the home Wi-Fi.");
  }
}

void printHelp() {
  Serial.println();
  Serial.println("XIAO ESP32-S3 dual MG90S + Wi-Fi controller ready.");
  Serial.println("Commands:");
  Serial.println("  test              - one 10% dual-servo flap");
  Serial.println("  f / m             - configured flap at 100% / 50% amplitude");
  Serial.println("  c                 - center both servos");
  Serial.println("  s                 - stop PWM and release both servo pins");
  Serial.println("  pulse <us> [us]   - set D3 and optional D9 logical pulse (1000..2000)");
  Serial.println("  flap <scale> <count> - e.g. flap 25 3");
  Serial.println("  rev2 <0|1>        - reverse D9 electrically; default 1");
  Serial.println("  wifi ap            - start setup AP without deleting saved Wi-Fi");
  Serial.println("  wifi connect       - retry the saved Wi-Fi");
  Serial.println("  wifi reset        - delete saved Wi-Fi and start setup AP");
  Serial.println("  status            - print servo and network status");
  Serial.println();
}

void handleSerialCommand(String command) {
  command.trim();
  if (command.length() == 0) {
    return;
  }
  int firstPulseUs = 0;
  int secondPulseUs = 0;
  int scalePercent = 0;
  int count = 0;
  int nextReverse2 = -1;

  if (command.equalsIgnoreCase("test")) {
    Serial.println("10% dual-servo flap");
    flapBothServos(10);
  } else if (command.equalsIgnoreCase("f")) {
    flapBothServos(100);
  } else if (command.equalsIgnoreCase("m")) {
    flapBothServos(50);
  } else if (command.equalsIgnoreCase("c")) {
    smoothMoveServos(CENTER_US, CENTER_US, returnMs);
  } else if (command.equalsIgnoreCase("s")) {
    stopServoSignals();
    Serial.println("Servo PWM stopped; D3 and D9 are released");
  } else if (command.equalsIgnoreCase("status")) {
    printStatus();
  } else if (command.equalsIgnoreCase("wifi ap")) {
    startProvisioningAccessPoint();
  } else if (command.equalsIgnoreCase("wifi connect")) {
    if (savedSsid.length() == 0) {
      Serial.println("No saved Wi-Fi; start setup AP instead.");
      startProvisioningAccessPoint();
    } else {
      beginStationConnection(provisioningApActive);
    }
  } else if (command.equalsIgnoreCase("wifi reset")) {
    preferences.remove(WIFI_SSID_KEY);
    preferences.remove(WIFI_PASSWORD_KEY);
    startProvisioningAccessPoint();
  } else if (command.equalsIgnoreCase("h") || command == "?") {
    printHelp();
  } else if (sscanf(command.c_str(), "pulse %d %d", &firstPulseUs, &secondPulseUs) == 2) {
    writeServoPulses(firstPulseUs, secondPulseUs);
  } else if (sscanf(command.c_str(), "pulse %d", &firstPulseUs) == 1) {
    writeServoPulses(firstPulseUs, firstPulseUs);
  } else if (sscanf(command.c_str(), "flap %d %d", &scalePercent, &count) >= 1) {
    scalePercent = constrain(scalePercent, 0, 100);
    count = constrain(count, 1, 8);
    for (int i = 0; i < count; i++) {
      if (!flapBothServos(scalePercent)) {
        break;
      }
    }
  } else if (sscanf(command.c_str(), "rev2 %d", &nextReverse2) == 1 && (nextReverse2 == 0 || nextReverse2 == 1)) {
    servo2Reversed = nextReverse2 == 1;
    if (servoSignalsEnabled) {
      writeServoPulses(currentServo1Us, currentServo2Us);
    }
    printStatus();
  } else {
    Serial.print("Unknown command: ");
    Serial.println(command);
    printHelp();
  }
}

void setup() {
  releaseServoPin(SERVO_1_PIN);
  releaseServoPin(SERVO_2_PIN);
  Serial.begin(BAUD_RATE);
  delay(500);
  WiFi.onEvent(recordWiFiEvent, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  printHelp();
  startNetwork();
  printStatus();
}

void loop() {
  static String inputLine = "";
  while (Serial.available() > 0) {
    const char input = Serial.read();
    if (input == '\n' || input == '\r') {
      handleSerialCommand(inputLine);
      inputLine = "";
    } else {
      inputLine += input;
      if (inputLine.length() > 80) {
        Serial.println("Command too long; clearing input");
        inputLine = "";
      }
    }
  }
  updateNetwork();
}
