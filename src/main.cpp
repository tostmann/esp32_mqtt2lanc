#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <esp_task_wdt.h> // Watchdog Library

#include "secrets.h"
#include "USB.h"
#include "USBCDC.h"
USBCDC USBSerial; 

// --- KONFIGURATION ---
const char* MQTT_DISCOVERY_PREFIX = "homeassistant";
const char* MQTT_TOPIC_CMD        = "camera/lanc/cmd";
const char* MQTT_TOPIC_SET_SPEED  = "camera/lanc/set_speed";
const char* MQTT_TOPIC_STATE      = "camera/lanc/state";

#define PIN_TX 17
#define PIN_RX 18
#define LED_PIN 2

// Watchdog Timeout in Sekunden (sollte länger sein als WiFi Connect Timeout)
#define WDT_TIMEOUT 15 

const int BIT_DURATION = 102; 

WiFiClient espClient;
PubSubClient client(espClient);

// Globals
String deviceId;
String topicCmd;
String topicSetSpeed;
String topicAvailability;
String discoveryPrefix = "homeassistant";

bool continuousActive = false;
byte contCmd1 = 0;
byte contCmd2 = 0;
int currentZoomDir = 0; 
int currentSpeed = 2; 

// --- LOGGING MACRO (Safe for Powerbanks) ---
// Schreibt nur auf Serial, wenn USB verbunden ist (DTR active)
template <typename... Args>
void LOG(const char *format, Args... args) {
    if (USBSerial) {
        USBSerial.printf(format, args...);
    }
}
void LOG(const char *msg) {
    if (USBSerial) {
        USBSerial.print(msg);
    }
}

// --- HELPER: DEVICE ID ---
String getDeviceId() {
    uint64_t mac = ESP.getEfuseMac();
    char buf[13];
    snprintf(buf, 13, "%04X%08X", (uint16_t)(mac >> 32), (uint32_t)mac);
    return String(buf);
}

// --- LOW LEVEL LANC SEND ---
void sendLancCommand(byte cmd1, byte cmd2, int repeats) {
    // WDT füttern, falls wir hier lange loops haben
    esp_task_wdt_reset();

    if (repeats > 1) LOG("LANC TX: %02X %02X (x%d)\r\n", cmd1, cmd2, repeats);
    
    for (int r = 0; r < repeats; r++) {
        unsigned long startWait = millis();
        while (pulseIn(PIN_RX, HIGH, 20000) < 5000) {
             if (millis() - startWait > 100) return; 
             yield();
        }
        delayMicroseconds(BIT_DURATION); 

        // Byte 0
        for (int i = 0; i < 8; i++) {
            digitalWrite(PIN_TX, (cmd1 & (1 << i)) ? HIGH : LOW);
            delayMicroseconds(BIT_DURATION);
        }
        digitalWrite(PIN_TX, LOW); 
        delayMicroseconds(10); 

        // Byte 1 Wait
        unsigned long waitStart = micros();
        while (digitalRead(PIN_RX) == HIGH) {
            if (micros() - waitStart > 5000) break;
        }
        delayMicroseconds(BIT_DURATION); 

        // Byte 1
        for (int i = 0; i < 8; i++) {
            digitalWrite(PIN_TX, (cmd2 & (1 << i)) ? HIGH : LOW);
            delayMicroseconds(BIT_DURATION);
        }
        digitalWrite(PIN_TX, LOW);
    }
}

// --- STATUS READER (Dummy) ---
void readLancStatus() {
    unsigned long duration = pulseIn(PIN_RX, HIGH, 15000);
    if (duration < 5000) return;

    for (int b = 0; b < 8; b++) {
        if (b > 0) {
            unsigned long w = micros();
            while(digitalRead(PIN_RX) == HIGH) { if (micros()-w > 5000) return; }
        }
        delayMicroseconds(BIT_DURATION + (BIT_DURATION/2));
        delayMicroseconds(BIT_DURATION * 8); 
    }
}

// --- MQTT & LOGIC ---

void publishDiscovery() {
  LOG("Sending HASS Discovery (Robust Mode)...\r\n");
  char topic[512], payload[1024];
  
  String uidPrefix = "lanc_" + deviceId;
  String devName = "LANC Controller " + deviceId;

  String deviceJson = "\"device\":{\"identifiers\":[\"" + uidPrefix + "\"],\"name\":\"" + devName + "\",\"manufacturer\":\"busware.de\",\"model\":\"ESP32 LANC Interface\",\"sw_version\":\"1.2.0\"}";
  String availabilityJson = "\"availability_topic\":\"" + topicAvailability + "\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\"";

  auto sendBtn = [&](const char* suffix, const char* name, const char* icon) {
      snprintf(topic, sizeof(topic), "%s/button/%s/%s/config", discoveryPrefix.c_str(), uidPrefix.c_str(), suffix);
      snprintf(payload, sizeof(payload), 
        "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",%s,\"command_topic\":\"%s\",\"payload_press\":\"%s\",\"icon\":\"%s\",%s}", 
        name, uidPrefix.c_str(), suffix, availabilityJson.c_str(), topicCmd.c_str(), suffix, icon, deviceJson.c_str());
      client.publish(topic, payload, true);
  };

  sendBtn("rec", "Record", "mdi:record-rec");
  sendBtn("stop", "Stop/Reset", "mdi:stop-circle-outline");
  sendBtn("zoom_in_fast", "Zoom In (Step)", "mdi:magnify-plus");
  sendBtn("zoom_out_fast", "Zoom Out (Step)", "mdi:magnify-minus");
  sendBtn("zoom_in_cont", "Fahrt: Zoom In", "mdi:camcorder");
  sendBtn("zoom_out_cont", "Fahrt: Zoom Out", "mdi:camcorder-off");
  sendBtn("focus_auto", "Fokus: Auto", "mdi:image-auto-adjust");
  sendBtn("focus_near", "Fokus: Nah (Fine)", "mdi:flower-tulip"); 
  sendBtn("focus_far", "Fokus: Fern (Fine)", "mdi:mountains");    

  snprintf(topic, sizeof(topic), "%s/number/%s/speed/config", discoveryPrefix.c_str(), uidPrefix.c_str());
  snprintf(payload, sizeof(payload), 
      "{\"name\":\"Zoom Speed\",\"unique_id\":\"%s_speed\",%s,\"command_topic\":\"%s\",\"min\":0,\"max\":7,\"step\":1,\"mode\":\"slider\",\"icon\":\"mdi:speedometer\",%s}", 
      uidPrefix.c_str(), availabilityJson.c_str(), topicSetSpeed.c_str(), deviceJson.c_str());
  client.publish(topic, payload, true);
}

void callback(char* topic, byte* payload, unsigned int length) {
  // WDT Reset auch bei eingehenden Nachrichten
  esp_task_wdt_reset();

  char msg[length + 1]; memcpy(msg, payload, length); msg[length] = '\0';
  
  if (strcmp(topic, topicSetSpeed.c_str()) == 0) {
      int val = atoi(msg);
      if (val >= 0 && val <= 7) {
          currentSpeed = val;
          LOG("Speed set to: %d\r\n", currentSpeed);
          
          if (continuousActive) {
               if (currentZoomDir == 1) { 
                   contCmd2 = currentSpeed * 2; 
               } else if (currentZoomDir == -1) { 
                   contCmd2 = 0x10 + (currentSpeed * 2);
               }
          }
      }
      return;
  }

  LOG("MQTT CMD: %s\r\n", msg);

  if (strcmp(msg, "stop") == 0) {
      continuousActive = false;
      currentZoomDir = 0;
      sendLancCommand(0x28, 0x00, 5);
      return;
  }

  if (strcmp(msg, "zoom_in_cont") == 0) {
      continuousActive = true;
      currentZoomDir = 1; 
      contCmd1 = 0x28; contCmd2 = currentSpeed * 2;
      return;
  }
  if (strcmp(msg, "zoom_out_cont") == 0) {
      continuousActive = true;
      currentZoomDir = -1;
      contCmd1 = 0x28; contCmd2 = 0x10 + (currentSpeed * 2);
      return;
  }

  continuousActive = false; 
  currentZoomDir = 0;

  if (strcmp(msg, "rec") == 0)            sendLancCommand(0x18, 0x33, 5); 
  else if (strcmp(msg, "zoom_in_fast") == 0) sendLancCommand(0x28, 0x0E, 25);
  else if (strcmp(msg, "zoom_out_fast") == 0) sendLancCommand(0x28, 0x1E, 25);
  else if (strcmp(msg, "focus_auto") == 0) sendLancCommand(0x28, 0x41, 5);
  else if (strcmp(msg, "focus_near") == 0) sendLancCommand(0x28, 0x47, 2); 
  else if (strcmp(msg, "focus_far") == 0)  sendLancCommand(0x28, 0x45, 2); 
}

void reconnect() {
  if (client.connect(("ESP32LANC-" + deviceId).c_str(), MQTT_USER, MQTT_PASS, topicAvailability.c_str(), 1, true, "offline")) {
      LOG("MQTT Connected with LWT!\r\n");
      client.publish(topicAvailability.c_str(), "online", true);
      client.subscribe(topicCmd.c_str());
      client.subscribe(topicSetSpeed.c_str());
      publishDiscovery();
  }
}

void setup_wifi() {
  delay(100);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  
  unsigned long startAttempt = millis();
  while (WiFi.status() != WL_CONNECTED) { 
      delay(200); 
      if(USBSerial) USBSerial.print("."); 
      
      esp_task_wdt_reset(); 
      
      if (millis() - startAttempt > 20000) {
         if(USBSerial) USBSerial.println("\nWiFi Failed! Rebooting...");
         ESP.restart();
      }
  }
  LOG("\r\nWiFi connected. IP: ");
  if(USBSerial) USBSerial.println(WiFi.localIP());
}

void setup() {
    USB.begin(); 
    USBSerial.begin(); 
    
    // --- WATCHDOG CONFIG (New API for ESP-IDF 5.x / Arduino v3.0+) ---
    esp_task_wdt_config_t wdt_config = {
        .timeout_ms = WDT_TIMEOUT * 1000,
        .idle_core_mask = 1 << 0,    // Core 0 überwachen
        .trigger_panic = true
    };
    esp_task_wdt_init(&wdt_config);
    esp_task_wdt_add(NULL); // Add current thread (Loop)

    pinMode(LED_PIN, OUTPUT);
    
    deviceId = getDeviceId();
    
    String baseTopic = "camera/lanc_" + deviceId;
    topicCmd = baseTopic + "/cmd";
    topicSetSpeed = baseTopic + "/set_speed";
    topicAvailability = baseTopic + "/availability";
    
    pinMode(PIN_RX, INPUT);
    pinMode(PIN_TX, OUTPUT);
    digitalWrite(PIN_TX, LOW); 
    
    setup_wifi();
    client.setServer(MQTT_SERVER, MQTT_PORT);
    client.setCallback(callback);
    
    LOG("LANC Driver Started (Watchdog & Safe-USB).\r\n");
}

void loop() {
    esp_task_wdt_reset();

    if (!client.connected()) {
        reconnect();
        if(!client.connected()) { 
            delay(1000); 
            esp_task_wdt_reset(); 
            return; 
        }
    }
    client.loop();
    
    if (continuousActive) {
        sendLancCommand(contCmd1, contCmd2, 1);
    } else {
        readLancStatus();
    }
}
