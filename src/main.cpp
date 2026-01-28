#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

#include "secrets.h"
#include "USB.h"
#include "USBCDC.h"
USBCDC USBSerial; 

// --- GLOBALS ---
String deviceId;
String topicCmd;
String topicSetSpeed;
String discoveryPrefix = "homeassistant";

#define PIN_TX 17
#define PIN_RX 18
#define LED_PIN 2

const int BIT_DURATION = 102; 

WiFiClient espClient;
PubSubClient client(espClient);

// Continuous Command Logic
bool continuousActive = false;
byte contCmd1 = 0;
byte contCmd2 = 0;
int currentZoomDir = 0; 

// Zoom Geschwindigkeit (0-7)
int currentSpeed = 2; 

// --- HELPER: DEVICE ID ---
String getDeviceId() {
    uint64_t mac = ESP.getEfuseMac();
    char buf[13];
    // Formatiert MAC als Hex-String (z.B. A1B2C3D4E5F6)
    snprintf(buf, 13, "%04X%08X", (uint16_t)(mac >> 32), (uint32_t)mac);
    return String(buf);
}

// --- LOW LEVEL LANC SEND ---
void sendLancCommand(byte cmd1, byte cmd2, int repeats) {
    if (repeats > 1) USBSerial.printf("LANC TX: %02X %02X (x%d)\r\n", cmd1, cmd2, repeats);
    
    for (int r = 0; r < repeats; r++) {
        unsigned long startWait = millis();
        // Sync: Warte auf Idle (High) > 5ms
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

        // Warten auf Startbit Byte 1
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
    // Wir lesen den Bus nur passiv mit, um Timing-Probleme durch Puffer-Überlauf zu vermeiden
    // und um zu warten, bis der Bus frei ist. Wir werten NICHTS mehr aus.
    unsigned long duration = pulseIn(PIN_RX, HIGH, 15000);
    if (duration < 5000) return;

    // Frame "schlucken"
    for (int b = 0; b < 8; b++) {
        if (b > 0) {
            unsigned long w = micros();
            while(digitalRead(PIN_RX) == HIGH) { if (micros()-w > 5000) return; }
        }
        delayMicroseconds(BIT_DURATION + (BIT_DURATION/2));
        delayMicroseconds(BIT_DURATION * 8); // Einfach warten statt Bits lesen
    }
}

// --- MQTT & LOGIC ---

void publishDiscovery() {
  USBSerial.println("Sending HASS Discovery (Multi-Device Support)...\r\n");
  char topic[256], payload[1024];
  
  // Unique ID Prefix
  String uidPrefix = "lanc_" + deviceId;
  String devName = "LANC Remote " + deviceId;

  auto sendBtn = [&](const char* suffix, const char* name, const char* icon) {
      // Config Topic: homeassistant/button/lanc_<ID>/<suffix>/config
      snprintf(topic, sizeof(topic), "%s/button/%s/%s/config", discoveryPrefix.c_str(), uidPrefix.c_str(), suffix);
      
      // Payload
      snprintf(payload, sizeof(payload), 
        "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",\"command_topic\":\"%s\",\"payload_press\":\"%s\",\"icon\":\"%s\",\"device\":{\"identifiers\":[\"%s\"],\"name\":\"%s\",\"manufacturer\":\"DIY\"}}", 
        name, uidPrefix.c_str(), suffix, topicCmd.c_str(), suffix, icon, uidPrefix.c_str(), devName.c_str());
      
      client.publish(topic, payload, true);
  };

  sendBtn("rec", "Record", "mdi:record-rec");
  sendBtn("stop", "Stop/Reset", "mdi:stop");
  sendBtn("zoom_in_fast", "Zoom In (Step)", "mdi:magnify-plus");
  sendBtn("zoom_out_fast", "Zoom Out (Step)", "mdi:magnify-minus");
  sendBtn("zoom_in_cont", "Fahrt: Zoom In", "mdi:movie-open-plus");
  sendBtn("zoom_out_cont", "Fahrt: Zoom Out", "mdi:movie-open-minus");
  
  sendBtn("focus_auto", "Fokus: Auto", "mdi:focus-auto");
  sendBtn("focus_near", "Fokus: Nah (Fine)", "mdi:focus-field");
  sendBtn("focus_far", "Fokus: Fern (Fine)", "mdi:focus-field-horizontal");

  // Slider
  snprintf(topic, sizeof(topic), "%s/number/%s/speed/config", discoveryPrefix.c_str(), uidPrefix.c_str());
  snprintf(payload, sizeof(payload), 
      "{\"name\":\"Zoom Speed\",\"unique_id\":\"%s_speed\",\"command_topic\":\"%s\",\"min\":0,\"max\":7,\"step\":1,\"mode\":\"slider\",\"icon\":\"mdi:speedometer\",\"device\":{\"identifiers\":[\"%s\"]}}", 
      uidPrefix.c_str(), topicSetSpeed.c_str(), uidPrefix.c_str());
  client.publish(topic, payload, true);
}

void callback(char* topic, byte* payload, unsigned int length) {
  char msg[length + 1]; memcpy(msg, payload, length); msg[length] = '\0';
  
  // Speed Slider
  if (strcmp(topic, topicSetSpeed.c_str()) == 0) {
      int val = atoi(msg);
      if (val >= 0 && val <= 7) {
          currentSpeed = val;
          USBSerial.printf("Speed set to: %d\r\n", currentSpeed);
          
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

  USBSerial.printf("MQTT CMD: %s\r\n", msg);

  if (strcmp(msg, "stop") == 0) {
      continuousActive = false;
      currentZoomDir = 0;
      sendLancCommand(0x28, 0x00, 5);
      return;
  }

  // Continuous Zoom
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
  if (client.connect(("ESP32LANC-" + deviceId).c_str(), MQTT_USER, MQTT_PASS)) {
      USBSerial.println("MQTT Connected!\r\n");
      client.subscribe(topicCmd.c_str());
      client.subscribe(topicSetSpeed.c_str());
      publishDiscovery();
  }
}

void setup_wifi() {
  delay(100);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) { delay(200); USBSerial.print("."); }
  USBSerial.printf("\r\nWiFi connected. IP: %s\r\n", WiFi.localIP().toString().c_str());
}

void setup() {
    USB.begin(); USBSerial.begin(); delay(2000);
    pinMode(LED_PIN, OUTPUT);
    
    // --- ID & Topics Generieren ---
    deviceId = getDeviceId();
    USBSerial.print("Device ID: "); USBSerial.println(deviceId);
    
    // Topic Aufbau: camera/lanc_<ID>/cmd
    String baseTopic = "camera/lanc_" + deviceId;
    topicCmd = baseTopic + "/cmd";
    topicSetSpeed = baseTopic + "/set_speed";
    
    pinMode(PIN_RX, INPUT);
    pinMode(PIN_TX, OUTPUT);
    digitalWrite(PIN_TX, LOW); 
    
    setup_wifi();
    client.setServer(MQTT_SERVER, MQTT_PORT);
    client.setCallback(callback);
    
    USBSerial.println("LANC Driver Started (Multi-Device, No Status).\r\n");
}

void loop() {
    if (!client.connected()) {
        reconnect();
        if(!client.connected()) { delay(1000); return; }
    }
    client.loop();
    
    if (continuousActive) {
        sendLancCommand(contCmd1, contCmd2, 1);
    } else {
        readLancStatus(); // Passiv
    }
}
