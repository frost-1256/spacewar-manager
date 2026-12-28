/* SPDX-License-Identifier: MIT
 *
 * Interface of \\.\EpiHaptics. All requests are METHOD_BUFFERED. Since driver 1.0.0.3 the user
 * who is logged on at the device may open it; before that, only SYSTEM and administrators.
 * Include <windows.h> and <winioctl.h>, or <ntddk.h>, first.
 */
#pragma once

#define EPIHAPTICS_DEVICE_NAME  L"\\Device\\EpiHaptics"
#define EPIHAPTICS_LINK_NAME    L"\\DosDevices\\EpiHaptics"
#define EPIHAPTICS_USER_PATH    L"\\\\.\\EpiHaptics"

#define EPIHAP_VERSION          1u
#define EPIHAP_PERIPHERALS      3u          /* 0: HAP_CFG 0xF000, 1: HAP_PTN 0xF100, 2: HAP_BOOST 0xF200 */
#define EPIHAP_FIFO_MAX         256u

#define EPIHAP_CODE(function, access) CTL_CODE(0x8E63u, 0x800u + (function), METHOD_BUFFERED, access)

/* out: EPIHAP_PROBE_RESULT. Never writes to the PMIC. The request succeeds if the gate is closed, too. */
#define IOCTL_EPIHAP_PROBE          EPIHAP_CODE(0, FILE_READ_ACCESS)
/* out: EPIHAP_STATUS. No hardware access. */
#define IOCTL_EPIHAP_STATUS         EPIHAP_CODE(1, FILE_READ_ACCESS)
/* Stops the motor before it returns. */
#define IOCTL_EPIHAP_STOP           EPIHAP_CODE(2, FILE_WRITE_ACCESS)

/* No probe is needed before the first play: the driver checks the hardware by itself, and refuses if
 * anything is not as expected.
 * The three play requests return as soon as the motor has started; the driver stops it. A new one
 * replaces the one that is playing. They fail with
 *   ERROR_ACCESS_DENIED (STATUS_ACCESS_DENIED)          the write gate is closed, see Blocked
 *   ERROR_BUSY (STATUS_DEVICE_BUSY)                     the motor has to rest, see RetryMs
 *   ERROR_INVALID_PARAMETER (STATUS_INVALID_PARAMETER)  a value is out of range
 *   ERROR_IO_DEVICE (STATUS_IO_DEVICE_ERROR)            see LastError */
/* in: EPIHAP_DIRECT */
#define IOCTL_EPIHAP_PLAY_DIRECT    EPIHAP_CODE(3, FILE_WRITE_ACCESS)
/* in: EPIHAP_EFFECT */
#define IOCTL_EPIHAP_PLAY_EFFECT    EPIHAP_CODE(4, FILE_WRITE_ACCESS)
/* in: EPIHAP_FIFO */
#define IOCTL_EPIHAP_PLAY_FIFO      EPIHAP_CODE(5, FILE_WRITE_ACCESS)

/* Continuous vibration at 1250 mV or less (code 25; the limit is 1270 mV). */
typedef struct _EPIHAP_DIRECT {
    ULONG DurationMs;                       /* 1..2000 */
    ULONG StrengthPct;                      /* 1..100 */
} EPIHAP_DIRECT;

#define EPIHAP_EFFECT_TICK      0u
#define EPIHAP_EFFECT_CLICK     1u
#define EPIHAP_EFFECT_HEAVY     2u
#define EPIHAP_EFFECT_DOUBLE    3u
#define EPIHAP_EFFECT_THUD      4u
#define EPIHAP_EFFECT_DTS0      5u          /* effect_0..5 of the device tree: 5..10 */
#define EPIHAP_EFFECT_COUNT     11u

typedef struct _EPIHAP_EFFECT {
    ULONG Effect;                           /* EPIHAP_EFFECT_* */
    ULONG StrengthPct;                      /* 1..100, scales the voltage */
    ULONG VmaxMv;                           /* 0: preset (at most 3600). Up to 9150 for pulses up to 50 ms, with a rest of
                                             * 20 pulse lengths before each. */
} EPIHAP_EFFECT;

/* Length of one FIFO sample. 170 Hz: one period of the motor is 5880 us. */
#define EPIHAP_RATE_PERIOD      0u          /* 5880 us, amplitude of a resonant drive */
#define EPIHAP_RATE_PERIOD_2    1u          /* 2940 us */
#define EPIHAP_RATE_PERIOD_4    2u          /* 1470 us */
#define EPIHAP_RATE_PERIOD_8    3u          /* 735 us */
#define EPIHAP_RATE_8KHZ        8u          /* 125 us, the waveform itself */

typedef struct _EPIHAP_FIFO {
    ULONG Rate;                             /* EPIHAP_RATE_* */
    ULONG StrengthPct;                      /* 1..100, scales the voltage */
    ULONG VmaxMv;                           /* 0: 3600. Limits as in EPIHAP_EFFECT */
    ULONG Count;                            /* 1..256, at most 500 ms */
    signed char Samples[EPIHAP_FIFO_MAX];   /* the whole structure has to be passed */
} EPIHAP_FIFO;

/* Blocked: why nothing may be written. 0: SAFE_TO_DRIVE. */
#define EPIHAP_BLOCK_NOT_PROBED     0x0001u
#define EPIHAP_BLOCK_MAP            0x0002u
#define EPIHAP_BLOCK_VERSION        0x0004u /* not arbiter version 5 */
#define EPIHAP_BLOCK_NO_APID        0x0008u
#define EPIHAP_BLOCK_OWNER          0x0010u /* HAP_CFG or HAP_PTN is not owned by EE 0 */
#define EPIHAP_BLOCK_AMBIGUOUS      0x0020u /* several APIDs to choose from */
#define EPIHAP_BLOCK_READ           0x0040u
#define EPIHAP_BLOCK_CFG_ID         0x0080u /* HAP_CFG is not 0x15/0x0A */
#define EPIHAP_BLOCK_PTN_ID         0x0100u
#define EPIHAP_BLOCK_BOOST_ID       0x0200u
#define EPIHAP_BLOCK_BAD_OVERRIDE   0x0400u /* Parameters\PatternId or BoostId is not an ID */
#define EPIHAP_BLOCK_REVISION       0x0800u
#define EPIHAP_BLOCK_BOOST_FOLLOW   0x1000u /* the boost converter does not follow HAP_CFG */

#define EPIHAP_FLAG_POWERED     0x1u
#define EPIHAP_FLAG_PLAYING     0x2u
#define EPIHAP_NO_APID          0xFFFFFFFFu

typedef struct _EPIHAP_PERIPHERAL {
    ULONG Ppid;
    ULONG Apid;                             /* EPIHAP_NO_APID: not found */
    ULONG Owner;                            /* EE that may write, EPIHAP_NO_APID: not found */
    ULONG MapEntries;
    ULONG OwnedEntries;
    ULONG Id;                               /* PERPH_TYPE << 8 | PERPH_SUBTYPE */
    ULONG ExpectedId;                       /* 0: unusable override */
    ULONG Revision;                         /* REVISION2 << 8 | REVISION1 */
} EPIHAP_PERIPHERAL;

typedef struct _EPIHAP_STATUS {
    ULONG Version;                          /* EPIHAP_VERSION */
    ULONG Flags;
    ULONG Blocked;                          /* EPIHAP_BLOCK_* */
    ULONG ArbiterVersion;
    EPIHAP_PERIPHERAL Peripherals[EPIHAP_PERIPHERALS];
    ULONG LastError;                        /* HwError in src/core/haptics_hw.hxx */
    ULONG LastLimit;                        /* PlanError in src/core/play_plan.hxx */
    ULONG LastBusError;                     /* SpmiStatus in src/core/spmi_arb.hxx */
    ULONG LastBusRegister;                  /* 0xF000..0xF2FF */
    ULONG LastFault;                        /* HAP_CFG FAULT_STATUS */
    ULONG RetryMs;                          /* valid after ERROR_BUSY */
    ULONG Plays;
    ULONG TimedStops;                       /* the time was up */
    ULONG RequestedStops;
    ULONG WatchdogStops;                    /* the backstop had to step in: should stay 0 */
    ULONG BusReads;
    ULONG BusWrites;                        /* 0 until something was played or stopped */
    ULONG BusErrors;
} EPIHAP_STATUS;

typedef struct _EPIHAP_PROBE_RESULT {
    EPIHAP_STATUS Status;
    ULONG Valid[EPIHAP_PERIPHERALS];        /* bit n: registers 8n..8n+7 were read */
    UCHAR Registers[EPIHAP_PERIPHERALS][256];
} EPIHAP_PROBE_RESULT;
