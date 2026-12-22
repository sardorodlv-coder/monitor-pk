// Служба MonitorPkSensor: единственное, что она умеет, - прочитать температуру процессора и ответить числом.
// Запускается по требованию программы; если 30 секунд никто не спрашивает, сама завершается.
#include "sensors.h"
#include "resource.h"
#include <sddl.h>
#include <shlobj.h>
#include <stdio.h>
#include <intrin.h>
#include <string.h>

typedef HRESULT(WINAPI* P_open)(PHANDLE);
typedef HRESULT(WINAPI* P_load)(HANDLE, const UCHAR*, SIZE_T);
typedef HRESULT(WINAPI* P_exec)(HANDLE, PCSTR, const ULONG64*, SIZE_T, PULONG64, SIZE_T, PSIZE_T);
typedef HRESULT(WINAPI* P_close)(HANDLE);

static std::wstring PawnDir()
{
    wchar_t p[MAX_PATH]{}; DWORD z = sizeof p;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PawnIO", L"InstallLocation", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, p, &z) == 0 && *p) {
        std::wstring s = p; if (s.front() == L'"') { s.erase(0, 1); if (!s.empty() && s.back() == L'"') s.pop_back(); }
        if (!s.empty() && s.back() == L'\\') s.pop_back();
        return s;
    }
    PWSTR f; std::wstring s; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64, 0, nullptr, &f))) { s = f; CoTaskMemFree(f); }
    return s + L"\\PawnIO";
}
static bool PawnInstalled() { return GetFileAttributesW((PawnDir() + L"\\PawnIOLib.dll").c_str()) != INVALID_FILE_ATTRIBUTES; }

// Температура процессора. Модули драйвера подписаны автором PawnIO, мы только читаем.
//  Intel                        IntelMSR:    датчик корпуса 0x1B1 (или самое горячее ядро 0x19C), предел 0x1A2
//  AMD Ryzen/EPYC (17h..1Ah)    AMDFamily17: регистр SMN 0x59800, поправки как в k10temp и LibreHardwareMonitor
//  AMD до Ryzen (10h..16h)      AMDFamily10: регистр 0xA4 северного моста или SMU
struct CpuTemp {
    enum Kind { None, Intel, Zen, K10 } kind = None;
    HMODULE lib = nullptr; HANDLE h = nullptr; P_exec exec = nullptr; P_close close_ = nullptr; HANDLE pci = nullptr;
    int tj = 0, family = 0, model = 0; bool package = false; float fix = 0; DWORD err = 0;

    void detect()
    {
        int r[4]; char vendor[13]{}; __cpuid(r, 0); int leaves = r[0]; memcpy(vendor, &r[1], 4); memcpy(vendor + 4, &r[3], 4); memcpy(vendor + 8, &r[2], 4);
        __cpuid(r, 1); family = (r[0] >> 8) & 15; model = (r[0] >> 4) & 15;
        if (family == 15 || family == 6) model |= ((r[0] >> 16) & 15) << 4;
        if (family == 15) family += (r[0] >> 20) & 255;
        if (!strcmp(vendor, "GenuineIntel")) {
            if (leaves >= 6) { __cpuid(r, 6); if (r[0] & 1) kind = Intel; package = (r[0] >> 6) & 1; }      // есть ли цифровой датчик и датчик корпуса
        } else if (!strcmp(vendor, "AuthenticAMD")) {
            char n[49]{}; for (int i = 0; i < 3; i++) { __cpuid(r, 0x80000002 + i); memcpy(n + i * 16, r, 16); }
            if (family >= 0x17 && family <= 0x1A) {
                kind = Zen;                                      // у этих моделей датчик намеренно завышен
                if (strstr(n, "1600X") || strstr(n, "1700X") || strstr(n, "1800X")) fix = -20;
                else if (strstr(n, "Threadripper 19") || strstr(n, "Threadripper 29")) fix = -27;
                else if (strstr(n, "2700X")) fix = -10;
            } else if (family >= 0x10 && family <= 0x16) kind = K10;
        }
    }
    bool call(const char* fn, const ULONG64* in, SIZE_T cin, ULONG64& v)
    {
        SIZE_T n = 0; HRESULT r = exec(h, fn, in, cin, &v, 1, &n);
        if (FAILED(r) || n < 1) { err = FAILED(r) ? (DWORD)r : ERROR_INVALID_DATA; return false; }
        return true;
    }
    bool msr(ULONG64 a, ULONG64& v) { return call("ioctl_read_msr", &a, 1, v); }
    bool pciCall(const char* fn, ULONG64 a, ULONG64& v)          // общий замок с другими программами мониторинга
    {
        if (!pci) pci = CreateMutexW(nullptr, FALSE, L"Global\\Access_PCI");
        if (!pci) pci = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, L"Global\\Access_PCI");
        if (pci) { DWORD w = WaitForSingleObject(pci, 50); if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) { err = ERROR_BUSY; return false; } }
        bool ok = call(fn, &a, 1, v); if (pci) ReleaseMutex(pci); return ok;
    }
    bool open()
    {
        if (h) return true;
        if (kind == None) detect();
        if (kind == None) { err = ERROR_NOT_SUPPORTED; return false; }
        if (!lib) lib = LoadLibraryExW((PawnDir() + L"\\PawnIOLib.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) { err = GetLastError(); return false; }
        auto o = (P_open)GetProcAddress(lib, "pawnio_open"); auto l = (P_load)GetProcAddress(lib, "pawnio_load");
        exec = (P_exec)GetProcAddress(lib, "pawnio_execute"); close_ = (P_close)GetProcAddress(lib, "pawnio_close");
        if (!o || !l || !exec || !close_) { err = ERROR_PROC_NOT_FOUND; return false; }
        HRESULT r = o(&h); if (FAILED(r)) { err = (DWORD)r; h = nullptr; return false; }
        HRSRC rs = FindResourceW(nullptr, MAKEINTRESOURCEW(kind == Intel ? IDR_INTELMSR : kind == Zen ? IDR_AMD17 : IDR_AMD10), RT_RCDATA);
        r = l(h, (const UCHAR*)LockResource(LoadResource(nullptr, rs)), SizeofResource(nullptr, rs));
        if (FAILED(r)) { err = (DWORD)r; shut(); return false; }
        if (kind == Intel) {
            ULONG64 v; if (msr(0x1A2, v)) tj = (int)((v >> 16) & 0xFF);      // предел процессора (TjMax)
            if (tj < 50 || tj > 130) tj = 100;
        }
        return true;
    }
    void shut() { if (h) close_(h); h = nullptr; }
    static float decodeZen(ULONG64 v, float fix)
    {
        float t = ((v >> 21) & 0x7FF) * 0.125f; if ((v & 0x80000) || (v & 0x30000) == 0x30000) t -= 49; return t + fix;
    }
    static bool decodeK10(ULONG64 v, int family, int model, float& t)
    {
        ULONG64 sel = v & 0x30000, raw = (v >> 21) & 0x7FF;
        if (family == 0x15 && model >= 0x60 && model <= 0x7F && sel) return false;      // LibreHardwareMonitor такое значение не принимает
        bool off = (family == 0x15 || family == 0x16) && sel == 0x30000;
        if (off && family == 0x15 && model <= 0x0F) raw &= 0x7FC;
        t = raw / 8.0f - (off ? 49 : 0); return true;
    }
    void read(CpuReply& a)
    {
        a = {}; ULONG64 v = 0; float t = 0; bool ok = false;
        if (!open()) { a.err = err; return; }
        if (kind == Intel && package) { ok = msr(0x1B1, v); t = (float)(tj - (int)((v >> 16) & 0x7F)); }
        else if (kind == Intel) {                                 // старые Intel: спрашиваем каждое ядро, берём самое горячее
            DWORD n = min(64ul, GetActiveProcessorCount(0)); int best = 127;
            for (DWORD i = 0; i < n; i++) { DWORD_PTR o = SetThreadAffinityMask(GetCurrentThread(), 1ull << i); if (o && msr(0x19C, v) && (v & 0x80000000)) { best = min(best, (int)((v >> 16) & 0x7F)); ok = true; } if (o) SetThreadAffinityMask(GetCurrentThread(), o); }
            t = (float)(tj - best);
        }
        else if (kind == Zen) { ok = pciCall("ioctl_read_smn", 0x59800, v); t = decodeZen(v, fix); }
        else if (family == 0x15 && model >= 0x60 && model <= 0x7F) { ok = pciCall("ioctl_read_smu", 0xD8200CA4, v) && decodeK10(v, family, model, t); }
        else { ULONG64 in[2] = { 0, 0xA4 }; ok = call("ioctl_read_miscctl", in, 2, v) && decodeK10(v, family, model, t); }
        if (ok && (t < 1 || t > 150)) { ok = false; err = ERROR_INVALID_DATA; }
        if (!ok) { a.err = err ? err : ERROR_INVALID_DATA; if (err != ERROR_BUSY) shut(); return; }
        a.ok = 1; a.tjMax = tj; a.tempC = (LONG)(t + 0.5f);
    }
};
#ifdef MPK_SELFTEST
int DecodeSelfTest()                                              // контрольные значения посчитаны по формулам Linux k10temp
{
    int bad = 0; auto eq = [&](float a, float b) { if (a < b - .01f || a > b + .01f) { bad++; printf("FAIL %f != %f\n", a, b); } }; float t = 0;
    eq(CpuTemp::decodeZen((ULONG64)(45 * 8) << 21, 0), 45); eq(CpuTemp::decodeZen(((ULONG64)((60 + 49) * 8) << 21) | 0x80000, 0), 60);
    eq(CpuTemp::decodeZen(((ULONG64)((72 + 49) * 8) << 21) | 0x30000, 0), 72); eq(CpuTemp::decodeZen((ULONG64)(65 * 8) << 21, -20), 45);
    CpuTemp::decodeK10((ULONG64)(38 * 8) << 21, 0x10, 4, t); eq(t, 38); CpuTemp::decodeK10(((ULONG64)((41 + 49) * 8) << 21) | 0x30000, 0x15, 0x30, t); eq(t, 41);
    if (CpuTemp::decodeK10(0x30000, 0x15, 0x65, t)) bad++;
    CpuTemp c; c.detect(); printf("этот процессор: kind=%d family=%X model=%X package=%d; ошибок %d\n", c.kind, c.family, c.model, c.package, bad); return bad;
}
#endif

static SERVICE_STATUS_HANDLE g_sh; static HANDLE g_stop;
static void Status(DWORD s) { SERVICE_STATUS st{ SERVICE_WIN32_OWN_PROCESS, s, s == SERVICE_RUNNING ? (DWORD)SERVICE_ACCEPT_STOP : 0 }; SetServiceStatus(g_sh, &st); }
static DWORD WINAPI Ctl(DWORD c, DWORD, LPVOID, LPVOID) { if (c == SERVICE_CONTROL_STOP) SetEvent(g_stop); return c == SERVICE_CONTROL_STOP || c == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED; }

static void WINAPI Run(DWORD, LPWSTR*)
{
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_sh = RegisterServiceCtrlHandlerExW(MPK_SERVICE, Ctl, nullptr);
    PSECURITY_DESCRIPTOR sd = nullptr;     // спрашивать могут только вошедшие в Windows пользователи этого ПК
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GRGW;;;IU)", SDDL_REVISION_1, &sd, nullptr);
    SECURITY_ATTRIBUTES sa{ sizeof sa, sd, FALSE };
    HANDLE p = CreateNamedPipeW(MPK_PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 64, 64, 200, &sa);
    LocalFree(sd);
    if (p == INVALID_HANDLE_VALUE) { Status(SERVICE_STOPPED); return; }
    Status(SERVICE_RUNNING);
    CpuTemp t; OVERLAPPED o{}; o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); HANDLE w[2] = { g_stop, o.hEvent };
    auto wait = [&](BOOL done, DWORD ms) {
        DWORD n; if (!done && GetLastError() != ERROR_IO_PENDING) return GetLastError() == ERROR_PIPE_CONNECTED;
        if (done) return true;
        if (WaitForMultipleObjects(2, w, FALSE, ms) != WAIT_OBJECT_0 + 1) { CancelIo(p); GetOverlappedResult(p, &o, &n, TRUE); return false; }
        return GetOverlappedResult(p, &o, &n, FALSE) != 0;
    };
    for (;;) {
        ResetEvent(o.hEvent);
        if (!wait(ConnectNamedPipe(p, &o), 30000)) break;
        BYTE q; ResetEvent(o.hEvent);
        if (wait(ReadFile(p, &q, 1, nullptr, &o), 500)) {
            CpuReply a; t.read(a); ResetEvent(o.hEvent);
            if (wait(WriteFile(p, &a, sizeof a, nullptr, &o), 500)) { ResetEvent(o.hEvent); wait(ReadFile(p, &q, 1, nullptr, &o), 500); }  // ждём, пока клиент заберёт ответ
        }
        DisconnectNamedPipe(p);
        if (WaitForSingleObject(g_stop, 0) == WAIT_OBJECT_0) break;
    }
    t.shut(); CloseHandle(p);
    Status(SERVICE_STOPPED);
}
int ServiceMain_() { SERVICE_TABLE_ENTRYW t[] = { { (LPWSTR)MPK_SERVICE, Run }, {} }; return StartServiceCtrlDispatcherW(t) ? 0 : 1; }

bool ServiceStartIfNeeded()
{
    SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT); if (!m) return false;
    SC_HANDLE s = OpenServiceW(m, MPK_SERVICE, SERVICE_START); DWORD e = GetLastError(); bool ok = false;
    if (s) { ok = StartServiceW(s, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING; e = GetLastError(); CloseServiceHandle(s); }
    CloseServiceHandle(m); SetLastError(e); return ok;
}

static DWORD RunWait(std::wstring cmd)
{
    STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi; DWORD c = GetLastError();
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return GetLastError();
    WaitForSingleObject(pi.hProcess, 120000); GetExitCodeProcess(pi.hProcess, &c); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return c;
}

int ServiceInstall()
{
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH); std::wstring dir = me; dir.erase(dir.rfind(L'\\'));
    if (!PawnInstalled()) {
        DWORD c = RunWait(L"\"" + dir + L"\\PawnIO_setup.exe\" -install -silent");
        DWORD one = 1; RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\MonitorPK", L"DriverByUs", REG_DWORD, &one, sizeof one);
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\MonitorPK", L"DriverResult", REG_DWORD, &c, sizeof c);
    }
    SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT); if (!m) return 2;
    std::wstring bin = std::wstring(L"\"") + me + L"\" --service";
    SC_HANDLE s = OpenServiceW(m, MPK_SERVICE, SERVICE_ALL_ACCESS);
    if (s) { SERVICE_STATUS st; ControlService(s, SERVICE_CONTROL_STOP, &st); ChangeServiceConfigW(s, SERVICE_NO_CHANGE, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, bin.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, L"Monitor PK: датчик процессора"); }
    else s = CreateServiceW(m, MPK_SERVICE, L"Monitor PK: датчик процессора", SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, bin.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
    if (!s) { CloseServiceHandle(m); return 3; }
    SERVICE_DESCRIPTIONW d{ (LPWSTR)L"Читает температуру процессора для программы Monitor PK. Работает, только пока открыта программа." };
    ChangeServiceConfig2W(s, SERVICE_CONFIG_DESCRIPTION, &d);
    PSECURITY_DESCRIPTOR sd = nullptr;     // обычному пользователю: только узнать состояние, запустить и остановить
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;CCLCSWRPWPDTLOCRRC;;;SY)(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;BA)(A;;CCLCSWRPWPLO;;;IU)", SDDL_REVISION_1, &sd, nullptr)) {
        SetServiceObjectSecurity(s, DACL_SECURITY_INFORMATION, sd); LocalFree(sd);
    }
    CloseServiceHandle(s); CloseServiceHandle(m);
    return PawnInstalled() ? 0 : 4;
}
int ServiceRemove(bool withDriver)
{
    if (SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT)) {
        if (SC_HANDLE s = OpenServiceW(m, MPK_SERVICE, SERVICE_ALL_ACCESS)) { SERVICE_STATUS st; ControlService(s, SERVICE_CONTROL_STOP, &st); Sleep(500); DeleteService(s); CloseServiceHandle(s); }
        CloseServiceHandle(m);
    }
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH); std::wstring dir = me; dir.erase(dir.rfind(L'\\'));
    // модуль ещё открыт в проводнике: убираем его в сторону, Windows сотрёт при следующем включении
    wchar_t w[MAX_PATH]; GetWindowsDirectoryW(w, MAX_PATH); std::wstring old = std::wstring(w) + L"\\Temp\\MonitorPKTap_" + std::to_wstring(GetTickCount64()) + L".old";
    if (MoveFileExW((dir + L"\\MonitorPKTap1.dll").c_str(), old.c_str(), 0) && !DeleteFileW(old.c_str())) MoveFileExW(old.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    if (withDriver) {
        RunWait(L"\"" + dir + L"\\PawnIO_setup.exe\" -uninstall -silent");
    }
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\MonitorPK");
    return 0;
}
