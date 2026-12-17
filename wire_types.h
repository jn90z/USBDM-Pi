#ifndef USBDM_PI_WIRE_TYPES_H
#define USBDM_PI_WIRE_TYPES_H
#include <stdint.h>

/* Preserve the legacy RP2040 little-endian SET_SPEED and SET_OPTIONS
 * decoding pending host qualification. GET_SPEED uses big-endian. */
static inline uint16_t usbdm_load_le16(const uint8_t *bytes)
{
    return (uint16_t)((uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8));
}
static inline uint16_t usbdm_load_be16(const uint8_t *bytes)
{
    return (uint16_t)(((uint32_t)bytes[0] << 8) | (uint32_t)bytes[1]);
}
/* Historical RP2040 options image: flags, VDD, clock, reconnect,
 * LE16 address, three reserved bytes and one trailing padding byte. */
#define USBDM_OPTIONS_WIRE_SIZE 10u
#endif
