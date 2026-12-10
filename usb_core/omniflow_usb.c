// Copyright (c) 2026 KSLengYu
// SPDX-License-Identifier: GPL-3.0-only

#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <setupapi.h>
#include <sddl.h>
#include <aclapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

#include "libwdi.h"
#include "restore_helper.h"

// ---- Dynamic WinUSB definitions ----
typedef PVOID WINUSB_INTERFACE_HANDLE, *PWINUSB_INTERFACE_HANDLE;

typedef struct _USB_INTERFACE_DESCRIPTOR {
    UCHAR bLength;
    UCHAR bDescriptorType;
    UCHAR bInterfaceNumber;
    UCHAR bAlternateSetting;
    UCHAR bNumEndpoints;
    UCHAR bInterfaceClass;
    UCHAR bInterfaceSubClass;
    UCHAR bInterfaceProtocol;
    UCHAR iInterface;
} USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;

typedef enum _USBD_PIPE_TYPE {
    UsbdPipeTypeControl,
    UsbdPipeTypeIsochronous,
    UsbdPipeTypeBulk,
    UsbdPipeTypeInterrupt
} USBD_PIPE_TYPE;

typedef struct _WINUSB_PIPE_INFORMATION {
    USBD_PIPE_TYPE PipeType;
    UCHAR PipeId;
    USHORT MaximumPacketSize;
    UCHAR Interval;
} WINUSB_PIPE_INFORMATION, *PWINUSB_PIPE_INFORMATION;

#pragma pack(push, 1)
typedef struct _WINUSB_SETUP_PACKET {
    UCHAR RequestType;
    UCHAR Request;
    USHORT Value;
    USHORT Index;
    USHORT Length;
} WINUSB_SETUP_PACKET, *PWINUSB_SETUP_PACKET;

typedef struct _NCM_NTB_PARAMS {
    uint16_t wLength;
    uint16_t bmNtbFormatsSupported;
    uint32_t dwNtbInMaxSize;
    uint16_t wNdpInDivisor;
    uint16_t wNdpInPayloadRemainder;
    uint16_t wNdpInAlignment;
    uint16_t wReserved;
    uint32_t dwNtbOutMaxSize;
    uint16_t wNdpOutDivisor;
    uint16_t wNdpOutPayloadRemainder;
    uint16_t wNdpOutAlignment;
    uint16_t wNtbOutMaxDatagrams;
} NCM_NTB_PARAMS;

typedef struct _NCM_NTH16 {
    uint32_t dwSignature;
    uint16_t wHeaderLength;
    uint16_t wSequence;
    uint16_t wBlockLength;
    uint16_t wNdpIndex;
} NCM_NTH16;
#pragma pack(pop)

typedef BOOL (WINAPI *PFN_WinUsb_Initialize)(HANDLE, PWINUSB_INTERFACE_HANDLE);
typedef BOOL (WINAPI *PFN_WinUsb_Free)(WINUSB_INTERFACE_HANDLE);
typedef BOOL (WINAPI *PFN_WinUsb_GetAssociatedInterface)(WINUSB_INTERFACE_HANDLE, UCHAR, PWINUSB_INTERFACE_HANDLE);
typedef BOOL (WINAPI *PFN_WinUsb_QueryInterfaceSettings)(WINUSB_INTERFACE_HANDLE, UCHAR, PUSB_INTERFACE_DESCRIPTOR);
typedef BOOL (WINAPI *PFN_WinUsb_SetCurrentAlternateInterface)(WINUSB_INTERFACE_HANDLE, UCHAR);
typedef BOOL (WINAPI *PFN_WinUsb_QueryPipe)(WINUSB_INTERFACE_HANDLE, UCHAR, UCHAR, PWINUSB_PIPE_INFORMATION);
typedef BOOL (WINAPI *PFN_WinUsb_ControlTransfer)(WINUSB_INTERFACE_HANDLE, WINUSB_SETUP_PACKET, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
typedef BOOL (WINAPI *PFN_WinUsb_ReadPipe)(WINUSB_INTERFACE_HANDLE, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
typedef BOOL (WINAPI *PFN_WinUsb_WritePipe)(WINUSB_INTERFACE_HANDLE, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
typedef BOOL (WINAPI *PFN_WinUsb_SetPipePolicy)(WINUSB_INTERFACE_HANDLE, UCHAR, ULONG, ULONG, PVOID);
typedef BOOL (WINAPI *PFN_WinUsb_AbortPipe)(WINUSB_INTERFACE_HANDLE, UCHAR);

static PFN_WinUsb_Initialize pWinUsb_Initialize;
static PFN_WinUsb_Free pWinUsb_Free;
static PFN_WinUsb_GetAssociatedInterface pWinUsb_GetAssociatedInterface;
static PFN_WinUsb_QueryInterfaceSettings pWinUsb_QueryInterfaceSettings;
static PFN_WinUsb_SetCurrentAlternateInterface pWinUsb_SetCurrentAlternateInterface;
static PFN_WinUsb_QueryPipe pWinUsb_QueryPipe;
static PFN_WinUsb_ControlTransfer pWinUsb_ControlTransfer;
static PFN_WinUsb_ReadPipe pWinUsb_ReadPipe;
static PFN_WinUsb_WritePipe pWinUsb_WritePipe;
static PFN_WinUsb_SetPipePolicy pWinUsb_SetPipePolicy;
static PFN_WinUsb_AbortPipe pWinUsb_AbortPipe;

// ---- Dynamic Wintun definitions ----
typedef void* WINTUN_ADAPTER_HANDLE;
typedef void* WINTUN_SESSION_HANDLE;
typedef WINTUN_ADAPTER_HANDLE (WINAPI *PFN_WintunCreateAdapter)(LPCWSTR, LPCWSTR, const GUID*);
typedef void (WINAPI *PFN_WintunCloseAdapter)(WINTUN_ADAPTER_HANDLE);
typedef WINTUN_SESSION_HANDLE (WINAPI *PFN_WintunStartSession)(WINTUN_ADAPTER_HANDLE, DWORD);
typedef void (WINAPI *PFN_WintunEndSession)(WINTUN_SESSION_HANDLE);
typedef HANDLE (WINAPI *PFN_WintunGetReadWaitEvent)(WINTUN_SESSION_HANDLE);
typedef BYTE* (WINAPI *PFN_WintunReceivePacket)(WINTUN_SESSION_HANDLE, DWORD*);
typedef void (WINAPI *PFN_WintunReleaseReceivePacket)(WINTUN_SESSION_HANDLE, const BYTE*);
typedef BYTE* (WINAPI *PFN_WintunAllocateSendPacket)(WINTUN_SESSION_HANDLE, DWORD);
typedef void (WINAPI *PFN_WintunSendPacket)(WINTUN_SESSION_HANDLE, const BYTE*);

static PFN_WintunCreateAdapter pWintunCreateAdapter;
static PFN_WintunCloseAdapter pWintunCloseAdapter;
static PFN_WintunStartSession pWintunStartSession;
static PFN_WintunEndSession pWintunEndSession;
static PFN_WintunGetReadWaitEvent pWintunGetReadWaitEvent;
static PFN_WintunReceivePacket pWintunReceivePacket;
static PFN_WintunReleaseReceivePacket pWintunReleaseReceivePacket;
static PFN_WintunAllocateSendPacket pWintunAllocateSendPacket;
static PFN_WintunSendPacket pWintunSendPacket;

// ---- Globals ----
static WINUSB_INTERFACE_HANDLE g_dataIf = NULL;
static UCHAR g_epIn = 0x81;
static UCHAR g_epOut = 0x01;
static WINTUN_SESSION_HANDLE g_session = NULL;
static volatile LONG g_running = 1;
static HANDLE g_stopEvent = NULL;
static NCM_NTB_PARAMS g_ntb = {0};
static CRITICAL_SECTION g_txLock;
static uint16_t g_txSeq = 0;

static const uint8_t WIN_MAC[6] = {0x02, 0x50, 0x43, 0x00, 0x00, 0x02};
static uint8_t WIN_IP[4]  = {10, 13, 37, 2};
static uint8_t MAC_IP[4]  = {10, 13, 37, 1};

typedef struct { uint8_t o1, o2, o3; } TUNNEL_PREFIX;
static const TUNNEL_PREFIX CANDIDATE_PREFIXES[] = {
    {10, 13, 37},
    {10, 13, 38},
    {10, 13, 39},
    {10, 13, 137},
    {10, 13, 138},
    {10, 13, 237},
    {10, 13, 238},
    {10, 13, 239},
    {100, 113, 37},
    {172, 31, 237},
    {192, 168, 237}
};
static volatile LONG64 g_peerMacPacked = 0xFFFFFFFFFFFFLL;
static volatile LONG g_hasPeerMac = 0;
static volatile LONG64 g_rxFrames = 0, g_txFrames = 0;

static const char *DEFAULT_WINUSB_GUID = "{E72A46C5-37CC-459F-8DA4-31ED9FD127E8}";

static int is_prefix_in_use(uint8_t o1, uint8_t o2, uint8_t o3) {
    uint32_t candStart = ((uint32_t)o1 << 24) | ((uint32_t)o2 << 16) | ((uint32_t)o3 << 8);
    uint32_t candMask  = 0xFFFFFF00u;
    DWORD ownIfIndex = 0;
    int conflict = 0;

    ULONG abufSz = 16384;
    PIP_ADAPTER_ADDRESSES addrs = (PIP_ADAPTER_ADDRESSES)malloc(abufSz);
    if (addrs) {
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &abufSz) == ERROR_BUFFER_OVERFLOW) {
            free(addrs);
            addrs = (PIP_ADAPTER_ADDRESSES)malloc(abufSz);
        }
        if (addrs && GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &abufSz) == NO_ERROR) {
            for (PIP_ADAPTER_ADDRESSES aa = addrs; aa; aa = aa->Next) {
                if (aa->FriendlyName && _wcsicmp(aa->FriendlyName, L"MacBridge") == 0) {
                    ownIfIndex = aa->IfIndex;
                    break;
                }
            }
            for (PIP_ADAPTER_ADDRESSES aa = addrs; aa && !conflict; aa = aa->Next) {
                if (aa->IfIndex == ownIfIndex || aa->OperStatus != IfOperStatusUp) continue;
                for (PIP_ADAPTER_UNICAST_ADDRESS ua = aa->FirstUnicastAddress; ua; ua = ua->Next) {
                    if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
                    const struct sockaddr_in *sin = (const struct sockaddr_in*)ua->Address.lpSockaddr;
                    uint32_t ip = ntohl(sin->sin_addr.s_addr);
                    UINT8 pfxLen = ua->OnLinkPrefixLength;
                    uint32_t mask = (pfxLen == 0) ? 0u : (pfxLen >= 32 ? 0xFFFFFFFFu : (~0u << (32 - pfxLen)));
                    if (mask != 0) {
                        uint32_t common = mask & candMask;
                        if ((ip & common) == (candStart & common)) {
                            conflict = 1;
                            break;
                        }
                    }
                }
            }
        }
        free(addrs);
    }
    if (conflict) return 1;

    ULONG rSz = 0;
    if (GetIpForwardTable(NULL, &rSz, FALSE) == ERROR_INSUFFICIENT_BUFFER && rSz > 0) {
        PMIB_IPFORWARDTABLE tbl = (PMIB_IPFORWARDTABLE)malloc(rSz);
        if (tbl) {
            if (GetIpForwardTable(tbl, &rSz, FALSE) == NO_ERROR) {
                for (DWORD i = 0; i < tbl->dwNumEntries; i++) {
                    const MIB_IPFORWARDROW *row = &tbl->table[i];
                    if (row->dwForwardIfIndex == ownIfIndex) continue;
                    uint32_t dest = ntohl(row->dwForwardDest);
                    uint32_t mask = ntohl(row->dwForwardMask);
                    if (mask == 0 || (dest & 0xF0000000u) == 0xE0000000u ||
                        dest == 0xFFFFFFFFu || (dest & 0xFF000000u) == 0x7F000000u) {
                        continue;
                    }
                    uint32_t common = mask & candMask;
                    if ((dest & common) == (candStart & common)) {
                        conflict = 1;
                        break;
                    }
                }
            }
            free(tbl);
        }
    }
    return conflict;
}

static void select_tunnel_subnet(int pairIdx) {
    int count = (int)(sizeof(CANDIDATE_PREFIXES) / sizeof(CANDIDATE_PREFIXES[0]));
    int start = (pairIdx >= 0) ? (pairIdx % count) : 0;
    int chosen = start;
    for (int i = 0; i < count; i++) {
        int idx = (start + i) % count;
        if (!is_prefix_in_use(CANDIDATE_PREFIXES[idx].o1, CANDIDATE_PREFIXES[idx].o2, CANDIDATE_PREFIXES[idx].o3)) {
            chosen = idx;
            break;
        }
    }
    const TUNNEL_PREFIX *p = &CANDIDATE_PREFIXES[chosen];
    WIN_IP[0] = p->o1; WIN_IP[1] = p->o2; WIN_IP[2] = p->o3; WIN_IP[3] = 2;
    MAC_IP[0] = p->o1; MAC_IP[1] = p->o2; MAC_IP[2] = p->o3; MAC_IP[3] = 1;
    if (chosen != start) {
        printf("[NET] Subnet %u.%u.%u.0/24 conflict detected, fallback -> %u.%u.%u.2/24\n",
               CANDIDATE_PREFIXES[start].o1, CANDIDATE_PREFIXES[start].o2, CANDIDATE_PREFIXES[start].o3,
               WIN_IP[0], WIN_IP[1], WIN_IP[2]);
    }
}

/** Resolve directory containing the current executable. */
static void get_exe_dir(char *outDir, DWORD cap) {
    GetModuleFileNameA(NULL, outDir, cap);
    char *slash = strrchr(outDir, '\\');
    if (slash) *slash = '\0';
    else strcpy(outDir, ".");
}

/** Create or harden an admin-only directory (SYSTEM + Administrators full control, blocks reparse points). */
static int ensure_admin_only_dir(const char *dirPath) {
    PSECURITY_DESCRIPTOR pSD = NULL;
    /* Protected DACL: grant Full Access only to SYSTEM (SY) and Built-in Administrators (BA). */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(
            "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1, &pSD, NULL)) {
        return 0;
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa), pSD, FALSE };
    BOOL created = CreateDirectoryA(dirPath, &sa);
    DWORD createErr = created ? 0 : GetLastError();
    if (!created && createErr != ERROR_ALREADY_EXISTS) {
        LocalFree(pSD);
        return 0;
    }

    DWORD attrs = GetFileAttributesA(dirPath);
    if (attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        LocalFree(pSD);
        return 0;
    }

    /* Enforce protected admin-only DACL even if the directory pre-existed. */
    BOOL daclPresent = FALSE, daclDefaulted = FALSE;
    PACL pDacl = NULL;
    if (GetSecurityDescriptorDacl(pSD, &daclPresent, &pDacl, &daclDefaulted) && daclPresent && pDacl) {
        SetNamedSecurityInfoA((LPSTR)dirPath, SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              NULL, NULL, pDacl, NULL);
    }
    LocalFree(pSD);
    return 1;
}

static int get_secure_drv_cache_dir(char *outDir, DWORD cap) {
    char progData[MAX_PATH] = {0}, baseDir[512] = {0};
    DWORD n = GetEnvironmentVariableA("ProgramData", progData, sizeof(progData));
    if (n == 0 || n >= sizeof(progData)) {
        strcpy(progData, "C:\\ProgramData");
    }
    DWORD pdAttrs = GetFileAttributesA(progData);
    if (pdAttrs == INVALID_FILE_ATTRIBUTES || (pdAttrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return 0;
    }
    snprintf(baseDir, sizeof(baseDir), "%s\\OmniFlow", progData);
    if (!ensure_admin_only_dir(baseDir)) return 0;

    snprintf(outDir, cap, "%s\\drv_cache", baseDir);
    if (!ensure_admin_only_dir(outDir)) return 0;
    return 1;
}

/** Fast SetupAPI check whether the MacBook USB-C CDC-NCM gadget parent is still attached. */
static int is_apple_usb_present(void) {
    HDEVINFO hAll = SetupDiGetClassDevsA(NULL, "USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (hAll == INVALID_HANDLE_VALUE) return 0;

    int found = 0;
    SP_DEVINFO_DATA did;
    did.cbSize = sizeof(did);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(hAll, i, &did); i++) {
        char hwid[1024] = {0};
        if (SetupDiGetDeviceRegistryPropertyA(hAll, &did, SPDRP_HARDWAREID, NULL, (PBYTE)hwid, sizeof(hwid) - 1, NULL)) {
            if (mb_is_apple_ncm_parent_hwid(hwid)) {
                found = 1;
                break;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(hAll);
    return found;
}

/** Detect Apple MacBook USB-C CDC-NCM gadget and bind WinUSB automatically via libwdi if needed. */
static int ensure_apple_winusb(int waitIfMissing) {
    wdi_set_log_level(WDI_LOG_LEVEL_WARNING);
    int waitedMsg = 0;

    while (g_running) {
        struct wdi_options_create_list ocl;
        ZeroMemory(&ocl, sizeof(ocl));
        ocl.list_all = TRUE;
        ocl.list_hubs = TRUE; /* Composite parent (usbccgp) requires list_hubs=TRUE */
        ocl.trim_whitespaces = TRUE;

        struct wdi_device_info *list = NULL, *target = NULL;
        int lr = wdi_create_list(&list, &ocl);
        if (lr == WDI_SUCCESS) {
            for (struct wdi_device_info *d = list; d != NULL; d = d->next) {
                if (d->vid == 0x05AC && (d->pid == 0x1902 || d->pid == 0x1905) &&
                    d->hardware_id && strstr(d->hardware_id, "&MI_") == NULL) {
                    target = d;
                    break;
                }
            }
        }

        if (!target) {
            if (list) wdi_destroy_list(list);
            if (!waitIfMissing) {
                printf("[ERR] No MacBook USB-C NCM device (VID_05AC PID_1902/1905) detected.\n");
                return -1;
            }
            if (!waitedMsg) {
                printf("[WAIT] Waiting for MacBook USB-C cable (VID_05AC PID_1902/1905)...\n");
                printf("       Plug in the Type-C cable between Windows and Mac.\n");
                waitedMsg = 1;
            }
            Sleep(1500);
            continue;
        }

        printf("[DETECT] Found Mac USB-C gadget: \"%s\"\n", target->desc ? target->desc : "MacBook");
        printf("         HardwareID=%s | CurrentDriver=%s\n",
               target->hardware_id, target->driver ? target->driver : "(none)");

        if (target->driver && _stricmp(target->driver, "WinUSB") == 0) {
            printf("[OK] WinUSB is already bound.\n");
            wdi_destroy_list(list);
            return 0;
        }

        char drvDir[512] = {0};
        if (!get_secure_drv_cache_dir(drvDir, sizeof(drvDir))) {
            printf("[ERR] Failed to initialize protected driver staging directory in ProgramData.\n");
            wdi_destroy_list(list);
            return -2;
        }

        struct wdi_options_prepare_driver opd;
        ZeroMemory(&opd, sizeof(opd));
        opd.driver_type = WDI_WINUSB;
        opd.vendor_name = "Apple, Inc.";
        opd.device_guid = (char*)DEFAULT_WINUSB_GUID;

        printf("[DRIVER] Preparing WinUSB INF/CAT via built-in libwdi...\n");
        int r = wdi_prepare_driver(target, drvDir, "MacBridge_Apple_NCM.inf", &opd);
        if (r != WDI_SUCCESS) {
            printf("[ERR] wdi_prepare_driver failed: %s (%d)\n", wdi_strerror(r), r);
            wdi_destroy_list(list);
            return -2;
        }

        struct wdi_options_install_driver oid;
        ZeroMemory(&oid, sizeof(oid));
        oid.pending_install_timeout = 30000;

        printf("[DRIVER] Installing WinUSB onto %s (this may take 5-15s)...\n", target->hardware_id);
        r = wdi_install_driver(target, drvDir, "MacBridge_Apple_NCM.inf", &oid);
        wdi_destroy_list(list);
        if (r != WDI_SUCCESS) {
            printf("[ERR] wdi_install_driver failed: %s (%d)\n", wdi_strerror(r), r);
            return -3;
        }

        printf("[OK] WinUSB bound cleanly without testsigning! Waiting for re-enumeration...\n");
        Sleep(1500);
        return 0;
    }
    return -1;
}

static int parse_guid(const char *s, GUID *g) {
    unsigned int d1, d2, d3;
    unsigned int d4[8];
    if (sscanf(s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}",
               &d1, &d2, &d3, &d4[0], &d4[1], &d4[2], &d4[3], &d4[4], &d4[5], &d4[6], &d4[7]) != 11) {
        return 0;
    }
    g->Data1 = d1;
    g->Data2 = (uint16_t)d2;
    g->Data3 = (uint16_t)d3;
    for (int i = 0; i < 8; i++) g->Data4[i] = (uint8_t)d4[i];
    return 1;
}

/** Check case-insensitively if path belongs to Apple 05AC:1902 or 05AC:1905 WinUSB device. */
static int path_matches_apple_ncm(const char *path) {
    char low[1024];
    size_t n = strlen(path);
    if (n >= sizeof(low)) n = sizeof(low) - 1;
    for (size_t i = 0; i < n; i++) low[i] = (char)tolower((unsigned char)path[i]);
    low[n] = '\0';
    return strstr(low, "vid_05ac&pid_1902") != NULL || strstr(low, "vid_05ac&pid_1905") != NULL;
}

static int find_winusb_apple_path(char *outPath, DWORD outCap, const char *overrideGuid) {
    GUID targetGuid;
    int haveGuid = 0;
    if (overrideGuid && parse_guid(overrideGuid, &targetGuid)) {
        haveGuid = 1;
    } else {
        HDEVINFO hAll = SetupDiGetClassDevsA(NULL, "USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        if (hAll != INVALID_HANDLE_VALUE) {
            SP_DEVINFO_DATA did;
            did.cbSize = sizeof(did);
            for (DWORD i = 0; SetupDiEnumDeviceInfo(hAll, i, &did); i++) {
                char hwid[1024] = {0}, svc[256] = {0};
                SetupDiGetDeviceRegistryPropertyA(hAll, &did, SPDRP_HARDWAREID, NULL, (PBYTE)hwid, sizeof(hwid) - 1, NULL);
                SetupDiGetDeviceRegistryPropertyA(hAll, &did, SPDRP_SERVICE, NULL, (PBYTE)svc, sizeof(svc) - 1, NULL);
                if (mb_is_apple_ncm_parent_hwid(hwid) && _stricmp(svc, "WinUSB") == 0) {
                    HKEY hk = SetupDiOpenDevRegKey(hAll, &did, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
                    if (hk != INVALID_HANDLE_VALUE) {
                        char guidBuf[256] = {0};
                        DWORD sz = sizeof(guidBuf) - 1, type = 0;
                        LONG rReg = RegQueryValueExA(hk, "DeviceInterfaceGUIDs", NULL, &type, (LPBYTE)guidBuf, &sz);
                        if (rReg != ERROR_SUCCESS) {
                            ZeroMemory(guidBuf, sizeof(guidBuf));
                            sz = sizeof(guidBuf) - 1;
                            rReg = RegQueryValueExA(hk, "DeviceInterfaceGUID", NULL, &type, (LPBYTE)guidBuf, &sz);
                        }
                        if (rReg == ERROR_SUCCESS) {
                            if (parse_guid(guidBuf, &targetGuid)) {
                                printf("[USB] Found WinUSB device (%s), GUID=%s\n", hwid, guidBuf);
                                haveGuid = 1;
                            }
                        }
                        RegCloseKey(hk);
                    }
                    if (haveGuid) break;
                }
            }
            SetupDiDestroyDeviceInfoList(hAll);
        }
    }

    if (!haveGuid) return 0;

    HDEVINFO hIf = SetupDiGetClassDevsA(&targetGuid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (hIf == INVALID_HANDLE_VALUE) return 0;

    SP_DEVICE_INTERFACE_DATA ifd;
    ifd.cbSize = sizeof(ifd);
    int found = 0;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hIf, NULL, &targetGuid, i, &ifd); i++) {
        DWORD req = 0;
        SetupDiGetDeviceInterfaceDetailA(hIf, &ifd, NULL, 0, &req, NULL);
        if (req == 0) continue;
        PSP_DEVICE_INTERFACE_DETAIL_DATA_A det = (PSP_DEVICE_INTERFACE_DETAIL_DATA_A)malloc(req);
        if (!det) continue;
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (SetupDiGetDeviceInterfaceDetailA(hIf, &ifd, det, req, NULL, NULL)) {
            if (path_matches_apple_ncm(det->DevicePath)) {
                strncpy(outPath, det->DevicePath, outCap - 1);
                outPath[outCap - 1] = 0;
                found = 1;
                free(det);
                break;
            }
        }
        free(det);
    }
    SetupDiDestroyDeviceInfoList(hIf);
    return found;
}

static uint16_t read_u16_le(const void *p) {
    uint16_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static uint32_t read_u32_le(const void *p) {
    uint32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static int is_pow2_u16(uint16_t v) {
    return v != 0 && (v & (uint16_t)(v - 1)) == 0;
}

static uint16_t align_up(uint16_t val, uint16_t align) {
    if (align <= 1) return val;
    uint32_t aligned = (((uint32_t)val + align - 1u) / align) * align;
    return (aligned > 0xFFFFu) ? 0xFFFFu : (uint16_t)aligned;
}

static uint16_t align_up_rem(uint16_t val, uint16_t div, uint16_t rem) {
    if (div <= 1) return val;
    uint16_t r = rem % div;
    uint16_t cur = val % div;
    if (cur == r) return val;
    uint32_t diff = (cur < r) ? (r - cur) : (div - cur + r);
    uint32_t next = (uint32_t)val + diff;
    return (next > 0xFFFFu) ? 0xFFFFu : (uint16_t)next;
}

static void trigger_shutdown(void) {
    InterlockedExchange(&g_running, 0);
    if (g_stopEvent) SetEvent(g_stopEvent);
}

static int is_usb_disconnect_err(DWORD err) {
    return err == ERROR_BAD_COMMAND ||
           err == ERROR_GEN_FAILURE ||
           err == ERROR_DEVICE_NOT_CONNECTED ||
           err == ERROR_INVALID_HANDLE ||
           err == ERROR_FILE_NOT_FOUND ||
           err == 433; /* ERROR_NO_SUCH_DEVICE */
}

/** Pack up to 32 Ethernet frames into one CDC-NCM NTB16 block and send over Bulk OUT. */
static void send_ncm_eth_batch(const uint8_t * const *frames, const uint16_t *lens, int count) {
    if (count <= 0) return;
    if (count > 32) count = 32;
    if (g_ntb.wNtbOutMaxDatagrams > 0 && count > g_ntb.wNtbOutMaxDatagrams) {
        count = g_ntb.wNtbOutMaxDatagrams;
    }

    uint16_t ndpAlign = is_pow2_u16(g_ntb.wNdpOutAlignment) && g_ntb.wNdpOutAlignment >= 4 && g_ntb.wNdpOutAlignment <= 64
        ? g_ntb.wNdpOutAlignment : 4;
    uint16_t div = is_pow2_u16(g_ntb.wNdpOutDivisor) && g_ntb.wNdpOutDivisor >= 4 && g_ntb.wNdpOutDivisor <= 64
        ? g_ntb.wNdpOutDivisor : 4;
    uint16_t rem = (uint16_t)(g_ntb.wNdpOutPayloadRemainder % div);
    uint32_t maxOut = (g_ntb.dwNtbOutMaxSize >= 2048 && g_ntb.dwNtbOutMaxSize <= 32764) ? g_ntb.dwNtbOutMaxSize : 16384;

    uint16_t ndpOff = align_up(sizeof(NCM_NTH16), ndpAlign);
    uint16_t ndpLen = (uint16_t)(8 + (count + 1) * 4);
    static uint8_t buf[32768];
    if ((uint32_t)ndpOff + ndpLen >= maxOut || (uint32_t)ndpOff + ndpLen > sizeof(buf)) {
        return;
    }

    uint16_t cursor = (uint16_t)(ndpOff + ndpLen);
    uint16_t dOffs[32];

    for (int i = 0; i < count; i++) {
        uint16_t dgramOff = align_up_rem(cursor, div, rem);
        if (dgramOff < cursor || (uint32_t)dgramOff + lens[i] > maxOut || (uint32_t)dgramOff + lens[i] > sizeof(buf)) {
            count = i;
            break;
        }
        dOffs[i] = dgramOff;
        cursor = (uint16_t)(dgramOff + lens[i]);
    }
    if (count == 0) return;

    uint16_t totalLen = cursor;
    if ((totalLen % 512) == 0 && (uint32_t)totalLen + 4 <= maxOut && (uint32_t)totalLen + 4 <= sizeof(buf)) {
        totalLen += 4;
    }

    EnterCriticalSection(&g_txLock);
    memset(buf, 0, (size_t)ndpOff + ndpLen);

    NCM_NTH16 *nth = (NCM_NTH16*)buf;
    nth->dwSignature = 0x484D434E; // NCMH
    nth->wHeaderLength = sizeof(NCM_NTH16);
    nth->wSequence = g_txSeq++;
    nth->wBlockLength = totalLen;
    nth->wNdpIndex = ndpOff;

    uint32_t sig = 0x304D434E; // NCM0
    memcpy(buf + ndpOff, &sig, 4);
    memcpy(buf + ndpOff + 4, &ndpLen, 2);
    uint16_t nextNdp = 0;
    memcpy(buf + ndpOff + 6, &nextNdp, 2);

    uint16_t prevEnd = (uint16_t)(ndpOff + ndpLen);
    for (int i = 0; i < count; i++) {
        if (dOffs[i] > prevEnd) memset(buf + prevEnd, 0, dOffs[i] - prevEnd);
        memcpy(buf + dOffs[i], frames[i], lens[i]);
        memcpy(buf + ndpOff + 8 + i * 4, &dOffs[i], 2);
        memcpy(buf + ndpOff + 8 + i * 4 + 2, &lens[i], 2);
        prevEnd = (uint16_t)(dOffs[i] + lens[i]);
    }
    uint32_t zeroEntry = 0;
    memcpy(buf + ndpOff + 8 + count * 4, &zeroEntry, 4);
    if (totalLen > prevEnd) memset(buf + prevEnd, 0, totalLen - prevEnd);

    ULONG written = 0;
    BOOL ok = pWinUsb_WritePipe(g_dataIf, g_epOut, buf, totalLen, &written, NULL);
    DWORD err = ok ? 0 : GetLastError();
    LeaveCriticalSection(&g_txLock);

    static volatile LONG g_txErrs = 0;
    if (ok) {
        InterlockedExchange(&g_txErrs, 0);
        InterlockedExchangeAdd64(&g_txFrames, (LONG64)count);
    } else if (g_running) {
        LONG errs = InterlockedIncrement(&g_txErrs);
        printf("[TX] WritePipe err=%lu\n", err);
        if (is_usb_disconnect_err(err) || errs >= 3) {
            printf("[USB] Cable disconnected or USB endpoint lost (TX err=%lu), stopping tunnel...\n", err);
            trigger_shutdown();
        }
    }
}

static void send_ncm_eth_frame(const uint8_t *frame, uint16_t frameLen) {
    send_ncm_eth_batch(&frame, &frameLen, 1);
}

static uint16_t inet_csum(const uint8_t *data, int len, uint32_t init) {
    uint32_t sum = init;
    for (int i = 0; i + 1 < len; i += 2) {
        sum += ((uint32_t)data[i] << 8) | data[i + 1];
    }
    if (len & 1) sum += ((uint32_t)data[len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)(~sum & 0xFFFFu);
}

/** Minimal zero-config DHCPv4 responder assigning 10.13.37.1/24 to macOS peer. */
static int try_handle_dhcp_v4(const uint8_t *eth, uint16_t len) {
    if (len < 14 + 20 + 8 + 240) return 0;
    const uint8_t *ip = eth + 14;
    if ((ip[0] >> 4) != 4 || ip[9] != 17) return 0;
    int ihl = (ip[0] & 0x0F) * 4;
    if (ihl < 20 || 14 + ihl + 8 + 240 > len) return 0;
    const uint8_t *udp = ip + ihl;
    uint16_t sport = (uint16_t)((udp[0] << 8) | udp[1]);
    uint16_t dport = (uint16_t)((udp[2] << 8) | udp[3]);
    if (sport != 68 || dport != 67) return 0;

    const uint8_t *bootp = udp + 8;
    int bootpLen = (int)len - (int)(bootp - eth);
    if (bootp[0] != 1 || bootpLen < 240) return 0;
    if (bootp[236] != 0x63 || bootp[237] != 0x82 || bootp[238] != 0x53 || bootp[239] != 0x63) return 0;

    uint8_t msgType = 0;
    int optOff = 240;
    while (optOff < bootpLen) {
        uint8_t code = bootp[optOff++];
        if (code == 0) continue;
        if (code == 255 || optOff >= bootpLen) break;
        uint8_t olen = bootp[optOff++];
        if (optOff + olen > bootpLen) break;
        if (code == 53 && olen >= 1) msgType = bootp[optOff];
        optOff += olen;
    }
    if (msgType != 1 && msgType != 3) return 1;

    uint8_t replyType = (msgType == 1) ? 2 : 5;
    uint8_t pkt[512];
    memset(pkt, 0, sizeof(pkt));

    uint16_t bcastFlag = (uint16_t)((bootp[10] << 8) | bootp[11]);
    if (bcastFlag & 0x8000) memset(pkt + 0, 0xFF, 6);
    else memcpy(pkt + 0, eth + 6, 6);
    memcpy(pkt + 6, WIN_MAC, 6);
    pkt[12] = 0x08; pkt[13] = 0x00;

    uint8_t *rip = pkt + 14;
    uint8_t *rudp = rip + 20;
    uint8_t *rbootp = rudp + 8;

    rbootp[0] = 2; rbootp[1] = 1; rbootp[2] = 6;
    memcpy(rbootp + 4, bootp + 4, 4);
    memcpy(rbootp + 10, bootp + 10, 2);
    memcpy(rbootp + 16, MAC_IP, 4);
    memcpy(rbootp + 20, WIN_IP, 4);
    memcpy(rbootp + 28, bootp + 28, 16);

    int o = 236;
    rbootp[o++] = 0x63; rbootp[o++] = 0x82; rbootp[o++] = 0x53; rbootp[o++] = 0x63;
    rbootp[o++] = 53; rbootp[o++] = 1; rbootp[o++] = replyType;
    rbootp[o++] = 54; rbootp[o++] = 4; memcpy(rbootp + o, WIN_IP, 4); o += 4;
    rbootp[o++] = 51; rbootp[o++] = 4; rbootp[o++] = 0; rbootp[o++] = 1; rbootp[o++] = 0x51; rbootp[o++] = 0x80;
    rbootp[o++] = 1;  rbootp[o++] = 4; rbootp[o++] = 255; rbootp[o++] = 255; rbootp[o++] = 255; rbootp[o++] = 0;
    rbootp[o++] = 255;
    int rbootpLen = (o < 300) ? 300 : o;

    uint16_t udpLen = (uint16_t)(8 + rbootpLen);
    uint16_t ipLen  = (uint16_t)(20 + udpLen);
    rip[0] = 0x45; rip[1] = 0x00;
    rip[2] = (uint8_t)(ipLen >> 8); rip[3] = (uint8_t)(ipLen & 0xFF);
    rip[4] = 0x12; rip[5] = 0x34;
    rip[6] = 0x40; rip[7] = 0x00;
    rip[8] = 64;   rip[9] = 17;
    memcpy(rip + 12, WIN_IP, 4);
    if (bcastFlag & 0x8000) memset(rip + 16, 0xFF, 4);
    else memcpy(rip + 16, MAC_IP, 4);
    uint16_t ipCsum = inet_csum(rip, 20, 0);
    rip[10] = (uint8_t)(ipCsum >> 8); rip[11] = (uint8_t)(ipCsum & 0xFF);

    rudp[0] = 0; rudp[1] = 67;
    rudp[2] = 0; rudp[3] = 68;
    rudp[4] = (uint8_t)(udpLen >> 8); rudp[5] = (uint8_t)(udpLen & 0xFF);
    uint32_t pseudo = 17u + udpLen;
    for (int i = 12; i < 20; i += 2) pseudo += ((uint32_t)rip[i] << 8) | rip[i + 1];
    uint16_t uCsum = inet_csum(rudp, udpLen, pseudo);
    if (uCsum == 0) uCsum = 0xFFFF;
    rudp[6] = (uint8_t)(uCsum >> 8); rudp[7] = (uint8_t)(uCsum & 0xFF);

    printf("[DHCP] Sent %s -> %u.%u.%u.%u\n", (replyType == 2) ? "OFFER" : "ACK",
           MAC_IP[0], MAC_IP[1], MAC_IP[2], MAC_IP[3]);
    send_ncm_eth_frame(pkt, (uint16_t)(14 + ipLen));
    return 1;
}

static void handle_eth_frame(const uint8_t *eth, uint16_t len) {
    if (len < 14) return;
    static const uint8_t ZERO_MAC[6] = {0, 0, 0, 0, 0, 0};
    if ((eth[6] & 1) == 0 &&
        memcmp(eth + 6, ZERO_MAC, 6) != 0 &&
        memcmp(eth + 6, WIN_MAC, 6) != 0) {
        uint64_t packed = 0;
        memcpy(&packed, eth + 6, 6);
        InterlockedExchange64(&g_peerMacPacked, (LONG64)packed);
        if (!InterlockedCompareExchange(&g_hasPeerMac, 1, 0)) {
            printf("[MAC] Learned peer MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
                   eth[6], eth[7], eth[8], eth[9], eth[10], eth[11]);
        }
    }

    uint16_t etype = (uint16_t)((eth[12] << 8) | eth[13]);
    if (etype == 0x0806 && len >= 42) {
        uint16_t htype = (uint16_t)((eth[14] << 8) | eth[15]);
        uint16_t ptype = (uint16_t)((eth[16] << 8) | eth[17]);
        uint16_t oper  = (uint16_t)((eth[20] << 8) | eth[21]);
        if (htype == 1 && ptype == 0x0800 && eth[18] == 6 && eth[19] == 4 && oper == 1) {
            const uint8_t *spa = eth + 28;
            const uint8_t *tpa = eth + 38;
            if (memcmp(eth + 6, WIN_MAC, 6) != 0 &&
                memcmp(spa, WIN_IP, 4) != 0 &&
                memcmp(tpa, WIN_IP, 4) == 0) {
                uint8_t reply[42];
                memcpy(reply + 0, eth + 6, 6);
                memcpy(reply + 6, WIN_MAC, 6);
                reply[12] = 0x08; reply[13] = 0x06;
                memcpy(reply + 14, eth + 14, 6);
                reply[20] = 0x00; reply[21] = 0x02;
                memcpy(reply + 22, WIN_MAC, 6);
                memcpy(reply + 28, WIN_IP, 4);
                memcpy(reply + 32, eth + 22, 6);
                memcpy(reply + 38, spa, 4);
                send_ncm_eth_frame(reply, 42);
            }
        }
        return;
    }

    if (etype == 0x0800 && try_handle_dhcp_v4(eth, len)) {
        return;
    }

    DWORD availIpLen = (DWORD)(len - 14);
    DWORD trueIpLen = 0;
    if (etype == 0x0800 && len >= 34) {
        uint8_t ver = eth[14] >> 4;
        uint8_t ihl = (uint8_t)((eth[14] & 0x0F) * 4);
        uint16_t tot = (uint16_t)(((uint16_t)eth[16] << 8) | eth[17]);
        if (ver == 4 && ihl >= 20 && tot >= ihl && (DWORD)tot <= availIpLen) {
            trueIpLen = tot;
        }
    } else if (etype == 0x86DD && len >= 54) {
        uint8_t ver = eth[14] >> 4;
        uint16_t plen = (uint16_t)(((uint16_t)eth[18] << 8) | eth[19]);
        if (ver == 6 && 40u + (DWORD)plen <= availIpLen) {
            trueIpLen = 40u + (DWORD)plen;
        }
    }

    if (trueIpLen > 0) {
        BYTE *pkt = pWintunAllocateSendPacket(g_session, trueIpLen);
        if (pkt) {
            memcpy(pkt, eth + 14, trueIpLen);
            pWintunSendPacket(g_session, pkt);
            InterlockedIncrement64(&g_rxFrames);
        }
    }
}

static DWORD WINAPI usb_rx_thread(LPVOID param) {
    (void)param;
    uint32_t bufCap = g_ntb.dwNtbInMaxSize ? g_ntb.dwNtbInMaxSize : 16384;
    if (bufCap < 16384) bufCap = 16384;
    if (bufCap > 65536) bufCap = 65536;
    uint8_t *buf = (uint8_t*)malloc(bufCap);
    if (!buf) return 1;

    int consecutiveErrs = 0;
    while (g_running) {
        ULONG nread = 0;
        if (!pWinUsb_ReadPipe(g_dataIf, g_epIn, buf, bufCap, &nread, NULL)) {
            DWORD err = GetLastError();
            if (!g_running) break;
            consecutiveErrs++;
            printf("[RX] ReadPipe err=%lu\n", err);
            if (is_usb_disconnect_err(err) || consecutiveErrs >= 3) {
                printf("[USB] Cable disconnected or device lost (RX err=%lu), stopping tunnel...\n", err);
                trigger_shutdown();
                break;
            }
            Sleep(100);
            continue;
        }
        consecutiveErrs = 0;
        if (nread < sizeof(NCM_NTH16)) continue;
        if (read_u32_le(buf) != 0x484D434E) continue; // NCMH
        uint16_t hdrLen = read_u16_le(buf + 4);
        uint16_t blockLen = read_u16_le(buf + 8);
        uint16_t ndpOff = read_u16_le(buf + 10);
        if (hdrLen != sizeof(NCM_NTH16)) continue;
        if (blockLen < sizeof(NCM_NTH16) || (uint32_t)blockLen > nread) continue;

        uint16_t seenNdps[8] = {0};
        for (int ndpIdx = 0; ndpIdx < 8 && ndpOff >= sizeof(NCM_NTH16) && (uint32_t)ndpOff + 8 <= blockLen; ndpIdx++) {
            int seen = 0;
            for (int k = 0; k < ndpIdx; k++) {
                if (seenNdps[k] == ndpOff) { seen = 1; break; }
            }
            if (seen) break;
            seenNdps[ndpIdx] = ndpOff;

            uint32_t ndpSig = read_u32_le(buf + ndpOff);
            if (ndpSig != 0x304D434E && ndpSig != 0x314D434E) break; // NCM0 / NCM1 (both NDP16)
            uint16_t ndpLen = read_u16_le(buf + ndpOff + 4);
            uint16_t nextNdp = read_u16_le(buf + ndpOff + 6);
            if (ndpLen < 12 || (uint32_t)ndpOff + ndpLen > blockLen) break;

            int hasCrc = (ndpSig == 0x314D434E);
            for (uint32_t off = (uint32_t)ndpOff + 8; off + 4 <= (uint32_t)ndpOff + ndpLen; off += 4) {
                uint16_t dIdx = read_u16_le(buf + off);
                uint16_t dLen = read_u16_le(buf + off + 2);
                if (dIdx == 0 && dLen == 0) break;
                if ((uint32_t)dIdx + dLen <= blockLen) {
                    if (hasCrc) {
                        if (dLen < 18) continue;
                        dLen -= 4;
                    }
                    if (dLen >= 14) {
                        handle_eth_frame(buf + dIdx, dLen);
                    }
                }
            }
            ndpOff = nextNdp;
        }
    }
    free(buf);
    return 0;
}

static DWORD WINAPI tun_rx_thread(LPVOID param) {
    (void)param;
    HANDLE ev = pWintunGetReadWaitEvent(g_session);
    const int MAX_BATCH = 20;
    const int SLOT_SZ = 2048;
    uint8_t *pool = (uint8_t*)malloc((size_t)MAX_BATCH * SLOT_SZ);
    if (!pool) return 1;
    const uint8_t *ptrs[20];
    uint16_t lens[20];
    uint32_t maxOut = (g_ntb.dwNtbOutMaxSize >= 2048 && g_ntb.dwNtbOutMaxSize <= 32764) ? g_ntb.dwNtbOutMaxSize : 16384;

    while (g_running) {
        int count = 0;
        uint32_t estBytes = 128;
        while (count < MAX_BATCH) {
            DWORD sz = 0;
            BYTE *pkt = pWintunReceivePacket(g_session, &sz);
            if (!pkt) {
                DWORD err = GetLastError();
                if (err == ERROR_NO_MORE_ITEMS) {
                    if (count == 0) WaitForSingleObject(ev, 200);
                    break;
                }
                printf("[TUN] WintunReceivePacket failed: %lu\n", err);
                trigger_shutdown();
                free(pool);
                return 1;
            }
            if (sz >= 20 && (int)(sz + 14) <= SLOT_SZ) {
                uint8_t ver = pkt[0] >> 4;
                uint16_t etype = (ver == 4) ? 0x0800 : (ver == 6 ? 0x86DD : 0);
                if (etype) {
                    uint8_t peerMac[6];
                    uint64_t packedMac = (uint64_t)InterlockedExchangeAdd64(&g_peerMacPacked, 0);
                    memcpy(peerMac, &packedMac, 6);
                    uint8_t *dst = pool + (size_t)count * SLOT_SZ;
                    memcpy(dst + 0, peerMac, 6);
                    memcpy(dst + 6, WIN_MAC, 6);
                    dst[12] = (uint8_t)(etype >> 8);
                    dst[13] = (uint8_t)(etype & 0xFF);
                    memcpy(dst + 14, pkt, sz);
                    ptrs[count] = dst;
                    lens[count] = (uint16_t)(sz + 14);
                    estBytes += (uint32_t)(sz + 14 + 8);
                    count++;
                }
            }
            pWintunReleaseReceivePacket(g_session, pkt);
            if (estBytes + 1600 > maxOut) break;
        }
        if (count > 0) {
            send_ncm_eth_batch(ptrs, lens, count);
        }
    }
    free(pool);
    return 0;
}

static BOOL WINAPI ctrl_handler(DWORD type) {
    (void)type;
    InterlockedExchange(&g_running, 0);
    if (g_stopEvent) SetEvent(g_stopEvent);
    return TRUE;
}

#define LOAD_PROC(dst, mod, sym, type) do { \
    dst = (type)(void*)GetProcAddress((mod), (sym)); \
    if (!(dst)) { printf("[ERR] Missing DLL proc: %s\n", (sym)); rc = 10; goto cleanup; } \
} while (0)

static void harden_dll_search_order(void) {
    typedef BOOL (WINAPI *PFN_SetDefaultDllDirectories)(DWORD);
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (hK32) {
        PFN_SetDefaultDllDirectories pSetDef =
            (PFN_SetDefaultDllDirectories)(void*)GetProcAddress(hK32, "SetDefaultDllDirectories");
        if (pSetDef) {
            /* LOAD_LIBRARY_SEARCH_APPLICATION_DIR (0x200) | LOAD_LIBRARY_SEARCH_SYSTEM32 (0x800) */
            pSetDef(0x00000200u | 0x00000800u);
        }
    }
}

static HMODULE load_sys32_dll(const char *dllName) {
    char sysDir[MAX_PATH] = {0}, fullPath[512] = {0};
    UINT n = GetSystemDirectoryA(sysDir, sizeof(sysDir));
    if (n == 0 || n >= sizeof(sysDir)) return NULL;
    snprintf(fullPath, sizeof(fullPath), "%s\\%s", sysDir, dllName);
    return LoadLibraryExA(fullPath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

typedef struct _MB_WINTRUST_FILE_INFO {
    DWORD cbStruct;
    LPCWSTR pcwszFilePath;
    HANDLE hFile;
    GUID *pgKnownSubject;
} MB_WINTRUST_FILE_INFO;

typedef struct _MB_WINTRUST_DATA {
    DWORD cbStruct;
    LPVOID pPolicyCallbackData;
    LPVOID pSIPClientData;
    DWORD dwUIChoice;
    DWORD fdwRevocationChecks;
    DWORD dwUnionChoice;
    union {
        MB_WINTRUST_FILE_INFO *pFile;
    } u;
    DWORD dwStateAction;
    HANDLE hWVTStateData;
    WCHAR *pwszURLReference;
    DWORD dwProvFlags;
    DWORD dwUIContext;
    LPVOID pSignatureSettings;
} MB_WINTRUST_DATA;

typedef LONG (WINAPI *PFN_WinVerifyTrust)(HWND, GUID*, LPVOID);

static int verify_dll_authenticode(const char *dllPath) {
    wchar_t wPath[512] = {0};
    if (MultiByteToWideChar(CP_ACP, 0, dllPath, -1, wPath, 511) <= 0) return 0;

    HMODULE hWvt = load_sys32_dll("wintrust.dll");
    if (!hWvt) return 0;

    PFN_WinVerifyTrust pWVT = (PFN_WinVerifyTrust)(void*)GetProcAddress(hWvt, "WinVerifyTrust");
    if (!pWVT) {
        FreeLibrary(hWvt);
        return 0;
    }

    /* WINTRUST_ACTION_GENERIC_VERIFY_V2 */
    GUID actionGuid = { 0x00aac56b, 0xcd44, 0x11d0, { 0x8c, 0xc2, 0x00, 0xc0, 0x4f, 0xc2, 0x95, 0xee } };
    MB_WINTRUST_FILE_INFO fi;
    ZeroMemory(&fi, sizeof(fi));
    fi.cbStruct = sizeof(fi);
    fi.pcwszFilePath = wPath;

    MB_WINTRUST_DATA wd;
    ZeroMemory(&wd, sizeof(wd));
    wd.cbStruct = sizeof(wd);
    wd.dwUIChoice = 2;          /* WTD_UI_NONE */
    wd.fdwRevocationChecks = 0; /* WTD_REVOKE_NONE (offline-safe) */
    wd.dwUnionChoice = 1;       /* WTD_CHOICE_FILE */
    wd.u.pFile = &fi;
    wd.dwStateAction = 1;       /* WTD_STATEACTION_VERIFY */
    wd.dwProvFlags = 0x00001000u; /* WTD_CACHE_ONLY_URL_RETRIEVAL */

    LONG status = pWVT((HWND)INVALID_HANDLE_VALUE, &actionGuid, &wd);
    wd.dwStateAction = 2;       /* WTD_STATEACTION_CLOSE */
    pWVT((HWND)INVALID_HANDLE_VALUE, &actionGuid, &wd);
    FreeLibrary(hWvt);

    if (status != 0) {
        printf("[ERR] wintun.dll digital signature check failed (0x%08lx). Refusing to load untrusted DLL.\n",
               (unsigned long)status);
        return 0;
    }
    return 1;
}

static HMODULE load_wintun_dll(void) {
    char exeDir[MAX_PATH] = {0}, dllPath[512] = {0};
    get_exe_dir(exeDir, sizeof(exeDir));
    snprintf(dllPath, sizeof(dllPath), "%s\\wintun.dll", exeDir);
    DWORD attrs = GetFileAttributesA(dllPath);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return NULL;
    }
    if (!verify_dll_authenticode(dllPath)) {
        return NULL;
    }
    return LoadLibraryExA(dllPath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

static int run_sys32_tool(const char *exeName, const char *args, char *outBuf, DWORD outCap) {
    char sysDir[MAX_PATH] = {0}, exePath[512] = {0}, cmdLine[2048] = {0};
    UINT n = GetSystemDirectoryA(sysDir, sizeof(sysDir));
    if (n == 0 || n >= sizeof(sysDir)) return -1;
    snprintf(exePath, sizeof(exePath), "%s\\%s", sysDir, exeName);
    snprintf(cmdLine, sizeof(cmdLine), "\"%s\" %s", exePath, args ? args : "");

    HANDLE hRead = NULL, hWrite = NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (outBuf && outCap > 1) {
        outBuf[0] = '\0';
        SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
        if (CreatePipe(&hRead, &hWrite, &sa, 0)) {
            SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdOutput = hWrite;
            si.hStdError = hWrite;
            si.hStdInput = INVALID_HANDLE_VALUE;
        }
    }

    BOOL ok = CreateProcessA(exePath, cmdLine, NULL, NULL, (hWrite != NULL), CREATE_NO_WINDOW, NULL, sysDir, &si, &pi);
    if (hWrite) CloseHandle(hWrite);
    if (!ok) {
        if (hRead) CloseHandle(hRead);
        return -1;
    }

    ULONGLONG startTick = GetTickCount64();
    DWORD total = 0;
    int timedOut = 0;

    for (;;) {
        if (hRead) {
            DWORD avail = 0;
            while (PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL) && avail > 0) {
                char discard[256];
                DWORD rd = 0;
                if (total + 1 < outCap) {
                    DWORD capRem = outCap - 1 - total;
                    DWORD toRead = avail < capRem ? avail : capRem;
                    if (!ReadFile(hRead, outBuf + total, toRead, &rd, NULL) || rd == 0) break;
                    total += rd;
                } else {
                    DWORD toRead = avail < sizeof(discard) ? avail : (DWORD)sizeof(discard);
                    if (!ReadFile(hRead, discard, toRead, &rd, NULL) || rd == 0) break;
                }
            }
        }
        DWORD wr = WaitForSingleObject(pi.hProcess, 40);
        if (wr == WAIT_OBJECT_0) {
            if (hRead) {
                DWORD avail = 0;
                while (PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL) && avail > 0 && total + 1 < outCap) {
                    DWORD rd = 0;
                    DWORD capRem = outCap - 1 - total;
                    DWORD toRead = avail < capRem ? avail : capRem;
                    if (!ReadFile(hRead, outBuf + total, toRead, &rd, NULL) || rd == 0) break;
                    total += rd;
                }
            }
            break;
        }
        if (GetTickCount64() - startTick > 12000ULL) {
            timedOut = 1;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 1000);
            break;
        }
    }

    if (hRead) {
        outBuf[total] = '\0';
        CloseHandle(hRead);
    }

    DWORD exitCode = 1;
    if (!timedOut) GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return timedOut ? -1 : (int)exitCode;
}

static DWORD WINAPI fw_setup_thread(LPVOID param) {
    (void)param;
    /* Ensure interface-scoped OmniFlow control/discovery (24810-24812), SMB (445), & Ping rules exist ONLY on MacBridge adapter */
    const char *ensureRules =
        "-NoProfile -NonInteractive -Command \""
        "Remove-NetFirewallRule -DisplayName 'OmniFlow USB-Control-In' -ErrorAction SilentlyContinue; "
        "New-NetFirewallRule -DisplayName 'OmniFlow USB-Control-In' -Direction Inbound -InterfaceAlias 'MacBridge' -Protocol TCP -LocalPort 24810,24811 -Action Allow -Profile Any -ErrorAction SilentlyContinue | Out-Null; "
        "Remove-NetFirewallRule -DisplayName 'OmniFlow USB-Discovery-In' -ErrorAction SilentlyContinue; "
        "New-NetFirewallRule -DisplayName 'OmniFlow USB-Discovery-In' -Direction Inbound -InterfaceAlias 'MacBridge' -Protocol UDP -LocalPort 24812 -Action Allow -Profile Any -ErrorAction SilentlyContinue | Out-Null; "
        "if (-not (Get-NetFirewallRule -DisplayName 'MacBridge SMB-In' -ErrorAction SilentlyContinue)) { "
        "New-NetFirewallRule -DisplayName 'MacBridge SMB-In' -Direction Inbound -InterfaceAlias 'MacBridge' -Protocol TCP -LocalPort 445 -Action Allow -Profile Any -ErrorAction SilentlyContinue | Out-Null }; "
        "if (-not (Get-NetFirewallRule -DisplayName 'MacBridge Ping-In' -ErrorAction SilentlyContinue)) { "
        "New-NetFirewallRule -DisplayName 'MacBridge Ping-In' -Direction Inbound -InterfaceAlias 'MacBridge' -Protocol ICMPv4 -IcmpType 8 -Action Allow -Profile Any -ErrorAction SilentlyContinue | Out-Null }\"";
    run_sys32_tool("WindowsPowerShell\\v1.0\\powershell.exe", ensureRules, NULL, 0);

    int confirmedPrivate = 0;
    for (int i = 0; i < 15 && g_running; i++) {
        char out[256] = {0};
        const char *psProf =
            "-NoProfile -NonInteractive -Command \""
            "$p = Get-NetConnectionProfile -InterfaceAlias 'MacBridge' -ErrorAction SilentlyContinue; "
            "if ($p) { "
            "if ($p.NetworkCategory -ne 'Private') { Set-NetConnectionProfile -InterfaceAlias 'MacBridge' -NetworkCategory Private -ErrorAction SilentlyContinue }; "
            "$p2 = Get-NetConnectionProfile -InterfaceAlias 'MacBridge' -ErrorAction SilentlyContinue; "
            "if ($p2) { Write-Output $p2.NetworkCategory } }\"";
        run_sys32_tool("WindowsPowerShell\\v1.0\\powershell.exe", psProf, out, sizeof(out));
        if (strstr(out, "Private") != NULL) {
            confirmedPrivate = 1;
            break;
        }
        if (g_stopEvent) {
            if (WaitForSingleObject(g_stopEvent, 1000) == WAIT_OBJECT_0) break;
        } else {
            Sleep(1000);
        }
    }

    if (g_running) {
        printf("[FW] Profile=%s\n", confirmedPrivate ? "Private" : "Public (Scoped rules active)");
    }
    return 0;
}

int main(int argc, char **argv) {
    harden_dll_search_order();
    SetConsoleOutputCP(65001);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    int pairIdx = 0;
    int waitCable = 1;
    int installOnly = 0;
    int doRestore = 0;
    const char *guidArg = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--pair") == 0 && i + 1 < argc) pairIdx = atoi(argv[++i]);
        else if (strcmp(argv[i], "--guid") == 0 && i + 1 < argc) guidArg = argv[++i];
        else if (strcmp(argv[i], "--no-wait") == 0) waitCable = 0;
        else if (strcmp(argv[i], "--install-only") == 0) installOnly = 1;
        else if (strcmp(argv[i], "--restore") == 0) doRestore = 1;
    }

    if (pairIdx < 0 || pairIdx > 3) {
        printf("[ERR] Invalid --pair %d (must be 0..3)\n", pairIdx);
        return 1;
    }

    int elev = mb_ensure_admin(argc, argv);
    if (elev > 0) return 0;
    if (elev < 0) return 1;

    if (doRestore) {
        return mb_restore_apple_driver();
    }

    printf("============================================================\n");
    printf(" OmniFlow USB-C Tunnel (Auto-Detect + WinUSB + Wintun)\n");
    printf("============================================================\n");

    int rc = 0;
    HMODULE hWinUsbDll = NULL, hWintunDll = NULL;
    HANDLE hFile = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE hIfs[8] = {0};
    int totalIfs = 0;
    WINTUN_ADAPTER_HANDLE adap = NULL;
    HANDLE tRx = NULL, tTx = NULL, tFw = NULL;
    BOOL txLockInit = FALSE;

    char stopEvName[64];
    snprintf(stopEvName, sizeof(stopEvName), "Local\\MacBridgeStop_%lu", GetCurrentProcessId());
    g_stopEvent = CreateEventA(NULL, TRUE, FALSE, stopEvName);
    SetConsoleCtrlHandler(ctrl_handler, TRUE);

    if (!guidArg) {
        if (ensure_apple_winusb(waitCable) != 0) {
            rc = 2;
            goto cleanup;
        }
    }
    if (installOnly) {
        printf("[DONE] Driver setup finished (--install-only).\n");
        rc = 0;
        goto cleanup;
    }

    hWinUsbDll = load_sys32_dll("winusb.dll");
    hWintunDll = load_wintun_dll();
    if (!hWinUsbDll || !hWintunDll) {
        printf("[ERR] Failed to load DLLs: winusb=%p wintun=%p err=%lu\n", (void*)hWinUsbDll, (void*)hWintunDll, GetLastError());
        rc = 1;
        goto cleanup;
    }

    LOAD_PROC(pWinUsb_Initialize, hWinUsbDll, "WinUsb_Initialize", PFN_WinUsb_Initialize);
    LOAD_PROC(pWinUsb_Free, hWinUsbDll, "WinUsb_Free", PFN_WinUsb_Free);
    LOAD_PROC(pWinUsb_GetAssociatedInterface, hWinUsbDll, "WinUsb_GetAssociatedInterface", PFN_WinUsb_GetAssociatedInterface);
    LOAD_PROC(pWinUsb_QueryInterfaceSettings, hWinUsbDll, "WinUsb_QueryInterfaceSettings", PFN_WinUsb_QueryInterfaceSettings);
    LOAD_PROC(pWinUsb_SetCurrentAlternateInterface, hWinUsbDll, "WinUsb_SetCurrentAlternateSetting", PFN_WinUsb_SetCurrentAlternateInterface);
    LOAD_PROC(pWinUsb_QueryPipe, hWinUsbDll, "WinUsb_QueryPipe", PFN_WinUsb_QueryPipe);
    LOAD_PROC(pWinUsb_ControlTransfer, hWinUsbDll, "WinUsb_ControlTransfer", PFN_WinUsb_ControlTransfer);
    LOAD_PROC(pWinUsb_ReadPipe, hWinUsbDll, "WinUsb_ReadPipe", PFN_WinUsb_ReadPipe);
    LOAD_PROC(pWinUsb_WritePipe, hWinUsbDll, "WinUsb_WritePipe", PFN_WinUsb_WritePipe);
    pWinUsb_SetPipePolicy = (PFN_WinUsb_SetPipePolicy)(void*)GetProcAddress(hWinUsbDll, "WinUsb_SetPipePolicy");
    pWinUsb_AbortPipe     = (PFN_WinUsb_AbortPipe)(void*)GetProcAddress(hWinUsbDll, "WinUsb_AbortPipe");

    LOAD_PROC(pWintunCreateAdapter, hWintunDll, "WintunCreateAdapter", PFN_WintunCreateAdapter);
    LOAD_PROC(pWintunCloseAdapter, hWintunDll, "WintunCloseAdapter", PFN_WintunCloseAdapter);
    LOAD_PROC(pWintunStartSession, hWintunDll, "WintunStartSession", PFN_WintunStartSession);
    LOAD_PROC(pWintunEndSession, hWintunDll, "WintunEndSession", PFN_WintunEndSession);
    LOAD_PROC(pWintunGetReadWaitEvent, hWintunDll, "WintunGetReadWaitEvent", PFN_WintunGetReadWaitEvent);
    LOAD_PROC(pWintunReceivePacket, hWintunDll, "WintunReceivePacket", PFN_WintunReceivePacket);
    LOAD_PROC(pWintunReleaseReceivePacket, hWintunDll, "WintunReleaseReceivePacket", PFN_WintunReleaseReceivePacket);
    LOAD_PROC(pWintunAllocateSendPacket, hWintunDll, "WintunAllocateSendPacket", PFN_WintunAllocateSendPacket);
    LOAD_PROC(pWintunSendPacket, hWintunDll, "WintunSendPacket", PFN_WintunSendPacket);

    char devPath[1024] = {0};
    for (int retry = 0; retry < 10 && g_running; retry++) {
        if (find_winusb_apple_path(devPath, sizeof(devPath), guidArg)) break;
        if (retry >= 2 && !is_apple_usb_present()) {
            printf("[USB] Cable disconnected before tunnel opened, stopping...\n");
            rc = 2;
            goto cleanup;
        }
        if (g_stopEvent) WaitForSingleObject(g_stopEvent, 500);
        else Sleep(500);
    }
    if (!devPath[0]) {
        printf("[ERR] WinUSB interface path did not appear. Try replugging the USB-C cable.\n");
        rc = 2;
        goto cleanup;
    }
    printf("[USB] Opening: %s\n", devPath);

    hFile = CreateFileA(devPath, GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (is_usb_disconnect_err(err)) {
            printf("[USB] Cable disconnected during tunnel setup (err=%lu), stopping...\n", err);
        } else {
            printf("[ERR] CreateFile failed: %lu (if 5, close any existing omniflow-usb/MacBridge instance)\n", err);
        }
        rc = 3;
        goto cleanup;
    }

    if (!pWinUsb_Initialize(hFile, &hIfs[0])) {
        DWORD err = GetLastError();
        if (is_usb_disconnect_err(err)) {
            printf("[USB] Cable disconnected during tunnel setup (err=%lu), stopping...\n", err);
        } else {
            printf("[ERR] WinUsb_Initialize failed: %lu\n", err);
        }
        rc = 4;
        goto cleanup;
    }

    totalIfs = 1;
    for (UCHAR a = 0; a < 7; a++) {
        if (pWinUsb_GetAssociatedInterface(hIfs[0], a, &hIfs[a + 1])) totalIfs++;
        else break;
    }

    int ctrlIdx = pairIdx * 2;
    int dataIdx = pairIdx * 2 + 1;
    if (dataIdx >= totalIfs) {
        printf("[ERR] pair %d out of range (totalIfs=%d)\n", pairIdx, totalIfs);
        rc = 5;
        goto cleanup;
    }

    WINUSB_INTERFACE_HANDLE hCtrl = hIfs[ctrlIdx];
    g_dataIf = hIfs[dataIdx];

    WINUSB_SETUP_PACKET sp = {0xA1, 0x80, 0, (USHORT)ctrlIdx, sizeof(g_ntb)};
    ULONG xfer = 0;
    ZeroMemory(&g_ntb, sizeof(g_ntb));
    if (pWinUsb_ControlTransfer(hCtrl, sp, (PUCHAR)&g_ntb, sizeof(g_ntb), &xfer, NULL) &&
        xfer == sizeof(g_ntb) && g_ntb.wLength == 0x1C) {
        if (!is_pow2_u16(g_ntb.wNdpOutAlignment) || g_ntb.wNdpOutAlignment < 4 || g_ntb.wNdpOutAlignment > 64) {
            g_ntb.wNdpOutAlignment = 4;
        }
        if (!is_pow2_u16(g_ntb.wNdpOutDivisor) || g_ntb.wNdpOutDivisor < 4 || g_ntb.wNdpOutDivisor > 64) {
            g_ntb.wNdpOutDivisor = 4;
        }
        g_ntb.wNdpOutPayloadRemainder %= g_ntb.wNdpOutDivisor;
        printf("[NCM] NTB params: inMax=%u outMax=%u outAlign=%u outDiv=%u maxDgram=%u\n",
               g_ntb.dwNtbInMaxSize, g_ntb.dwNtbOutMaxSize, g_ntb.wNdpOutAlignment,
               g_ntb.wNdpOutDivisor, g_ntb.wNtbOutMaxDatagrams);
    } else {
        ZeroMemory(&g_ntb, sizeof(g_ntb));
        g_ntb.dwNtbInMaxSize = 16384;
        g_ntb.dwNtbOutMaxSize = 16384;
        g_ntb.wNdpOutAlignment = 4;
        g_ntb.wNdpOutDivisor = 4;
    }

    uint32_t inMax = (g_ntb.dwNtbInMaxSize > 0 && g_ntb.dwNtbInMaxSize <= 32768) ? g_ntb.dwNtbInMaxSize : 16384;
    WINUSB_SETUP_PACKET spSize = {0x21, 0x86, 0, (USHORT)ctrlIdx, 4};
    pWinUsb_ControlTransfer(hCtrl, spSize, (PUCHAR)&inMax, 4, &xfer, NULL);

    WINUSB_SETUP_PACKET spFilt = {0x21, 0x43, 0x000E, (USHORT)ctrlIdx, 0};
    pWinUsb_ControlTransfer(hCtrl, spFilt, NULL, 0, &xfer, NULL);

    pWinUsb_SetCurrentAlternateInterface(g_dataIf, 0);
    Sleep(200);
    if (!pWinUsb_SetCurrentAlternateInterface(g_dataIf, 1)) {
        DWORD err = GetLastError();
        if (is_usb_disconnect_err(err)) {
            printf("[USB] Cable disconnected during tunnel setup (err=%lu), stopping...\n", err);
        } else {
            printf("[ERR] SetCurrentAlternateSetting(1) failed: %lu\n", err);
        }
        rc = 6;
        goto cleanup;
    }

    USB_INTERFACE_DESCRIPTOR altDesc = {0};
    if (pWinUsb_QueryInterfaceSettings(g_dataIf, 1, &altDesc)) {
        for (UCHAR p = 0; p < altDesc.bNumEndpoints; p++) {
            WINUSB_PIPE_INFORMATION pi = {0};
            if (pWinUsb_QueryPipe(g_dataIf, 1, p, &pi)) {
                if (pi.PipeId & 0x80) g_epIn = pi.PipeId; else g_epOut = pi.PipeId;
            }
        }
    }
    if (pWinUsb_SetPipePolicy) {
        ULONG txTimeoutMs = 1000; /* 0x03 = PIPE_TRANSFER_TIMEOUT */
        pWinUsb_SetPipePolicy(g_dataIf, g_epOut, 0x03, sizeof(txTimeoutMs), &txTimeoutMs);
    }

    GUID adapGuid = {0x6b3a1201, 0x9c4e, 0x4b12, {0x9a, 0x11, 0x05, 0xac, 0x19, 0x02, 0x00, 0x01}};
    adap = pWintunCreateAdapter(L"MacBridge", L"MacBridge", &adapGuid);
    if (!adap) {
        printf("[ERR] WintunCreateAdapter failed: %lu\n", GetLastError());
        rc = 7;
        goto cleanup;
    }
    g_session = pWintunStartSession(adap, 0x400000);
    if (!g_session) {
        printf("[ERR] WintunStartSession failed: %lu\n", GetLastError());
        rc = 8;
        goto cleanup;
    }

    select_tunnel_subnet(pairIdx);

    char netshArgs[256];
    snprintf(netshArgs, sizeof(netshArgs),
             "interface ip set address name=\"MacBridge\" static %u.%u.%u.%u 255.255.255.0",
             WIN_IP[0], WIN_IP[1], WIN_IP[2], WIN_IP[3]);
    run_sys32_tool("netsh.exe", netshArgs, NULL, 0);
    run_sys32_tool("netsh.exe", "interface ipv4 set subinterface \"MacBridge\" mtu=1500 store=active", NULL, 0);

    if (!g_running || !is_apple_usb_present()) {
        printf("[USB] Cable disconnected during tunnel setup, stopping...\n");
        rc = 2;
        goto cleanup;
    }

    printf("------------------------------------------------------------\n");
    printf("[READY] Windows IP : %u.%u.%u.%u / 24\n", WIN_IP[0], WIN_IP[1], WIN_IP[2], WIN_IP[3]);
    printf("[READY] Mac IP     : %u.%u.%u.%u / 24 (Auto via DHCP)\n", MAC_IP[0], MAC_IP[1], MAC_IP[2], MAC_IP[3]);
    printf("[TIP]   Mac Finder Cmd+K -> smb://%u.%u.%u.%u\n", WIN_IP[0], WIN_IP[1], WIN_IP[2], WIN_IP[3]);
    printf("[TIP]   Press Ctrl+C to stop (run omniflow-restore.exe to revert driver)\n");
    printf("------------------------------------------------------------\n");
    printf("[OK] Tunnel UP (%u.%u.%u.%u <-> %u.%u.%u.%u)\n",
           WIN_IP[0], WIN_IP[1], WIN_IP[2], WIN_IP[3],
           MAC_IP[0], MAC_IP[1], MAC_IP[2], MAC_IP[3]);

    InitializeCriticalSection(&g_txLock);
    txLockInit = TRUE;
    tRx = CreateThread(NULL, 0, usb_rx_thread, NULL, 0, NULL);
    tTx = CreateThread(NULL, 0, tun_rx_thread, NULL, 0, NULL);
    if (!tRx || !tTx) {
        printf("[ERR] Failed to start worker threads (%lu)\n", GetLastError());
        rc = 9;
        goto cleanup;
    }
    tFw = CreateThread(NULL, 0, fw_setup_thread, NULL, 0, NULL);

    while (g_running) {
        if (g_stopEvent) WaitForSingleObject(g_stopEvent, 2000);
        else Sleep(2000);
        if (!g_running) break;
        printf("[STAT] RX_frames=%llu TX_frames=%llu peerMAC=%s\n",
               (unsigned long long)InterlockedExchangeAdd64(&g_rxFrames, 0),
               (unsigned long long)InterlockedExchangeAdd64(&g_txFrames, 0),
               g_hasPeerMac ? "learned" : "unknown");
    }

cleanup:
    InterlockedExchange(&g_running, 0);
    if (g_stopEvent) SetEvent(g_stopEvent);
    if (g_dataIf && pWinUsb_AbortPipe) {
        pWinUsb_AbortPipe(g_dataIf, g_epIn);
        pWinUsb_AbortPipe(g_dataIf, g_epOut);
    }
    if (hFile != INVALID_HANDLE_VALUE) CancelIoEx(hFile, NULL);
    if (g_session && pWintunGetReadWaitEvent) {
        HANDLE tunEv = pWintunGetReadWaitEvent(g_session);
        if (tunEv) SetEvent(tunEv);
    }

    BOOL rxExited = TRUE, txExited = TRUE, fwExited = TRUE;
    if (tRx) {
        rxExited = (WaitForSingleObject(tRx, 5000) == WAIT_OBJECT_0);
        CloseHandle(tRx);
    }
    if (tTx) {
        txExited = (WaitForSingleObject(tTx, 5000) == WAIT_OBJECT_0);
        CloseHandle(tTx);
    }
    if (tFw) {
        fwExited = (WaitForSingleObject(tFw, 4000) == WAIT_OBJECT_0);
        CloseHandle(tFw);
    }

    /* Only free shared WinUSB / Wintun / lock / event objects if all worker threads terminated cleanly (prevents UAF). */
    if (!rxExited || !txExited || !fwExited) {
        printf("[WARN] Worker thread teardown timed out; exiting process directly for safe OS reclaim.\n");
        ExitProcess((UINT)rc);
    }

    if (g_session && pWintunEndSession) { pWintunEndSession(g_session); g_session = NULL; }
    if (adap && pWintunCloseAdapter) { pWintunCloseAdapter(adap); adap = NULL; }
    if (txLockInit) DeleteCriticalSection(&g_txLock);
    if (pWinUsb_Free) {
        for (int i = totalIfs - 1; i >= 0; i--) {
            if (hIfs[i]) pWinUsb_Free(hIfs[i]);
        }
    }
    if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
    if (g_stopEvent) { CloseHandle(g_stopEvent); g_stopEvent = NULL; }
    if (hWintunDll) FreeLibrary(hWintunDll);
    if (hWinUsbDll) FreeLibrary(hWinUsbDll);
    return rc;
}
