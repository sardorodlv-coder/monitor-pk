// Макет панели задач Windows 10: те же окна и та же логика перекладки, что у проводника.
// Проверяем, что индикатор встаёт между списком окон и значками, следит за изменениями и возвращает место.
#include <windows.h>
#include <stdio.h>
static HWND T, R, K, N; static int trayW = 300, H = 40;
static void Layout() { RECT c; GetClientRect(T, &c); MoveWindow(N, c.right - trayW, 0, trayW, c.bottom, TRUE); MoveWindow(R, 100, 0, c.right - trayW - 100, c.bottom, TRUE); }
static LRESULT CALLBACK P(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (h == R && m == WM_SIZE) { RECT c; GetClientRect(R, &c); MoveWindow(K, 0, 0, c.right, c.bottom, TRUE); }
  if (h == T && m == WM_SIZE) Layout();
  if (m == WM_PAINT) { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT c; GetClientRect(h, &c); HBRUSH b = CreateSolidBrush(h == K ? RGB(60, 70, 90) : h == N ? RGB(70, 50, 60) : RGB(28, 33, 44)); FillRect(d, &c, b); DeleteObject(b); EndPaint(h, &p); return 0; }
  return DefWindowProcW(h, m, w, l); }
static void Pump(int ms) { DWORD t = GetTickCount(); MSG m; while (GetTickCount() - t < (DWORD)ms) { while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(5); } }
static bool Check(const char* n, bool on) {
  RECT k, t, b{}; GetWindowRect(K, &k); GetWindowRect(N, &t); HWND bar = FindWindowExW(T, nullptr, L"MonitorPkBar", nullptr); bool vis = bar && IsWindowVisible(bar); if (bar) GetWindowRect(bar, &b);
  bool ok = on ? vis && b.right == t.left && b.left == k.right && b.bottom - b.top == H : !vis && k.right == t.left;
  printf("%-46s %s  список ..%d | индикатор %d..%d | значки %d..\n", n, ok ? "ОК " : "НЕТ", k.right, b.left, b.right, t.left); fflush(stdout); return ok; }
static void Shot(const wchar_t* f) { RECT r; GetWindowRect(T, &r); int w = r.right - r.left, h = r.bottom - r.top; HDC s = GetDC(0), d = CreateCompatibleDC(s); BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, h, 1, 32, BI_RGB }; void* p; HBITMAP b = CreateDIBSection(s, &bi, 0, &p, 0, 0); SelectObject(d, b); BitBlt(d, 0, 0, w, h, s, r.left, r.top, SRCCOPY);
  BITMAPFILEHEADER fh{ 0x4D42, (DWORD)(54 + w * h * 4), 0, 0, 54 }; FILE* o; if (!_wfopen_s(&o, f, L"wb")) { fwrite(&fh, 14, 1, o); fwrite(&bi.bmiHeader, 40, 1, o); fwrite(p, 1, w * h * 4, o); fclose(o); } }
int wmain(int c, wchar_t** v) {
  SetConsoleOutputCP(65001); SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); const wchar_t* cl[] = { L"MpkMockTray", L"ReBarWindow32", L"MSTaskSwWClass", L"TrayNotifyWnd" };
  WNDCLASSW wc{}; wc.lpfnWndProc = P; wc.hInstance = GetModuleHandleW(0); for (auto n : cl) { wc.lpszClassName = n; UnregisterClassW(n, 0); RegisterClassW(&wc); }
  T = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cl[0], L"", WS_POPUP | WS_CLIPCHILDREN, 200, 900, 1400, H, 0, 0, wc.hInstance, 0);
  R = CreateWindowExW(0, cl[1], L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 10, 10, T, 0, wc.hInstance, 0); K = CreateWindowExW(0, cl[2], L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, R, 0, wc.hInstance, 0); N = CreateWindowExW(0, cl[3], L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 10, 10, T, 0, wc.hInstance, 0);
  Layout(); ShowWindow(T, SW_SHOWNOACTIVATE); Pump(300); int bad = 0; bad += !Check("до запуска", false);
  auto run = [&](const wchar_t* a, bool wait) { wchar_t cmd[600]; swprintf_s(cmd, L"\"%s\" %s", v[1], a); STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{}; CreateProcessW(0, cmd, 0, 0, 0, 0, 0, 0, &si, &pi); if (wait) { while (WaitForSingleObject(pi.hProcess, 0) != WAIT_OBJECT_0) Pump(20); } return pi.hProcess; };
  HANDLE p = run(L"--tray --taskbar MpkMockTray", false); Pump(4000); bad += !Check("запущена", true); Shot(v[2]);
  trayW = 340; Layout(); Pump(400); bad += !Check("добавился значок", true);
  trayW = 260; Layout(); Pump(400); bad += !Check("значков стало меньше", true);
  SetWindowPos(T, 0, 200, 900, 1100, H, SWP_NOZORDER | SWP_NOACTIVATE); Pump(400); bad += !Check("экран стал уже", true);
  H = 30; SetWindowPos(T, 0, 200, 910, 1100, H, SWP_NOZORDER | SWP_NOACTIVATE); Pump(400); bad += !Check("маленькие кнопки (30 px)", true); Shot(v[3]);
  H = 60; SetWindowPos(T, 0, 200, 880, 1100, H, SWP_NOZORDER | SWP_NOACTIVATE); Pump(400); bad += !Check("высокая панель (60 px)", true);
  SetWindowPos(T, 0, 200, 300, 62, 600, SWP_NOZORDER | SWP_NOACTIVATE); Pump(400); { HWND b = FindWindowExW(T, 0, L"MonitorPkBar", 0); bool ok = b && !IsWindowVisible(b); bad += !ok; printf("%-46s %s\n", "вертикальная панель: индикатор спрятан", ok ? "ОК" : "НЕТ"); }
  H = 40; SetWindowPos(T, 0, 200, 900, 1400, H, SWP_NOZORDER | SWP_NOACTIVATE); Pump(500); bad += !Check("снова горизонтальная", true);
  FILETIME a, b, k0, u0, k1, u1; GetProcessTimes(p, &a, &b, &k0, &u0); Pump(10000); GetProcessTimes(p, &a, &b, &k1, &u1); printf("расход за 10 с: %.0f мс\n", ((k1.dwLowDateTime - k0.dwLowDateTime) + (u1.dwLowDateTime - u0.dwLowDateTime)) / 1e4);
  run(L"--stop", true); Pump(500); bad += !Check("закрыта: место вернулось", false);
  printf(bad ? "ОШИБОК: %d\n" : "ВСЁ ПРОШЛО\n", bad); return bad; }
