# 📖 ESP32 API Documentation for ARC Dashboard
เอกสารนี้จัดทำขึ้นสำหรับผู้พัฒนาเฟิร์มแวร์ ESP32 เพื่อให้สามารถเชื่อมต่อและรับส่งข้อมูลกับ Web Dashboard ของเครื่องกายภาพบำบัด ARC ได้อย่างสมบูรณ์

---

## ⚙️ 1. ภาพรวมการทำงาน (System Overview)
บอร์ด ESP32 จะต้องทำหน้าที่เป็น **WebSocket Server** (แนะนำพอร์ต 81) และมี **HTTP Server** (พอร์ต 80) เป็นตัวสำรอง
1. **เมื่อไม่มีการทำงาน:** ส่งข้อมูลสถานะปัจจุบัน (มุม, สถานะเซนเซอร์) ไปยังหน้าเว็บทุกๆ 50-100ms
2. **เมื่อเริ่มเซสชัน:** รับคำสั่งเริ่มการทำงานจากเว็บ, บันทึกการนับจำนวนครั้ง (Reps), ควบคุมมอเตอร์ และส่งข้อมูลอัปเดตแบบ Real-time กลับไปที่เว็บ
3. **ระบบความปลอดภัย:** หากเกิด E-Stop, ลิมิตสวิตช์ถูกชน, หรือ Overcurrent บอร์ดต้องหยุดมอเตอร์ทันที และส่งสถานะแจ้งเว็บ

---

## 🌐 2. การตั้งค่าเส้นทางเชื่อมต่อ (Endpoints & URLs)
บอร์ด ESP32 จะต้องเปิดพอร์ตให้บริการเพื่อให้ Web Dashboard สามารถตั้งค่าเชื่อมต่อเข้ามาได้ โดยอ้างอิงจาก IP ของบอร์ด ESP32 (ตัวอย่าง IP: `192.168.1.100`) หน้าเว็บจะมีช่องให้กรอกค่าดังนี้:

### 2.1 ESP32 WebSocket URL (การเชื่อมต่อหลัก)
**รูปแบบ:** `ws://<ESP_IP>:81/ws` 
*(เช่น `ws://192.168.1.100:81/ws` — สำหรับการเชื่อมต่อ real-time)*
* ใช้รับส่งข้อมูลสถานะและคำสั่งแบบรวดเร็ว (Low Latency) แบบ 2 ทางตลอดเวลา

### 2.2 ESP32 HTTP URL (การเชื่อมต่อสำรอง)
**รูปแบบ:** `http://<ESP_IP>:80` 
*(เช่น `http://192.168.1.100:80` — fallback เมื่อ WebSocket ไม่สามารถใช้ได้)*
* ต้องรองรับการร้องขอผ่าน HTTP:
  * **`GET /data`** : ส่ง JSON Payload ข้อมูลสถานะกลับไปให้เว็บ 
  * **`POST /command`** : รับ JSON คำสั่งจากเว็บ

---

## 📡 3. การส่งข้อมูลจาก ESP32 ไปยังหน้าเว็บ (Data Payload)
ESP32 ต้องส่งข้อความแบบ JSON ไปยัง Web Clients ที่เชื่อมต่ออยู่ผ่าน WebSocket (หรือตอบกลับทาง HTTP GET `/data`) อย่างต่อเนื่อง (ประมาณ 10-20 Hz)

**ตัวอย่าง JSON Payload ที่ต้องส่งออก:**
```json
{
  "angle": 45.5,
  "reps": 5,
  "target_reps": 15,
  "mode": "passive",
  "speed": 1000,
  "accel": 500,
  "limit_0": false,
  "limit_150": false,
  "e_stop": false,
  "overcurrent": false,
  "running": true,
  "error": null
}
```

### คำอธิบายตัวแปร (Fields)
| Key | Type | Description |
|---|---|---|
| `angle` | Float | ค่ามุมปัจจุบันที่อ่านได้จากเซนเซอร์ (0.0 ถึง 150.0 องศา) |
| `reps` | Integer | จำนวนครั้งที่ทำสำเร็จแล้ว (บอร์ด ESP32 ควรเป็นคนนับเองเพื่อความแม่นยำ) |
| `target_reps` | Integer | เป้าหมายจำนวนครั้งที่ต้องทำ (ตั้งค่าผ่านเว็บ) |
| `mode` | String | โหมดปัจจุบัน ได้แก่ `"passive"`, `"active"`, `"resist"` |
| `speed` | Float | ความเร็วมอเตอร์ปัจจุบัน (Steps/s) |
| `accel` | Float | ความเร่งมอเตอร์ปัจจุบัน (Steps/s²) |
| `limit_0` | Boolean | `true` ถ้าลิมิตสวิตช์ฝั่ง 0 องศาถูกชน |
| `limit_150`| Boolean | `true` ถ้าลิมิตสวิตช์ฝั่ง 150 องศาถูกชน |
| `e_stop` | Boolean | `true` ถ้าปุ่มฉุกเฉินถูกกด (ทั้งจากเว็บหรือฮาร์ดแวร์) |
| `overcurrent`| Boolean| `true` ถ้ากระแสมอเตอร์เกินกำหนด (Overcurrent) |
| `running` | Boolean | `true` ถ้าเครื่องกำลังทำงานอยู่, `false` ถ้าหยุด/รอคำสั่ง |
| `error` | String/Null | ใส่ข้อความ Error ถ้ามีปัญหา เช่น `"Sensor Error"`, ถ้าปกติให้ส่ง `null` |

---

## 📥 4. การรับคำสั่งจาก Web Dashboard (Commands)
หน้าเว็บจะส่งคำสั่งไปยัง ESP32 ผ่าน WebSocket (เป็น JSON String) หรือผ่าน HTTP POST ไปที่ endpoint `/command`

**รูปแบบคำสั่งที่เว็บส่งมา:**
```json
{
  "cmd": "ชื่อคำสั่ง",
  "value": "ค่าที่ส่งมาด้วย (อาจเป็นตัวเลข, ข้อความ หรือ null)"
}
```

### รายการคำสั่ง (Command List) ที่ต้องรองรับ
| `cmd` | `value` (ตัวอย่าง) | สิ่งที่ ESP32 ต้องทำ |
|---|---|---|
| `"start"` | `15` (targetReps)| เริ่มการทำงาน, รีเซ็ต `reps` เป็น 0, เซ็ตเป้าหมายเป็น 15, ตั้งสถานะ `running = true` |
| `"stop"` | `null` | หยุดการทำงานของมอเตอร์อย่างนุ่มนวล, ตั้งสถานะ `running = false` |
| `"reset"` | `null` | รีเซ็ตค่า `reps` เป็น 0, นำมอเตอร์กลับสู่ตำแหน่ง 0 องศา (Homing) |
| `"set_target"` | `20` | อัปเดตค่า `target_reps` โดยไม่ต้องเริ่มเซสชันใหม่ |
| `"set_mode"` | `"active"` | เปลี่ยนโหมดการทำงาน (`"passive"`, `"active"`, `"resist"`) |
| `"set_speed"` | `1200` | อัปเดตค่าความเร็วมอเตอร์ (Max Speed) |
| `"set_accel"` | `500` | อัปเดตค่าความเร่งมอเตอร์ (Acceleration) |
| `"e_stop"` | `null` | ล็อกการทำงานทันที ตัดไฟมอเตอร์, ตั้งสถานะ `e_stop = true` |

---

## 💻 5. โครงสร้างโค้ด ESP32 เบื้องต้น (Arduino IDE / C++)

แนะนำให้ใช้ไลบรารี `ArduinoJson` สำหรับจัดการ JSON และ `WebSocketsServer` สำหรับสื่อสารแบบ Real-time

```cpp
#include <WiFi.h>
#include <ArduinoJson.h>
#include <WebSocketsServer.h>

WebSocketsServer webSocket = WebSocketsServer(81);

// ฟังก์ชันสร้างและส่งข้อมูล JSON ไปให้หน้าเว็บ
void sendDataToWeb() {
  StaticJsonDocument<256> doc;
  doc["angle"] = currentAngle;
  doc["reps"] = currentReps;
  doc["target_reps"] = targetReps;
  doc["mode"] = currentMode;
  doc["speed"] = maxSpeed;
  doc["accel"] = acceleration;
  doc["limit_0"] = limit0Active;
  doc["limit_150"] = limit150Active;
  doc["e_stop"] = eStopActive;
  doc["overcurrent"] = overcurrentActive;
  doc["running"] = isRunning;
  doc["error"] = nullptr; // หรือข้อความ error

  String payload;
  serializeJson(doc, payload);
  webSocket.broadcastTXT(payload);
}

// ฟังก์ชันรับคำสั่งจาก Web Dashboard
void webSocketEvent(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
  if (type == WStype_TEXT) {
    StaticJsonDocument<256> doc;
    DeserializationError error = deserializeJson(doc, payload);
    
    if (!error) {
      String cmd = doc["cmd"];
      
      if (cmd == "start") {
        targetReps = doc["value"];
        currentReps = 0;
        isRunning = true;
        // ... [เขียนโค้ดสั่งมอเตอร์เริ่มทำงานที่นี่] ...
      } 
      else if (cmd == "stop") {
        isRunning = false;
        // ... [เขียนโค้ดหยุดมอเตอร์ที่นี่] ...
      }
      else if (cmd == "e_stop") {
        eStopActive = true;
        isRunning = false;
        // ... [เขียนโค้ดสั่งตัดไฟมอเตอร์/ล็อกระบบทันที] ...
      }
      else if (cmd == "set_mode") {
        currentMode = doc["value"].as<String>();
      }
      else if (cmd == "set_speed") {
        maxSpeed = doc["value"];
      }
      // ... จัดการกับ cmd อื่นๆ ตามตารางด้านบน ...
    }
  }
}

void setup() {
  Serial.begin(115200);
  
  // เชื่อมต่อ WiFi
  WiFi.begin("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD");
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  
  // --- ปริ้นต์ URL สำหรับนำไปคัดลอกใส่หน้า Settings ของเว็บ ---
  String ip = WiFi.localIP().toString();
  Serial.println("\n=========================================");
  Serial.println("🎯 นำข้อความด้านล่างไปใช้งานในหน้าตั้งค่า (Settings):");
  Serial.println("");
  Serial.println("ESP32 WebSocket URL");
  Serial.println("ws://" + ip + ":81/ws");
  Serial.println("เช่น ws://" + ip + ":81/ws — สำหรับการเชื่อมต่อ real-time");
  Serial.println("");
  Serial.println("ESP32 HTTP URL");
  Serial.println("http://" + ip + ":80");
  Serial.println("เช่น http://" + ip + ":80 — fallback เมื่อ WebSocket ไม่สามารถใช้ได้");
  Serial.println("=========================================\n");
  
  // เริ่มต้น WebSocket Server
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
}

void loop() {
  webSocket.loop();
  
  // อัปเดตข้อมูลขึ้นเว็บทุกๆ 100ms
  static unsigned long lastSend = 0;
  if (millis() - lastSend > 100) {
    lastSend = millis();
    sendDataToWeb();
  }
}
```
