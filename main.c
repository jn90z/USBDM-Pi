/** @file main.c
 * Cooperative USB command processing and programmer status indication.
 * Target operations currently run synchronously; keep hardware waits bounded
 * so the main loop can resume servicing USB after a missing target response.
 */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "bsp/board.h"
#include "tusb.h"

#include "usb_descriptors.h"

#include "functions.h"
#include "pio_functions.h"
#include "bdm.h"
#include "config.h"
#include "probe_diag.h"

enum  {
  BLINK_COMMAND_OK = 125,
  BLINK_NOT_MOUNTED = 250,
  BLINK_MOUNTED     = 1000,
  BLINK_SUSPENDED   = 2500,

  BLINK_ALWAYS_ON   = UINT32_MAX,
  BLINK_ALWAYS_OFF  = 0
};

static uint32_t blink_interval_ms = BLINK_NOT_MOUNTED;

//------------- prototypes -------------//
void device_init(void);
void usbdm_task(void);
void led_blinking_task(void);


/*------------- MAIN -------------*/
int main(void)
{
  board_init();
  tusb_init();

  // Set clock and connect BDM
  device_init();

  while (1)
  {
    tud_task(); // tinyusb device task

    usbdm_task();

    led_blinking_task();
  }

  return 0;
}

//--------------------------------------------------------------------+
// Device callbacks
//--------------------------------------------------------------------+

// Invoked when device is mounted
void tud_mount_cb(void)
{
  blink_interval_ms = BLINK_MOUNTED;
}

// Invoked when device is unmounted
void tud_umount_cb(void)
{
  #if USBDM_ENABLE_DIAGNOSTICS
  probe_diag_stop();
  #endif
  usbdm_reset_session();
  blink_interval_ms = BLINK_NOT_MOUNTED;
}

//--------------------------------------------------------------------+
// Device init
//--------------------------------------------------------------------+

// USB suspend also covers loss of host signalling on a separately powered Pico.
void tud_suspend_cb(bool remote_wakeup_en)
{
  (void)remote_wakeup_en;
#if USBDM_ENABLE_DIAGNOSTICS
  probe_diag_stop();
#endif
  usbdm_reset_session();
  blink_interval_ms = BLINK_SUSPENDED;
}

void tud_resume_cb(void)
{
  blink_interval_ms = BLINK_MOUNTED;
}
void device_init(void)
{
  // Derive system clock from the PLL configuration in config.h (128 MHz).
  set_sys_clock_pll(VCO_FREQ * MHZ, POST_DEV1, POST_DEV2);
}

//--------------------------------------------------------------------+
// USBDM task
//--------------------------------------------------------------------+
void usbdm_task(void)
{
  /* Preservation builds must not assert BKGD from an incidental button
   * press. The legacy five-second manual attach is retained only for
   * explicit write-capable bench builds and triggers once per press. */
#if !USBDM_READ_ONLY
  static bool previous_button = false;
  bool button = board_button_read() != 0;
  if (button && !previous_button
#if USBDM_ENABLE_DIAGNOSTICS
      && !probe_diag_active()
#endif
  )
  {
    bdm_clear_error();
    bdm_connect();
    bdm_cmd_sync();
  }
  previous_button = button;
#endif

  USBDM_ErrorCode command_status;

  // Advance queued replies even when the host sends no further request.
  if (!usbdm_service_tx() && tud_vendor_available())
  {
    // Receive command from EP1 OUT
    command_status = receive_USB_command();

    if ((uint8_t)command_status==BDM_RC_OK)
    {
      blink_interval_ms = BLINK_COMMAND_OK;
    }
    else if (command_status != BDM_RC_BUSY)
    {
      // A fragmented request is not an error; preserve the previous indication.
      blink_interval_ms = BLINK_ALWAYS_OFF;
    }
  }

  return;
}

//--------------------------------------------------------------------+
// BLINKING TASK
//--------------------------------------------------------------------+
void led_blinking_task(void)
{
  static uint32_t start_ms = 0;
  static bool led_state = false;

  // Handle steady states explicitly; sentinel values are not time intervals.
  if (blink_interval_ms == BLINK_ALWAYS_OFF || blink_interval_ms == BLINK_ALWAYS_ON)
  {
    board_led_write(blink_interval_ms == BLINK_ALWAYS_ON);
    start_ms = board_millis();
    return;
  }

  // Blink every interval ms
  if ( board_millis() - start_ms < blink_interval_ms) return; // not enough time
  start_ms += blink_interval_ms;

  board_led_write(led_state);
  led_state = 1 - led_state; // toggle
}