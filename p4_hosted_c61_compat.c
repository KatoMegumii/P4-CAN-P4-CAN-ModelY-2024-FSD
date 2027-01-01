#include <stddef.h>
#include <stdint.h>
#include "sdkconfig.h"

#if defined(CONFIG_IDF_TARGET_ESP32P4) && defined(CONFIG_ESP_HOSTED_ENABLED)

// Matches interface_buffer_handle_t in espressif__esp_hosted/host/drivers/transport/transport_drv.h.
typedef struct {
  void *priv_buffer_handle;
  uint8_t if_type;
  uint8_t if_num;
  uint8_t *payload;
  uint8_t flag;
  uint16_t payload_len;
  uint16_t seq_num;
  uint8_t payload_zcopy;
  void (*free_buf_handle)(void *buf_handle);
} p4_hosted_if_buf_t;

_Static_assert(offsetof(p4_hosted_if_buf_t, payload) == 8u, "payload offset mismatch");
_Static_assert(offsetof(p4_hosted_if_buf_t, payload_len) == 14u, "payload_len offset mismatch");

#define P4_HOSTED_PRIV_EVENT_INIT         0x22u
#define P4_HOSTED_PRIV_FIRMWARE_CHIP_ID   0x12u
#define P4_HOSTED_CHIP_ID_ESP32C6         13u
#define P4_HOSTED_CHIP_ID_ESP32C61        20u

extern void __real_process_priv_communication(p4_hosted_if_buf_t *buf_handle);

// Arduino-ESP32 3.3.x prebuilds libespressif__esp_hosted.a with
// CONFIG_ESP_HOSTED_CP_TARGET_ESP32C6=1 and asserts in verify_host_config_for_slave()
// when paired with an ESP32-C61 coprocessor (e.g. Wireless-Tag WT9932P4C61-TINY),
// even though the 4-bit SDIO transport and ESP-Hosted RPC protocol are identical.
void __wrap_process_priv_communication(p4_hosted_if_buf_t *buf_handle) {
  if (buf_handle && buf_handle->payload && buf_handle->payload_len >= 5u) {
    uint8_t *payload = buf_handle->payload;
    if (payload[0] == P4_HOSTED_PRIV_EVENT_INIT) {
      size_t total_len = payload[1];
      const size_t max_avail = (size_t)buf_handle->payload_len - 2u;
      if (total_len > max_avail) {
        total_len = max_avail;
      }
      size_t pos = 0;
      while (pos + 2u < total_len) {
        const uint8_t tag = payload[2u + pos];
        const uint8_t len = payload[2u + pos + 1u];
        if (pos + 2u + (size_t)len > total_len) {
          break;
        }
        if (tag == P4_HOSTED_PRIV_FIRMWARE_CHIP_ID && len == 1u &&
            payload[2u + pos + 2u] == P4_HOSTED_CHIP_ID_ESP32C61) {
          payload[2u + pos + 2u] = P4_HOSTED_CHIP_ID_ESP32C6;
          break;
        }
        pos += 2u + (size_t)len;
      }
    }
  }
  __real_process_priv_communication(buf_handle);
}

#endif
