// WalkieTalkie_S3 — config.cpp
// MQTT defaults kept verbatim from the original esp32_love_link config.cpp.
// Only the deleted features' topics were removed (miss / invate / avatars).
#include "config.h"

// MQTT parameters (variables, so the Wi-Fi portal can overwrite them)
char MQTT_IP[100] = "broker-cn.emqx.io";  // MQTT server address
uint16_t PORT = 1883;                     // MQTT server port
char MQTT_USER[50] = "test1";             // MQTT username
char MQTT_PASSWORD[50] = "12345678";      // MQTT password

char device_name[15] = "";  // set at runtime in the Wi-Fi portal
bool OwnerMode = 1;         // 0 = one side, 1 = the other side; set in the portal

char LOCALTOPIC[100];        // audio data receive topic
char PUBTOPIC[100];          // audio data send topic
char LOCAL_statusTopic[100]; // peer status receive topic
char PUB_statusTopic[100];   // own status send topic

void configureTopics() {
    if (OwnerMode == 0) {
        snprintf(LOCALTOPIC, sizeof(LOCALTOPIC), "%s_ESP32_SENDER/i2s", device_name);
        snprintf(PUBTOPIC, sizeof(PUBTOPIC), "%s_ESP32_RECVER/i2s", device_name);
        snprintf(LOCAL_statusTopic, sizeof(LOCAL_statusTopic), "%s_ESP32_SENDER/status", device_name);
        snprintf(PUB_statusTopic, sizeof(PUB_statusTopic), "%s_ESP32_RECVER/status", device_name);
    } else {
        snprintf(LOCALTOPIC, sizeof(LOCALTOPIC), "%s_ESP32_RECVER/i2s", device_name);
        snprintf(PUBTOPIC, sizeof(PUBTOPIC), "%s_ESP32_SENDER/i2s", device_name);
        snprintf(LOCAL_statusTopic, sizeof(LOCAL_statusTopic), "%s_ESP32_RECVER/status", device_name);
        snprintf(PUB_statusTopic, sizeof(PUB_statusTopic), "%s_ESP32_SENDER/status", device_name);
    }
}
