// WalkieTalkie_S3 — IISAudio.cpp
// I2S driver layer rewritten for Arduino core 3.x (esp_driver_i2s / i2s_std.h).
// The legacy driver/i2s.h API (i2s_driver_install / i2s_set_pin / i2s_read /
// i2s_write / i2s_zero_dma_buffer / i2s_driver_uninstall) does not exist in
// core 3.x. Only this file changed: the conversions and the 8 kHz /
// 128-sample behaviour are verbatim from the original IISAudio.cpp.
//
// Pin map (ESP32-S3, see config.h):
//   MIC I2S0 RX, 32-bit, mono RIGHT: BCK 14, WS 15, DIN 13
//     (original: 14 / 15 / 32, Philips/I2S format, ONLY_RIGHT)
//   SPK I2S1 TX, 16-bit, mono LEFT:  BCK 17, WS 18, DOUT 16
//     (original: 26 / 22 / 25, MSB format, ONLY_LEFT)
// DMA: 3 descriptors x 256 frames, as in the original (dma_buf_count 3,
// dma_buf_len 256).
#include "IISAudio.h"
#include "config.h"

#include <stdint.h>

int32_t *samples_32bit;  // raw 32-bit data read from the mic, length 128
int16_t *samples_16bit;  // converted 16-bit data, length 128
uint8_t *samples_8bit;   // converted 8-bit data, length 128
int16_t *recive_16bit_list;  // received data converted to 16-bit, length 128

static i2s_chan_handle_t rec_handle = NULL;  // I2S0 RX (mic)
static i2s_chan_handle_t spk_handle = NULL;  // I2S1 TX (speaker)

void I2SInit() {
  samples_32bit = (int32_t *)malloc(sizeof(int32_t) * 128);
  samples_16bit = (int16_t *)malloc(sizeof(int16_t) * 128);
  samples_8bit = (uint8_t *)malloc(sizeof(uint8_t) * 128);
  recive_16bit_list = (int16_t *)malloc(sizeof(int16_t) * 128);

  esp_err_t err;

  // --- Mic: I2S0 RX, Philips format, 32-bit, mono RIGHT ---
  i2s_chan_config_t rec_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(REC_I2S_PORT, I2S_ROLE_MASTER);
  rec_chan_cfg.dma_desc_num = 3;
  rec_chan_cfg.dma_frame_num = 256;
  err = i2s_new_channel(&rec_chan_cfg, NULL, &rec_handle);
  CHECK(err);
  i2s_std_config_t rec_std_cfg = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {},
  };
  rec_std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_RIGHT;  // ONLY_RIGHT, as original
  rec_std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  rec_std_cfg.gpio_cfg.bclk = (gpio_num_t)MIC_BCK_PIN;
  rec_std_cfg.gpio_cfg.ws = (gpio_num_t)MIC_WS_PIN;
  rec_std_cfg.gpio_cfg.dout = I2S_GPIO_UNUSED;
  rec_std_cfg.gpio_cfg.din = (gpio_num_t)MIC_DIN_PIN;
  err = i2s_channel_init_std_mode(rec_handle, &rec_std_cfg);
  CHECK(err);
  err = i2s_channel_enable(rec_handle);
  CHECK(err);

  // --- Speaker: I2S1 TX, MSB format, 16-bit, mono LEFT ---
  i2s_chan_config_t spk_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(SPK_I2S_PORT, I2S_ROLE_MASTER);
  spk_chan_cfg.dma_desc_num = 3;
  spk_chan_cfg.dma_frame_num = 256;
  err = i2s_new_channel(&spk_chan_cfg, &spk_handle, NULL);
  CHECK(err);
  i2s_std_config_t spk_std_cfg = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
      .slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {},
  };
  spk_std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;  // ONLY_LEFT, as original
  spk_std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  spk_std_cfg.gpio_cfg.bclk = (gpio_num_t)SPK_BCK_PIN;
  spk_std_cfg.gpio_cfg.ws = (gpio_num_t)SPK_WS_PIN;
  spk_std_cfg.gpio_cfg.dout = (gpio_num_t)SPK_DOUT_PIN;
  spk_std_cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
  err = i2s_channel_init_std_mode(spk_handle, &spk_std_cfg);
  CHECK(err);
  err = i2s_channel_enable(spk_handle);
  CHECK(err);
}

void I2SDeinit() {
  // Free the buffers
  free(samples_32bit);
  free(samples_16bit);
  free(samples_8bit);
  free(recive_16bit_list);
  esp_err_t err;
  if (rec_handle != NULL) {
    i2s_channel_disable(rec_handle);
    err = i2s_del_channel(rec_handle);
    CHECK(err);
    rec_handle = NULL;
  }
  if (spk_handle != NULL) {
    i2s_channel_disable(spk_handle);
    err = i2s_del_channel(spk_handle);
    CHECK(err);
    spk_handle = NULL;
  }
}

int I2Sread(int16_t *samples, int count) {
    static int32_t samples_32bit[128];  // max 128 samples (shadows the
    // global of the same name, exactly as in the original)
    size_t bytes_read = 0;

    if (count > 128) {
        count = 128;  // limit to max read size
    }

    i2s_channel_read(rec_handle, (char *)samples_32bit, sizeof(int32_t) * count, &bytes_read, portMAX_DELAY);
    int samples_read = bytes_read / sizeof(int32_t);

    // Convert, verbatim from the original
    for (int i = 0; i < samples_read; i++) {
        int32_t temp = samples_32bit[i] >> 11;
        samples[i] = (temp > INT16_MAX) ? INT16_MAX : (temp < -INT16_MAX) ? -INT16_MAX : (int16_t)temp;
    }
    return samples_read;
}

void covert_bit(int16_t *temp_samples_16bit, uint8_t *temp_samples_8bit, uint8_t len)  // 16-bit to 8-bit
{
  for (uint8_t i = 0; i < len; i++) {
    temp_samples_8bit[i] = (temp_samples_16bit[i] + 32768) >> 8;
  }
}

void I2Swrite(int16_t *samples, int count)  // data to speaker
{
    size_t bytes_written = 0;
    i2s_channel_write(spk_handle, samples, sizeof(uint16_t) * count, &bytes_written, portMAX_DELAY);
}

// Old driver i2s_zero_dma_buffer() replacement: the new driver has no
// DMA-zero API. Disabling a channel discards its DMA buffers; re-enabling
// restarts it, so the channel is left running exactly as before.
void i2s_zero_dma_buffer(i2s_port_t port) {
    i2s_chan_handle_t handle = NULL;
    if (port == REC_I2S_PORT) {
        handle = rec_handle;
    } else if (port == SPK_I2S_PORT) {
        handle = spk_handle;
    }
    if (handle == NULL) {
        return;
    }
    i2s_channel_disable(handle);
    i2s_channel_enable(handle);
}
