/**
 * @file security_qg8.h
 * @brief Pure classification of independently acquired QG8 security readings.
 *
 * No target I/O is performed here. Callers must obtain both observations
 * independently and preserve transport failure information. This helper
 * cannot establish electrical integrity or distinguish QG8 from QG4.
 * See docs/SECURITY-DETECTION.md for the qualification requirements.
 */
#ifndef SECURITY_QG8_H
#define SECURITY_QG8_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    QG8_SECURITY_UNKNOWN = 0,
    QG8_SECURITY_SECURED,
    QG8_SECURITY_UNSECURED
} qg8_security_state_t;

/** Raw high-page register values from one complete read sequence. */
typedef struct {
    bool transport_ok;
    uint8_t sdidh;
    uint8_t sdidl;
    uint8_t fopt;
    uint8_t fprot;
} qg8_security_sample_t;

/**
 * Decode the current security state only if two observations agree.
 * SDIDH's upper nibble is ignored for the family identifier. FOPT
 * reserved bits must be zero. Block protection is reported separately.
 */
static inline qg8_security_state_t qg8_classify_security(
    qg8_security_sample_t a, qg8_security_sample_t b)
{
    uint16_t id_a = ((uint16_t)(a.sdidh & 0x0Fu) << 8) | a.sdidl;
    uint16_t id_b = ((uint16_t)(b.sdidh & 0x0Fu) << 8) | b.sdidl;
    if (!a.transport_ok || !b.transport_ok ||
        id_a != 0x009u || id_b != 0x009u ||
        a.fopt != b.fopt || a.fprot != b.fprot ||
        (a.fopt & 0x3Cu) != 0u)
        return QG8_SECURITY_UNKNOWN;

    return (a.fopt & 0x03u) == 0x02u
        ? QG8_SECURITY_UNSECURED : QG8_SECURITY_SECURED;
}

#endif /* SECURITY_QG8_H */
