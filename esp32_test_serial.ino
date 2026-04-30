/* ============================================================
   ARC — ESP32 Test Sketch (Serial Monitor Only)
   
   ทดสอบ Dashboard + Google Sheets โดยไม่ต้องมีเซนเซอร์/มอเตอร์
   ควบคุมทุกอย่างผ่าน Serial Monitor
   สอดคล้องกับ Flowchart ครบทุกขั้นตอน
   
   คำสั่งใน Serial Monitor:
   ─────────────────────────────────────────────────
   a <value>     → ตั้งมุม (0-150)       เช่น: a 75.5
   r             → เพิ่ม rep +1
   t <value>     → ตั้งเป้าหมาย reps     เช่น: t 20
   m <mode>      → ตั้งโหมด              เช่น: m assist
   s             → Start session (fetch config from Sheets)
   x             → Stop session (log complete to Sheets)
   e             → Toggle E-Stop
   l0            → Toggle Limit 0°
   l1            → Toggle Limit 150°
   o             → Toggle Overcurrent
   c             → Fetch config from Google Sheets
   p             → Ping Google Sheets
   d             → แสดงสถานะปัจจุบัน
   h             → แสดงคำสั่งทั้งหมด
   ─────────────────────────────────────────────────
   
   Libraries needed:
   - WiFi.h (built-in)
   - HTTPClient.h (built-in)
   - WebServer.h (built-in)
   - WebSocketsServer (by Links2004)
   - ArduinoJson (by Benoit Blanchon)
   ============================================================ */

#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <ArduinoJson.h>

// ── WiFi Credentials ────────────────────────────────────────
const char* ssid     = "Rung_2.4G";
const char* password = "0819044736";

// ── Google Apps Script URL ──────────────────────────────────
const char* APPS_SCRIPT_URL = "https://script.google.com/macros/s/AKfycbziupOl3q1rjUlYYPRuyBup0OqhQ1KD7WVBL0x1b33PfP7s4GamMeJEHfReyKOXesbC/exec";

// ── Server Instances ────────────────────────────────────────
WebServer httpServer(80);
WebSocketsServer wsServer(81);

// ── State Variables ─────────────────────────────────────────
float   currentAngle    = 0.0;
int     currentReps     = 0;
int     targetReps      = 15;
String  currentMode     = "passive";
float   maxSpeed        = 1000.0;
float   acceleration    = 500.0;
bool    isRunning       = false;
bool    eStopActive     = false;
bool    limit0Active    = false;
bool    limit150Active  = false;
bool    overcurrentActive = false;
String  errorMsg        = "";

// ── Config from Sheets ──────────────────────────────────────
float   safeRangeMin    = 0.0;
float   safeRangeMax    = 150.0;
bool    sheetsReachable = false;

// ── Timing ──────────────────────────────────────────────────
unsigned long lastSendTime = 0;
const unsigned long SEND_INTERVAL_MS = 100;
unsigned long lastLogTime = 0;
const unsigned long LOG_INTERVAL_MS = 5000;
unsigned long sessionStartTime = 0;
float sessionAngleMax = 0;
float sessionAngleMin = 150;

int wsClientCount = 0;

// ════════════════════════════════════════════════════════════
//  SETUP
// ════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("╔══════════════════════════════════════════╗");
  Serial.println("║  ARC ESP32 — Test Mode (Flowchart)      ║");
  Serial.println("║  ไม่มีเซนเซอร์ — ควบคุมผ่าน Serial     ║");
  Serial.println("╚══════════════════════════════════════════╝");

  // ── Step 2: WiFi ────────────────────────────────────────
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[WiFi] Connecting");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    attempts++;
    if (attempts > 40) {
      Serial.println("\n[WiFi] Failed! Restarting...");
      delay(2000);
      ESP.restart();
    }
  }

  Serial.printf("\n[WiFi] Connected! IP: %s\n", WiFi.localIP().toString().c_str());

  // ── Step 3: Check Sheets ────────────────────────────────
  checkSheetsReachable();

  // ── Step 4: Fetch config ────────────────────────────────
  if (sheetsReachable) fetchConfigFromSheets();

  // ── Servers ─────────────────────────────────────────────
  httpServer.on("/", HTTP_GET, []() {
    httpServer.sendHeader("Access-Control-Allow-Origin", "*");
    httpServer.send(200, "text/html",
      "<html><body style='font-family:monospace;background:#1a1a2e;color:#e0e0e0;padding:40px'>"
      "<h1 style='color:#00d2ff'>ARC ESP32 Test Server</h1>"
      "<p>WebSocket: ws://" + WiFi.localIP().toString() + ":81</p>"
      "</body></html>");
  });
  httpServer.on("/data", HTTP_GET, handleGetData);
  httpServer.on("/command", HTTP_POST, handlePostCommand);
  httpServer.on("/data", HTTP_OPTIONS, handleCORS);
  httpServer.on("/command", HTTP_OPTIONS, handleCORS);
  httpServer.begin();

  wsServer.begin();
  wsServer.onEvent(webSocketEvent);

  Serial.println("┌──────────────────────────────────────────┐");
  Serial.printf("│  WS:   ws://%s:81\n", WiFi.localIP().toString().c_str());
  Serial.printf("│  HTTP: http://%s\n", WiFi.localIP().toString().c_str());
  Serial.printf("│  Sheets: %s\n", sheetsReachable ? "✓ Connected" : "✗ Not connected");
  Serial.println("└──────────────────────────────────────────┘");

  printHelp();
}

// ════════════════════════════════════════════════════════════
//  MAIN LOOP
// ════════════════════════════════════════════════════════════
void loop() {
  httpServer.handleClient();
  wsServer.loop();

  if (Serial.available()) {
    String input = Serial.readStringUntil('\n');
    input.trim();
    if (input.length() > 0) processSerialCommand(input);
  }

  unsigned long now = millis();
  if (now - lastSendTime >= SEND_INTERVAL_MS) {
    lastSendTime = now;
    broadcastData();
  }

  // Continuous logging to Sheets during session
  if (isRunning && (now - lastLogTime >= LOG_INTERVAL_MS)) {
    lastLogTime = now;
    logRunningToSheets();
  }
}

// ════════════════════════════════════════════════════════════
//  GOOGLE SHEETS COMMUNICATION
// ════════════════════════════════════════════════════════════
void checkSheetsReachable() {
  if (strlen(APPS_SCRIPT_URL) < 10) {
    Serial.println("[Sheets] No URL configured.");
    sheetsReachable = false;
    return;
  }
  Serial.println("[Sheets] Checking...");
  for (int i = 1; i <= 3; i++) {
    HTTPClient http;
    http.begin(String(APPS_SCRIPT_URL) + "?action=ping");
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(10000);
    int code = http.GET();
    http.end();
    if (code == 200) {
      Serial.println("[Sheets] ✓ Reachable!");
      sheetsReachable = true;
      return;
    }
    Serial.printf("[Sheets] Attempt %d failed (%d)\n", i, code);
    delay(2000);
  }
  Serial.println("[Sheets] ✗ Not reachable.");
  sheetsReachable = false;
}

void fetchConfigFromSheets() {
  Serial.println("[Sheets] Fetching config...");
  HTTPClient http;
  http.begin(String(APPS_SCRIPT_URL) + "?action=getConfig");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(10000);
  int code = http.GET();
  if (code == 200) {
    String body = http.getString();
    DynamicJsonDocument doc(1024);
    if (!deserializeJson(doc, body) && doc["success"]) {
      JsonObject cfg = doc["data"];
      maxSpeed     = cfg["max_speed"]      | 1000.0f;
      acceleration = cfg["acceleration"]   | 500.0f;
      targetReps   = cfg["target_reps"]    | 15;
      currentMode  = (const char*)(cfg["mode"] | "passive");
      safeRangeMin = cfg["safe_range_min"] | 0.0f;
      safeRangeMax = cfg["safe_range_max"] | 150.0f;
      Serial.printf("[Sheets] ✓ Speed:%.0f Accel:%.0f Target:%d Mode:%s Range:%.0f-%.0f\n",
        maxSpeed, acceleration, targetReps, currentMode.c_str(), safeRangeMin, safeRangeMax);
    } else {
      Serial.println("[Sheets] ✗ Parse error");
    }
  } else {
    Serial.printf("[Sheets] ✗ GET failed: %d\n", code);
  }
  http.end();
}

void logRunningToSheets() {
  if (!sheetsReachable) return;
  HTTPClient http;
  http.begin(APPS_SCRIPT_URL);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(5000);

  StaticJsonDocument<256> doc;
  doc["action"] = "logRunning";
  doc["angle"] = currentAngle;
  doc["status"] = "Running";
  doc["reps"] = currentReps;
  doc["mode"] = currentMode;
  doc["e_stop"] = eStopActive;
  doc["limit_0"] = limit0Active;
  doc["limit_150"] = limit150Active;
  doc["overcurrent"] = overcurrentActive;

  String payload;
  serializeJson(doc, payload);
  int code = http.POST(payload);
  http.end();
  Serial.printf("[Sheets] Log: θ=%.1f° reps=%d (%d)\n", currentAngle, currentReps, code);
}

void logSessionCompleteToSheets() {
  if (!sheetsReachable) return;
  unsigned long dur = (millis() - sessionStartTime) / 1000;
  HTTPClient http;
  http.begin(APPS_SCRIPT_URL);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(5000);

  StaticJsonDocument<256> doc;
  doc["action"] = "logSessionComplete";
  doc["reps_done"] = currentReps;
  doc["reps_target"] = targetReps;
  doc["mode"] = currentMode;
  doc["angle_max"] = sessionAngleMax;
  doc["angle_min"] = sessionAngleMin;
  doc["duration_sec"] = dur;

  String payload;
  serializeJson(doc, payload);
  http.POST(payload);
  http.end();
  Serial.printf("[Sheets] Session complete logged (%lus)\n", dur);
}

// ════════════════════════════════════════════════════════════
//  SERIAL COMMAND PROCESSING
// ════════════════════════════════════════════════════════════
void processSerialCommand(String input) {
  char cmd = input.charAt(0);
  String arg = "";
  if (input.length() > 2) {
    arg = input.substring(2);
    arg.trim();
  }

  switch (cmd) {
    case 'a': case 'A': {
      if (arg.length() > 0) {
        currentAngle = constrain(arg.toFloat(), 0.0, 150.0);
        if (isRunning) {
          if (currentAngle > sessionAngleMax) sessionAngleMax = currentAngle;
          if (currentAngle < sessionAngleMin) sessionAngleMin = currentAngle;
        }
        Serial.printf("[Angle] → %.1f°\n", currentAngle);
        // Safety check
        if (isRunning && (currentAngle < safeRangeMin || currentAngle > safeRangeMax)) {
          Serial.printf("[Safety] ⚠ Out of range [%.0f°, %.0f°]\n", safeRangeMin, safeRangeMax);
        }
      } else {
        Serial.println("[Error] เช่น: a 75.5");
      }
      break;
    }
    case 'r': case 'R': {
      if (arg.length() > 0) {
        currentReps = constrain(arg.toInt(), 0, 999);
      } else {
        currentReps++;
      }
      Serial.printf("[Reps] %d/%d%s\n", currentReps, targetReps,
        currentReps >= targetReps ? " ★ TARGET!" : "");
      break;
    }
    case 't': case 'T': {
      if (arg.length() > 0) {
        targetReps = constrain(arg.toInt(), 1, 100);
        Serial.printf("[Target] → %d\n", targetReps);
      }
      break;
    }
    case 'm': case 'M': {
      if (arg == "passive" || arg == "assist" || arg == "resist") {
        currentMode = arg;
        Serial.printf("[Mode] → %s\n", currentMode.c_str());
      } else {
        Serial.println("[Error] passive / assist / resist");
      }
      break;
    }
    case 's': case 'S': {
      if (eStopActive) {
        Serial.println("[Error] E-Stop active!");
        break;
      }
      // Fetch config from Sheets before starting (Flowchart step 4→9)
      if (sheetsReachable) fetchConfigFromSheets();
      isRunning = true;
      currentReps = 0;
      errorMsg = "";
      sessionStartTime = millis();
      sessionAngleMax = 0;
      sessionAngleMin = 150;
      Serial.printf("[Session] ▶ Start — Target:%d Mode:%s\n", targetReps, currentMode.c_str());
      break;
    }
    case 'x': case 'X': {
      isRunning = false;
      // Log session complete to Sheets (Flowchart step 8)
      logSessionCompleteToSheets();
      Serial.printf("[Session] ■ Stop — Done:%d/%d\n", currentReps, targetReps);
      break;
    }
    case 'e': case 'E': {
      eStopActive = !eStopActive;
      if (eStopActive) {
        isRunning = false;
        errorMsg = "Emergency Stop Activated";
        Serial.println("[E-Stop] 🚨 ON");
      } else {
        errorMsg = "";
        Serial.println("[E-Stop] ✓ OFF");
      }
      break;
    }
    case 'l': case 'L': {
      if (input.length() >= 2) {
        char w = input.charAt(1);
        if (w == '0') { limit0Active = !limit0Active; Serial.printf("[Limit] 0° → %s\n", limit0Active ? "ON" : "OFF"); }
        else if (w == '1') { limit150Active = !limit150Active; Serial.printf("[Limit] 150° → %s\n", limit150Active ? "ON" : "OFF"); }
      }
      break;
    }
    case 'o': case 'O': {
      overcurrentActive = !overcurrentActive;
      if (overcurrentActive) {
        errorMsg = "Overcurrent Detected";
        Serial.println("[OC] ⚡ Overcurrent ON");
      } else {
        if (errorMsg == "Overcurrent Detected") errorMsg = "";
        Serial.println("[OC] ✓ Overcurrent OFF");
      }
      break;
    }
    case 'c': case 'C': {
      fetchConfigFromSheets();
      break;
    }
    case 'p': case 'P': {
      checkSheetsReachable();
      break;
    }
    case 'd': case 'D': { printStatus(); break; }
    case 'h': case 'H': { printHelp(); break; }
    case '?': {
      Serial.printf("θ:%.1f° Reps:%d/%d Mode:%s Run:%s E:%s OC:%s Sheets:%s Clients:%d\n",
        currentAngle, currentReps, targetReps, currentMode.c_str(),
        isRunning?"Y":"N", eStopActive?"Y":"N", overcurrentActive?"Y":"N",
        sheetsReachable?"Y":"N", wsClientCount);
      break;
    }
    default:
      Serial.printf("[Error] Unknown '%c' — type h for help\n", cmd);
      break;
  }
}

// ════════════════════════════════════════════════════════════
//  PRINT HELPERS
// ════════════════════════════════════════════════════════════
void printHelp() {
  Serial.println("┌──────────────────────────────────────────┐");
  Serial.println("│        Serial Commands (Flowchart)       │");
  Serial.println("├──────────────────────────────────────────┤");
  Serial.println("│  a <val>   Set angle         a 75.5      │");
  Serial.println("│  r         Add rep +1                    │");
  Serial.println("│  t <val>   Set target        t 20        │");
  Serial.println("│  m <mode>  Set mode          m assist    │");
  Serial.println("│  s         Start session (fetch config)  │");
  Serial.println("│  x         Stop session (log complete)   │");
  Serial.println("│  e         Toggle E-Stop                 │");
  Serial.println("│  l0 / l1   Toggle Limit switches         │");
  Serial.println("│  o         Toggle Overcurrent            │");
  Serial.println("│  c         Fetch config from Sheets      │");
  Serial.println("│  p         Ping Sheets                   │");
  Serial.println("│  d         Show status       ?  Quick    │");
  Serial.println("└──────────────────────────────────────────┘");
}

void printStatus() {
  Serial.println();
  Serial.println("┌─── Status ────────────────────────────────┐");
  Serial.printf("│  Angle:      %.1f° (safe: %.0f°-%.0f°)\n", currentAngle, safeRangeMin, safeRangeMax);
  Serial.printf("│  Reps:       %d / %d\n", currentReps, targetReps);
  Serial.printf("│  Mode:       %s\n", currentMode.c_str());
  Serial.printf("│  Speed:      %.0f  Accel: %.0f\n", maxSpeed, acceleration);
  Serial.printf("│  Running:    %s\n", isRunning ? "▶ Yes" : "■ No");
  Serial.printf("│  E-Stop:     %s\n", eStopActive ? "🚨 ON" : "✓ Off");
  Serial.printf("│  Limit 0°:   %s\n", limit0Active ? "ON" : "Off");
  Serial.printf("│  Limit 150°: %s\n", limit150Active ? "ON" : "Off");
  Serial.printf("│  Overcurrent:%s\n", overcurrentActive ? "⚡ ON" : "✓ Off");
  Serial.printf("│  Sheets:     %s\n", sheetsReachable ? "✓ Connected" : "✗ Not connected");
  Serial.printf("│  WS Clients: %d\n", wsClientCount);
  Serial.println("└────────────────────────────────────────────┘");
}

// ════════════════════════════════════════════════════════════
//  DATA BROADCASTING
// ════════════════════════════════════════════════════════════
String buildJsonPayload() {
  StaticJsonDocument<512> doc;
  doc["angle"]       = currentAngle;
  doc["reps"]        = currentReps;
  doc["target_reps"] = targetReps;
  doc["mode"]        = currentMode;
  doc["speed"]       = maxSpeed;
  doc["accel"]       = acceleration;
  doc["limit_0"]     = limit0Active;
  doc["limit_150"]   = limit150Active;
  doc["e_stop"]      = eStopActive;
  doc["overcurrent"] = overcurrentActive;
  doc["running"]     = isRunning;
  doc["error"]       = errorMsg.length() > 0 ? errorMsg : (const char*)nullptr;

  String payload;
  serializeJson(doc, payload);
  return payload;
}

void broadcastData() {
  if (wsClientCount == 0) return;
  String payload = buildJsonPayload();
  wsServer.broadcastTXT(payload);
}

// ════════════════════════════════════════════════════════════
//  HTTP & WEBSOCKET HANDLERS
// ════════════════════════════════════════════════════════════
void handleCORS() {
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
  httpServer.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  httpServer.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  httpServer.send(204);
}

void handleGetData() {
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
  httpServer.send(200, "application/json", buildJsonPayload());
}

void handlePostCommand() {
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
  if (!httpServer.hasArg("plain")) {
    httpServer.send(400, "application/json", "{\"error\":\"No body\"}");
    return;
  }
  processDashboardCommand(httpServer.arg("plain"));
  httpServer.send(200, "application/json", "{\"status\":\"ok\"}");
}

void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      wsClientCount++;
      Serial.printf("[WS] Client #%u connected (%d total)\n", num, wsClientCount);
      String outPayload = buildJsonPayload();
      wsServer.sendTXT(num, outPayload);
      break;
    }
    case WStype_DISCONNECTED:
      wsClientCount = max(0, wsClientCount - 1);
      Serial.printf("[WS] Client #%u disconnected (%d total)\n", num, wsClientCount);
      break;
    case WStype_TEXT:
      Serial.printf("[WS] #%u: %s\n", num, payload);
      processDashboardCommand(String((char*)payload));
      break;
  }
}

// ════════════════════════════════════════════════════════════
//  DASHBOARD COMMAND PROCESSING
// ════════════════════════════════════════════════════════════
void processDashboardCommand(String jsonStr) {
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, jsonStr)) return;

  const char* cmd = doc["cmd"];
  if (!cmd) return;

  if (strcmp(cmd, "start") == 0) {
    if (doc.containsKey("value")) targetReps = constrain(doc["value"].as<int>(), 1, 100);
    if (!eStopActive) {
      if (sheetsReachable) fetchConfigFromSheets();
      isRunning = true;
      currentReps = 0;
      errorMsg = "";
      sessionStartTime = millis();
      sessionAngleMax = 0;
      sessionAngleMin = 150;
      Serial.printf("[Dashboard] ▶ Start (target:%d)\n", targetReps);
    }
  }
  else if (strcmp(cmd, "stop") == 0) {
    isRunning = false;
    logSessionCompleteToSheets();
    Serial.printf("[Dashboard] ■ Stop (%d/%d)\n", currentReps, targetReps);
  }
  else if (strcmp(cmd, "reset") == 0) {
    isRunning = false;
    currentReps = 0;
    errorMsg = "";
  }
  else if (strcmp(cmd, "set_target") == 0 && doc.containsKey("value")) {
    targetReps = constrain(doc["value"].as<int>(), 1, 100);
  }
  else if (strcmp(cmd, "set_mode") == 0 && doc.containsKey("value")) {
    currentMode = doc["value"].as<String>();
  }
  else if (strcmp(cmd, "set_speed") == 0 && doc.containsKey("value")) {
    maxSpeed = constrain(doc["value"].as<float>(), 100.0, 5000.0);
  }
  else if (strcmp(cmd, "set_accel") == 0 && doc.containsKey("value")) {
    acceleration = constrain(doc["value"].as<float>(), 100.0, 3000.0);
  }
  else if (strcmp(cmd, "e_stop") == 0) {
    eStopActive = true;
    isRunning = false;
    errorMsg = "Emergency Stop (Remote)";
    Serial.println("[Dashboard] 🚨 E-Stop!");
  }
}
