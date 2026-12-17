#ifndef PROBE_DIAG_H
#define PROBE_DIAG_H
#include <stdbool.h>
#include <stdint.h>

/* Private bulk commands; deliberately outside the legacy USBDM command map. */
#define PROBE_DIAG_QUERY 0xe0
#define PROBE_DIAG_START 0xe1
#define PROBE_DIAG_STOP  0xe2
#define PROBE_DIAG_CONFIRM 0xa5
#define PROBE_DIAG_VERSION 1
#define PROBE_DIAG_MAX_US 10000000u

enum probe_diag_mode {
    PROBE_HIZ = 0, PROBE_HIGH, PROBE_LOW, PROBE_1HZ, PROBE_1KHZ, PROBE_SYNC
};

bool probe_diag_active(void);
uint8_t probe_diag_mode(void);
/* Snapshot the IRQ-owned fields together for a coherent wire reply. */
void probe_diag_snapshot(bool *running, uint8_t *current_mode);
bool probe_diag_start(uint8_t mode);
void probe_diag_stop(void);
#endif
