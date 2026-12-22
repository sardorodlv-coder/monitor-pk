// Модуль панели задач: загружается в проводник штатным API XAML Diagnostics.
// Делает одно: раздвигает место слева от часов (отступ у кнопки часов) и сообщает программе, где оно.
// Рисует сама программа в своём процессе. Если программа закрылась или упала, отступ убирается сам.
#include "shared.h"
#include <ocidl.h>
#include <xamlom.h>
#include <stdio.h>
#undef GetCurrentTime
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
namespace wux = winrt::Windows::UI::Xaml;

static HINSTANCE g_inst;
static HWND g_wnd;                 // окно модуля, живёт на потоке панели
static HWND g_app;                 // индикатор
static HANDLE g_appProc, g_appWait;
static double g_width;             // сколько места просит программа, dip
static LPARAM g_lastS = -1; static WPARAM g_lastX = (WPARAM)-1;
static wux::FrameworkElement g_clock{ nullptr };
static volatile LONG g_found;
static wux::Thickness g_orig{};
static winrt::event_token g_layout{}, g_unloaded{};
static winrt::com_ptr<IXamlDiagnostics> g_diag;
static winrt::com_ptr<IVisualTreeServiceCallback2> g_cb;
static volatile LONG g_advised;

static void Advise();

static void Report()
{
    if (!g_clock || !g_app || g_width <= 0) return;
    try {
        auto p = g_clock.TransformToVisual(nullptr).TransformPoint({ 0, 0 });
        double sc = 1.0;
        if (auto r = g_clock.XamlRoot()) sc = r.RasterizationScale();
        WPARAM x = (WPARAM)(LONG)(p.X * sc + 0.5); LPARAM s = (LPARAM)(sc * 1000 + 0.5);
        if (x != g_lastX || s != g_lastS) { g_lastX = x; g_lastS = s; PostMessageW(g_app, MPK_PLACE, x, s); }
    } catch (...) {}
}

static void Apply()
{
    if (!g_clock) return;
    try {
        auto m = g_orig; m.Left += g_width;
        g_clock.Margin(m);
        g_lastX = (WPARAM)-1;
        Report();
    } catch (...) {}
}

static void Release()          // программа закрылась: вернуть панель как была
{
    if (g_appWait) { UnregisterWaitEx(g_appWait, nullptr); g_appWait = nullptr; }
    if (g_appProc) { CloseHandle(g_appProc); g_appProc = nullptr; }
    g_app = nullptr; g_width = 0; Apply();
}

static VOID CALLBACK AppGone(PVOID, BOOLEAN) { PostMessageW(g_wnd, MPK_RESERVE, 0, 0); }

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == MPK_RESERVE) {
        HWND app = (HWND)l;
        if (w == 0 || !IsWindow(app)) {
            if (w == 0 && app && app != g_app) return 1;      // это не наш текущий хозяин
            Release(); return 1;
        }
        if (app != g_app) {
            if (g_app) Release();
            DWORD pid = 0; GetWindowThreadProcessId(app, &pid);
            g_app = app;
            g_appProc = OpenProcess(SYNCHRONIZE, FALSE, pid);
            if (g_appProc) RegisterWaitForSingleObject(&g_appWait, g_appProc, AppGone, nullptr, INFINITE, WT_EXECUTEONLYONCE);
        }
        g_width = (double)w; Apply();
        return g_clock ? 2 : 1;
    }
    return DefWindowProcW(h, m, w, l);
}

static void EnsureWindow()
{
    if (g_wnd) return;
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = g_inst; wc.lpszClassName = MPK_TAP_CLASS;
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(0, MPK_TAP_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_inst, nullptr);
}

static void Drop()             // кнопку часов пересоздали: ждём новую
{
    if (g_clock) { try { g_clock.LayoutUpdated(g_layout); g_clock.Unloaded(g_unloaded); } catch (...) {} }
    g_clock = nullptr; InterlockedExchange(&g_found, 0);
    Advise();
}

static void Take(wux::FrameworkElement const& e)
{
    g_clock = e; g_orig = e.Margin();
    g_layout = e.LayoutUpdated([](auto&&, auto&&) { Report(); });
    g_unloaded = e.Unloaded([](auto&&, auto&&) { Drop(); });
    EnsureWindow();
    Apply();
    InterlockedExchange(&g_found, 1);
}

struct Watcher : winrt::implements<Watcher, IVisualTreeServiceCallback2, winrt::non_agile>
{
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement el, VisualMutationType t) noexcept override
    {
        try {
#ifdef MPK_DUMP
            if (t == Add) {
                FILE* f = nullptr; wchar_t p[MAX_PATH]; GetTempPathW(MAX_PATH, p); wcscat_s(p, L"mpk_tree.txt");
                if (!_wfopen_s(&f, p, L"a, ccs=UTF-8") && f) { fwprintf(f, L"%s#%s\n", el.Type ? el.Type : L"", el.Name ? el.Name : L""); fclose(f); }
            }
#endif
            if (t == Add && !g_clock && el.Name && !wcscmp(el.Name, L"NotificationCenterButton")) {
                winrt::Windows::Foundation::IInspectable o{ nullptr };
                if (SUCCEEDED(g_diag->GetIInspectableFromHandle(el.Handle, reinterpret_cast<::IInspectable**>(winrt::put_abi(o)))))
                    if (auto fe = o.try_as<wux::FrameworkElement>()) Take(fe);
            }
        } catch (...) {}
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) noexcept override { return S_OK; }
};

// подписка на дерево нужна только чтобы найти часы; нашли - сразу отписываемся, чтобы не грузить проводник
static DWORD WINAPI AdviseThread(LPVOID)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try {
        if (auto vt = g_diag.try_as<IVisualTreeService3>()) {
            if (SUCCEEDED(vt->AdviseVisualTreeChange(g_cb.get()))) {
                for (int i = 0; i < 600 && !g_found; i++) Sleep(100);
                vt->UnadviseVisualTreeChange(g_cb.get());
            }
        }
    } catch (...) {}
    InterlockedExchange(&g_advised, 0);
    CoUninitialize();
    return 0;
}
static void Advise()
{
    if (!g_diag || InterlockedExchange(&g_advised, 1)) return;
    if (HANDLE t = CreateThread(nullptr, 0, AdviseThread, nullptr, 0, nullptr)) CloseHandle(t); else InterlockedExchange(&g_advised, 0);
}

struct Site : winrt::implements<Site, IObjectWithSite, winrt::non_agile>
{
    winrt::com_ptr<IUnknown> site;
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* s) noexcept override
    {
        try {
            site.copy_from(s);
            if (s && !g_diag) {
                g_diag = site.as<IXamlDiagnostics>();
                g_cb = winrt::make<Watcher>().as<IVisualTreeServiceCallback2>();
                Advise();
            }
            return S_OK;
        } catch (...) { return winrt::to_hresult(); }
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID r, void** o) noexcept override { return site ? site->QueryInterface(r, o) : E_FAIL; }
};

struct Factory : winrt::implements<Factory, IClassFactory, winrt::non_agile>
{
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID r, void** o) noexcept override
    {
        if (outer) return CLASS_E_NOAGGREGATION;
        try { return winrt::make<Site>()->QueryInterface(r, o); } catch (...) { return winrt::to_hresult(); }
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }
};

STDAPI DllGetClassObject(REFCLSID c, REFIID r, LPVOID* o)
{
    if (c != CLSID_MonitorPkTap) return CLASS_E_CLASSNOTAVAILABLE;
    try { return winrt::make<Factory>()->QueryInterface(r, o); } catch (...) { return winrt::to_hresult(); }
}
STDAPI DllCanUnloadNow() { return S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID)
{
    if (why == DLL_PROCESS_ATTACH) { g_inst = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
