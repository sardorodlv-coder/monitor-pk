// Monitor PK: нагрузка и температура процессора, видеокарты и SSD слева от часов.
#include "sensors.h"
#include "resource.h"
#include "gfx.h"
#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl_core.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <process.h>
#include <ocidl.h>
#include <xamlom.h>
#include <math.h>

#define MAIN_CLASS L"MonitorPkMain"
#define POP_CLASS  L"MonitorPkPopup"
#define TAP_DLL    L"MonitorPKTap1.dll"
enum { WM_DATA = WM_APP + 10, WM_TRAY, WM_RELAY, WM_OPEN, WM_MENU_, WM_REPAIRED };

// ===================== настройки =====================
// границы (22.12.2026): CPU - предел 100 (Intel и сам процессор); GPU - тесты RX 580/480 (75 норма, 83 сброс частот);
// SSD - Lexar заявляет до 70, сам диск предупреждает с 90
struct Settings { int show[3] = { 1,1,1 }, warm[3] = { 80,76,70 }, hot[3] = { 95,83,85 }, sec = 1, tray = 1, lang = 0, nearClock = 1; } S;
static const wchar_t* REG = L"Software\\MonitorPK";
static const wchar_t* RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static int RegGet(const wchar_t* n, int d) { DWORD v, z = 4; return RegGetValueW(HKEY_CURRENT_USER, REG, n, RRF_RT_REG_DWORD, nullptr, &v, &z) ? d : (int)v; }
static void RegSet(const wchar_t* n, int v) { DWORD d = v; RegSetKeyValueW(HKEY_CURRENT_USER, REG, n, REG_DWORD, &d, 4); }
static const wchar_t* DN[3] = { L"Cpu", L"Gpu", L"Ssd" };
static void Load()
{
    if (RegGet(L"LimitsRev", 1) < 2) {                          // границы пересмотрены: прежние начальные значения больше не нужны
        for (int i = 0; i < 3; i++) { std::wstring n = DN[i]; RegSet((n + L"Warm").c_str(), S.warm[i]); RegSet((n + L"Hot").c_str(), S.hot[i]); }
        RegSet(L"LimitsRev", 2);
    }
    for (int i = 0; i < 3; i++) { std::wstring n = DN[i]; S.show[i] = RegGet((n + L"Show").c_str(), 1); S.warm[i] = RegGet((n + L"Warm").c_str(), S.warm[i]); S.hot[i] = RegGet((n + L"Hot").c_str(), S.hot[i]); }
    if (!(S.show[0] | S.show[1] | S.show[2])) S.show[0] = 1;
    S.sec = RegGet(L"Seconds", 1); if (S.sec != 2 && S.sec != 5) S.sec = 1;
    S.tray = RegGet(L"TrayIcon", 1); S.nearClock = RegGet(L"NearClock", 1);
    S.lang = RegGet(L"Lang", PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_UZBEK ? 1 : 0);
}
static void Save()
{
    for (int i = 0; i < 3; i++) { std::wstring n = DN[i]; RegSet((n + L"Show").c_str(), S.show[i]); RegSet((n + L"Warm").c_str(), S.warm[i]); RegSet((n + L"Hot").c_str(), S.hot[i]); }
    RegSet(L"Seconds", S.sec); RegSet(L"TrayIcon", S.tray); RegSet(L"Lang", S.lang);
}
static std::wstring Exe() { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); return p; }
static bool AutoGet() { return RegGetValueW(HKEY_CURRENT_USER, RUNKEY, L"Monitor PK", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == 0; }
static void AutoSet(bool on)
{
    if (on) { std::wstring v = L"\"" + Exe() + L"\" --tray"; RegSetKeyValueW(HKEY_CURRENT_USER, RUNKEY, L"Monitor PK", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2); }
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUNKEY, L"Monitor PK");
}
static void Health(const wchar_t* part, const wchar_t* v)      // что сейчас не так: для внешних программ, пишем только при изменении
{
    static SRWLOCK l = SRWLOCK_INIT; static std::map<std::wstring, std::wstring> last; AcquireSRWLockExclusive(&l);
    if (last[part] != v || last.size() == 0) { last[part] = v; std::wstring s = v; RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\MonitorPK\\State", part, REG_SZ, s.c_str(), (DWORD)(s.size() + 1) * 2); }
    ReleaseSRWLockExclusive(&l);
}

// ===================== тексты =====================
enum Str { T_CPU, T_GPU, T_SSD, T_SETTINGS, T_TASKMGR, T_BACK, T_SHOW, T_UPDATE, T_WARN, T_YELLOW, T_RED, T_AUTO, T_TRAY, T_LANG, T_EXIT, T_DETAILS, T_FIX, T_NOCPU, T_FIXING, T_NOREAD, T_SEC, T_NOSUP };
static const wchar_t* TX[][2] = {
    { L"Процессор", L"Protsessor" }, { L"Видеокарта", L"Videokarta" }, { L"Диск SSD", L"SSD disk" },
    { L"Настройки", L"Sozlamalar" }, { L"Диспетчер задач", L"Vazifalar menejeri" }, { L"Назад", L"Orqaga" },
    { L"Показывать у часов", L"Soat yonida ko‘rsatish" }, { L"Обновлять каждые", L"Yangilash oralig‘i" }, { L"Предупреждать о нагреве", L"Qizish haqida ogohlantirish" },
    { L"Жёлтый с", L"Sariq" }, { L"Красный с", L"Qizil" }, { L"Запускать вместе с Windows", L"Windows bilan birga ishga tushirish" },
    { L"Значок среди значков у часов", L"Soat yonidagi belgi" }, { L"Язык", L"Til" }, { L"Закрыть программу", L"Dasturni yopish" }, { L"Подробности", L"Batafsil" }, { L"Исправить", L"Tuzatish" },
    { L"Температура процессора сейчас недоступна. Нажмите «Исправить»: программа сама восстановит датчик, Windows один раз спросит разрешение.",
      L"Protsessor harorati hozir ko‘rinmayapti. «Tuzatish» tugmasini bosing: dastur datchikni o‘zi tiklaydi, Windows bir marta ruxsat so‘raydi." },
    { L"Восстанавливаю датчик…", L"Datchik tiklanmoqda…" }, { L"нет данных", L"ma’lumot yo‘q" }, { L"с", L"s" },
    { L"Этот процессор не отдаёт свою температуру программам. Остальные показатели работают.", L"Bu protsessor haroratini dasturlarga bermaydi. Qolgan ko‘rsatkichlar ishlaydi." } };
static const wchar_t* T(int i) { return TX[i][S.lang]; }

// ===================== цвета =====================
struct Theme { Col ink, dim, track, acc, ok, warm, hot, panel, line, well, btn, hover; };
static bool Light(const wchar_t* which) { DWORD v = 0, z = 4; RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", which, RRF_RT_REG_DWORD, nullptr, &v, &z); return v != 0; }
static Theme GetTheme(bool light)
{
    if (light) return { C(0x1B1F27), C(0x505A6C), C(0xC3C9D4), C(0x0067C0), C(0x0F7A3D), C(0x8A5200), C(0xC4321F), C(0xF7F8FB), C(0xD9DDE5), C(0xE9ECF2), C(0xE4E8EF), C(0x000000, .06f) };
    return { C(0xF3F5F9), C(0xB4BCCB), C(0x475063), C(0x4CC2FF), C(0x6FDD9B), C(0xFFC15E), C(0xFF7A6B), C(0x262C39), C(0x414A5C), C(0x1C212C), C(0x343C4D), C(0xFFFFFF, .08f) };
}
static HWND g_main, g_bar, g_pop; static UINT g_taskbarCreated;
static const wchar_t* g_tbClass = L"Shell_TrayWnd";              // другое имя только для проверки на макете
static DWORD Build() { static DWORD b = [] { DWORD v = 0; wchar_t s[16]{}; DWORD z = sizeof s; if (!RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, s, &z)) v = _wtoi(s); return v; }(); return b; }
static float Scale(HWND h)                                       // GetDpiForWindow появилась в Windows 10 1607
{
    static auto f = (UINT(WINAPI*)(HWND))GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"); UINT d = f ? f(h) : 0;
    if (!d) { HDC c = GetDC(nullptr); d = GetDeviceCaps(c, LOGPIXELSY); ReleaseDC(nullptr, c); } return d / 96.f;
}

static void DrawTemp(Gfx& g, const Theme& t, int i, int v, float x, float cy, float size, int al)   // температура: зелёная - норма, жёлтая - тепло, красная - горячо
{
    std::wstring s = v == NO_TEMP ? L"—" : std::to_wstring(v) + L"°"; float w = g.width(s, size, false);
    if (al == Gfx::R) x -= w; else if (al == Gfx::M) x -= w / 2;
    bool hot = v != NO_TEMP && v >= S.hot[i], warm = v != NO_TEMP && v >= S.warm[i];
    g.text(s, { x, cy - size, w + 4, size * 2 }, size, false, Gfx::L, hot ? t.hot : warm ? t.warm : v == NO_TEMP ? t.dim : t.ok);
}

// ===================== индикатор у часов =====================
static const wchar_t* LB[3] = { L"CPU", L"GPU", L"SSD" };
static int BarWidth() { int n = S.show[0] + S.show[1] + S.show[2]; return 88 + (n - 1) * 74;   /* числа стоят по центру своего места, поэтому зазоры одинаковы и при 1%, и при 100% */ }
static void PaintItems(Gfx& g, const Theme& t, const Snapshot& s, float cy)
{
    float x = 10;
    for (int i = 0; i < 3; i++) if (S.show[i]) {
        int l = s.r[i].load;
        g.ring(x + 16.5f, cy, 14.25f, 2.5f, t.track, t.acc, l);
        g.text(LB[i], { x, cy - 17, 33, 33 }, 9.5f, false, Gfx::M, t.ink);
        g.text(l < 0 ? L"—" : std::to_wstring(l) + L"%", { x + 31, cy - 17, 40, 17 }, 13, true, Gfx::M, t.ink);
        DrawTemp(g, t, i, s.r[i].temp, x + 51.5f, cy + 8, 13, Gfx::M);
        x += 74;
    }
}
struct Bar {
    Gfx g; HWND h = nullptr, parent = nullptr; float sc = 1; int right = -1, wait = 0; bool classic = false, vertical = false; HWND task = nullptr, tray = nullptr; HWINEVENTHOOK hook = nullptr; bool hover = false, placed = false; Reading shown[3]; bool dirty = true;
    void draw(bool force)
    {
        if (!placed) return; Snapshot s; SensorsGet(s);
        if (!force && !dirty && !memcmp(shown, s.r, sizeof shown)) return;      // числа не изменились - не рисуем
        memcpy(shown, s.r, sizeof shown); dirty = false;
        RECT r; GetClientRect(h, &r); if (r.right <= 0 || r.bottom <= 0) return;
        float H = r.bottom / sc, W = r.right / sc, cy = H / 2; Theme t = GetTheme(Light(L"SystemUsesLightTheme"));
        if (!g.begin(r.right, r.bottom, sc, C(0, 0))) return;
        g.fill({ 0, 0, W, H }, C(0, 1 / 255.f));                                 // почти прозрачно, чтобы ловить щелчки
        if (hover) g.fill({ 2, 4, W - 4, H - 8 }, t.hover, 4);
        PaintItems(g, t, s, cy);
        g.end();
        POINT z{}; SIZE q{ r.right, r.bottom }; BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(h, nullptr, nullptr, &q, g.dc, &z, 0, &bf, ULW_ALPHA);
    }
    void place(int r, float scale)
    {
        RECT p; GetClientRect(parent, &p); right = r; sc = scale * min(1.f, p.bottom / scale / 40);      // низкая панель («маленькие кнопки»): рисуем мельче
        int w = (int)ceilf(BarWidth() * sc);
        SetWindowPos(h, HWND_TOP, right - w, 0, w, p.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        placed = true; draw(true);
    }
    void fallback()                        // встать у часов не удалось - рядом, левее значков
    {
        HWND n = FindWindowExW(parent, nullptr, L"TrayNotifyWnd", nullptr); RECT a, b;
        if (n && GetWindowRect(n, &a) && GetWindowRect(parent, &b)) place(a.left - b.left, Scale(parent));
    }
    // ---------- классическая панель (Windows 10): список окон делаем короче и встаём между ним и значками ----------
    static Bar* self;
    void findClassic()
    {
        HWND bridge = FindWindowExW(parent, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
        tray = FindWindowExW(parent, nullptr, L"TrayNotifyWnd", nullptr); HWND re = FindWindowExW(parent, nullptr, L"ReBarWindow32", nullptr);
        task = re ? FindWindowExW(re, nullptr, L"MSTaskSwWClass", nullptr) : nullptr;
        classic = tray && task && (Build() < 22000 || !bridge) && IsWindowVisible(task);
    }
    void fit()
    {
        RECT p, n, k; if (!GetWindowRect(parent, &p) || !GetWindowRect(tray, &n) || !GetWindowRect(task, &k)) return;
        vertical = p.bottom - p.top > p.right - p.left;
        if (vertical) { if (placed) { placed = false; ShowWindow(h, SW_HIDE); } Health(L"Bar", L"vertical"); return; }   // на узкой вертикальной панели места нет: есть значок и окно
        float s = Scale(parent), q = s * min(1.f, (p.bottom - p.top) / s / 40); int w = (int)ceilf(BarWidth() * q), to = n.left - w;
        if (to - k.left < 60 * s) return;                                       // совсем нет места
        if (k.right != to) SetWindowPos(task, nullptr, 0, 0, to - k.left, k.bottom - k.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        RECT m; GetWindowRect(h, &m); if (!placed || m.right != n.left || m.right - m.left != w || m.bottom - m.top != p.bottom - p.top) place(n.left - p.left, s);
        Health(L"Bar", L"ok");
    }
    static void CALLBACK Moved(HWINEVENTHOOK, DWORD, HWND w, LONG id, LONG, DWORD, DWORD) { if (self && id == OBJID_WINDOW && (w == self->tray || w == self->task || w == self->parent)) SetTimer(self->h, 2, 30, nullptr); }
    void startClassic()                                                          // дальше только по событиям: пока панель не меняется, ничего не делаем
    {
        self = this; DWORD pid, tid = GetWindowThreadProcessId(parent, &pid); KillTimer(h, 1);
        hook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, Moved, pid, tid, WINEVENT_OUTOFCONTEXT); fit();
    }
    void stopClassic()
    {
        if (hook) UnhookWinEvent(hook); hook = nullptr; self = nullptr; RECT n, k;
        if (!vertical && GetWindowRect(tray, &n) && GetWindowRect(task, &k)) SetWindowPos(task, nullptr, 0, 0, n.left - k.left, k.bottom - k.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    HWND tap() { return FindWindowExW(HWND_MESSAGE, nullptr, MPK_TAP_CLASS, nullptr); }
    void reserve() { if (HWND t = tap()) PostMessageW(t, MPK_RESERVE, BarWidth(), (LPARAM)h); }
    void tick()
    {
        if (!S.nearClock) { fallback(); SetTimer(h, 1, 2000, nullptr); Health(L"Bar", L"fallback"); return; }
        if (placed && right >= 0 && wait < 0) { KillTimer(h, 1); return; }
        if (!wait && !tap() && Build() >= 22000) {
            std::wstring c = L"\"" + Exe() + L"\" --attach"; STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi;
            if (CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
            RegSet(L"AttachTick", (int)(GetTickCount64() / 1000));
        }
        if (++wait % 4 == 1) reserve();
        if (wait == 60 && !placed) { fallback(); Health(L"Bar", L"fallback"); }   // 15 секунд нет ответа: пока стоим рядом
        if (wait > 60 && wait < 240) SetTimer(h, 1, 2000, nullptr); else if (wait >= 240) KillTimer(h, 1);
    }
    LRESULT proc(HWND w, UINT m, WPARAM a, LPARAM b)
    {
        switch (m) {
        case MPK_PLACE: wait = -1; place((int)a, (int)b / 1000.f); Health(L"Bar", L"ok"); return 0;
        case WM_TIMER: if (a == 2) { KillTimer(w, 2); if (classic) fit(); } else if (!classic) tick(); return 0;
        case WM_DATA: draw(false); return 0;
        case WM_RELAY: dirty = true; if (classic) fit(); else if (S.nearClock && wait < 0) reserve(); else if (placed) fallback(); draw(true); return 0;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_MOUSEMOVE: if (!hover) { hover = true; TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, w }; TrackMouseEvent(&t); draw(true); } return 0;
        case WM_MOUSELEAVE: hover = false; draw(true); return 0;
        case WM_LBUTTONUP: { DWORD pid = GetCurrentProcessId(); AllowSetForegroundWindow(pid); PostMessageW(g_main, WM_OPEN, 0, 1); return 0; }
        case WM_RBUTTONUP: PostMessageW(g_main, WM_MENU_, 0, 0); return 0;
        case WM_CLOSE: if (classic) stopClassic(); else if (HWND t = tap()) PostMessageW(t, MPK_RESERVE, 0, (LPARAM)w); DestroyWindow(w); return 0;
        case WM_NCDESTROY: if (hook) UnhookWinEvent(hook); hook = nullptr; self = nullptr; g_bar = nullptr; PostQuitMessage(0); break;
        }
        return DefWindowProcW(w, m, a, b);
    }
};
Bar* Bar::self;
static LRESULT CALLBACK BarProc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_NCCREATE) SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)b)->lpCreateParams);
    auto p = (Bar*)GetWindowLongPtrW(w, GWLP_USERDATA); return p ? p->proc(w, m, a, b) : DefWindowProcW(w, m, a, b);
}
// отдельный поток: окно живёт внутри панели задач, и открытые окна программы не должны её задерживать
static unsigned __stdcall BarThread(void*)
{
    Bar b; b.parent = FindWindowW(g_tbClass, nullptr); if (!b.parent || !b.g.init()) return 1;
    b.h = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE, MPK_BAR_CLASS, L"Monitor PK", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1, b.parent, nullptr, GetModuleHandleW(nullptr), &b);
    if (!b.h) return 2;
    g_bar = b.h; b.findClassic(); if (b.classic) b.startClassic(); else { SetTimer(b.h, 1, 250, nullptr); b.tick(); }
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}
static HANDLE g_barThread;
static void BarStart()
{
    if (g_barThread) { if (WaitForSingleObject(g_barThread, 3000) != WAIT_OBJECT_0) return; CloseHandle(g_barThread); }
    g_barThread = (HANDLE)_beginthreadex(nullptr, 256 * 1024, BarThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
}

// ===================== окно с подробностями и настройками =====================
enum { ID_SET = 1, ID_TM, ID_FIX, ID_BACK, ID_SHOW = 10, ID_SEC = 20, ID_LIM = 30, ID_AUTO = 50, ID_TRAY, ID_LANG = 60 };
static bool g_fixing; static ULONGLONG g_closed;
struct Popup {
    Gfx g; HWND h = nullptr; float sc = 1; bool settings = false; int hot = 0, down = 0, focus = 0; bool keys = false;
    struct Hit { Rc r; int id; }; std::vector<Hit> hits; Snapshot s; Theme t;
    static constexpr float W = 380, P = 16;
    bool hit(Rc r, int id) { if (!g.measure) hits.push_back({ r, id }); return hot == id; }
    void ringFocus(Rc r, int id) { if (keys && focus == id) g.frame({ r.x - 2, r.y - 2, r.w + 4, r.h + 4 }, t.ink, 6, 2); }
    void button(Rc r, const std::wstring& s_, int id, bool on = false)
    {
        bool o = hit(r, id); g.fill(r, on ? t.acc : t.btn, 5); if (o && !on) g.fill(r, t.hover, 5);
        Col k = on ? (Light(L"AppsUseLightTheme") ? C(0xFFFFFF) : C(0x0D1730)) : t.ink; g.text(s_, r, 13, false, Gfx::M, k); ringFocus(r, id);
    }
    float toggle(float y, const std::wstring& s_, bool on, int id)
    {
        Rc r{ P - 6, y, W - 2 * P + 12, 34 }; if (hit(r, id)) g.fill(r, t.hover, 5);
        g.text(s_, { P, y, 280, 34 }, 13, false, Gfx::L, t.ink);
        Rc k{ W - P - 40, y + 7, 40, 20 };
        if (on) { g.fill(k, t.acc, 10); g.dot(k.x + 30, k.y + 10, 6, Light(L"AppsUseLightTheme") ? C(0xFFFFFF) : C(0x0D1730)); }
        else { g.frame(k, t.dim, 10); g.dot(k.x + 10, k.y + 10, 5, t.dim); }
        ringFocus(r, id); return y + 34;
    }
    float details()
    {
        float y = P;
        for (int i = 0; i < 3; i++) {
            g.text(T(T_CPU + i), { P, y, 220, 20 }, 14, true, Gfx::L, t.ink); g.text(s.name[i], { P, y + 20, 230, 16 }, 12, false, Gfx::L, t.dim);
            int l = s.r[i].load; DrawTemp(g, t, i, s.r[i].temp, W - P, y + 18, 20, Gfx::R);
            g.text(l < 0 ? L"—" : std::to_wstring(l) + L"%", { W - P - 160, y + 4, 106, 28 }, 20, true, Gfx::R, t.ink);
            y += 44; g.fill({ P, y, W - 2 * P, 44 }, t.well, 4); g.graph({ P, y, W - 2 * P, 44 }, s.hist[i], s.count, HIST, t.acc); y += 44 + 18;
        }
        if (s.cpuErr || g_fixing) {
            if (!g_fixing && s.cpuErr == ERROR_NOT_SUPPORTED) y += g.para(T(T_NOSUP), P, y, W - 2 * P, 13, t.dim) + 18;
            else if (g_fixing) { g.text(T(T_FIXING), { P, y, W - 2 * P, 20 }, 13, false, Gfx::L, t.ink); y += 34; }
            else { y += g.para(T(T_NOCPU), P, y, W - 2 * P, 13, t.ink) + 10; button({ P, y, 110, 34 }, T(T_FIX), ID_FIX, true); y += 34 + 18; }
        }
        g.fill({ 0, y, W, 1 }, t.line); y += 10;
        button({ P, y, 169, 34 }, T(T_SETTINGS), ID_SET); button({ P + 179, y, 169, 34 }, T(T_TASKMGR), ID_TM);
        return y + 34 + 12;
    }
    float head(float y, int id) { y += 12; g.text(T(id), { P, y, W - 2 * P, 20 }, 12, false, Gfx::L, t.dim); return y + 24; }
    float setup()
    {
        float y = P; button({ P, y, 84, 34 }, T(T_BACK), ID_BACK); g.text(T(T_SETTINGS), { P + 98, y, 200, 34 }, 16, true, Gfx::L, t.ink); y += 38;
        y = head(y, T_SHOW); for (int i = 0; i < 3; i++) y = toggle(y, T(T_CPU + i), S.show[i], ID_SHOW + i);
        y += 12; g.text(T(T_UPDATE), { P, y, 200, 34 }, 13, false, Gfx::L, t.ink); int o[3] = { 1, 2, 5 };
        for (int i = 0; i < 3; i++) button({ W - P - 162 + i * 56.f, y, 50, 34 }, std::to_wstring(o[i]) + L" " + T(T_SEC), ID_SEC + i, S.sec == o[i]);
        y += 38; y = head(y, T_WARN);
        g.text(T(T_YELLOW), { P + 108, y - 2, 110, 20 }, 12, false, Gfx::M, t.warm); g.text(T(T_RED), { P + 238, y - 2, 110, 20 }, 12, false, Gfx::M, t.hot); y += 22;
        for (int i = 0; i < 3; i++) {
            g.text(LB[i], { P, y, 80, 34 }, 13, false, Gfx::L, t.ink);
            for (int k = 0; k < 2; k++) {
                float x = P + 108 + k * 130; int id = ID_LIM + i * 4 + k * 2;
                button({ x, y, 34, 34 }, L"−", id); g.text(std::to_wstring(k ? S.hot[i] : S.warm[i]) + L"°", { x + 34, y, 42, 34 }, 13, true, Gfx::M, t.ink); button({ x + 76, y, 34, 34 }, L"+", id + 1);
            }
            y += 40;
        }
        y += 6; y = toggle(y, T(T_AUTO), AutoGet(), ID_AUTO); y = toggle(y, T(T_TRAY), S.tray, ID_TRAY);
        y += 6; g.text(T(T_LANG), { P, y, 100, 34 }, 13, false, Gfx::L, t.ink);
        button({ W - P - 212, y, 100, 34 }, L"Русский", ID_LANG, S.lang == 0); button({ W - P - 106, y, 106, 34 }, L"O‘zbekcha", ID_LANG + 1, S.lang == 1);
        return y + 34 + P;
    }
    float body() { return settings ? setup() : details(); }
    void layout()
    {
        SensorsGet(s); t = GetTheme(Light(L"AppsUseLightTheme")); g.measure = true; float H = body(); g.measure = false;
        HWND tb = FindWindowW(g_tbClass, nullptr); HMONITOR mo = MonitorFromWindow(tb, MONITOR_DEFAULTTOPRIMARY); MONITORINFO mi{ sizeof mi }; GetMonitorInfoW(mo, &mi);
        sc = Scale(h); int w = (int)(W * sc), hh = (int)ceilf(H * sc), gap = (int)(12 * sc);
        bool top = mi.rcWork.top > mi.rcMonitor.top, left = mi.rcWork.left > mi.rcMonitor.left;      // панель может быть сверху или слева
        SetWindowPos(h, HWND_TOPMOST, left ? mi.rcWork.left + gap : mi.rcWork.right - w - gap, top ? mi.rcWork.top + gap : max(mi.rcWork.top, mi.rcWork.bottom - hh - gap), w, hh, SWP_NOACTIVATE);
        InvalidateRect(h, nullptr, FALSE);
    }
    void paint()
    {
        PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); hits.clear();
        if (g.begin(r.right, r.bottom, sc, t.panel)) { body(); if (Build() < 22000) g.frame({ 0, 0, r.right / sc, r.bottom / sc }, t.line, 0); g.end(); BitBlt(d, 0, 0, r.right, r.bottom, g.dc, 0, 0, SRCCOPY); }
        EndPaint(h, &ps);
    }
    int at(LPARAM l) { float x = GET_X_LPARAM(l) / sc, y = GET_Y_LPARAM(l) / sc; for (auto& i : hits) if (x >= i.r.x && x < i.r.x + i.r.w && y >= i.r.y && y < i.r.y + i.r.h) return i.id; return 0; }
    void act(int id)
    {
        bool lay = false;
        if (id == ID_SET || id == ID_BACK) { settings = id == ID_SET; hot = focus = 0; lay = true; }
        else if (id == ID_TM) { ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); DestroyWindow(h); return; }
        else if (id == ID_FIX) {
            std::wstring e = Exe(); SHELLEXECUTEINFOW x{ sizeof x }; x.fMask = SEE_MASK_NOCLOSEPROCESS; x.lpVerb = L"runas"; x.lpFile = e.c_str(); x.lpParameters = L"--install"; x.hwnd = h;
            if (ShellExecuteExW(&x) && x.hProcess) { g_fixing = true; lay = true; HANDLE th = (HANDLE)_beginthreadex(nullptr, 0, [](void* p) -> unsigned { WaitForSingleObject(p, 180000); CloseHandle(p); PostMessageW(g_main, WM_REPAIRED, 0, 0); return 0; }, x.hProcess, 0, nullptr); if (th) CloseHandle(th); }
        }
        else if (id >= ID_SHOW && id < ID_SHOW + 3) { int i = id - ID_SHOW; if (!S.show[i] || S.show[0] + S.show[1] + S.show[2] > 1) S.show[i] ^= 1; }
        else if (id >= ID_SEC && id < ID_SEC + 3) { int o[3] = { 1, 2, 5 }; S.sec = o[id - ID_SEC]; SensorsInterval(S.sec * 1000); }
        else if (id >= ID_LIM && id < ID_LIM + 12) {
            int i = (id - ID_LIM) / 4, k = (id - ID_LIM) % 4, d = k & 1 ? 1 : -1;
            if (k < 2) S.warm[i] = max(30, min(S.hot[i] - 1, S.warm[i] + d)); else S.hot[i] = max(S.warm[i] + 1, min(110, S.hot[i] + d));
        }
        else if (id == ID_AUTO) AutoSet(!AutoGet());
        else if (id == ID_TRAY) { S.tray ^= 1; PostMessageW(g_main, WM_RELAY, 0, 0); }
        else if (id == ID_LANG || id == ID_LANG + 1) { S.lang = id - ID_LANG; lay = true; }
        Save(); if (g_bar) PostMessageW(g_bar, WM_RELAY, 0, 0);
        if (lay) layout(); else InvalidateRect(h, nullptr, FALSE);
    }
    void step(int d) { if (hits.empty()) return; int n = (int)hits.size(), k = -1; for (int i = 0; i < n; i++) if (hits[i].id == focus) k = i; k = k < 0 ? (d > 0 ? 0 : n - 1) : (k + d + n) % n; focus = hits[k].id; keys = true; InvalidateRect(h, nullptr, FALSE); }
    LRESULT proc(HWND w, UINT m, WPARAM a, LPARAM b)
    {
        switch (m) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_DATA: { DWORD e = s.cpuErr; SensorsGet(s); if (!settings) { if ((e != 0) != (s.cpuErr != 0)) layout(); else InvalidateRect(w, nullptr, FALSE); } return 0; }
        case WM_RELAY: layout(); return 0;
        case WM_MOUSEMOVE: { int i = at(b); if (i != hot) { hot = i; InvalidateRect(w, nullptr, FALSE); } TRACKMOUSEEVENT q{ sizeof q, TME_LEAVE, w }; TrackMouseEvent(&q); return 0; }
        case WM_MOUSELEAVE: hot = 0; InvalidateRect(w, nullptr, FALSE); return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: down = at(b); keys = false; return 0;
        case WM_LBUTTONUP: { int i = at(b); if (i && i == down) act(i); down = 0; return 0; }
        case WM_KEYDOWN:
            if (a == VK_ESCAPE) { if (settings) act(ID_BACK); else DestroyWindow(w); }
            else if (a == VK_TAB) step(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); else if (a == VK_DOWN) step(1); else if (a == VK_UP) step(-1);
            else if ((a == VK_RETURN || a == VK_SPACE) && focus) act(focus);
            return 0;
        case WM_ACTIVATE: if (LOWORD(a) == WA_INACTIVE && !g_fixing) PostMessageW(w, WM_CLOSE, 0, 0); return 0;
        case WM_DPICHANGED: layout(); return 0;
        case WM_NCDESTROY: g_pop = nullptr; g_closed = GetTickCount64(); SetWindowLongPtrW(w, GWLP_USERDATA, 0); delete this; return 0;
        }
        return DefWindowProcW(w, m, a, b);
    }
};
static LRESULT CALLBACK PopProc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_NCCREATE) { auto p = (Popup*)((CREATESTRUCTW*)b)->lpCreateParams; p->h = w; SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)p); }
    auto p = (Popup*)GetWindowLongPtrW(w, GWLP_USERDATA); return p ? p->proc(w, m, a, b) : DefWindowProcW(w, m, a, b);
}
static void PopOpen(bool settings, bool toggle)
{
    if (g_pop) { if (toggle) { DestroyWindow(g_pop); return; } SetForegroundWindow(g_pop); auto p = (Popup*)GetWindowLongPtrW(g_pop, GWLP_USERDATA); if (settings != p->settings) p->act(settings ? ID_SET : ID_BACK); return; }
    if (toggle && GetTickCount64() - g_closed < 250) return;         // этот же щелчок только что закрыл окно
    auto p = new Popup; if (!p->g.init()) { delete p; return; } p->settings = settings;
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, POP_CLASS, L"Monitor PK", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), p);
    if (!h) return;
    DWM_WINDOW_CORNER_PREFERENCE c = DWMWCP_ROUND; DwmSetWindowAttribute(h, DWMWA_WINDOW_CORNER_PREFERENCE, &c, sizeof c);
    Theme t = GetTheme(Light(L"AppsUseLightTheme")); COLORREF k = RGB((int)(t.line.r * 255), (int)(t.line.g * 255), (int)(t.line.b * 255)); DwmSetWindowAttribute(h, DWMWA_BORDER_COLOR, &k, sizeof k);
    g_pop = h; p->layout(); ShowWindow(h, SW_SHOW); SetForegroundWindow(h);
}

// ===================== главное невидимое окно, трей =====================
static bool g_trayOn;
static NOTIFYICONDATAW Nid() { NOTIFYICONDATAW n{ sizeof n }; n.hWnd = g_main; n.uID = 1; return n; }
static void TrayUpdate()
{
    auto n = Nid();
    if (S.tray && !g_trayOn) {
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP; n.uCallbackMessage = WM_TRAY; n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
        wcscpy_s(n.szTip, L"Monitor PK"); g_trayOn = Shell_NotifyIconW(NIM_ADD, &n); n.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &n);
    } else if (!S.tray && g_trayOn) { Shell_NotifyIconW(NIM_DELETE, &n); g_trayOn = false; }
}
static void TrayTip()                                           // подсказку обновляем, только когда на значок навели мышь
{
    static ULONGLONG last; if (GetTickCount64() - last < 900) return; last = GetTickCount64();
    Snapshot s; SensorsGet(s); auto n = Nid(); n.uFlags = NIF_TIP | NIF_SHOWTIP; std::wstring t = L"Monitor PK";
    for (int i = 0; i < 3; i++) t += std::wstring(L"\n") + LB[i] + L" " + (s.r[i].load < 0 ? L"—" : std::to_wstring(s.r[i].load) + L"%") + L"  " + (s.r[i].temp == NO_TEMP ? L"—" : std::to_wstring(s.r[i].temp) + L"°");
    wcsncpy_s(n.szTip, t.c_str(), _TRUNCATE); Shell_NotifyIconW(NIM_MODIFY, &n);
}
static void Menu()
{
    HMENU m = CreatePopupMenu(); AppendMenuW(m, 0, 1, T(T_DETAILS)); AppendMenuW(m, 0, 2, T(T_SETTINGS)); AppendMenuW(m, 0, 3, T(T_TASKMGR)); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, 0, 4, T(T_EXIT));
    SetMenuDefaultItem(m, 1, FALSE); POINT p; GetCursorPos(&p); SetForegroundWindow(g_main);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, p.x, p.y, 0, g_main, nullptr); PostMessageW(g_main, WM_NULL, 0, 0); DestroyMenu(m);
    if (c == 1 || c == 2) PopOpen(c == 2, false); else if (c == 3) ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); else if (c == 4) DestroyWindow(g_main);
}
static bool g_locked, g_dark;
static LRESULT CALLBACK MainProc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    switch (m) {
    case WM_DATA: {
        if (g_bar) PostMessageW(g_bar, WM_DATA, 0, 0); if (g_pop) SendMessageW(g_pop, WM_DATA, 0, 0);
        Snapshot s; SensorsGet(s); if (s.count > 7) for (int i = 0; i < 3; i++) Health(DN[i], s.r[i].load < 0 ? L"no load" : s.r[i].temp != NO_TEMP ? L"ok" : i == 0 && !s.cpuErr ? L"wait" : i == 0 && s.cpuErr == ERROR_NOT_SUPPORTED ? L"unsupported" : L"no temp");
        return 0; }
    case WM_OPEN: PopOpen(a != 0, b != 0); return 0;
    case WM_MENU_: Menu(); return 0;
    case WM_RELAY: TrayUpdate(); return 0;
    case WM_REPAIRED: g_fixing = false; SensorsRetryCpu(); if (g_pop) { SetForegroundWindow(g_pop); SendMessageW(g_pop, WM_RELAY, 0, 0); } return 0;
    case WM_TRAY: switch (LOWORD(b)) { case NIN_SELECT: case NIN_KEYSELECT: PopOpen(false, true); break; case WM_CONTEXTMENU: Menu(); break; case WM_MOUSEMOVE: TrayTip(); break; } return 0;
    case WM_SETTINGCHANGE: if (b && !lstrcmpiW((LPCWSTR)b, L"ImmersiveColorSet")) { if (g_bar) PostMessageW(g_bar, WM_RELAY, 0, 0); if (g_pop) SendMessageW(g_pop, WM_RELAY, 0, 0); } return 0;
    // экран заблокирован или погашен: датчики не опрашиваем совсем
    case WM_WTSSESSION_CHANGE: if (a == WTS_SESSION_LOCK) g_locked = true; else if (a == WTS_SESSION_UNLOCK) g_locked = false; SensorsPause(g_locked || g_dark); return 0;
    case WM_POWERBROADCAST: if (a == PBT_POWERSETTINGCHANGE) { auto p = (POWERBROADCAST_SETTING*)b; if (p->PowerSetting == GUID_SESSION_DISPLAY_STATUS) { g_dark = *(DWORD*)p->Data == 0; SensorsPause(g_locked || g_dark); } } return TRUE;
    case WM_TIMER: KillTimer(w, a); if (a == 5) BarStart(); return 0;
    case WM_ENDSESSION: if (a) DestroyWindow(w); return 0;
    case WM_CLOSE: DestroyWindow(w); return 0;
    case WM_DESTROY: {
        if (g_trayOn) { auto n = Nid(); Shell_NotifyIconW(NIM_DELETE, &n); } if (g_pop) DestroyWindow(g_pop); if (g_bar) PostMessageW(g_bar, WM_CLOSE, 0, 0);
        if (g_barThread) WaitForSingleObject(g_barThread, 2000); SensorsStop(); PostQuitMessage(0); return 0; }
    }
    if (m == g_taskbarCreated && m) {                          // проводник перезапустился: встаём на место заново
        int now = (int)(GetTickCount64() / 1000), near_ = now - RegGet(L"AttachTick", -100000);
        int bad = near_ >= 0 && near_ < 60 ? RegGet(L"AttachBad", 0) + 1 : 0; RegSet(L"AttachBad", bad);
        if (bad >= 2) { S.nearClock = 0; RegSet(L"NearClock", 0); }   // дважды подряд сразу после нас: больше в проводник не лезем
        g_trayOn = false; TrayUpdate(); SetTimer(w, 5, 1500, nullptr); return 0;
    }
    return DefWindowProcW(w, m, a, b);
}

// ===================== запуск =====================
static int Preview(const wchar_t* a)                            // проверка вида: --preview файл.bmp нагрузка градусы (x3)
{
    wchar_t f[MAX_PATH]; Snapshot s; Gfx g; int w = BarWidth(), h = 48;
    if (swscanf_s(a, L"%259s %d %d %d %d %d %d", f, (unsigned)MAX_PATH, &s.r[0].load, &s.r[0].temp, &s.r[1].load, &s.r[1].temp, &s.r[2].load, &s.r[2].temp) != 7 || !g.init()) return 1;
    if (!g.begin(w, h, 1, C(0x1C212C))) return 2;
    PaintItems(g, GetTheme(false), s, h / 2.f); g.end();
    std::vector<BYTE> px(w * h * 4); BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, h, 1, 32, BI_RGB }; HBITMAP b = (HBITMAP)GetCurrentObject(g.dc, OBJ_BITMAP); HDC d = GetDC(nullptr); GetDIBits(d, b, 0, h, px.data(), &bi, DIB_RGB_COLORS); ReleaseDC(nullptr, d);
    BITMAPFILEHEADER fh{ 0x4D42, (DWORD)(54 + px.size()), 0, 0, 54 }; FILE* o; if (_wfopen_s(&o, f, L"wb") || !o) return 3;
    fwrite(&fh, sizeof fh, 1, o); fwrite(&bi.bmiHeader, 40, 1, o); fwrite(px.data(), 1, px.size(), o); fclose(o); return 0;
}
static int Attach()                                             // короткий помощник: загрузить модуль в панель и выйти
{
    std::wstring dll = Exe(); dll.erase(dll.rfind(L'\\') + 1); dll += TAP_DLL;
    HMODULE x = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); if (!x) return 1;
    auto f = (decltype(&InitializeXamlDiagnosticsEx))GetProcAddress(x, "InitializeXamlDiagnosticsEx"); if (!f) return 2;
    for (int t = 0; t < 20; t++) {
        if (FindWindowExW(HWND_MESSAGE, nullptr, MPK_TAP_CLASS, nullptr)) return 0;
        DWORD pid = 0; GetWindowThreadProcessId(FindWindowW(L"Shell_TrayWnd", nullptr), &pid);
        if (pid) for (int i = 1; i < 60; i++) {
            wchar_t n[64]; swprintf_s(n, L"VisualDiagConnection%d", i); HRESULT hr = f(n, pid, L"", dll.c_str(), CLSID_MonitorPkTap, nullptr);
            if (SUCCEEDED(hr)) return 0; if (hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
        }
        Sleep(500);
    }
    return 3;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmd, int)
{
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    std::wstring c = cmd; auto has = [&](const wchar_t* s) { return c.find(s) != c.npos; };
    if (has(L"--service")) return ServiceMain_();
    if (has(L"--uninstall")) return ServiceRemove(has(L"--driver"));
    if (has(L"--install")) return ServiceInstall();
    if (has(L"--attach")) return Attach();
    if (has(L"--probe ")) { SensorsProbe(c.substr(c.find(L"--probe ") + 8).c_str()); return 0; }
    static std::wstring tb; if (has(L"--taskbar ")) { tb = c.substr(c.find(L"--taskbar ") + 10); g_tbClass = tb.c_str(); }
    if (has(L"--preview ")) { Load(); return Preview(c.c_str() + c.find(L"--preview ") + 10); }
    HWND old = FindWindowW(MAIN_CLASS, nullptr);
    if (has(L"--stop")) { if (old) { DWORD pid; GetWindowThreadProcessId(old, &pid); HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid); PostMessageW(old, WM_CLOSE, 0, 0); if (p) { WaitForSingleObject(p, 5000); CloseHandle(p); } } return 0; }
    CreateMutexW(nullptr, FALSE, L"Local\\MonitorPkOne");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { if (old && !has(L"--tray")) { DWORD pid; GetWindowThreadProcessId(old, &pid); AllowSetForegroundWindow(pid); PostMessageW(old, WM_OPEN, has(L"--settings"), 0); } return 0; }
    SetCurrentProcessExplicitAppUserModelID(L"Sardorodlv.MonitorPK");
    if (HMODULE u = Build() >= 17763 ? LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) : nullptr) if (auto f = (int(WINAPI*)(int))GetProcAddress(u, MAKEINTRESOURCEA(135))) f(1);   // меню в цвет темы Windows
    Load(); if (RegGet(L"FirstRun", 1)) { RegSet(L"FirstRun", 0); AutoSet(true); Save(); }
    if (AutoGet()) AutoSet(true);                               // путь к программе мог измениться
    RegisterApplicationRestart(L"--tray", 0);                    // упала - Windows запустит снова
    WNDCLASSEXW k{ sizeof k }; k.hInstance = inst; k.hCursor = LoadCursorW(nullptr, IDC_ARROW); k.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    k.lpfnWndProc = MainProc; k.lpszClassName = MAIN_CLASS; RegisterClassExW(&k);
    k.lpfnWndProc = BarProc; k.lpszClassName = MPK_BAR_CLASS; RegisterClassExW(&k);
    k.lpfnWndProc = PopProc; k.lpszClassName = POP_CLASS; if (Build() < 22000) k.style = CS_DROPSHADOW; RegisterClassExW(&k);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_main = CreateWindowExW(WS_EX_TOOLWINDOW, MAIN_CLASS, L"Monitor PK", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr); if (!g_main) return 1;
    ChangeWindowMessageFilterEx(g_main, g_taskbarCreated, MSGFLT_ALLOW, nullptr);
    WTSRegisterSessionNotification(g_main, NOTIFY_FOR_THIS_SESSION); RegisterPowerSettingNotification(g_main, &GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
    SensorsStart(g_main, WM_DATA, S.sec * 1000); TrayUpdate(); BarStart();
    if (!has(L"--tray")) PostMessageW(g_main, WM_OPEN, has(L"--settings"), 0);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
