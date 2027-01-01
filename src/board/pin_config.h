#pragma once
// Wireless-Tag WT9932P4C61-TINY (WT01P461-S1-N16R32X):
// ESP32-P4 rev 3.2 + ESP32-C61 ESP-Hosted over internal 4-bit SDIO.
#define CAN_BODY_TX 4
#define CAN_BODY_RX 5
#define CAN_CHASSIS_TX 6
#define CAN_CHASSIS_RX 3
#define CAN_PARTY_TX 20
#define CAN_PARTY_RX 21
#define HOSTED_CLK 18
#define HOSTED_CMD 19
#define HOSTED_D0 14
#define HOSTED_D1 15
#define HOSTED_D2 16
#define HOSTED_D3 17
#define HOSTED_RESET 13
// C61_IO9 (C61 BOOT) routes to P4 IO2 on WT9932P4C61-TINY; kept as INPUT.
#define HOSTED_C6_BOOT 2
// Onboard WS2812 RGB LED (J6) on WT9932P4C61-TINY.
#define ONBOARD_RGB_LED_PIN 51
