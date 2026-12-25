// Walkie Talkie Rev B | classic ESP32-DevKitC-32E | Arduino-ESP32 3.3.12
// Adapted from atomic14/esp32-walkie-talkie (MIT, see LICENSE.atomic14).
// Board integration, driver and radio queue implementation for this revision.
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <driver/i2s_std.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "Voice.h"

#if !CONFIG_IDF_TARGET_ESP32
#error "Select ESP32 Dev Module for Rev B, not an S3 or C3."
#endif


constexpr gpio_num_t bitClock = GPIO_NUM_18;
constexpr gpio_num_t wordSelect = GPIO_NUM_19;
constexpr gpio_num_t microphoneIn = GPIO_NUM_21;
constexpr gpio_num_t amplifierOut = GPIO_NUM_5;
constexpr int amplifierEnable = 22;
constexpr int talkPin = 17;
constexpr uint8_t broadcast[6] = {0xff,0xff,0xff,0xff,0xff,0xff};
constexpr size_t queueDepth = 8;
constexpr size_t prebuffer = 2;
constexpr uint32_t timeoutMs = 65;
i2s_chan_handle_t tx = nullptr;
i2s_chan_handle_t rx = nullptr;
QueueHandle_t incoming = nullptr;
SemaphoreHandle_t sendSlot = nullptr;
std::atomic<bool> talking{false};
std::atomic<uint32_t> dropped{0};
std::atomic<uint32_t> sendErrors{0};
radio::TalkSwitch ptt;
radio::Packet outbound{};
radio::Audio frame{};
int32_t stereo[2 * radio::kSamples];
bool playing = false;
uint32_t lastEmpty = 0;
uint32_t lastReport = 0;
unsigned discardMicFrames = 0;

void fail(const char *where, esp_err_t error) {
  digitalWrite(amplifierEnable, LOW);
  Serial.printf("%s: %s\n", where, esp_err_to_name(error));
  while (true) delay(500);
}
void check(esp_err_t error, const char *where) {
  if (error != ESP_OK) fail(where, error);
}

// Callbacks run on the Wi-Fi task. No blocking I/O or heap allocations here.
void receiveAudio(const esp_now_recv_info_t *info, const uint8_t *data, int length) {
  if (!info || talking.load() || !radio::matches(data, length)) return;
  if (xQueueSend(incoming, data + sizeof(radio::kTag), 0) != pdTRUE) ++dropped;
}
void sentAudio(const esp_now_send_info_t *, esp_now_send_status_t result) {
  if (result != ESP_NOW_SEND_SUCCESS) ++sendErrors;
  xSemaphoreGive(sendSlot);
}
void startRadio() {
  incoming = xQueueCreate(queueDepth, sizeof(radio::Audio));
  sendSlot = xSemaphoreCreateBinary();
  if (!incoming || !sendSlot) fail("audio queue", ESP_ERR_NO_MEM);
  xSemaphoreGive(sendSlot);
  memcpy(outbound.tag, radio::kTag, sizeof(radio::kTag));
  if (!WiFi.mode(WIFI_STA)) fail("Wi-Fi station", ESP_FAIL);
  WiFi.disconnect(false, false);
  check(esp_wifi_set_ps(WIFI_PS_NONE), "Wi-Fi power mode");
  check(esp_wifi_set_channel(radio::kChannel, WIFI_SECOND_CHAN_NONE), "channel");
  check(esp_now_init(), "ESP-NOW");
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, broadcast, sizeof(broadcast));
  peer.channel = radio::kChannel;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  check(esp_now_add_peer(&peer), "broadcast peer");
  check(esp_now_register_recv_cb(receiveAudio), "receive callback");
  check(esp_now_register_send_cb(sentAudio), "send callback");
}
void startBus() {
  // One controller supplies the clock pair shared by MK1 and U4.
  // Two 32-bit slots give the MEMS mic the required 64 clocks per frame.
  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  channel.dma_desc_num = 4;
  channel.dma_frame_num = radio::kSamples;
  channel.auto_clear_after_cb = true;
  check(i2s_new_channel(&channel, &tx, &rx), "I2S pair");
  i2s_std_config_t bus{};
  bus.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(radio::kHz);
  bus.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  bus.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  bus.gpio_cfg.bclk = bitClock;
  bus.gpio_cfg.ws = wordSelect;
  bus.gpio_cfg.din = microphoneIn;
  bus.gpio_cfg.dout = amplifierOut;
  check(i2s_channel_init_std_mode(tx, &bus), "I2S output");
  check(i2s_channel_init_std_mode(rx, &bus), "I2S input");
  check(i2s_channel_enable(tx), "enable speaker clock");
  check(i2s_channel_enable(rx), "enable microphone");
}
void transmitFrame() {
  // Drop a late frame rather than blocking the radio task or building latency.
  if (xSemaphoreTake(sendSlot, 0) != pdTRUE) {
    ++dropped;
    return;
  }
  for (unsigned i=0; i<radio::kSamples; ++i)
    outbound.audio.pcm[i] = radio::encode(stereo[2*i]);  // MK1 SEL grounded
  if (esp_now_send(broadcast, reinterpret_cast<const uint8_t*>(&outbound),
                   sizeof(outbound)) != ESP_OK) {
    ++sendErrors;
    xSemaphoreGive(sendSlot);
  }
}
void playOrSilence(bool transmit) {
  const auto waiting = uxQueueMessagesWaiting(incoming);
  if (playing || !waiting || transmit) lastEmpty = millis();
  else if (waiting < prebuffer && uint32_t(millis()-lastEmpty) > 90) {
    xQueueReceive(incoming, &frame, 0);
    lastEmpty = millis();
  }
  if (!transmit && !playing && waiting >= prebuffer)
    playing = true;
  if (!transmit && playing && xQueueReceive(incoming, &frame, 0) == pdTRUE) {
    for (unsigned i=0; i<radio::kSamples; ++i) {
      const int32_t value = radio::decode(frame.pcm[i]);
      stereo[2*i] = stereo[2*i+1] = value;
    }
  } else {
    playing = false;
    memset(stereo, 0, sizeof(stereo));
  }
  size_t written=0;
  esp_err_t err=i2s_channel_write(tx, stereo, sizeof(stereo), &written, timeoutMs);
  if (err != ESP_OK || written != sizeof(stereo)) {
    playing = false;
    ++dropped;
  }
}


void setup() {
  pinMode(amplifierEnable, OUTPUT);
  digitalWrite(amplifierEnable, LOW);
  pinMode(talkPin, INPUT_PULLUP);
  Serial.begin(115200);
  startRadio();
  startBus();
  Serial.println("Rev B ready. Release GPIO17 to arm. ESP-NOW broadcast is public.");
}

void loop() {
  size_t got = 0;
  esp_err_t err=i2s_channel_read(rx, stereo, sizeof(stereo), &got, timeoutMs);
  const bool txNow = ptt.update(digitalRead(talkPin)==LOW, millis());
  if (txNow != talking.load()) {
    digitalWrite(amplifierEnable, LOW);
    talking.store(txNow);
    xQueueReset(incoming);
    playing = false;
    discardMicFrames = txNow ? 2 : 0;
    Serial.println(txNow ? "TX" : "RX");
  }
  if (err != ESP_OK || got != sizeof(stereo)) {
    digitalWrite(amplifierEnable, LOW);
    ++dropped;
    delay(1);
    return;
  }
  if (txNow) {
    if (discardMicFrames) --discardMicFrames;
    else transmitFrame();
  }
  playOrSilence(txNow);
  digitalWrite(amplifierEnable, txNow ? LOW : HIGH);
  if (uint32_t(millis()-lastReport) >= 5000) {
    lastReport = millis();
    Serial.printf("drops=%lu send-errors=%lu\n", (unsigned long)dropped.load(),
                  (unsigned long)sendErrors.load());
  }
}

