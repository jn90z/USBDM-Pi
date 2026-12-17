/** @file usbdm.c
 * USB vendor transport: assemble bounded requests, dispatch complete commands,
 * and return protocol status. Host compatibility and USB packet boundaries remain
 * to be validated; this change does not qualify target programming.
 */
#include <stddef.h>
#include <string.h>
#include "tusb_option.h"

#if (TUSB_OPT_DEVICE_ENABLED && CFG_TUD_VENDOR)
#include "device/usbd_pvt.h"
#include "class/vendor/vendor_device.h"

#include "device/usbd.h"

#include "pico/stdlib.h"

#include "cmd_proc.h"
#include "config.h"


/* One request at a time. Size counts the first length byte, but excludes
 * continuation markers. Use size_t for arithmetic before narrowing to the
 * protocol's eight-bit length. Never dispatch a partial or oversized frame. */
static uint8_t command_buffer[MAX_COMMAND_SIZE];
static size_t command_size;
static size_t offset;

/* One outstanding response; retain unsent bytes across USB polling cycles. */
static uint8_t tx_buffer[MAX_COMMAND_SIZE];
static size_t tx_size;
static size_t tx_offset;
static absolute_time_t rx_deadline;

static void reset_receive_state(void)
{
  command_size = 0;
  offset = 0;
}

/** Discard session state on USB disconnect; never replay an old command. */
void usbdm_reset_session(void)
{
  reset_receive_state();
  tx_size = tx_offset = 0;
}

/** Pump the queued response without blocking TinyUSB's cooperative loop.
 * Return true while a response remains outstanding. */
bool usbdm_service_tx(void)
{
  if (tx_offset < tx_size) {
    size_t remaining = tx_size - tx_offset;
    size_t available = tud_vendor_write_available();
    if (available > remaining) available = remaining;
    if (available) {
      const size_t written = tud_vendor_write(tx_buffer + tx_offset, (uint32_t)available);
      if (written > available) { tx_size = tx_offset = 0; return false; }
      tx_offset += written;
      /* SDK 1.5.1 uses the legacy TinyUSB flush name. Newer TinyUSB
       * versions retain it as a compatibility alias. */
      tud_vendor_flush();
    }
  }
  if (tx_offset == tx_size) {
    tx_offset = tx_size = 0;
    return false;
  }
  return true;
}

//--------------------------------------------------------------------+
// USB UTILS
//--------------------------------------------------------------------+

/**
 *  Set a command response over EP1 IN
 * 
 *  @param total_bytes   = # of bytes to send
 *  @param byte_count = ptr to bytes to send
 *  
 *
 *  @note : Returns before the command has been sent.
 *
 *  @note : Format
 *      - [0]    = response
 *      - [1..N] = parameters
 */
void send_USB_response(uint8_t *buffer, uint8_t byte_count)
{
  /* The polling loop does not dispatch another request until this response
   * is queued to TinyUSB. Copy because the command buffer is reusable. */
  if (tx_size != 0 || byte_count == 0 || byte_count > sizeof(tx_buffer))
    return;
  memcpy(tx_buffer, buffer, byte_count);
  tx_size = byte_count;
  tx_offset = 0;
  usbdm_service_tx();
}


/**
 *   Receive a command over EP1 OUT
 * 
 *  @param itf = number of the interface to use
 * 
 *  @note : Format
 *       - [0]    = size of command (N) 
 *       - [1]    = command 
 *       - [2..N] = parameters 
 *
 *   ======================================================= 
 *   Format - a command is made up of up to 2 pkts
 *   The size of the 1st pkt indicates if subsequent pkts
 *   are used.
 *
 *    1st pkt
 *   +--------------------------+
 *   |  Size of entire command  |  0 - size includes 2nd pkt
 *   +--------------------------+
 *   |  Command byte            |  1
 *   +--------------------------+
 *   |                          |  2... up to BDM_OUT_EP_MAXSIZE-2
 *   | //// DATA ////////////// |
 *   |                          |
 *   +--------------------------+
 *    2nd pkt (optional)
 *   +--------------------------+
 *   |  0                       |  0 - Ensures pkt can't be mistaken as 1st pkt
 *   +--------------------------+
 *   |                          |  1... up to BDM_OUT_EP_MAXSIZE-1
 *   | //// DATA ////////////// |
 *   |                          |
 *   +--------------------------+
*/

USBDM_ErrorCode receive_USB_command(void)
{
  if (usbdm_service_tx())
    return BDM_RC_BUSY;
  /* Expired partial frames are discarded before a new packet is parsed. */
  if (offset && time_reached(rx_deadline))
    reset_receive_state();
  uint8_t packet[BDM_IN_EP_MAXSIZE];
  size_t count = tud_vendor_read(packet, sizeof(packet));
  if (count == 0)
    return BDM_RC_BUSY;
  if (count > sizeof(packet)) goto malformed;

  /* A nonzero prefix starts a request; zero marks a continuation.
   * Reject unexpected prefixes instead of combining unrelated commands.
   * The continuation marker is not part of the assembled request. */
  size_t skip = 0;
  if (offset == 0)
  {
    command_size = packet[0];
    if (command_size < 2 || command_size > sizeof(command_buffer))
      goto malformed;
  }
  else
  {
    if (packet[0] != 0 || count < 2)
      goto malformed;
    skip = 1;
  }

  size_t payload = count - skip;
  if (offset > command_size || payload > command_size - offset)
    goto malformed;

  memcpy(command_buffer + offset, packet + skip, payload);
  offset += payload;
  rx_deadline = make_timeout_time_ms(1000);
  if (offset != command_size)
    return BDM_RC_BUSY;

  /* Dispatch only after all declared bytes have arrived. The command
   * dispatcher must independently validate command-specific arguments. */
  const size_t received_size = command_size;
  reset_receive_state();
  uint8_t response_size = command_exec(command_buffer, received_size, sizeof(command_buffer));
  if (response_size == 0 || response_size > sizeof(command_buffer))
    goto malformed;
  send_USB_response(command_buffer, response_size);
  return command_buffer[0];

malformed:
  reset_receive_state();
  return send_USB_error_response(BDM_RC_ILLEGAL_PARAMS, 1);
}


/* Microsoft OS 1.0 extended compatible ID descriptor, interface zero.
 * Static storage is required throughout the asynchronous EP0 transfer.
 * This advertises the inbox WinUSB driver, not target capabilities. */
static uint8_t ms_compat_id[40] = {
  40,0,0,0, 0,1, 4,0, 1, 0,0,0,0,0,0,0,
  0,1, 'W','I','N','U','S','B',0,0,
  0,0,0,0,0,0,0,0, 0,0,0,0,0,0
};

// Invoked on Control Requests(Vendor type)
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const * request)
{
  // nothing to with DATA & ACK stage
  if (stage != CONTROL_STAGE_SETUP) return true;

  // Handle vendor request only
  TU_VERIFY(request->bmRequestType_bit.type == TUSB_REQ_TYPE_VENDOR);

  /* OS 1.0 compatible ID: vendor/device/IN, wValue=0, wIndex=4.
   * TinyUSB truncates the transfer to the host's requested length. */
  if (request->bRequest == 0x30) {
    if (request->bmRequestType != 0xC0 || request->wValue != 0 ||
        request->wIndex != 4 || request->wLength == 0)
      return false;
    return tud_control_xfer(rhport, request, ms_compat_id, sizeof(ms_compat_id));
  }

  switch ( request->bRequest )
  {
    case CMD_USBDM_GET_VER:
    {
      
      /* Control transfer data must remain valid after this callback. */
      static uint8_t versionConstant[5];
      versionConstant[0] = BDM_RC_OK; 
      versionConstant[1] = VERSION_SW;      // BDM SW/HW version
      versionConstant[2] = VERSION_HW;      // ICP_Version_SW;
      versionConstant[3] = 0;               // ICP_Version_HW;
      versionConstant[4] = VERSION_HW;

      return tud_control_xfer(rhport, request, versionConstant, sizeof(versionConstant));
      
      break;
    }
    default: return false; // stall unsupported request
  }

  return true;
}


USBDM_ErrorCode send_USB_error_response(USBDM_ErrorCode code, uint8_t size)
{
  // Error
  command_buffer[0] = code;
  set_command_status(code);

  send_USB_response(command_buffer, size);

  return code;
}

#endif
  

