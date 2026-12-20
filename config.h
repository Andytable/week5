// WalkieTalkie_S3 — config.h
// Ported from xianhui06/esp32_love_link (AGPL-3.0), walkie-talkie only.
// Original was a classic-ESP32 "couple walkie-talkie" with LVGL clock/weather/
// love/miss/music/IR/LCD features. All of those are DELETED in this port.
// What remains: Wi-Fi + MQTT voice intercom, PTT button, battery ADC read,
// TALK LED. See README.md in this folder.
//
// Pairing: the two devices must use the SAME device_name (set in the Wi-Fi
// portal) with OPPOSITE OwnerMode (0 on one device, 1 on the other).
// OwnerMode is set in the portal's Advanced settings ("OwnerMode (0 or 1)").
// Default MQTT broker is the public broker-cn.emqx.io:1883 (demo credentials
// test1 / 12345678). The original author warns this public broker cannot
// really carry voice traffic — use a self-hosted MQTT broker for real use.
#ifndef CONFIG_H
#define CONFIG_H

#include <stdio.h>

extern void configureTopics();  // configure MQTT topics from device_name + OwnerMode

// ---- ESP32-S3 Dev Board pins (FINAL pin map, see README.md) ----
// MIC (I2S0 RX, 32-bit mono RIGHT): BCK 14, WS 15, DIN 13
#define MIC_BCK_PIN 14
#define MIC_WS_PIN 15
#define MIC_DIN_PIN 13
// SPK (I2S1 TX, 16-bit mono LEFT): BCK 17, WS 18, DOUT 16
#define SPK_BCK_PIN 17
#define SPK_WS_PIN 18
#define SPK_DOUT_PIN 16
// PTT button (was 23 on the classic ESP32): button to GND, INPUT_PULLUP, active LOW
#define PTT_PIN 21
// Battery ADC (was 34): ADC1_CH3, divider BAT+/2, raw-count thresholds
// 2580 / 2400 / 2260 kept verbatim from the original Battery()
#define BAT_ADC_PIN 4
// TALK LED (new, walkie-talkie only): GPIO38 -> 1k -> red LED anode, cathode GND.
// On while PTT is held and while receiving audio.
#define TALK_LED_PIN 38

// ---- MQTT configuration (variables, defaults in config.cpp) ----
extern char MQTT_IP[100];       // MQTT server address
extern uint16_t PORT;           // MQTT server port
extern char MQTT_USER[50];      // MQTT username
extern char MQTT_PASSWORD[50];  // MQTT password

extern char device_name[15];  // set in the Wi-Fi portal; must match the peer's
extern bool OwnerMode;        // 0 = one side, 1 = the other side (portal: OwnerMode field)

// ---- Dynamic topics (configured by configureTopics()) ----
extern char LOCALTOPIC[100];        // audio data receive topic
extern char PUBTOPIC[100];          // audio data send topic
extern char LOCAL_statusTopic[100]; // peer status receive topic
extern char PUB_statusTopic[100];   // own status send topic

#endif  // CONFIG_H
