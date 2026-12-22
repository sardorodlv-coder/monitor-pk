// Monitor PK: общее для программы, модуля панели задач и службы датчика.
#pragma once
#include <windows.h>
#include <guiddef.h>

#define MPK_VERSION_W   L"1.1.0"
#define MPK_TAP_CLASS   L"MonitorPkTapWnd1"     // окно модуля внутри проводника (message-only)
#define MPK_BAR_CLASS   L"MonitorPkBar"         // индикатор
#define MPK_PIPE        L"\\\\.\\pipe\\MonitorPkCpu"
#define MPK_SERVICE     L"MonitorPkSensor"

// программа -> модуль: wParam = ширина места в dip (0 = убрать), lParam = HWND индикатора
#define MPK_RESERVE     (WM_APP + 1)
// модуль -> программа: wParam = левый край часов в px от левого края панели, lParam = масштаб * 1000
#define MPK_PLACE       (WM_APP + 2)

// {5E2C6D0A-7B3F-4C9E-9A51-3D8C1F60B7A2}
static const CLSID CLSID_MonitorPkTap =
{ 0x5e2c6d0a, 0x7b3f, 0x4c9e, { 0x9a, 0x51, 0x3d, 0x8c, 0x1f, 0x60, 0xb7, 0xa2 } };

struct CpuReply { DWORD ok; LONG tempC; LONG tjMax; DWORD err; };
