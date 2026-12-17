/** @file cmd_proc.c
 * @brief Decode USBDM host commands and dispatch HCS08 target operations.
 * Request length and variable payload bounds are checked before dispatch.
 * Detected transport failures are returned as status-only replies.
 */
#include <stddef.h>
#include <string.h>
#include "cmd_proc.h"

#include "config.h"
#include "BDM_options.h"

#include "bdm.h"
#include "security_qg8.h"
#include "probe_diag.h"
#include "wire_types.h"

//! Options for the BDM
//!
//! see \ref BDM_Option_t
BDM_Option_t bdm_option = {
 /* cycleVddOnReset    */   false,               //!< Cycle target Power when resetting
 /* cycleVddOnConnect  */   false,               //!< Cycle target Power if connection problems (when resetting?)
 /* leaveTargetPowered */   false,               //!< Leave target power on when exiting
 /* guessSpeed         */   true,                //!< Guess speed for target w/o ACKN
 /* useResetSignal     */   false,               //!< Use RESET signal on BDM interface
 /* targetVdd          */   BDM_TARGET_VDD_OFF,  //!< Target Vdd (off, 3.3V or 5V)
 /* useAltBDMClock     */   CS_DEFAULT,          //!< Use alternative BDM clock source in target
 /* autoReconnect      */   AUTOCONNECT_STATUS,  //!< Automatically re-connect to target (for speed change)
 /* SBDFRaddress       */   HCS08_SBDFR_DEFAULT, //!< Default HCS08_SBDFR address
 /* reserved           */   {0}                  //   Reserved
};

//! Status of the BDM
//!
static CableStatus_t cable_status =  {
   T_HCS08,             // target_type
   WAIT,              // ackn
   NO_RESET_ACTIVITY, // reset
   SPEED_SYNC,     // speed
   BDM_TARGET_VDD_EXT,                 // power
   0,                 // wait150_cnt
   0,                 // wait64_cnt
   0,                 // sync_length
   0,                 // bdmpprValue
};

//--------------------------------------------------------------------+
// COMMANDS CODE
//--------------------------------------------------------------------+

   // ---------- Common to all targets-------------
   // 0:  CMD_USBDM_GET_COMMAND_STATUS
   // 1:  CMD_USBDM_SET_TARGET
   // 2:  CMD_USBDM_SET_VDD
   // 3:  CMD_USBDM_DEBUG
   // 4:  CMD_USBDM_GET_BDM_STATUS
   // 5:  CMD_USBDM_GET_CAPABILITIES
   // 6:  CMD_USBDM_SET_OPTIONS
   // 7(Illegal):  RESERVED
   // 8:  CMD_USBDM_CONTROL_PINS
   // 9(Illegal):  RESERVED
   // 10(Illegal):  RESERVED
   // 11(Illegal):  RESERVED
   // 12(Illegal):  CMD_USBD M_GET_VER (EP0)
   // 13(Illegal):  RESERVED
   // 14(Illegal):  CMD_USBDM_ICP_BOOT (EP0)

// ---------- Target specific versions(HCS08/RS08) -------------
   // 15:  CMD_USBDM_CONNECT
   // 16:  CMD_USBDM_SET_SPEED
   // 17:  CMD_USBDM_GET_SPEED

   // 18(Illegal):  CMD_CUSTOM_COMMAND
   // 19(Illegal):  RESERVED

   // 20:  CMD_USBDM_READ_STATUS_REG
   // 21:  CMD_USBDM_WRITE_CONTROL_REG

   // 22:  CMD_USBDM_TARGET_RESET
   // 23:  CMD_USBDM_TARGET_STEP
   // 24  CMD_USBDM_TARGET_GO
   // 25:  CMD_USBDM_TARGET_HALT

   // 26:  CMD_USBDM_WRITE_REG
   // 27:  CMD_USBDM_READ_REG

   // 28:  CMD_USBDM_WRITE_CREG
   // 29:  CMD_USBDM_READ_CREG

   // 30:  CMD_USBDM_WRITE_DREG
   // 31:  CMD_USBDM_READ_DREG

   // 32:  CMD_USBDM_WRITE_MEM
   // 33:  CMD_USBDM_READ_MEM
//--------------------------------------------------------------------+
static USBDM_ErrorCode command_status = BDM_RC_OK;
static uint8_t response_size = 1;

/*
 *   Processes all commands received over USB
 *
 *   The command is expected to be in \ref command_buffer[1..N]
 *
 *   @return Number of bytes left in commandBuffer to be sent back as response.\n
 *          command_buffer[0]    = result code, BDM_RC_OK => success, else failure error code\n
 *          command_buffer[1..N] = command results
 */
uint8_t command_exec(uint8_t *command_buffer, size_t received_size, size_t capacity)
{
  /* A short request can produce a full-size response. Validate backing
   * storage and actual received length before accessing either wire byte. */
  if (!command_buffer || capacity == 0) return 0;
  if (capacity < MAX_COMMAND_SIZE || received_size < 2 ||
      received_size > MAX_COMMAND_SIZE || received_size > capacity ||
      command_buffer[0] != received_size) {
    command_status = BDM_RC_ILLEGAL_PARAMS;
    command_buffer[0] = (uint8_t)command_status;
    return 1;
  }
  const size_t command_size = received_size;
  const uint8_t command = command_buffer[1];

  // Default response size (maybe will be changed inside a function)
  response_size = 1;

  /* Dedicated, target-free protocol; no access to ordinary BDM handlers.
   * Confirmation is an operator assertion, not electrical target detection.
   * The existing preservation allowlist below remains unchanged. */
#if USBDM_ENABLE_DIAGNOSTICS
  if (command == PROBE_DIAG_QUERY ||
      command == PROBE_DIAG_START ||
      command == PROBE_DIAG_STOP)
  {
    command_status = BDM_RC_ILLEGAL_PARAMS;
    if (command == PROBE_DIAG_QUERY && command_size == 2) {
      command_status = BDM_RC_OK;
      command_buffer[1] = 'P'; command_buffer[2] = 'D';
      command_buffer[3] = PROBE_DIAG_VERSION;
      bool running;
      probe_diag_snapshot(&running, &command_buffer[5]);
      command_buffer[4] = running ? 1u : 0u;
      response_size = 6;
    } else if (command == PROBE_DIAG_STOP && command_size == 2) {
      probe_diag_stop();
      command_status = BDM_RC_OK;
    } else if (command == PROBE_DIAG_START && command_size == 4 &&
               command_buffer[2] <= PROBE_SYNC &&
               command_buffer[3] == PROBE_DIAG_CONFIRM) {
      command_status = probe_diag_active() ? BDM_RC_BUSY :
        (probe_diag_start(command_buffer[2]) ? BDM_RC_OK : BDM_RC_FAIL);
    }
    command_buffer[0] = (uint8_t)command_status;
    return response_size;
  }
  if (probe_diag_active()) {
    command_status = BDM_RC_BUSY;
    command_buffer[0] = (uint8_t)command_status;
    return 1;
  }
#endif

  /* Validate all input fields before a handler can consume them. The
   * packet assembler guarantees storage capacity, not command semantics.
   * In particular, a short write must never reuse bytes from an old frame. */
  size_t minimum = 2;
  switch (command)
  {
    case CMD_USBDM_SET_TARGET:
    case CMD_USBDM_TARGET_RESET:
      minimum = 3; break;
    case CMD_USBDM_SET_VDD:
    case CMD_USBDM_CONTROL_PINS:
    case CMD_USBDM_SET_SPEED:
    case CMD_USBDM_READ_REG:
    case CMD_USBDM_READ_DREG:
      minimum = 4; break;
    case CMD_USBDM_SET_OPTIONS:
      minimum = 2u + USBDM_OPTIONS_WIRE_SIZE; break;
    case CMD_USBDM_WRITE_CONTROL_REG:
      minimum = 6; break;
    case CMD_USBDM_WRITE_REG:
    case CMD_USBDM_WRITE_DREG:
    case CMD_USBDM_READ_MEM:
    case CMD_USBDM_WRITE_MEM:
      minimum = 8; break;
    default:
      break;
  }
  if (command_size < minimum || command_size > MAX_COMMAND_SIZE ||
      (command == CMD_USBDM_WRITE_MEM &&
       (size_t)command_buffer[3] > (size_t)command_size - 8))
  {
    command_status = BDM_RC_ILLEGAL_PARAMS;
    command_buffer[0] = (uint8_t)command_status;
    return 1;
  }

  /* The HCS08 address bus is 16 bits. Reject requests that would
   * truncate a wider address or wrap across 0xFFFF, before any target
   * operation is attempted. Only ordinary byte access is implemented. */
  if (command == CMD_USBDM_READ_MEM || command == CMD_USBDM_WRITE_MEM)
  {
    uint32_t address = ((uint32_t)command_buffer[6] << 8) | command_buffer[7];
    uint32_t count = command_buffer[3];
    if (command_buffer[4] || command_buffer[5] ||
        count == 0 || address + count > 0x10000u)
    {
      command_status = BDM_RC_ILLEGAL_PARAMS;
      command_buffer[0] = (uint8_t)command_status;
      return 1;
    }
    if (command_buffer[2] != MS_Byte)
    {
      command_status = BDM_RC_FEATURE_NOT_SUPPORTED;
      command_buffer[0] = (uint8_t)command_status;
      return 1;
    }
  }

  /* Fail closed in preservation builds. No host command may enable
   * writes at runtime. This allowlist deliberately excludes reset, halt,
   * go, register writes, memory writes, pin control and unknown commands.
   * Reads of memory-mapped peripheral registers may still have side effects;
   * the preservation memory handler also enforces an address allowlist.
   * Electrical qualification and target security checks remain mandatory. */
#if USBDM_READ_ONLY
  switch (command)
  {
    case CMD_USBDM_GET_COMMAND_STATUS:
    case CMD_USBDM_GET_BDM_STATUS:
    case CMD_USBDM_GET_CAPABILITIES:
    case CMD_USBDM_GET_SPEED:
    case CMD_USBDM_CONNECT:
    case CMD_USBDM_READ_STATUS_REG:
    case CMD_USBDM_READ_REG:
    case CMD_USBDM_READ_DREG:
    case CMD_USBDM_READ_MEM:
      break;
    case CMD_USBDM_SET_VDD:
      /* This Pico has no target supply switch. Accept only explicit OFF
       * as a harmless initialization request. Never acknowledge ON or
       * ENABLE as successful, and never change target power here. */
      if (command_buffer[2] == 0 &&
          command_buffer[3] == BDM_TARGET_VDD_OFF)
      {
        command_status = BDM_RC_OK;
        command_buffer[0] = (uint8_t)command_status;
        return 1;
      }
      /* fall through */
    case CMD_USBDM_SET_TARGET:
      /* Selecting HCS08 is a configuration operation only. The VDD
       * case above must not accidentally select a target. */
      if (command == CMD_USBDM_SET_TARGET &&
          command_buffer[2] == T_HCS08) break;
      /* fall through */
    default:
      command_status = BDM_RC_FEATURE_NOT_SUPPORTED;
      command_buffer[0] = (uint8_t)command_status;
      return 1;
  }
#endif

  bdm_clear_error();
  switch(command)
  {
    case CMD_USBDM_GET_COMMAND_STATUS:  //0
    {
      break;
    }
    case CMD_USBDM_SET_TARGET:  //1
    {
      command_status = _cmd_usbdm_set_target(command_buffer);
      break;
    }
    case CMD_USBDM_SET_VDD:  //2
    {
      command_status = _cmd_usbdm_set_vdd(command_buffer);
      break;
    }
    case CMD_USBDM_GET_BDM_STATUS:  //4
    {
      command_status = _cmd_usbdm_get_bdm_status(command_buffer);
      break;
    }
    case CMD_USBDM_GET_CAPABILITIES:  //5
    {
      command_status = _cmd_usbdm_get_capabilities(command_buffer);
      break;
    }
    case CMD_USBDM_SET_OPTIONS:  //6
    {
      command_status = _cmd_usbdm_set_options(command_buffer);
      break;
    }
    case CMD_USBDM_CONTROL_PINS:  //8
    {
      // Not implemented
      command_status = _cmd_usbdm_control_pins(command_buffer);
      break;
    }
    case CMD_USBDM_CONNECT:  //15
    {
      command_status = _cmd_usbdm_connect();
      break;
    }
    case CMD_USBDM_SET_SPEED:  //16
    {
      command_status = _cmd_usbdm_set_speed(command_buffer);
      break;
    }
    case CMD_USBDM_GET_SPEED:  //17
    {
      command_status = _cmd_usbdm_get_speed(command_buffer);
      break;
    }
    case CMD_USBDM_READ_STATUS_REG:  //20
    {
      command_status = _cmd_usbdm_read_status_reg(command_buffer);
      break;
    }
    case CMD_USBDM_WRITE_CONTROL_REG:  //21
    {
      command_status = _cmd_usbdm_write_control_reg(command_buffer);
      break;
    }
    case CMD_USBDM_TARGET_RESET:  //22
    {
      command_status = _cmd_usbdm_reset(command_buffer);
      break;
    }
    case CMD_USBDM_TARGET_STEP:  //23
    {
      command_status = _cmd_usbdm_step(command_buffer);
      break;
    }
    case CMD_USBDM_TARGET_GO:  //24
    {
      command_status = _cmd_usbdm_go(command_buffer);
      break;
    }
    case CMD_USBDM_TARGET_HALT:  //25
    {
      command_status = _cmd_usbdm_halt(command_buffer);
      break;
    }
    case CMD_USBDM_WRITE_REG:  //26
    {
      command_status = _cmd_usbdm_write_reg(command_buffer);
      break;
    }
    case CMD_USBDM_READ_REG:  //27
    {
      command_status = _cmd_usbdm_read_reg(command_buffer);
      break;
    }
    case CMD_USBDM_WRITE_DREG:  //30
    {
      command_status = _cmd_usbdm_write_bkpt(command_buffer);
      break;
    }
    case CMD_USBDM_READ_DREG:  //31
    {
      command_status = _cmd_usbdm_read_bkpt(command_buffer);
      break;
    }
    case CMD_USBDM_WRITE_MEM:  //32
    {
      command_status = _cmd_usbdm_write_mem(command_buffer);
      break;
    }
    case CMD_USBDM_READ_MEM:  //33
    {
      command_status = _cmd_usbdm_read_mem(command_buffer);
      break;
    }
    default: 
    {
      command_status = BDM_RC_FAIL; 
      break;
    }
  }
  
  // Never return placeholder data as a successful target read.
  if (bdm_has_error())
    command_status = BDM_RC_BKGD_TIMEOUT;
  // Error replies contain status only, never partially populated data.
  if (command_status != BDM_RC_OK)
    response_size = 1;
  command_buffer[0] = (uint8_t)command_status;

  return response_size;
}

void set_command_status(uint8_t status)
{
  command_status = (USBDM_ErrorCode)status;
}

//--------------------------------------------------------------------+
// USB COMMAND FUNCTIONS
//--------------------------------------------------------------------+

//! Set target type
//! Initialise interface for given target
//! @note
//!   command_buffer        \n
//!   - [2] = target type
//!  @note
//!   In our implementation, only one target is available.
//!
uint8_t _cmd_usbdm_set_target(uint8_t* command_buffer)
{
  return BDM_RC_OK;
}

//! Directly control Target Vdd
//!
//! @note
//!   command_buffer\n
//!     Entry: [2..3] = control value (MSB unused)\n
//!     Exit:  none
//!
uint8_t _cmd_usbdm_set_vdd(uint8_t* command_buffer)
{
  // Save the request in bdm_option
  bdm_option.targetVdd = command_buffer[3];

  // Vdd  is not actually set. Our target is self powered.

  return BDM_RC_OK;
}

uint8_t _cmd_usbdm_get_bdm_status(uint8_t* command_buffer)
{
  uint16_t status = 0;
  switch (cable_status.speed) 
  {
//  case SPEED_NO_INFO       : status |= S_NOT_CONNECTED;  break; 
    case SPEED_USER_SUPPLIED : status |= S_USER_DONE;      break; 
    case SPEED_SYNC          : status |= S_SYNC_DONE;      break; 
    case SPEED_GUESSED       : status |= S_GUESS_DONE;     break; 
  }
  // Assume power present
  status |= S_POWER_EXT;

  command_buffer[1] = (uint8_t) (status>>8);
  command_buffer[2] = (uint8_t) status;
  response_size = 3;

  return BDM_RC_OK;
}

// Capability vector
static const uint8_t capabilities[] = 
{
	// Inversion is hidden by driver!
	// Note: CAP_HCS08 & CAP_CFV1 are returned inverted for backwards compatibility
  // (Returns 16-bit value)
   (uint8_t)((TARGET_CAPABILITY^(CAP_HCS08|CAP_CFV1))>>8),     // MSB
   (uint8_t)((TARGET_CAPABILITY^(CAP_HCS08|CAP_CFV1))&0xFF),   // LSB

   (uint8_t)(MAX_COMMAND_SIZE>>8),  // MSB
   (uint8_t)MAX_COMMAND_SIZE,       // LSB

   VERSION_MAJOR,             // Extended firmware version number nn.nn.nn
   VERSION_MINOR,
   VERSION_MICRO,
};

//! Returns capability vector for hardware
//! @return
//!  command_buffer                                                \n
//!   - [1..2] = BDM capability, see cmd_proc.h  \n
//!   - [3..4] = Maximum command buffer size  \n
//!
uint8_t _cmd_usbdm_get_capabilities(uint8_t* command_buffer) 
{
   // Copy BDM capabilities
   (void)memcpy(command_buffer+1, capabilities, sizeof(capabilities));
   response_size = (uint8_t)(sizeof(capabilities) + 1u);

   return BDM_RC_OK;
}

//! Set various options
//!
//! @note
//!   command_buffer\n
//!   - [2..N] = options (image of \ref BDM_Option_t)
//!
//!  @return
//!    BDM_RC_OK => success
//!
uint8_t _cmd_usbdm_set_options(uint8_t* command_buffer) 
{
   /* Decode the legacy wire image, not the compiler's bitfield layout.
    * The trailing padding byte is ignored. Preservation blocks this command. */
   const uint8_t flags = command_buffer[2];
   const uint8_t vdd = command_buffer[3];
   const uint8_t clock = command_buffer[4];
   const uint8_t reconnect = command_buffer[5];
   if ((vdd != BDM_TARGET_VDD_OFF && vdd != BDM_TARGET_VDD_3V3 &&
        vdd != BDM_TARGET_VDD_5V && vdd != BDM_TARGET_VDD_ENABLE &&
        vdd != BDM_TARGET_VDD_DISABLE) ||
       (clock != CS_DEFAULT && clock != CS_ALT && clock != CS_NORMAL) ||
       reconnect > AUTOCONNECT_ALWAYS)
       return BDM_RC_ILLEGAL_PARAMS;
   bdm_option.cycleVddOnReset = (flags & 1u) != 0;
   bdm_option.cycleVddOnConnect = (flags & 2u) != 0;
   bdm_option.leaveTargetPowered = (flags & 4u) != 0;
   bdm_option.guessSpeed = (flags & 8u) != 0;
   bdm_option.useResetSignal = (flags & 16u) != 0;
   bdm_option.targetVdd = vdd;
   bdm_option.useAltBDMClock = clock;
   bdm_option.autoReconnect = reconnect;
   bdm_option.SBDFRaddress = usbdm_load_le16(command_buffer + 6);
   memcpy(bdm_option.reserved, command_buffer + 8, sizeof(bdm_option.reserved));
   return BDM_RC_OK;
}


//! Directly control pins
//!
//! @note
//!   commandBuffer\n
//!     Entry: [2..3] = control value\n
//!     Exit:  [1..2] = pin values (MSB unused) - not yet implemented
//!
uint8_t _cmd_usbdm_control_pins(uint8_t* command_buffer) 
{
  response_size = 3;
  command_buffer[1] = 0;
  command_buffer[2] = 0;

  return BDM_RC_OK;
}


//! HCS12/HCS08/RS08/CFV1 - Try to connect to the target
//!
//! @return
//!    == \ref BDM_RC_OK => success   
//!
uint8_t _cmd_usbdm_connect(void)
{
  // Since we have no control over target's power supply, we can't connect it via software. 
  // To connect the target, press pico's board button and cycle target power supply(turn off->turn on)
  bdm_cmd_sync();

  return BDM_RC_OK;
}

//! HCS12/HCS08/RS08/CFV1 -  Set comm speed to user supplied value
//!
//! @note
//!  command_buffer                                 \n
//!  - [1..2] = 16-bit Sync value in 60MHz ticks
//!
//! @return
//!    == \ref BDM_RC_OK => success        \n
//!    != \ref BDM_RC_OK => error
//!
uint8_t _cmd_usbdm_set_speed(uint8_t* command_buffer)
{
  const uint16_t sync_value = usbdm_load_le16(command_buffer + 2);
  if (sync_value == 0) return BDM_RC_ILLEGAL_PARAMS;
  cable_status.sync_length = sync_value;
  cable_status.speed       = SPEED_USER_SUPPLIED; // User told us (even if it doesn't work!)

  return BDM_RC_OK;
}

//! HCS12,HCS08,RS08 & CFV1 -  Read current speed
//!
//! @return
//!    == \ref BDM_RC_OK => success                \n
//!    != \ref BDM_RC_OK => error                  \n
//!                                                \n
//!  command_buffer                                 \n
//!   - [1..2] => 16-bit Sync value in 60MHz ticks
//!
uint8_t _cmd_usbdm_get_speed(uint8_t* command_buffer) 
{
  uint16_t sync_length = bdm_cmd_get_sync_length();
  command_buffer[1] = (uint8_t)(sync_length>>8);
  command_buffer[2] = (uint8_t)(sync_length&0xFF);

  response_size = 3;
  return BDM_RC_OK;
}

//! HCS12/HCS08/RS08/CFV1 -  Read Target BDM Status Register
//!
//! @return
//!    == \ref BDM_RC_OK => success       \n
//!    != \ref BDM_RC_OK => error         \n
//!                                       \n
//!  command_buffer                        \n
//!  - [1..4] => 8-bit Status register [MSBs are zero]
//!
uint8_t _cmd_usbdm_read_status_reg(uint8_t* command_buffer)
{
  response_size = 5;
  command_buffer[1] = 0;
  command_buffer[2] = 0;
  command_buffer[3] = 0;

  // Save status on command_buffer[4]
  bdm_cmd_read_status(command_buffer);

  return BDM_RC_OK;
}

//! HCS12/HCS08/RS08/CFV1 -  Write Target BDM Control Register
//!
//! @note
//!  command_buffer                                          \n
//!   - [2..5] => 8-bit control register value [MSBs ignored]
//!
//! @return
//!    == \ref BDM_RC_OK => success       \n
//!    != \ref BDM_RC_OK => error         \n
//!
uint8_t _cmd_usbdm_write_control_reg(uint8_t* command_buffer)
{
  bdm_cmd_write_control(command_buffer);

  return BDM_RC_OK;
}

//! HCS12/HCS08/RS08/CFV1 -  Reset Target
//!
//! @note
//!  commandBuffer                                          \n
//!   - [2] => 8-bit reset control [see \ref TargetMode_t]
//!
//! @return
//!    == \ref BDM_RC_OK => success       \n
//!    != \ref BDM_RC_OK => error         \n
//!
uint8_t _cmd_usbdm_reset(uint8_t* command_buffer)
{
  switch (command_buffer[2] & RESET_TYPE_MASK)
  {
  case RESET_HARDWARE:
  {
    return BDM_RC_FEATURE_NOT_SUPPORTED;
  }
  case RESET_POWER:
  {
    return BDM_RC_FEATURE_NOT_SUPPORTED;
  }
  case RESET_SOFTWARE:
  {
    // Soft reset HCS08
    bdm_cmd_reset();
    break;
  }
  default:
  {
    return BDM_RC_ILLEGAL_PARAMS;
  }
  }

  return BDM_RC_OK;
}

uint8_t _cmd_usbdm_step(uint8_t* command_buffer)
{
  bdm_cmd_trace();
  return BDM_RC_OK;
}

uint8_t _cmd_usbdm_go(uint8_t* command_buffer)
{
  bdm_cmd_go();
  return BDM_RC_OK;
}

uint8_t _cmd_usbdm_halt(uint8_t* command_buffer)
{
  bdm_cmd_halt();
  return BDM_RC_OK;
}


//! RS08/HCS08 Write core register
//!
//! @note
//!  command_buffer                                         \n
//!  - [2..3] => 16-bit register number [MSB ignored]      \n
//!  - [4..7] => 32-bit register value  [some MSBs ignored]
//!
//! @return
//!    == \ref BDM_RC_OK => success       \n
//!    != \ref BDM_RC_OK => error         \n
//!
uint8_t _cmd_usbdm_write_reg(uint8_t* command_buffer)
{

  switch (command_buffer[3]) {
    case HCS08_RegPC :
        // 16 bit register
        bdm_cmd_write_pc(command_buffer);
        break;
    case HCS08_RegHX  :
        // 16 bit register
        bdm_cmd_write_hx(command_buffer);
        break;
    case HCS08_RegSP :
        // 16 bit register
        bdm_cmd_write_sp(command_buffer);
        break;
    case HCS08_RegA  :
        // 8 bit register
        bdm_cmd_write_a(command_buffer);
        break;
    case HCS08_RegCCR :
        // 8 bit register
        bdm_cmd_write_ccr(command_buffer);
        break;
    default:
        return BDM_RC_ILLEGAL_PARAMS;
  }

  return BDM_RC_OK;
}


//! RS08/HCS08 Read core register
//!
//! @note
//!  command_buffer                                         \n
//!  - [2..3] => 16-bit register number [MSB ignored]      \n
//!
//! @return
//!    == \ref BDM_RC_OK => success                         \n
//!    != \ref BDM_RC_OK => error                           \n
//!                                                         \n
//!  command_buffer                                          \n
//!  - [1..4] => 32-bit register value  [some MSBs ignored]
//!
uint8_t _cmd_usbdm_read_reg(uint8_t* command_buffer)
{
  command_buffer[1] = 0;
  command_buffer[2] = 0;

  switch (command_buffer[3]) {
    case HCS08_RegPC :
        // 16 bit register
        bdm_cmd_read_pc(command_buffer);
        break;
    case HCS08_RegHX  :
        // 16 bit register
        bdm_cmd_read_hx(command_buffer);
        break;
    case HCS08_RegSP :
        // 16 bit register
        bdm_cmd_read_sp(command_buffer);
        break;
    case HCS08_RegA  :
        // 8 bit register
        bdm_cmd_read_a(command_buffer);
        break;
    case HCS08_RegCCR :
        // 8 bit register
        bdm_cmd_read_ccr(command_buffer);
        break;
    default:
        return BDM_RC_ILLEGAL_PARAMS;
  }

  response_size = 5;

  return BDM_RC_OK;
}

//! HCS08/RS08 Write to Breakpoint reg
//!
//! @note
//!  commandBuffer                                    \n
//!  - [2..3] => 16-bit register number [ignored]     \n
//!  - [4..7] => 32-bit register value  [MSBs ignored]
//!
//! @return
//!    == \ref BDM_RC_OK => success        \n
//!    != \ref BDM_RC_OK => error
//!
uint8_t _cmd_usbdm_write_bkpt(uint8_t* command_buffer)
{
  uint8_t addr_h = command_buffer[6];
  uint8_t addr_l = command_buffer[7];

  bdm_cmd_write_bkpt(addr_h, addr_l);

  return BDM_RC_OK;
}


//! HCS08/RS08 Read from Breakpoint reg
//!
//! @note
//!  commandBuffer                                    \n
//!  - [2..3] => 16-bit register number [ignored]     \n
//!  - [1..4] => 32-bit register value  [MSBs zeroed]
//!
//! @return
//!    == \ref BDM_RC_OK => success                         \n
//!    != \ref BDM_RC_OK => error                           \n
//!                                                         \n
//!  commandBuffer                                          \n
//!  - [1..4] => 32-bit register value  [some MSBs ignored]
//!
uint8_t _cmd_usbdm_read_bkpt(uint8_t* command_buffer)
{
  command_buffer[1] = 0;
  command_buffer[2] = 0;

  // Return status plus four register bytes, matching the other register reads.
  bdm_cmd_read_bkpt(command_buffer);
  response_size = 5;

  return BDM_RC_OK;
}


//! HCS08/RS08 -  Write block of bytes to memory
//!
//! @note
//!  command_buffer                           \n
//!  - [2]    = element size/mode            \n
//!  - [3]    = # of bytes                   \n
//!  - [4..7] = address [MSB ignored]        \n
//!  - [8..N] = data to write
//!
//! @return
//!    == \ref BDM_RC_OK => success       \n
//!    != \ref BDM_RC_OK => error         \n
//!
uint8_t _cmd_usbdm_write_mem(uint8_t* command_buffer) 
{
  uint8_t mode        = command_buffer[2];
  uint8_t  count      = command_buffer[3];
  uint8_t addr_h      = command_buffer[6];
  uint8_t addr_l      = command_buffer[7];
  uint16_t addr       = (uint16_t)((addr_h<<8) | addr_l);
  uint8_t *data_ptr   = command_buffer+8;

  if (mode & MS_FAST)
  {
    // Not supported (yet)
    return BDM_RC_FEATURE_NOT_SUPPORTED;
  }
  else
  {
    while (count > 0)
    {
      bdm_cmd_write_byte((uint8_t)(addr>>8), (uint8_t)(addr&0xFF), *data_ptr);
      if (bdm_has_error()) return BDM_RC_BKGD_TIMEOUT;

      count--;        // decrement count of bytes
      data_ptr++;     // increment buffer pointer
      addr++;         // increment memory address
    }
  }

  return BDM_RC_OK;
}

#if USBDM_READ_ONLY
/**
 * Acquire one independent set of identification and live flash status
 * registers. Every read uses an explicit address; no cached values or
 * auto-increment state are trusted. Stop immediately on a transport error.
 */
static qg8_security_sample_t qg8_read_security_sample(void)
{
  qg8_security_sample_t sample = {0};
  bdm_cmd_read_byte(0x18, 0x06, &sample.sdidh);
  if (bdm_has_error()) return sample;
  bdm_cmd_read_byte(0x18, 0x07, &sample.sdidl);
  if (bdm_has_error()) return sample;
  bdm_cmd_read_byte(0x18, 0x21, &sample.fopt);
  if (bdm_has_error()) return sample;
  bdm_cmd_read_byte(0x18, 0x24, &sample.fprot);
  sample.transport_ok = !bdm_has_error();
  return sample;
}

/**
 * Restrict preservation-mode memory access to known diagnostic registers
 * or the QG8 flash address window. Do not grant a persistent authorization:
 * independently verify identity and live security before every flash block.
 * QG4 and QG8 share a family ID, so physical part identification is still
 * required before interpreting the flash size.
 */
static uint8_t qg8_preservation_read_check(uint16_t address, uint8_t count)
{
  uint32_t end = (uint32_t)address + count;
  if ((address == 0x1806u && count <= 2u) ||
      (address == 0x1807u && count == 1u) ||
      (address == 0x1821u && count == 1u) ||
      (address == 0x1824u && count == 1u))
    return BDM_RC_OK;

  if (address < 0xE000u || end > 0x10000u)
    return BDM_RC_FEATURE_NOT_SUPPORTED;

  qg8_security_sample_t first = qg8_read_security_sample();
  if (!first.transport_ok) return BDM_RC_BKGD_TIMEOUT;
  qg8_security_sample_t second = qg8_read_security_sample();
  if (!second.transport_ok) return BDM_RC_BKGD_TIMEOUT;

  switch (qg8_classify_security(first, second))
  {
    case QG8_SECURITY_UNSECURED: return BDM_RC_OK;
    case QG8_SECURITY_SECURED: return BDM_RC_SECURED;
    default: return BDM_RC_NO_CONNECTION;
  }
}
#endif

//! HCS08/RS08 -  Read block of data from memory
//!
//! @note
//!  command_buffer                       \n
//!  - [2]    = element size/mode        \n
//!  - [3]    = # of bytes               \n
//!  - [4..7] = address [MSB ignored]
//!
//! @return
//!    == \ref BDM_RC_OK => success      \n
//!    != \ref BDM_RC_OK => error        \n
//!                                      \n
//!  commandBuffer                       \n
//!  - [1..N]  = data read
//!
uint8_t _cmd_usbdm_read_mem(uint8_t* command_buffer) 
{
  uint8_t mode = command_buffer[2];
  uint8_t  count      = command_buffer[3];
  uint8_t addr_h      = command_buffer[6];
  uint8_t addr_l      = command_buffer[7];
  uint16_t addr       = (uint16_t)((addr_h<<8) | addr_l);
  uint8_t  *data_ptr  = command_buffer+1;

  if (count > MAX_COMMAND_SIZE-1)
  {
    return BDM_RC_ILLEGAL_PARAMS; // requested block + status is too long to fit into the buffer
  }

#if USBDM_READ_ONLY
  uint8_t security_status = qg8_preservation_read_check(addr, count);
  if (security_status != BDM_RC_OK)
    return security_status;
#endif

  response_size = (uint8_t)(count + 1u);

  if (mode & MS_FAST)
  {
    // Not supported (yet)
    return BDM_RC_FEATURE_NOT_SUPPORTED;
  }
  else
  {
    while (count > 0)
    {
      bdm_cmd_read_byte((uint8_t)(addr>>8), (uint8_t)(addr&0xFF), data_ptr);
      if (bdm_has_error()) return BDM_RC_BKGD_TIMEOUT;

      count--;        // decrement count of bytes
      data_ptr++;     // increment buffer pointer
      addr++;         // increment memory address
    }
  }

  return BDM_RC_OK;
}