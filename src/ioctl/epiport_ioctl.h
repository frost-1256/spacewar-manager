/* SPDX-License-Identifier: MIT
 *
 * Interface of \\.\EpiPort. All requests are METHOD_BUFFERED. SYSTEM, administrators and the user
 * who is logged on at the device may open it.
 * Include <windows.h> and <winioctl.h>, or <ntddk.h>, first.
 */
#pragma once

#define EPIPORT_DEVICE_NAME     L"\\Device\\EpiPort"
#define EPIPORT_LINK_NAME       L"\\DosDevices\\EpiPort"
#define EPIPORT_USER_PATH       L"\\\\.\\EpiPort"

#define EPIPORT_VERSION         7u          /* 2: rate sign, UCSI trace; 3: UCSI events; 4: FLAG_REPLUG;
                                             * 5: temperatures, wireless;
                                             * 6: EpiPmicGlink; 7: reasons of reverse charging */

#define EPIPORT_CODE(function, access) CTL_CODE(0x8E64u, 0x800u + (function), METHOD_BUFFERED, access)

/* out: EPIPORT_PROBE_RESULT. Only reads. Succeeds if something is blocked, too. */
#define IOCTL_EPIPORT_PROBE         EPIPORT_CODE(0, FILE_READ_ACCESS)
/* out: EPIPORT_STATUS. Reads the battery, and after START_UCSI the connector. */
#define IOCTL_EPIPORT_STATUS        EPIPORT_CODE(1, FILE_READ_ACCESS)
/* in: EPIPORT_CHARGE. ERROR_ACCESS_DENIED: blocked, see Blocked[]. ERROR_NOT_READY: the battery is too low for bypass. */
#define IOCTL_EPIPORT_SET_CHARGE    EPIPORT_CODE(2, FILE_WRITE_ACCESS)
/* in: EPIPORT_ROLE. ERROR_ACCESS_DENIED: blocked, see Blocked[]. */
#define IOCTL_EPIPORT_SET_ROLE      EPIPORT_CODE(3, FILE_WRITE_ACCESS)
/* Starts the UCSI mailbox like the Android driver does (PPM_RESET, notification enable, GET_*) and reads
 * the connector: this unlocks the USB-C telemetry and the role "auto". It sends commands, so it is not
 * part of the probe. It does not ask for another role or power contract. Every request starts anew. */
#define IOCTL_EPIPORT_START_UCSI    EPIPORT_CODE(4, FILE_WRITE_ACCESS)

/* out: EPIPORT_THERMAL. Only reads the TSENS registers. Succeeds if nothing is usable, too: see Valid. */
#define IOCTL_EPIPORT_THERMAL       EPIPORT_CODE(5, FILE_READ_ACCESS)
/* out: EPIPORT_WLS_PROBE_RESULT. Opens the GLINK channel PMIC_LOGS_ADSP_APPS, sends requests that only ask, and
 * closes it again. Takes up to about 10 s. Succeeds if nobody answers, too. */
#define IOCTL_EPIPORT_WLS_PROBE     EPIPORT_CODE(6, FILE_WRITE_ACCESS)
/* in: ULONG, 1 on, 0 off. Reverse wireless charging. ERROR_ACCESS_DENIED: blocked; ERROR_NOT_READY: the battery is
 * below 25 % or 3650 mV; ERROR_BUSY: too warm (battery above 45 degrees C, SoC above 85); ERROR_BAD_COMMAND: there is
 * power from USB or from a wireless charger. ReverseRefused tells the reason exactly.
 * A USB-PD charger that is plugged in while this is on can switch the phone off at once (seen on the phone). The driver looks once a
 * second, which may be too late for that. */
#define IOCTL_EPIPORT_SET_REVERSE   EPIPORT_CODE(7, FILE_WRITE_ACCESS)

/* Index of Blocked[]. A capability is SAFE if its value is 0. */
#define EPIPORT_CAP_TELEMETRY       0u
#define EPIPORT_CAP_CHARGE          1u      /* limit, bypass */
#define EPIPORT_CAP_CURRENT         2u      /* current limit in mA */
#define EPIPORT_CAP_ROLE            3u      /* host, device */
#define EPIPORT_CAP_AUTO_ROLE       4u
#define EPIPORT_CAP_THERMAL         5u
#define EPIPORT_CAP_REVERSE         6u      /* reverse wireless charging */
#define EPIPORT_CAPS                7u

#define EPIPORT_BLOCK_NOT_PROBED    0x001u
#define EPIPORT_BLOCK_NO_INTERFACE  0x002u  /* the device interface is not there or not enabled */
#define EPIPORT_BLOCK_REQUEST       0x004u  /* a read request failed, see LastStatus */
#define EPIPORT_BLOCK_BAD_DATA      0x008u  /* an answer has the wrong size or impossible values */
#define EPIPORT_BLOCK_NO_BATTERY    0x010u
#define EPIPORT_BLOCK_NO_EFFECT     0x020u  /* the battery kept charging although charging was stopped */
#define EPIPORT_BLOCK_NO_SCALE      0x040u  /* Parameters\FullScaleMa is not set; not needed with EpiPmicGlink */
#define EPIPORT_BLOCK_UCSI          0x080u  /* UCSI not started yet, or it does not answer */
#define EPIPORT_BLOCK_NOT_TESTED    0x100u  /* IOCTL_EPIPORT_WLS_PROBE has not run in this session */
#define EPIPORT_BLOCK_NO_CHANNEL    0x200u  /* PMIC_LOGS_ADSP_APPS could not be opened */
#define EPIPORT_BLOCK_NO_ANSWER     0x400u  /* the firmware does not answer for this */

#define EPIPORT_CHARGE_NORMAL       0u
#define EPIPORT_CHARGE_LIMIT        1u
#define EPIPORT_CHARGE_BYPASS       2u

typedef struct _EPIPORT_CHARGE {
    ULONG Mode;                     /* EPIPORT_CHARGE_* */
    ULONG LimitPct;                 /* 50..100, only for LIMIT */
    ULONG HysteresisPct;            /* 1..20, 0: 5; only for LIMIT */
    ULONG MaxCurrentMa;             /* 500..6500, 0: no limit */
} EPIPORT_CHARGE;

#define EPIPORT_ROLE_DEFAULT        0u      /* what Windows had before the first request */
#define EPIPORT_ROLE_AUTO           1u
#define EPIPORT_ROLE_HOST           2u
#define EPIPORT_ROLE_DEVICE         3u

#define EPIPORT_ROLE_NO_DEVICE      0x1u    /* only for AUTO: no device role when a PC is attached */

typedef struct _EPIPORT_ROLE {
    ULONG Mode;                     /* EPIPORT_ROLE_* */
    ULONG Flags;
} EPIPORT_ROLE;

/* Flags of EPIPORT_STATUS */
#define EPIPORT_FLAG_CHARGE_PAUSED  0x001u  /* this driver keeps the battery from charging now */
#define EPIPORT_FLAG_LOW_BATTERY    0x002u  /* below 15 % or 3550 mV: charging is never paused */
#define EPIPORT_FLAG_FAILSAFE       0x004u  /* no usable battery data: normal charging */
#define EPIPORT_FLAG_EFFECT_SEEN    0x008u  /* charging stopped when it was told to */
#define EPIPORT_FLAG_ONLINE         0x010u  /* external power */
#define EPIPORT_FLAG_CHARGING       0x020u
#define EPIPORT_FLAG_ATTACHED       0x040u  /* USB-C partner */
#define EPIPORT_FLAG_SOURCING       0x080u  /* the phone supplies VBUS */
#define EPIPORT_FLAG_ROLE_RETRY     0x100u  /* the controller has not taken the role yet */

#define EPIPORT_FLAG_REPLUG         0x200u  /* external power, but UCSI sees nobody: normal after a cold start,
                                             * until the cable is plugged in again. AUTO keeps the role. */
#define EPIPORT_FLAG_REVERSE        0x400u  /* reverse wireless charging is on */
/* LastReverseStop, ReverseRefused, ReverseBlocker */
#define EPIPORT_REVERSE_NONE        0u
#define EPIPORT_REVERSE_LOW_BATTERY 1u
#define EPIPORT_REVERSE_HOT_BATTERY 2u
#define EPIPORT_REVERSE_HOT_SOC     3u
#define EPIPORT_REVERSE_NO_DATA     4u      /* a value that is needed cannot be read */
#define EPIPORT_REVERSE_FIRMWARE    5u      /* the firmware has ended it */
#define EPIPORT_REVERSE_USB         6u      /* power from USB */
#define EPIPORT_REVERSE_WIRELESS    7u      /* the phone is on a wireless charger */
#define EPIPORT_REVERSE_USER        8u      /* switched off on request */
#define EPIPORT_REVERSE_FLASH       10u     /* rear flash or torch is active */
#define EPIPORT_REVERSE_SUSPEND     9u      /* sleep, shutdown or unload */

#define EPIPORT_FLAG_EPIPMIC        0x800u  /* EpiPmicGlink.sys is there, not qcpmicglink */

/* Valid of EPIPORT_STATUS: which groups of values can be used */
#define EPIPORT_VALID_BATTERY       0x01u   /* SocPct .. CycleCount */
#define EPIPORT_VALID_RATE          0x02u   /* RateMw, CurrentMa */
#define EPIPORT_VALID_TEMP          0x04u
#define EPIPORT_VALID_USB           0x08u   /* Partner .. ChargerType */
#define EPIPORT_VALID_CONTRACT      0x10u   /* ContractMv, ContractMa */
#define EPIPORT_VALID_VBUS          0x20u   /* VbusMv, IbusMa, InputMw, AdapterType; only with EpiPmicGlink */
#define EPIPORT_VALID_ROLE          0x40u   /* UrsMode, UrsRole */
#define EPIPORT_VALID_WIRELESS      0x80u   /* Wireless*, Tx*; only with EpiPmicGlink */

/* ChargerType. UCSI does not tell SDP from an unknown default source, nor DCP from CDP. */
#define EPIPORT_CHARGER_NONE        0u
#define EPIPORT_CHARGER_USB         1u      /* USB default current, SDP */
#define EPIPORT_CHARGER_BC12        2u      /* DCP or CDP */
#define EPIPORT_CHARGER_TYPEC_1A5   3u
#define EPIPORT_CHARGER_TYPEC_3A    4u
#define EPIPORT_CHARGER_PD          5u
#define EPIPORT_CHARGER_PPS         6u
#define EPIPORT_CHARGER_OTG         7u      /* the phone is the source */

#define EPIPORT_PARTNER_NONE        0u
#define EPIPORT_PARTNER_PERIPHERAL  1u
#define EPIPORT_PARTNER_PC          2u
#define EPIPORT_PARTNER_CHARGER     3u
#define EPIPORT_PARTNER_OTHER       4u      /* audio or debug accessory */
#define EPIPORT_PARTNER_UNKNOWN     5u      /* connected, but of no known type */

typedef struct _EPIPORT_STATUS {
    ULONG Version;                  /* EPIPORT_VERSION */
    ULONG Flags;                    /* EPIPORT_FLAG_* */
    ULONG Valid;                    /* EPIPORT_VALID_* */
    ULONG Blocked[EPIPORT_CAPS];    /* EPIPORT_BLOCK_* */
    /* battery */
    ULONG SocPct;
    ULONG VoltageMv;
    LONG  RateMw;                   /* > 0: charging, whatever the sign of the firmware */
    LONG  CurrentMa;                /* RateMw / VoltageMv */
    LONG  TempDeciC;                /* 0.1 degrees C */
    ULONG RemainingMwh;
    ULONG FullMwh;
    ULONG DesignMwh;
    ULONG CycleCount;
    /* USB-C */
    ULONG Partner;                  /* EPIPORT_PARTNER_* */
    ULONG ChargerType;              /* EPIPORT_CHARGER_* */
    ULONG ContractMv;
    ULONG ContractMa;
    ULONG VbusMv;
    ULONG IbusMa;
    ULONG RoleMode;                 /* EPIPORT_ROLE_* */
    ULONG RoleFlags;
    ULONG UrsMode;                  /* 1 host, 2 device, 3 automatic, 4 none */
    ULONG UrsRole;                  /* 0 none, 1 host, 2 device */
    /* charge policy */
    EPIPORT_CHARGE Policy;
    ULONG AppliedPct;               /* charge rate this driver has set; 100: normal */
    /* counters */
    ULONG ReadRequests;
    ULONG WriteRequests;            /* 0 until a policy or role was set */
    ULONG FailedRequests;
    ULONG FloorTrips;               /* low battery ended a pause */
    ULONG FailsafeTrips;
    LONG  LastStatus;               /* NTSTATUS of the last failed request */
    ULONG LastCode;                 /* its I/O control code */
    /* reverse charging */
    ULONG ReverseStops;             /* ended for safety or by the firmware */
    ULONG LastReverseStop;          /* EPIPORT_REVERSE_*, why it was switched off the last time */
    /* only with EpiPmicGlink, see Valid */
    ULONG InputMw;                  /* VbusMv * IbusMa */
    ULONG AdapterType;              /* number of the firmware */
    ULONG WirelessOnline;           /* the phone is on a wireless charger */
    ULONG WirelessMv, WirelessMa;   /* 0 if not online */
    ULONG WirelessType;             /* number of the firmware */
    ULONG TxOn;                     /* reverse charging as the firmware sees it */
    ULONG TxMv, TxMa;               /* 0 if off */
    ULONG TxStatus, TxFod;          /* numbers of the firmware; 0 if off */
    ULONG ChargeMaxMa;              /* highest battery current, 0: not known */
    ULONG UsbOnline;                /* with VbusMv */
    /* reverse charging */
    ULONG ReverseRefused;           /* EPIPORT_REVERSE_*, why the last request for "on" failed; 0: it did not */
    ULONG ReverseBlocker;           /* EPIPORT_REVERSE_*, why it could not be switched on now; 0 while it is on */
    ULONG ReverseStopUsbMv;         /* USB voltage at the last stop because of USB */
} EPIPORT_STATUS;

/* Index of Interfaces[] */
#define EPIPORT_IF_BATTERY          0u      /* {f4116444-4837-49a5-b2c7-433fe501f2aa} qcpmicglink, battery manager */
#define EPIPORT_IF_UCSI             1u      /* {bc8ef524-7dd5-4b44-8846-078f3f43febc} qcpmicglink, UCSI mailbox */
#define EPIPORT_IF_URS              2u      /* {5e837b9c-19ba-43fc-b8dd-849e6293e543} UrsCx, role switch */
#define EPIPORT_IF_MINICLASS        3u      /* {6c7ff145-be42-4ed4-adf1-2ecd06ef23b7} battery miniclass, not used */
#define EPIPORT_IF_USBC             4u      /* {86261f2e-b53a-4a26-8f26-327900331cf8} qcusbcucsi, not used */
#define EPIPORT_IF_USBC_PHY         5u      /* {bc289d6f-6a67-4c83-b84f-68e05f68998a} qcusbcucsi, not used */
#define EPIPORT_IF_EPIPMIC          6u      /* {5b0e0c8e-6d43-4c0b-9e0f-3a2d7c51e4b6} EpiPmicGlink */
#define EPIPORT_INTERFACES          7u

/* Index of Ucsi[]: the last run of each command */
#define EPIPORT_UCSI_RESET          0u
#define EPIPORT_UCSI_NOTIFICATION   1u
#define EPIPORT_UCSI_CAPABILITY     2u
#define EPIPORT_UCSI_CONNECTOR_CAP  3u
#define EPIPORT_UCSI_CONNECTOR      4u
#define EPIPORT_UCSI_PDO            5u
#define EPIPORT_UCSI_ERROR          6u
#define EPIPORT_UCSI_ALL_NOTIFY     7u      /* only if there is power but no partner */
#define EPIPORT_UCSI_SLOTS          8u
#define EPIPORT_UCSI_EVENTS         64u

typedef struct _EPIPORT_UCSI_TRACE {
    ULONG CommandLow, CommandHigh;  /* CONTROL */
    ULONG Result;                   /* 0 not run, 1 done, 2 read failed, 3 write failed, 4 no version, 5 busy,
                                     * 6 timeout, 7 error or not supported */
    ULONG Cci;                      /* when the command was complete, before the acknowledge */
    UCHAR Message[16];              /* MESSAGE IN at that time */
} EPIPORT_UCSI_TRACE;

/* What happened during the last START_UCSI, until the log was full */
typedef struct _EPIPORT_UCSI_EVENT {
    ULONG AtMs;                     /* sum of the waits before */
    ULONG Write;                    /* 1: a command was sent; 0: CCI has changed */
    ULONG Value;                    /* CONTROL (low half) or CCI */
} EPIPORT_UCSI_EVENT;

typedef struct _EPIPORT_PROBE_RESULT {
    EPIPORT_STATUS Status;
    ULONG Interfaces[EPIPORT_INTERFACES];   /* 1: enabled */
    ULONG RawStatus[5];             /* answer of 0x80090FA8 */
    ULONG RawInfo[9];               /* answer of 0x80090FAC, level 0: BATTERY_INFORMATION */
    ULONG RawTemperature;           /* level 2 */
    ULONG RatePositiveCharges;      /* Parameters\RatePositiveCharges: how RawStatus[3] is read */
    EPIPORT_UCSI_TRACE Ucsi[EPIPORT_UCSI_SLOTS];
    ULONG UcsiEventCount;
    EPIPORT_UCSI_EVENT UcsiEvents[EPIPORT_UCSI_EVENTS];
    ULONG RawUcsiValid;
    UCHAR RawUcsi[48];              /* answer of 0x80330FA4: UCSI mailbox as it is */
} EPIPORT_PROBE_RESULT;

/* Sensors 0..14: TSENS0, 15..26: TSENS1 */
#define EPIPORT_SENSORS             27u
#define EPIPORT_SENSOR_CPU_LITTLE   1u      /* 4 cores, 2 of the cluster */
#define EPIPORT_SENSOR_CPU_BIG      7u      /* 2 for each of the cores 4..7 */
#define EPIPORT_SENSOR_GPU          16u     /* 2 */
#define EPIPORT_SENSOR_DDR          21u

/* Index of Group[] */
#define EPIPORT_GROUP_AOSS          0u
#define EPIPORT_GROUP_CPU_LITTLE    1u
#define EPIPORT_GROUP_CPU_BIG       2u
#define EPIPORT_GROUP_GPU           3u
#define EPIPORT_GROUP_NPU           4u
#define EPIPORT_GROUP_VIDEO         5u
#define EPIPORT_GROUP_DDR           6u
#define EPIPORT_GROUP_MODEM         7u
#define EPIPORT_GROUP_CAMERA        8u
#define EPIPORT_GROUPS              9u

typedef struct _EPIPORT_THERMAL {
    ULONG Version;                  /* EPIPORT_VERSION */
    ULONG Valid;                    /* bit n: sensor n */
    ULONG GroupValid;               /* bit n: group n */
    LONG  HottestDeciC;             /* only if Valid is not 0 */
    LONG  Group[EPIPORT_GROUPS];    /* the hottest sensor of each, 0.1 degrees C */
    LONG  DeciC[EPIPORT_SENSORS];
    ULONG Raw[EPIPORT_SENSORS];     /* TM_Sn_STATUS */
    ULONG Ctrl[2];                  /* SROT + 4 of both controllers */
    ULONG Trdy[2];                  /* TM + 0xE4 */
} EPIPORT_THERMAL;

#define EPIPORT_WLS_QUERIES         10u
#define EPIPORT_WLS_FRAMES          16u

typedef struct _EPIPORT_WLS_QUERY {
    ULONG Owner, Opcode, Property;
    ULONG Result;                   /* 0 not sent, 1 answer, 2 no answer, 3 sending failed, 4 the firmware refused */
    ULONG Value;                    /* of the property; for owner 0x800D the size of the answer */
    ULONG Code;                     /* ret_code */
} EPIPORT_WLS_QUERY;

typedef struct _EPIPORT_WLS_FRAME {
    ULONG AtMs;                     /* since the start of the probe */
    ULONG Size;
    UCHAR Data[32];                 /* the first bytes */
} EPIPORT_WLS_FRAME;

typedef struct _EPIPORT_WLS_PROBE_RESULT {
    ULONG Version;
    ULONG Blocked;                  /* EPIPORT_BLOCK_*, 0: reverse charging can be used */
    LONG  OpenStatus;               /* NTSTATUS. STATUS_IO_TIMEOUT: the firmware did not open its side */
    LONG  CloseStatus;
    ULONG ConnectedMs;
    ULONG Milliseconds;             /* for everything */
    EPIPORT_WLS_QUERY Queries[EPIPORT_WLS_QUERIES];
    ULONG FrameCount;               /* everything that came in; only the first ones are kept */
    EPIPORT_WLS_FRAME Frames[EPIPORT_WLS_FRAMES];
} EPIPORT_WLS_PROBE_RESULT;
