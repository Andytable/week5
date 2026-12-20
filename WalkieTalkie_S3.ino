// WalkieTalkie_S3 — main sketch
// ESP32-S3 Dev Board walkie-talkie, ported from xianhui06/esp32_love_link
// (AGPL-3.0), walkie-talkie only. Board: ESP32S3 Dev Module, Arduino core 3.3.12.
// Libraries: PubSubClient 2.8.0, Button2 2.7.0. See README.md in this folder.
//
// What it does: press and hold the PTT button (GPIO21, to GND) to talk.
// 8 kHz I2S mic audio is sent as 8-bit MQTT payloads to the peer device,
// which plays it on its I2S speaker. 0xFF = stop/mute signal. Half-duplex:
// it never sends while receiving. No screen, no LVGL, no clock/weather/
// love/miss/music/IR in this port — status is on Serial (115200) only.
//
// Pairing: both devices use the SAME device_name with OPPOSITE OwnerMode.
// Set both in the Wi-Fi portal (AP "情侣对讲机", 192.168.4.1).

#include <Arduino.h>
#include <Button2.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <Preferences.h>
#include "config.h"
#include "IISAudio.h"
#include "AudioMqtt.h"
#include "SetWiFi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"

// ---- Wi-Fi provisioning state (from the original main.cpp) ----
WiFi_Info wifi_info_list[5];  // up to 5 stored Wi-Fi networks
const int wifi_info_count = sizeof(wifi_info_list) / sizeof(WiFi_Info);
bool setWiFi_Flag = false;       // provisioning done flag
bool wifiScanComplete = false;   // Wi-Fi scan finished flag
String cachedSSIDs[15];  // cached SSIDs found by the scan
int cachedSSIDCount = 0; // number of cached SSIDs
bool wifi_state = false; // Wi-Fi connected flag

// ---- MQTT ----
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);
bool send_flag = true;

// ---- Walkie-talkie state (from the original main.cpp / audiopage.cpp) ----
unsigned long lastReceiveTime = 0;  // last time audio data was received
bool currentBtnState;
bool speakOut;
bool previousBtnState = false;
float volume = 3.0;  // playback volume; loaded from Preferences ("i2ssets"), default 3.0
bool I2S_STATE = false;
extern int16_t *recive_16bit_list;
extern int16_t *samples_16bit;
bool onlineStatus = false;
bool appStatus = false;

// PTT button (middle button of the original, now the ONLY button)
Button2 Button_middle = Button2(PTT_PIN);

// ---- FreeRTOS task handles ----
TaskHandle_t audioTaskHandle = NULL;
TaskHandle_t mqttTaskHandle = NULL;
TaskHandle_t mqttProcessingTaskHandle;

// ---- Audio buffers (from the original main.cpp) ----
#define MAX_AUDIO_BUFFER_SIZE 1024
#define STREAM_BUFFER_SIZE (MAX_AUDIO_BUFFER_SIZE * 2)
StreamBufferHandle_t audioStreamBuffer;
static int16_t recive_16bit[MAX_AUDIO_BUFFER_SIZE];
static int16_t output_16bit[MAX_AUDIO_BUFFER_SIZE * 2];

// ---- Battery check ----
unsigned long lastBatteryCheck = 0;

// Function declarations
void loadWiFiInfo();
void tryConnectWiFi();
void setWiFi();
String sanitizeSSID(String ssid);
void Battery();
void mqtt_reconnect();
void mqttcallback_status(char *topic, byte *payload, unsigned int length);
void callback(char *topic, byte *payload, unsigned int length);
void checkAudioTimeout();
void audio_send();
void audioProcessingTask(void *parameter);
void mqttProcessingTask(void *parameter);
void mqttCheckConnectionTask(void *pvParameters);
void middlepressed(Button2 &btn);
void middlereleased(Button2 &btn);
void setup_button();

// Load saved Wi-Fi info (verbatim from the original, minus the citycode line)
void loadWiFiInfo() {
  preferences.begin("wifi", true);
  for (int i = 0; i < wifi_info_count; i++) {
    String ssid = preferences.getString(("ssid" + String(i)).c_str(), "");
    String password = preferences.getString(("password" + String(i)).c_str(), "");
    if (ssid.length() > 0) {
      strncpy(wifi_info_list[i].ssid, ssid.c_str(), sizeof(wifi_info_list[i].ssid));
      strncpy(wifi_info_list[i].password, password.c_str(), sizeof(wifi_info_list[i].password));
    }
  }
  String devicename = preferences.getString("devicename", "");
  strncpy(device_name, devicename.c_str(), sizeof(device_name) - 1);  // ensure null termination
  device_name[sizeof(device_name) - 1] = '\0';
  // OwnerMode is stored under the original Preferences key "gender" (the
  // portal's OwnerMode field writes it). Kept verbatim for compatibility
  // with devices provisioned by the original firmware.
  OwnerMode = preferences.getBool("gender", 0);
  preferences.getString("mqtt_ip", MQTT_IP).toCharArray(MQTT_IP, sizeof(MQTT_IP));  // fall back to config.cpp defaults
  preferences.getString("mqtt_user", MQTT_USER).toCharArray(MQTT_USER, sizeof(MQTT_USER));
  preferences.getString("mqtt_pass", MQTT_PASSWORD).toCharArray(MQTT_PASSWORD, sizeof(MQTT_PASSWORD));
  PORT = preferences.getUInt("mqtt_port", PORT);
  preferences.end();
  Serial.print("MQTT port: ");
  Serial.println(PORT);
}

// SSID escaping (verbatim from the original)
String sanitizeSSID(String ssid) {
  ssid.replace("&", "&amp;");
  ssid.replace("<", "&lt;");
  ssid.replace(">", "&gt;");
  return ssid;
}

// Try to connect to Wi-Fi (verbatim from the original, except the TFT
// progress-bar loading() calls, which are now plain delay(30))
void tryConnectWiFi() {
  Serial.println("wifiSTA启动");
  WiFi.mode(WIFI_STA);
  bool connected = false;
  IPAddress dns(114, 114, 114, 114);  // DNS
  // Scan for available Wi-Fi networks
  Serial.println("扫描可用的 WiFi 网络...");
  int networkCount = WiFi.scanNetworks();
  wifiScanComplete = true;
  Serial.println("WiFi 扫描完成！");
  if (networkCount > 0) {
    cachedSSIDCount = min(networkCount, 15);  // limit cached SSIDs
    for (int i = 0; i < networkCount; i++) {
      String ssid = WiFi.SSID(i);
      Serial.print("找到网络: ");
      Serial.println(ssid);
      if (i < cachedSSIDCount) {
        cachedSSIDs[i] = sanitizeSSID(WiFi.SSID(i));  // cache SSID
      }
      // Check against saved Wi-Fi info
      for (int j = 0; j < wifi_info_count; j++) {
        if (ssid == wifi_info_list[j].ssid) {
          Serial.print("尝试连接到匹配的网络: ");
          Serial.println(ssid);
          WiFi.begin(ssid.c_str(), wifi_info_list[j].password);
          int connectTimes = 0;
          while (WiFi.status() != WL_CONNECTED && connectTimes < 190) {
            for (byte n = 0; n < 10; n++) {
              delay(30);
              connectTimes++;
              if (WiFi.status() == WL_CONNECTED) {
                connected = true;
                break;
              }
            }
          }
          if (connected) {
            Serial.println("WiFi online!");
            Serial.print("IP address: ");
            Serial.println(WiFi.localIP());
            wifi_state = true;
            return;
          } else {
            Serial.println("连接失败。");
          }
        }
      }
    }
  }

  // If nothing connected, try the saved Wi-Fi info directly
  if (!connected) {
    Serial.println("寻找有效内容");
    int lastValidIndex = -1;
    for (int i = 0; i < wifi_info_count; i++) {
      if (strlen(wifi_info_list[i].ssid) > 0) {
        lastValidIndex = i;
      }
    }

    for (int i = lastValidIndex; i >= 0; i--) {
      if (strlen(wifi_info_list[i].ssid) > 0) {
        Serial.print("正在连接 ");
        Serial.println(wifi_info_list[i].ssid);
        WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE, dns);
        WiFi.begin(wifi_info_list[i].ssid, wifi_info_list[i].password);

        int connectTimes = 0;
        while (WiFi.status() != WL_CONNECTED && connectTimes < 190) {
          for (byte n = 0; n < 10; n++) {
            delay(30);
            connectTimes++;
            if (WiFi.status() == WL_CONNECTED) {
              connected = true;
              break;
            }
          }
        }

        if (connected) {
          Serial.println("WiFi online!");
          Serial.print("IP address: ");
          Serial.println(WiFi.localIP());
          return;
        } else {
          Serial.println("连接失败。");
        }
      }
    }
  }

  if (!connected) {
    Serial.println("启动配网模式...");
    setWiFi();
  }
}

// Captive-portal Wi-Fi provisioning (verbatim from the original, minus TFT)
void setWiFi() {
  initBasic();
  initSoftAP();
  initWebServer();
  initDNS();
  while (setWiFi_Flag == false) {
    server.handleClient();
    dnsServer.processNextRequest();
    if (WiFi.status() == WL_CONNECTED) {
      server.stop();
      setWiFi_Flag = true;
    }
  }
}

// Battery voltage read (original thresholds kept verbatim; Serial only now,
// the original drew battery icons on the screen here)
void Battery() {
  uint16_t batteryLevel = analogRead(BAT_ADC_PIN);
  Serial.print("Battery ADC raw: ");
  Serial.print(batteryLevel);
  if (batteryLevel >= 2580) {
    Serial.println(" (full / charging)");
  } else if (batteryLevel >= 2400) {
    Serial.println(" (high)");
  } else if (batteryLevel >= 2260) {
    Serial.println(" (medium)");
  } else {
    Serial.println(" (low)");
  }
}

// MQTT reconnect (verbatim from the original, minus the deleted miss/invate
// topic subscriptions)
unsigned int mqtt_reconn_count = 0;  // MQTT reconnect attempts; give up after >5
bool mqtt_conn_flag = true;          // reconnect allowed by default

void mqtt_reconnect() {
  // Loop until we're online
  if (!mqttClient.connected() && mqtt_conn_flag) {
    Serial.print("Attempting MQTT connection...");
    // Create a random client ID
    String clientId = "test1";
    clientId += String(random(0xffff), HEX);
    // Attempt to connect with username and password
    if (mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD, PUB_statusTopic, 1, true, "offline")) {
      Serial.println("CONNECTED...");
      mqttClient.subscribe(LOCALTOPIC, 0);
      mqttClient.subscribe(LOCAL_statusTopic, 0);
      mqttClient.publish(PUB_statusTopic, "online", true);
      mqttClient.publish(PUB_statusTopic, "request", true);
      Serial.printf("正在请求对方在线的状态\n");
      mqtt_reconn_count = 0;
    } else {
      Serial.print("failed, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" try again in 5 seconds");

      mqtt_reconn_count++;
      if (mqtt_reconn_count > 5)
        mqtt_conn_flag = false;  // give up connecting
    }
  }
}

// Peer status message handler (verbatim from the original, minus the screen
// update; the "request" reply is now always the talk-mode reply)
void mqttcallback_status(char *topic, byte *payload, unsigned int length) {
  Serial.println("status:");
  String msg = "";
  for (int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  msg.trim();  // strip leading/trailing spaces

  if (msg == "online") {
    onlineStatus = true;
    appStatus = false;
    Serial.println("对方设备在线");
  }
  if (msg == "offline") {
    onlineStatus = false;
    appStatus = false;
    Serial.println("对方设备离线");
  }
  if (msg == "apponline") {
    onlineStatus = true;
    appStatus = true;
    Serial.println("对方已打开app");
  }
  if (msg == "request") {
    if (send_flag == true) {
      mqttClient.publish(PUB_statusTopic, "apponline", true);
    } else {
      mqttClient.publish(PUB_statusTopic, "online", true);
    }
  }
}

// 2-second receive timeout (verbatim from the original)
void checkAudioTimeout() {
  if (audio_recive && (millis() - lastReceiveTime > 2000)) {
    i2s_zero_dma_buffer(SPK_I2S_PORT);
    Serial.println("自动静音");
    audio_recive = false;
  }
}

// MQTT message router (verbatim from the original, minus the deleted
// miss/invate branches and the I2S-page check — this device is always in
// talk mode, so audio always runs)
void callback(char *topic, byte *payload, unsigned int length) {
  if (strcmp(topic, LOCALTOPIC) == 0) {
    lastReceiveTime = millis();  // update last-receive time
    audioCallback(topic, payload, length);
  } else if (strcmp(topic, LOCAL_statusTopic) == 0) {
    mqttcallback_status(topic, payload, length);
  }
}

// Send mic audio while PTT is held (verbatim from audiopage.cpp audio_send(),
// minus the LVGL chart flag; i2s_zero_dma_buffer is now the core-3.x shim)
void audio_send() {
  if (currentBtnState) {
    i2s_zero_dma_buffer(SPK_I2S_PORT);
    speakOut = 0;
    int samples_read = I2Sread(samples_16bit, 128);
    if (!audio_recive) {  // do not send while receiving audio
      covert_bit(samples_16bit, samples_8bit, samples_read);
      sendData(samples_8bit, samples_read);
    }
  }
  currentBtnState = Button_middle.isPressed();
  if (previousBtnState && !currentBtnState && !audio_recive) {
    i2s_zero_dma_buffer(REC_I2S_PORT);
    sendStopSignal();  // send stop signal
  }
  previousBtnState = currentBtnState;  // update button state
}

// Audio send task (verbatim from the original, minus the I2S-page check)
void audioProcessingTask(void *parameter) {
  while (true) {
    audio_send();
    vTaskDelay(1);  // give other tasks some time
  }
}

// MQTT audio playback task (verbatim from the original, minus the chart flag.
// NOTE the original 0xFF handling: bytesReceived is decremented TWICE for a
// trailing 0xFF byte. That is kept exactly as written.)
void mqttProcessingTask(void *parameter) {
  uint8_t receivedData[MAX_AUDIO_BUFFER_SIZE];
  size_t bytesReceived;

  while (true) {
    bytesReceived = xStreamBufferReceive(audioStreamBuffer, receivedData, sizeof(receivedData), portMAX_DELAY);
    if (bytesReceived > 0) {
      // Check whether the last byte is 0xFF
      if (receivedData[bytesReceived - 1] == 0xFF) {
        i2s_zero_dma_buffer(SPK_I2S_PORT);
        Serial.printf("静音\n");
        bytesReceived--;  // ignore the trailing mute byte
        bytesReceived--;  // (original code decrements twice — kept verbatim)
      } else if (bytesReceived > 0 && bytesReceived <= MAX_AUDIO_BUFFER_SIZE) {
        for (int i = 0; i < bytesReceived; i++) {
          recive_16bit[i] = ((receivedData[i] - 128) << 5) * volume;
          output_16bit[i] = recive_16bit[i];  // single channel only
        }
        I2Swrite(output_16bit, bytesReceived);
      } else if (bytesReceived > MAX_AUDIO_BUFFER_SIZE) {
        Serial.println("接收到的数据超过缓冲区大小");
      }
    }
  }
}

// MQTT connection watchdog task (verbatim from the original)
void mqttCheckConnectionTask(void *pvParameters) {
  for (;;) {
    if (!mqttClient.connected()) {
      mqtt_reconnect();
    }
    vTaskDelay(pdMS_TO_TICKS(2000));  // check every 2 seconds
  }
}

// PTT button handlers (the original only sent LVGL events here; now Serial)
void middlepressed(Button2 &btn) {
  Serial.println("PTT pressed");
}

void middlereleased(Button2 &btn) {
  Serial.println("PTT released");
}

// Init the PTT button (only button kept; left/right were page navigation)
void setup_button() {
  Button_middle.setDoubleClickTime(500);
  Button_middle.setLongClickTime(1000);
  Button_middle.setPressedHandler(middlepressed);
  Button_middle.setReleasedHandler(middlereleased);
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println();
  Serial.println("WalkieTalkie_S3 starting...");
  // Seed the random client-ID suffix so the two devices do not end up with
  // the same MQTT client ID (the original never seeded random()).
  randomSeed(esp_random());

  pinMode(TALK_LED_PIN, OUTPUT);
  digitalWrite(TALK_LED_PIN, LOW);

  Serial.println("载入wifi信息");
  loadWiFiInfo();    // load saved Wi-Fi info
  tryConnectWiFi();  // connect, or open the provisioning portal
  configureTopics(); // configure MQTT topics from device_name + OwnerMode

  Serial.print("device_name: ");
  Serial.print(device_name);
  Serial.print("  OwnerMode: ");
  Serial.println(OwnerMode);
  Serial.print("Audio RX topic: ");
  Serial.println(LOCALTOPIC);
  Serial.print("Audio TX topic: ");
  Serial.println(PUBTOPIC);

  Serial.print("本地IP: ");
  Serial.println(WiFi.localIP());

  // Playback volume (original goto_I2S_page() default: 3.0)
  preferences.begin("i2ssets", false);
  volume = preferences.getFloat("volume", 3.0);
  preferences.end();
  Serial.print("volume: ");
  Serial.println(volume);

  // I2S audio (mic + speaker) — always on in this port, no pages
  I2SInit();
  Serial.println("初始化i2s");
  audioStreamBuffer = xStreamBufferCreate(STREAM_BUFFER_SIZE, 1);
  I2S_STATE = true;

  setup_button();  // init PTT button
  currentBtnState = Button_middle.isPressed();

  Battery();  // one battery reading at boot

  // MQTT
  mqttClient.setServer(MQTT_IP, PORT);
  mqttClient.setCallback(callback);
  xTaskCreatePinnedToCore(
    mqttCheckConnectionTask,  // task function
    "MQTTCheckTask",          // task name
    4096,                     // stack size
    NULL,                     // parameters
    2,                        // priority
    NULL,                     // handle
    0                         // core 0
  );

  // Audio tasks (as in the original goto_I2S_page(), minus the chart task)
  xTaskCreatePinnedToCore(
    audioProcessingTask,  // task function
    "AudioTask",          // task name
    4096 * 2,             // stack size
    NULL,                 // parameters
    0,                    // priority
    &audioTaskHandle,     // handle
    0                     // core 0
  );
  xTaskCreatePinnedToCore(
    mqttProcessingTask,  // task function
    "MQTTTask",          // task name
    4096 * 2,            // stack size
    NULL,                // parameters
    1,                   // priority
    &mqttTaskHandle,     // handle
    0                    // core 0
  );

  Serial.println("WalkieTalkie_S3 ready. Hold PTT (GPIO21) to talk.");
}

void loop() {
  Button_middle.loop();  // poll the PTT button
  mqttClient.loop();     // handle MQTT

  // 2-second receive timeout (was only checked on the I2S page)
  checkAudioTimeout();

  // TALK LED: on while PTT is held and while receiving audio
  digitalWrite(TALK_LED_PIN, (currentBtnState || audio_recive) ? HIGH : LOW);

  // Battery reading every 60 s (was a 60 s Thread in the original)
  if (millis() - lastBatteryCheck > 60000UL) {
    lastBatteryCheck = millis();
    Battery();
  }
}
