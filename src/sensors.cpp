// Датчики. Всё читается напрямую у Windows, без сторонних библиотек:
//  CPU нагрузка  - GetSystemTimes            CPU температура - наша служба (драйвер PawnIO)
//  GPU           - D3DKMT, как в диспетчере задач (любая видеокарта)
//  SSD           - счётчик занятости и датчик температуры самого диска
#include "sensors.h"
#include <winioctl.h>
#include <ntddstor.h>
#include <nvme.h>
#include <process.h>
#include <stdio.h>
#include <math.h>
#include <vector>
typedef _Return_type_success_(return >= 0) LONG NTSTATUS;
#include <d3dkmthk.h>

static SRWLOCK g_lock = SRWLOCK_INIT;
static Snapshot g_snap;
static HWND g_notify; static UINT g_msg;
static HANDLE g_thread, g_quit, g_change, g_timer;
static volatile LONG g_interval = 1000, g_paused, g_retry = 1;

// ---------- процессор ----------
struct Cpu {
    ULONGLONG idle = 0, total = 0;
    int load()
    {
        FILETIME i, k, u; if (!GetSystemTimes(&i, &k, &u)) return -1;
        auto q = [](FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; };
        ULONGLONG id = q(i), tot = q(k) + q(u), di = id - idle, dt = tot - total;
        bool first = !total; idle = id; total = tot;
        if (first || !dt) return -1;
        return (int)min(100.0, max(0.0, 100.0 * (1.0 - (double)di / dt)) + 0.5);
    }
    int tries = 0, last = NO_TEMP; DWORD err = 0;
    int temp()
    {
        if (InterlockedExchange(&g_retry, 0)) { tries = 0; err = 0; }
        if (tries >= 5) return NO_TEMP;
        BYTE ask = 1; CpuReply rep{}; DWORD n = 0;
        if (CallNamedPipeW(MPK_PIPE, &ask, 1, &rep, sizeof rep, &n, 200) && n == sizeof rep) {
            if (rep.ok) { tries = 0; err = 0; return last = rep.tempC; }
            if (rep.err == ERROR_BUSY) return last;                     // датчик на миг занят другой программой
            err = rep.err == (DWORD)HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) ? ERROR_NOT_SUPPORTED : rep.err ? rep.err : ERROR_INVALID_DATA;
            tries = err == ERROR_NOT_SUPPORTED ? 5 : tries + 1; return last = NO_TEMP;
        }
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) {               // служба спит - будим
            if (!ServiceStartIfNeeded()) e = GetLastError(); else e = ERROR_SERVICE_NOT_ACTIVE;
        }
        if (e == ERROR_SEM_TIMEOUT || e == ERROR_PIPE_BUSY) return NO_TEMP;
        if (++tries >= 5) err = e;
        return NO_TEMP;
    }
    static std::wstring name()
    {
        wchar_t b[128]{}; DWORD z = sizeof b;
        RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, b, &z);
        std::wstring s = b;
        for (auto x : { L"(R)", L"(TM)", L" CPU", L"12th Gen ", L"13th Gen ", L"11th Gen ", L" Processor" })
            for (size_t p; (p = s.find(x)) != s.npos;) s.erase(p, wcslen(x));
        if (auto p = s.find(L" @"); p != s.npos) s.erase(p);
        while (!s.empty() && s.back() == L' ') s.pop_back();
        return s;
    }
};

// ---------- видеокарта ----------
struct Gpu {
    D3DKMT_HANDLE h = 0; LUID luid{}; std::wstring nm; UINT nodes = 0;
    std::vector<LONGLONG> run; LONGLONG last = 0;
    decltype(&D3DKMTEnumAdapters2) Enum = nullptr; decltype(&D3DKMTQueryAdapterInfo) Info = nullptr;
    decltype(&D3DKMTQueryStatistics) Stat = nullptr; decltype(&D3DKMTCloseAdapter) Close = nullptr;

    void open()
    {
        HMODULE g = GetModuleHandleW(L"gdi32.dll"); if (!g) return;
        Enum = (decltype(Enum))GetProcAddress(g, "D3DKMTEnumAdapters2");
        Info = (decltype(Info))GetProcAddress(g, "D3DKMTQueryAdapterInfo");
        Stat = (decltype(Stat))GetProcAddress(g, "D3DKMTQueryStatistics");
        Close = (decltype(Close))GetProcAddress(g, "D3DKMTCloseAdapter");
        if (!Enum || !Info || !Stat || !Close) return;
        D3DKMT_ENUMADAPTERS2 e{}; if (Enum(&e) < 0 || !e.NumAdapters) return;
        std::vector<D3DKMT_ADAPTERINFO> a(e.NumAdapters); e.pAdapters = a.data();
        if (Enum(&e) < 0) return;
        ULONGLONG best = 0;
        for (UINT i = 0; i < e.NumAdapters; i++) {      // берём карту с наибольшей собственной памятью
            D3DKMT_ADAPTERTYPE t{}; q(a[i].hAdapter, KMTQAITYPE_ADAPTERTYPE, t);
            D3DKMT_SEGMENTSIZEINFO s{}; q(a[i].hAdapter, KMTQAITYPE_GETSEGMENTSIZE, s);
            ULONGLONG v = s.DedicatedVideoMemorySize + 1;
            if (!t.SoftwareDevice && t.RenderSupported && v > best) { if (h) shut(h); h = a[i].hAdapter; luid = a[i].AdapterLuid; best = v; }
            else shut(a[i].hAdapter);
        }
        if (!h) return;
        static D3DKMT_ADAPTERREGISTRYINFO ri; if (q(h, KMTQAITYPE_ADAPTERREGISTRYINFO, ri)) nm = ri.AdapterString;
        D3DKMT_QUERYSTATISTICS s{}; s.Type = D3DKMT_QUERYSTATISTICS_ADAPTER; s.AdapterLuid = luid;
        if (Stat(&s) >= 0) nodes = s.QueryResult.AdapterInformation.NodeCount;
        run.assign(nodes, 0);
    }
    void shut(D3DKMT_HANDLE x) { D3DKMT_CLOSEADAPTER c{ x }; Close(&c); }
    void close() { if (h) shut(h); h = 0; last = 0; }
    template<class T> bool q(D3DKMT_HANDLE a, KMTQUERYADAPTERINFOTYPE t, T& d)
    {
        D3DKMT_QUERYADAPTERINFO i{}; i.hAdapter = a; i.Type = t; i.pPrivateDriverData = &d; i.PrivateDriverDataSize = sizeof d;
        return Info(&i) >= 0;
    }
    int load()
    {
        if (!h) return -1;
        LARGE_INTEGER n, f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f);
        double el = last ? (double)(n.QuadPart - last) / f.QuadPart * 1e7 : 0, mx = 0;
        for (UINT i = 0; i < nodes; i++) {
            D3DKMT_QUERYSTATISTICS s{}; s.Type = D3DKMT_QUERYSTATISTICS_NODE; s.AdapterLuid = luid; s.QueryNode.NodeId = i;
            if (Stat(&s) < 0) { close(); open(); return -1; }     // драйвер перезапустился - открываем заново
            LONGLONG r = s.QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart;
            if (el > 0) mx = max(mx, (double)(r - run[i]) / el);
            run[i] = r;
        }
        bool first = !last; last = n.QuadPart;
        return first ? -1 : (int)(min(1.0, mx) * 100 + 0.5);
    }
    int temp()
    {
        if (!h) return NO_TEMP;
        D3DKMT_ADAPTER_PERFDATA p{};
        if (!q(h, KMTQAITYPE_ADAPTERPERFDATA, p) || !p.Temperature) return NO_TEMP;
        return (int)((p.Temperature + 5) / 10);
    }
};

// ---------- диск с Windows ----------
struct Ssd {
    HANDLE h = INVALID_HANDLE_VALUE; std::wstring nm; LONGLONG idle = 0, when = 0; int tcache = NO_TEMP; ULONGLONG tnext = 0;
    void open()
    {
        wchar_t w[MAX_PATH]; GetWindowsDirectoryW(w, MAX_PATH);
        wchar_t v[] = L"\\\\.\\C:"; v[4] = w[0];
        HANDLE vol = CreateFileW(v, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (vol == INVALID_HANDLE_VALUE) return;
        BYTE b[256]; DWORD n; auto e = (VOLUME_DISK_EXTENTS*)b; int disk = 0;
        if (DeviceIoControl(vol, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, b, sizeof b, &n, nullptr) && e->NumberOfDiskExtents) disk = e->Extents[0].DiskNumber;
        CloseHandle(vol);
        wchar_t p[64]; swprintf_s(p, L"\\\\.\\PhysicalDrive%d", disk);
        h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        STORAGE_PROPERTY_QUERY q{}; q.PropertyId = StorageDeviceProperty; BYTE d[1024]{};
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, d, sizeof d, &n, nullptr)) {
            auto x = (STORAGE_DEVICE_DESCRIPTOR*)d;
            if (x->ProductIdOffset) for (char* c = (char*)d + x->ProductIdOffset; *c; c++) nm += (wchar_t)(unsigned char)*c;
            while (!nm.empty() && nm.back() == L' ') nm.pop_back();
        }
    }
    void close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    int load()
    {
        DISK_PERFORMANCE p{}; DWORD n;
        if (!DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, nullptr, 0, &p, sizeof p, &n, nullptr)) return -1;
        LONGLONG di = p.IdleTime.QuadPart - idle, dt = p.QueryTime.QuadPart - when;
        bool first = !when; idle = p.IdleTime.QuadPart; when = p.QueryTime.QuadPart;
        if (first || dt <= 0) return -1;
        return (int)(min(1.0, max(0.0, 1.0 - (double)di / dt)) * 100 + 0.5);
    }
    int temp()                                          // диск греется медленно: раз в 5 секунд достаточно
    {
        ULONGLONG now = GetTickCount64(); if (now < tnext) return tcache;
        tnext = now + 4900; tcache = NO_TEMP; DWORD n;
        STORAGE_PROPERTY_QUERY q{}; q.PropertyId = StorageDeviceTemperatureProperty; BYTE b[512]{};
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, b, sizeof b, &n, nullptr)) {
            auto t = (STORAGE_TEMPERATURE_DATA_DESCRIPTOR*)b;
            if (t->InfoCount && t->TemperatureInfo[0].Temperature > 0) return tcache = t->TemperatureInfo[0].Temperature;
        }
        struct { STORAGE_PROPERTY_QUERY q; BYTE x[sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + sizeof(NVME_HEALTH_INFO_LOG)]; } r{};
        r.q.PropertyId = StorageDeviceProtocolSpecificProperty; r.q.QueryType = PropertyStandardQuery;
        auto s = (STORAGE_PROTOCOL_SPECIFIC_DATA*)r.q.AdditionalParameters;
        s->ProtocolType = ProtocolTypeNvme; s->DataType = NVMeDataTypeLogPage; s->ProtocolDataRequestValue = NVME_LOG_PAGE_HEALTH_INFO;
        s->ProtocolDataOffset = sizeof *s; s->ProtocolDataLength = sizeof(NVME_HEALTH_INFO_LOG);
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &r, sizeof r, &r, sizeof r, &n, nullptr)) {
            auto d = (STORAGE_PROTOCOL_DATA_DESCRIPTOR*)&r;
            auto l = (NVME_HEALTH_INFO_LOG*)((BYTE*)&d->ProtocolSpecificData + d->ProtocolSpecificData.ProtocolDataOffset);
            int k = l->Temperature[0] | (l->Temperature[1] << 8); if (k > 200) tcache = k - 273;
        }
        return tcache;
    }
};

static unsigned __stdcall Loop(void*)
{
    // просим Windows считать этот поток фоновым: экономные ядра и частоты
    THREAD_POWER_THROTTLING_STATE eco{ THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, THREAD_POWER_THROTTLING_EXECUTION_SPEED };
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &eco, sizeof eco);
    Cpu cpu; Gpu gpu; Ssd ssd; gpu.open(); ssd.open();
    AcquireSRWLockExclusive(&g_lock);
    g_snap.name[S_CPU] = Cpu::name(); g_snap.name[S_GPU] = gpu.nm; g_snap.name[S_SSD] = ssd.nm;
    ReleaseSRWLockExclusive(&g_lock);
    auto arm = [] {
        if (g_paused) { CancelWaitableTimer(g_timer); return; }
        LARGE_INTEGER d; d.QuadPart = -(LONGLONG)g_interval * 10000;
        SetWaitableTimerEx(g_timer, &d, g_interval, nullptr, nullptr, nullptr, 100);
    };
    cpu.load(); gpu.load(); ssd.load(); arm();
    HANDLE w[3] = { g_quit, g_change, g_timer };
    for (;;) {
        DWORD k = WaitForMultipleObjects(3, w, FALSE, INFINITE);
        if (k == WAIT_OBJECT_0) break;
        if (k == WAIT_OBJECT_0 + 1) {
            if (!g_paused) { cpu.load(); gpu.load(); ssd.load(); }    // после паузы отсчёт с нуля
            arm(); continue;
        }
        Reading r[S_COUNT];
        r[S_CPU] = { cpu.load(), cpu.temp() }; r[S_GPU] = { gpu.load(), gpu.temp() }; r[S_SSD] = { ssd.load(), ssd.temp() };
        AcquireSRWLockExclusive(&g_lock);
        for (int i = 0; i < S_COUNT; i++) {
            g_snap.r[i] = r[i];
            memmove(g_snap.hist[i], g_snap.hist[i] + 1, HIST - 1);
            g_snap.hist[i][HIST - 1] = (unsigned char)max(0, r[i].load);
        }
        if (g_snap.count < HIST) g_snap.count++;
        g_snap.cpuErr = cpu.err;
        ReleaseSRWLockExclusive(&g_lock);
        PostMessageW(g_notify, g_msg, 0, 0);
    }
    gpu.close(); ssd.close();
    return 0;
}

void SensorsStart(HWND n, UINT m, int ms)
{
    g_notify = n; g_msg = m; g_interval = ms;
    g_quit = CreateEventW(nullptr, TRUE, FALSE, nullptr); g_change = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    g_thread = (HANDLE)_beginthreadex(nullptr, 128 * 1024, Loop, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
}
void SensorsInterval(int ms) { InterlockedExchange(&g_interval, ms); SetEvent(g_change); }
void SensorsPause(bool p) { if (InterlockedExchange(&g_paused, p) != (LONG)p) { if (!p) g_retry = 1; SetEvent(g_change); } }
void SensorsRetryCpu() { g_retry = 1; }
void SensorsStop() { if (!g_thread) return; SetEvent(g_quit); WaitForSingleObject(g_thread, 2000); CloseHandle(g_thread); g_thread = nullptr; }
void SensorsGet(Snapshot& o) { AcquireSRWLockShared(&g_lock); o = g_snap; ReleaseSRWLockShared(&g_lock); }

void SensorsProbe(const wchar_t* file)
{
    FILE* f; if (_wfopen_s(&f, file, L"w, ccs=UTF-8") || !f) return;
    Cpu c; Gpu g; Ssd s; g.open(); s.open();
    fwprintf(f, L"cpu=%s\ngpu=%s nodes=%u\nssd=%s\n", Cpu::name().c_str(), g.nm.c_str(), g.nodes, s.nm.c_str());
    c.load(); g.load(); s.load();
    for (int i = 0; i < 6; i++) {
        Sleep(1000);
        int cl = c.load(), ct = c.temp(), gl = g.load(), gt = g.temp(), sl = s.load(), st = s.temp();
        fwprintf(f, L"cpu %d%% %d (err %lu) | gpu %d%% %d | ssd %d%% %d\n", cl, ct, c.err, gl, gt, sl, st);
    }
    fclose(f);
}
