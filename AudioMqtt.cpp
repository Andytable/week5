// WalkieTalkie_S3 — AudioMqtt.cpp
// MQTT audio handling, verbatim from the original AudioMqtt.cpp except:
// the duplicated include block and the LVGL / audiopage includes are deleted,
// and list_refresh_falg (waveform chart flag) is gone with the screen.
#include "AudioMqtt.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"

bool audio_recive = false;  // receiving-audio flag
extern PubSubClient mqttClient;
extern float volume;
extern StreamBufferHandle_t audioStreamBuffer;

/**
 * @brief MQTT audio message callback.
 * Converts received audio data and sends it to the stream buffer.
 * A 0xFF stop/mute signal is also sent to the stream buffer.
 */
void audioCallback(char* topic, byte* payload, unsigned int length) {

    for (int i = 0; i < length; i++) {
    recive_16bit_list[i] = ((payload[i] - 128) << 5) * 5;
  }
    if (length == 1 && payload[0] == 0xFF) {
    // Send the mute signal to the stream buffer
    xStreamBufferSend(audioStreamBuffer, payload, length, 0);
    Serial.printf("静音0");  // audio data received
    audio_recive = false;
    return;
  }
  audio_recive = true;  // audio data received
  xStreamBufferSend(audioStreamBuffer, payload, length, 0);
}

/**
 * @brief Send audio data over MQTT.
 */
void sendData(const uint8_t *data, uint16_t len) {
  if (MQTT_CONNECTED == mqttClient.state()) {
    if (false == mqttClient.publish(PUBTOPIC, data, len, 0)) {
      Serial.println("sendfailed");
    }
  } else {
    Serial.println("not connect");
  }
}

/**
 * @brief Send the stop signal (0xFF) over MQTT.
 */
void sendStopSignal() {
  const uint8_t stopMessage[] = {0xFF};  // stop signal
  if (MQTT_CONNECTED == mqttClient.state()) {
    if (false == mqttClient.publish(PUBTOPIC, stopMessage, sizeof(stopMessage), 0)) {
      Serial.println("停止信号发送失败");
    }
  } else {
    Serial.println("未连接");
  }
}
