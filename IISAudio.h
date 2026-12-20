// WalkieTalkie_S3 — IISAudio.h
// I2S audio layer, rewritten for Arduino core 3.x (esp_driver_i2s).
// The legacy driver/i2s.h used by the original is GONE in core 3.x, so the
// driver layer below had to change. The function names, signatures and the
// audio algorithm (8 kHz, 128-sample chunks, >>11 clamp, covert_bit) are
// unchanged from the original, so the calling code is untouched.
#ifndef _IISAUDIO_
#define _IISAUDIO_

#include <stdint.h>
#include <Arduino.h>
#include <driver/i2s_std.h>
#include <driver/i2s_common.h>

#define SAMPLE_RATE 8000

#define CHECK(err)   if (err != ESP_OK) {Serial.printf("Failed installing driver: %d\n", err);while (true);}

const i2s_port_t REC_I2S_PORT = I2S_NUM_0;
const i2s_port_t SPK_I2S_PORT = I2S_NUM_1;

extern int32_t *samples_32bit;  // raw 32-bit data read from the mic, length 128
extern int16_t *samples_16bit;  // converted 16-bit data, length 128
extern uint8_t *samples_8bit;   // converted 8-bit data, length 128
extern int16_t *recive_16bit_list;  // received data converted to 16-bit, length 128

void I2SInit();  // init I2S devices
int I2Sread(int16_t *samples, int count);  // read microphone
void covert_bit(int16_t *temp_samples_16bit, uint8_t *temp_samples_8bit, uint8_t len);  // 16-bit to 8-bit
void I2Swrite(int16_t *samples, int count);  // write to speaker
void I2SDeinit();  // uninstall I2S devices

// Compatibility shim for the old driver's i2s_zero_dma_buffer(port).
// The new driver has no DMA-zero API: this disables the channel (which
// discards its DMA buffers) and re-enables it, leaving it running.
// Used exactly where the original called i2s_zero_dma_buffer().
void i2s_zero_dma_buffer(i2s_port_t port);

#endif
