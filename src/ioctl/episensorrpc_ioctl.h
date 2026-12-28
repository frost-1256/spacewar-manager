// SPDX-License-Identifier: MIT
// Interface between EpiSensorRpc.sys and user-mode tools. \\.\EpiSensorRpc, administrators and SYSTEM only.
// Unchanged ABI v2 layout from spacewar-sensors/src/episensorrpc_ioctl.h + rpc/smmu_guard.hxx.
#pragma once
#include <cstdint>

namespace epi {
namespace smmu {

inline constexpr uint32_t kStreams = 4;

struct Stream {
    uint32_t sid, blockers;  // 0: safe
    uint32_t matches, index, smr, s2cr, bank, bankRead;
    uint32_t sctlr, ttbr0Lo, ttbr0Hi, tcr, fsr, farLo, farHi, fsynr0;
};

struct Report {
    uint32_t ran, blockers;  // global blockers; they are part of every stream as well
    uint32_t scr0, idr0, idr1, sgfsr;
    Stream streams[kStreams];
};

} // namespace smmu
} // namespace epi

#define EPIRPC_VERSION 2u
#define EPIRPC_WIN32_PATH L"\\\\.\\EpiSensorRpc"

#define EPIRPC_CTL(function) CTL_CODE(FILE_DEVICE_UNKNOWN, function, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA)
#define IOCTL_EPIRPC_SMMU      EPIRPC_CTL(0x901)  // out: epi::smmu::Report. Reads registers, writes nothing
#define IOCTL_EPIRPC_START     EPIRPC_CTL(0x902)  // attach to sensor_pd and serve files
#define IOCTL_EPIRPC_STOP      EPIRPC_CTL(0x903)
#define IOCTL_EPIRPC_STATUS    EPIRPC_CTL(0x904)  // out: EPIRPC_STATUS
#define IOCTL_EPIRPC_LOG       EPIRPC_CTL(0x905)  // in: UINT32 first number, out: EPIRPC_LOG
#define IOCTL_EPIRPC_RESTARTED EPIRPC_CTL(0x906)

enum EPIRPC_STATE : UINT32 {
    EpiRpcIdle = 0,
    EpiRpcWaitingFiles,    // the folder does not exist yet
    EpiRpcWaitingChannel,  // GLINK not connected
    EpiRpcAttaching,
    EpiRpcListening,       // the ADSP can read files
    EpiRpcRetrying,        // the ADSP refused; next attempt in a second
    // The following states end the worker; START tries again.
    EpiRpcStopped,
    EpiRpcNoFiles,
    EpiRpcSmmuRefused,
    EpiRpcNoChannel,
    EpiRpcNoMemory,
    EpiRpcGaveUp,          // too many refusals
    EpiRpcBusy,            // the ADSP did not give the shared memory back. A restart of sensor_pd or of Windows helps
    EpiRpcAutoBlocked,     // automatic start skipped: the last one did not survive a minute
};

struct EPIRPC_STATUS {
    UINT32 Version;
    UINT32 State;           // EPIRPC_STATE
    UINT32 AutoAttach;
    UINT32 Sid;             // stream in use, 0 if none
    UINT32 Attaches;        // successful ones since the driver was loaded
    UINT32 Requests;        // answered calls of the ADSP
    UINT32 FilesOpened;     // of this connection
    UINT32 LogNext;         // number of the next journal line
    UINT32 LastEnd;         // epi::frpc::SessionEnd
    UINT32 LastCall;        // epi::frpc::CallStatus
    INT32  LastResult;      // return value of the ADSP
    INT32  LastNtStatus;
    epi::smmu::Report Smmu; // last check
};

struct EPIRPC_LOG_LINE {
    UINT32 Number;
    UINT32 TimeMs;          // since the driver was loaded
    INT32  Result;
    UINT32 Value;
    char   Name[20];
    char   Path[108];
};

#define EPIRPC_LOG_LINES 28
struct EPIRPC_LOG {
    UINT32 Count;
    UINT32 Lost;            // lines that were overwritten before they were read
    EPIRPC_LOG_LINE Lines[EPIRPC_LOG_LINES];
};
