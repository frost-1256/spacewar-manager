/* SPDX-License-Identifier: MIT
 *
 * Interface of \\.\EpiFlash. All requests are METHOD_BUFFERED. SYSTEM, administrators and the user who is
 * logged on at the device may open it. Include <windows.h> and <winioctl.h>, or <ntddk.h>, first.
 */
#pragma once

#define EPIFLASH_DEVICE_NAME    L"\\Device\\EpiFlash"
#define EPIFLASH_LINK_NAME      L"\\DosDevices\\EpiFlash"
#define EPIFLASH_USER_PATH      L"\\\\.\\EpiFlash"

#define EPIFLASH_VERSION        1u
#define EPIFLASH_CHANNELS       4u

#define EPIFLASH_CODE(function, access) CTL_CODE(0x8E65u, 0x800u + (function), METHOD_BUFFERED, access)

/* out: EPIFLASH_PROBE_RESULT. Checks everything again. Never writes to the PMIC. Succeeds if the gate is closed, too. */
#define IOCTL_EPIFLASH_PROBE    EPIFLASH_CODE(0, FILE_READ_ACCESS)
/* out: EPIFLASH_STATUS. The same without the register dump. Never writes to the PMIC. */
#define IOCTL_EPIFLASH_STATUS   EPIFLASH_CODE(1, FILE_READ_ACCESS)
/* Switches the light off before it returns. Writes nothing if it is off already. */
#define IOCTL_EPIFLASH_OFF      EPIFLASH_CODE(2, FILE_WRITE_ACCESS)

/* The driver checks the hardware by itself before each of these two. They return as soon as the light is on; the
 * driver switches it off. A new request replaces the light that is on. They fail with
 *   ERROR_ACCESS_DENIED (STATUS_ACCESS_DENIED)          the write gate is closed, see Blocked
 *   ERROR_BUSY (STATUS_DEVICE_BUSY)                     the LED has to rest after a flash, see RetryMs
 *   ERROR_INVALID_PARAMETER (STATUS_INVALID_PARAMETER)  a value is out of range
 *   ERROR_IO_DEVICE (STATUS_IO_DEVICE_ERROR)            see LastError and LastFault */
/* in: EPIFLASH_TORCH */
#define IOCTL_EPIFLASH_TORCH    EPIFLASH_CODE(3, FILE_WRITE_ACCESS)
/* in: EPIFLASH_FLASH */
#define IOCTL_EPIFLASH_FLASH    EPIFLASH_CODE(4, FILE_WRITE_ACCESS)

/* All currents are for the LED: the sum of channels 0 and 3, which share it equally. Channels 1 and 2 have no LED and
 * are never switched on. (1.0.0.1 switched on all four, which the PMIC refused.) */
#define EPIFLASH_TORCH_MAX_MA   300u
#define EPIFLASH_FLASH_MIN_MA   100u
#define EPIFLASH_FLASH_MAX_MA   1000u
#define EPIFLASH_FLASH_MIN_MS   10u
#define EPIFLASH_FLASH_MAX_MS   500u

/* Goes off by itself after TORCH_LIMIT_MS, on a fault, when the display goes off, and with sleep, shutdown and removal. */
#define EPIFLASH_TORCH_LIMIT_MS 600000u
typedef struct _EPIFLASH_TORCH {
    ULONG CurrentMa;                        /* 1..300, in steps of 10, rounded down; less than 10 gives 10 */
} EPIFLASH_TORCH;

typedef struct _EPIFLASH_FLASH {
    ULONG CurrentMa;                        /* 100..1000, in steps of 25, rounded down */
    ULONG DurationMs;                       /* 10..500 */
} EPIFLASH_FLASH;

/* Blocked: why the light may not be switched on. 0: SAFE_TO_DRIVE. */
#define EPIFLASH_BLOCK_NOT_PROBED   0x0001u
#define EPIFLASH_BLOCK_MAP          0x0002u
#define EPIFLASH_BLOCK_VERSION      0x0004u /* not arbiter version 5 */
#define EPIFLASH_BLOCK_NO_APID      0x0008u
#define EPIFLASH_BLOCK_OWNER        0x0010u /* not owned by EE 0 */
#define EPIFLASH_BLOCK_AMBIGUOUS    0x0020u /* several APIDs to choose from */
#define EPIFLASH_BLOCK_READ         0x0040u
#define EPIFLASH_BLOCK_ID           0x0080u /* not type 0x18, subtype 0x07 */
/* These two may pass. They still let IOCTL_EPIFLASH_OFF switch off a light that is on. */
#define EPIFLASH_BLOCK_FAULT        0x0100u /* any bit in STATUS1..3, or the fault interrupt */
#define EPIFLASH_BLOCK_REVERSE      0x0400u /* reverse wireless charging is active */
#define EPIFLASH_BLOCK_IN_USE       0x0200u /* the module or a channel is on, and not by this driver */

#define EPIFLASH_FLAG_POWERED   0x1u
#define EPIFLASH_FLAG_LIVE      0x2u        /* the registers in the status were read for this request */

#define EPIFLASH_MODE_OFF       0u
#define EPIFLASH_MODE_TORCH     1u
#define EPIFLASH_MODE_FLASH     2u

#define EPIFLASH_NO_APID        0xFFFFFFFFu

typedef struct _EPIFLASH_STATUS {
    ULONG Version;                          /* EPIFLASH_VERSION */
    ULONG Flags;
    ULONG Mode;                             /* EPIFLASH_MODE_* */
    ULONG Blocked;                          /* EPIFLASH_BLOCK_* */
    ULONG ArbiterVersion;
    ULONG Ppid;
    ULONG Apid;                             /* EPIFLASH_NO_APID: not found */
    ULONG Owner;                            /* EE that may write, EPIFLASH_NO_APID: not found */
    ULONG MapEntries;
    ULONG OwnedEntries;
    ULONG Id;                               /* PERPH_TYPE << 8 | PERPH_SUBTYPE */
    ULONG ExpectedId;
    ULONG Revision;                         /* REVISION2 << 8 | REVISION1 */
    ULONG CurrentMa;                        /* of the LED, as set up; 0: off */
    ULONG RemainingMs;
    /* Registers, valid with FLAG_LIVE */
    ULONG Fault;                            /* STATUS1 | STATUS2 << 8 | STATUS3 << 16 | INT_RT_STS << 24 */
    UCHAR ModuleEnable;
    UCHAR ChannelEnable;
    UCHAR Resolution;
    UCHAR Reserved;
    UCHAR Timer[EPIFLASH_CHANNELS];
    UCHAR Target[EPIFLASH_CHANNELS];
    UCHAR Strobe[EPIFLASH_CHANNELS];
    ULONG LastFault;                        /* like Fault, the last one that was not 0 while the light was on */
    ULONG LastError;                        /* HwError in src/core/flash_hw.hxx */
    ULONG LastBusError;                     /* SpmiStatus in src/core/spmi_arb.hxx */
    ULONG LastBusRegister;                  /* 0xEE00..0xEEFF */
    ULONG RetryMs;                          /* valid after ERROR_BUSY */
    ULONG Lights;
    ULONG TimedStops;                       /* the time was up */
    ULONG RequestedStops;
    ULONG FaultStops;                       /* the supervision of the torch found a fault */
    ULONG PowerStops;                       /* the display went off */
    ULONG WatchdogStops;                    /* the backstop had to step in: should stay 0 */
    ULONG BusReads;
    ULONG BusWrites;                        /* 0 until the light was switched on */
    ULONG BusErrors;
} EPIFLASH_STATUS;

typedef struct _EPIFLASH_PROBE_RESULT {
    EPIFLASH_STATUS Status;
    ULONG Valid;                            /* bit n: registers 8n..8n+7 were read */
    UCHAR Registers[256];
} EPIFLASH_PROBE_RESULT;
