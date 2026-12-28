/* SPDX-License-Identifier: MIT
 *
 * Interface of \\.\EpiGlyph. All requests are METHOD_BUFFERED.
 * Include <windows.h> and <winioctl.h>, or <ntddk.h>, first.
 */
#pragma once

#define EPIGLYPH_DEVICE_NAME    L"\\Device\\EpiGlyph"
#define EPIGLYPH_LINK_NAME      L"\\DosDevices\\EpiGlyph"
#define EPIGLYPH_USER_PATH      L"\\\\.\\EpiGlyph"

#define EPIGLYPH_VERSION        1u
#define EPIGLYPH_CHANNELS       18u
#define EPIGLYPH_REGISTERS      0x71u

#define EPIGLYPH_CODE(function, access) CTL_CODE(0x8E61u, 0x800u + (function), METHOD_BUFFERED, access)

/* out: EPIGLYPH_STATUS. No bus access. */
#define IOCTL_EPIGLYPH_STATUS   EPIGLYPH_CODE(0, FILE_READ_ACCESS)
/* out: EPIGLYPH_PROBE. Starts the chip again if it is not running and reads its registers. */
#define IOCTL_EPIGLYPH_PROBE    EPIGLYPH_CODE(1, FILE_READ_ACCESS)
/* in: EPIGLYPH_SET. Takes direct control and shows the levels before it returns. */
#define IOCTL_EPIGLYPH_SET      EPIGLYPH_CODE(2, FILE_WRITE_ACCESS)
/* Gives the LEDs back to the HID LampArray (Windows Dynamic Lighting). */
#define IOCTL_EPIGLYPH_RELEASE  EPIGLYPH_CODE(3, FILE_WRITE_ACCESS)

/* Since driver 1.0.0.2. Both last until the driver is restarted; an older driver answers
 * ERROR_INVALID_FUNCTION.
 * in: ULONG, 1..160. 0 is refused, larger values are clamped. */
#define IOCTL_EPIGLYPH_SET_GLOBAL_CURRENT EPIGLYPH_CODE(4, FILE_WRITE_ACCESS)
/* in: EPIGLYPH_SCALING. */
#define IOCTL_EPIGLYPH_SET_SCALING        EPIGLYPH_CODE(5, FILE_WRITE_ACCESS)
/* out: EPIGLYPH_CURRENTS. No bus access. */
#define IOCTL_EPIGLYPH_GET_CURRENTS       EPIGLYPH_CODE(6, FILE_READ_ACCESS)

/* Since driver 1.0.0.3. out: EPIGLYPH_DIAGNOSTICS. Reads the pin registers, no bus access. */
#define IOCTL_EPIGLYPH_GET_DIAGNOSTICS    EPIGLYPH_CODE(7, FILE_READ_ACCESS)

typedef struct _EPIGLYPH_DIAGNOSTICS {
    ULONG PinMismatches;                    /* a pin was found with another owner */
    ULONG ArbitrationLosses;                /* another master was on the bus */
    ULONG Timeouts;                         /* the time of an operation was used up */
    ULONG MaxStretchUs;                     /* longest wait for SCL */
    ULONG LastFrameUs;                      /* wall clock, interruptions included */
    ULONG MaxFrameUs;
    ULONG RetryInUs;                        /* pause after repeated failures, 0: none */
    ULONG PinsLost;                         /* 1: stopped until a probe or the next D0 entry */
    ULONG FoundCtl[3];                      /* SDA, SCL, EN before the first use, 0: not read yet */
    ULONG Ctl[3];                           /* now; 0xFFFFFFFF: not mapped */
    ULONG Io[3];
} EPIGLYPH_DIAGNOSTICS;

typedef struct _EPIGLYPH_SCALING {
    ULONG Mask;                             /* bit n: channel n */
    UCHAR Scaling[EPIGLYPH_CHANNELS];       /* SL, DC current of one channel */
    UCHAR Reserved[2];
} EPIGLYPH_SCALING;

/* The driver never lets GlobalCurrent * Scaling of a channel exceed GlobalCurrentMax * Stock. */
typedef struct _EPIGLYPH_CURRENTS {
    ULONG GlobalCurrent;
    ULONG GlobalCurrentMax;
    UCHAR Wanted[EPIGLYPH_CHANNELS];        /* as set */
    UCHAR Active[EPIGLYPH_CHANNELS];        /* in the chip, after the limit */
    UCHAR Stock[EPIGLYPH_CHANNELS];
    UCHAR Reserved[2];
} EPIGLYPH_CURRENTS;

typedef struct _EPIGLYPH_SET {
    ULONG Mask;                             /* bit n: channel n; other channels keep their level */
    USHORT Levels[EPIGLYPH_CHANNELS];       /* 0..4095, larger values are clamped */
} EPIGLYPH_SET;

#define EPIGLYPH_FLAG_POWERED       0x01u   /* the device is in D0 */
#define EPIGLYPH_FLAG_READY         0x02u   /* the chip is configured */
#define EPIGLYPH_FLAG_ACKED         0x04u   /* the chip answered at the last start */
#define EPIGLYPH_FLAG_DIRECT        0x08u   /* direct control */
#define EPIGLYPH_FLAG_LAMPARRAY     0x10u   /* the virtual HID device was started */
#define EPIGLYPH_FLAG_AUTONOMOUS    0x20u   /* no HID host controls the lamps */

typedef struct _EPIGLYPH_STATUS {
    ULONG Version;                          /* EPIGLYPH_VERSION */
    ULONG Flags;
    ULONG ChipId;                           /* 0x02 */
    ULONG GlobalCurrent;                    /* GCCR in use, after the limit */
    ULONG LastError;                        /* HwError in src/core/glyph_hw.hxx */
    LONG LastBusError;                      /* I2cStatus in src/core/tlmm_i2c.hxx, kept after it is cured */
    LONG LampArrayStatus;                   /* NTSTATUS of VhfCreate and VhfStart */
    ULONG Transfers;
    ULONG TransferFailures;
    ULONG BusRecoveries;
    ULONG ChipRestarts;
    ULONG HidReports;
    ULONG HidIgnored;
    USHORT Levels[EPIGLYPH_CHANNELS];       /* what the chip shows */
    USHORT DirectLevels[EPIGLYPH_CHANNELS]; /* all zero without direct control */
} EPIGLYPH_STATUS;

typedef struct _EPIGLYPH_PROBE {
    EPIGLYPH_STATUS Status;
    UCHAR Registers[EPIGLYPH_REGISTERS];    /* index = register number */
    UCHAR Valid[(EPIGLYPH_REGISTERS + 7) / 8];
} EPIGLYPH_PROBE;
