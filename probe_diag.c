/** Target-free GP15 electrical diagnostic. Never invokes a target command.
 * The default Pico alarm pool runs on core 0; its IRQ owns the deadline and
 * square-wave edges. USB servicing or a blocked host cannot extend the lease.
 */
#include "config.h"
#include "probe_diag.h"
#include "bdm.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"

#if USBDM_ENABLE_DIAGNOSTICS
static volatile bool active;
static volatile uint8_t mode;
static volatile alarm_id_t alarm;
static volatile uint64_t deadline;
static volatile uint32_t interval;
static volatile bool level;

/* Called only with IRQs masked or from the alarm IRQ. The GPIO is already SIO. */
static void release_pin(void)
{
    gpio_set_dir(DATA_PIN, GPIO_IN);
    gpio_disable_pulls(DATA_PIN);
    active = false;
    mode = PROBE_HIZ;
    alarm = 0;
}

static int64_t diagnostic_alarm(alarm_id_t id, void *unused)
{
    (void)unused;
    if (!active || id != alarm) return 0;
    if (time_us_64() >= deadline || !interval) {
        release_pin();
        return 0;
    }
    level = !level;
    gpio_put(DATA_PIN, level);
    /* Negative interval means phase-locked to the previous scheduled time. */
    return -(int64_t)interval;
}

bool probe_diag_active(void) { return active; }
uint8_t probe_diag_mode(void) { return mode; }

void probe_diag_snapshot(bool *running, uint8_t *current_mode)
{
    const uint32_t irq = save_and_disable_interrupts();
    if (running) *running = active;
    if (current_mode) *current_mode = mode;
    restore_interrupts(irq);
}

bool probe_diag_start(uint8_t requested)
{
    if (requested > PROBE_SYNC) return false;
    const uint32_t irq = save_and_disable_interrupts();
    if (active) { restore_interrupts(irq); return false; }
    /* Park the BDM state machine, discard cached target timing, and transfer
     * ownership to SIO before any diagnostic output is enabled. */
    bdm_probe_release();
    gpio_init(DATA_PIN);
    gpio_set_dir(DATA_PIN, GPIO_IN);
    gpio_disable_pulls(DATA_PIN);
    mode = requested;
    interval = requested == PROBE_1HZ ? 500000u :
               requested == PROBE_1KHZ ? 500u : 0u;
    const uint64_t started = time_us_64();
    deadline = started + PROBE_DIAG_MAX_US;
    active = true;
    /* Arm first. A full alarm pool must fail with the pin released. */
    alarm = add_alarm_at(from_us_since_boot(started + (interval ? interval : PROBE_DIAG_MAX_US)),
                         diagnostic_alarm, NULL, false);
    if (alarm <= 0) {
        release_pin();
        restore_interrupts(irq);
        return false;
    }
    if (requested != PROBE_HIZ) {
        level = requested == PROBE_HIGH || interval != 0;
        gpio_put(DATA_PIN, level);
        gpio_set_dir(DATA_PIN, GPIO_OUT);
        if (requested == PROBE_SYNC) {
            /* Bench-only synthetic SYNC request: nominal 64 us low at the
             * 2 MHz reference clock, short speed-up high, then release.
             * No response is expected or measured; not a real BDM attach.
             */
            busy_wait_us_32(64);
            gpio_put(DATA_PIN, true);
            busy_wait_at_least_cycles(64);
            gpio_set_dir(DATA_PIN, GPIO_IN);
        }
    }
    restore_interrupts(irq);
    return true;
}

void probe_diag_stop(void)
{
    uint32_t irq = save_and_disable_interrupts();
    if (active) {
        alarm_id_t old = alarm;
        release_pin();             /* Release before cancelling the timer. */
        if (old > 0) cancel_alarm(old);
    }
    restore_interrupts(irq);
}
#endif
