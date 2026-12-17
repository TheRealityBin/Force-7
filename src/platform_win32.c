/* Force 7 recomp - Win32 front end: window, GDI presentation, keyboard, XInput, waveOut audio, winmm MIDI. */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "app.h"
#include "platform.h"

static HWND g_hwnd;
static int g_fullscreen, g_cur_scale;
static WINDOWPLACEMENT g_wp = {sizeof(WINDOWPLACEMENT)};
static int g_running = 1;

/* ---------------- MIDI ---------------- */
static HMIDIOUT g_midi;
static char g_midi_names[16][64];
int plat_midi_count(void) { UINT n = midiOutGetNumDevs(); return n > 16 ? 16 : (int)n; }
const char *plat_midi_name(int i) {
    MIDIOUTCAPSA caps;
    if (midiOutGetDevCapsA((UINT_PTR)i, &caps, sizeof caps) != MMSYSERR_NOERROR) return "?";
    snprintf(g_midi_names[i & 15], 64, "%s", caps.szPname);
    return g_midi_names[i & 15];
}
int plat_midi_open(int i) {
    plat_midi_close();
    if (i >= plat_midi_count()) return -1;
    return midiOutOpen(&g_midi, (UINT)i, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR ? 0 : -1;
}
void plat_midi_close(void) { if (g_midi) { midiOutReset(g_midi); midiOutClose(g_midi); g_midi = NULL; } }
void plat_midi_send(uint8_t st, uint8_t d1, uint8_t d2) {
    if (g_midi) midiOutShortMsg(g_midi, (DWORD)st | ((DWORD)d1 << 8) | ((DWORD)d2 << 16));
}

/* ---------------- files ---------------- */
void plat_list_dir(const char *dir, void (*cb)(void *, const char *), void *user) {
    char pat[MAX_PATH + 8];
    snprintf(pat, sizeof pat, "%s/*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char p[MAX_PATH * 2];
        snprintf(p, sizeof p, "%s/%s", dir, fd.cFileName);
        cb(user, p);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
void plat_mkdir(const char *d) { CreateDirectoryA(d, NULL); }
int plat_copy_file(const char *a, const char *b) { return CopyFileA(a, b, FALSE) ? 0 : -1; }
void plat_quit(void) { g_running = 0; }

/* ---------------- window sizing ---------------- */
static void client_size_for_scale(int scale, int *w, int *h) { *w = 320 * scale; *h = 240 * scale; }

static void set_window_scale(int scale) {
    if (g_fullscreen) return;
    int w, h; client_size_for_scale(scale, &w, &h);
    RECT r = {0, 0, w, h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(g_hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    g_cur_scale = scale;
}

void plat_set_fullscreen(int on) {
    if (!g_hwnd || on == g_fullscreen) return;
    DWORD style = (DWORD)GetWindowLongA(g_hwnd, GWL_STYLE);
    if (on) {
        MONITORINFO mi = {sizeof mi};
        GetWindowPlacement(g_hwnd, &g_wp);
        GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLongA(g_hwnd, GWL_STYLE, (LONG)(style & ~WS_OVERLAPPEDWINDOW));
        SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        ShowCursor(FALSE);
    } else {
        SetWindowLongA(g_hwnd, GWL_STYLE, (LONG)(style | WS_OVERLAPPEDWINDOW));
        SetWindowPlacement(g_hwnd, &g_wp);
        SetWindowPos(g_hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        ShowCursor(TRUE);
    }
    g_fullscreen = on;
}

/* ---------------- presentation ---------------- */
static void present(HDC dc) {
    int w, h; float aspect;
    const uint32_t *px = app_video(&w, &h, &aspect);
    if (!px || w <= 0 || h <= 0) return;
    RECT cr; GetClientRect(g_hwnd, &cr);
    int cw = cr.right, ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return;
    int dw = cw, dh = (int)(cw / aspect);
    if (dh > ch) { dh = ch; dw = (int)(ch * aspect); }
    int dx = (cw - dw) / 2, dy = (ch - dh) / 2;
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, dx, dy, dw, dh, 0, 0, w, h, px, &bi, DIB_RGB_COLORS, SRCCOPY);
    HBRUSH b = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT r;
    if (dy > 0) { r.left = 0; r.top = 0; r.right = cw; r.bottom = dy; FillRect(dc, &r, b); r.top = dy + dh; r.bottom = ch; FillRect(dc, &r, b); }
    if (dx > 0) { r.left = 0; r.top = 0; r.right = dx; r.bottom = ch; FillRect(dc, &r, b); r.left = dx + dw; r.right = cw; FillRect(dc, &r, b); }
}

/* ---------------- keyboard ---------------- */
static int map_vk(WPARAM vk, LPARAM lp) {
    int ext = (lp >> 24) & 1;
    if (vk >= 'A' && vk <= 'Z') return AK_A + (int)(vk - 'A');
    if (vk >= '0' && vk <= '9') return AK_0 + (int)(vk - '0');
    if (vk >= VK_F1 && vk <= VK_F12) return AK_F1 + (int)(vk - VK_F1);
    switch (vk) {
    case VK_UP: return AK_UP; case VK_DOWN: return AK_DOWN; case VK_LEFT: return AK_LEFT; case VK_RIGHT: return AK_RIGHT;
    case VK_RETURN: return AK_RETURN; case VK_ESCAPE: return AK_ESCAPE; case VK_SPACE: return AK_SPACE;
    case VK_BACK: return AK_BACKSPACE; case VK_TAB: return AK_TAB;
    case VK_SHIFT: return (MapVirtualKeyA((UINT)((lp >> 16) & 0xff), MAPVK_VSC_TO_VK_EX) == VK_RSHIFT) ? AK_RSHIFT : AK_LSHIFT;
    case VK_CONTROL: return ext ? AK_RCTRL : AK_LCTRL;
    case VK_MENU: return ext ? AK_RALT : AK_LALT;
    case VK_HOME: return AK_HOME; case VK_END: return AK_END; case VK_PAUSE: return AK_PAUSE;
    case VK_DELETE: return AK_DELETE; case VK_INSERT: return AK_INSERT;
    case VK_PRIOR: return AK_PGUP; case VK_NEXT: return AK_PGDN;
    case VK_OEM_MINUS: return AK_MINUS; case VK_OEM_PLUS: return AK_EQUALS;
    case VK_OEM_4: return AK_LBRACKET; case VK_OEM_6: return AK_RBRACKET;
    case VK_OEM_1: return AK_SEMICOLON; case VK_OEM_7: return AK_QUOTE;
    case VK_OEM_COMMA: return AK_COMMA; case VK_OEM_PERIOD: return AK_PERIOD;
    case VK_OEM_2: return AK_SLASH; case VK_OEM_5: return AK_BACKSLASH; case VK_OEM_3: return AK_BACKQUOTE;
    case VK_NUMPAD8: return AK_UP; case VK_NUMPAD2: return AK_DOWN; case VK_NUMPAD4: return AK_LEFT; case VK_NUMPAD6: return AK_RIGHT;
    case VK_NUMPAD0: return AK_LCTRL;
    }
    return AK_NONE;
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: g_running = 0; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); present(dc); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (msg == WM_SYSKEYDOWN && wp == VK_RETURN) { plat_set_fullscreen(!g_fullscreen); return 0; }
        if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;
        app_key(map_vk(wp, lp), 1);
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP:
        app_key(map_vk(wp, lp), 0);
        return 0;
    case WM_CHAR:
        if (wp != '\r' && wp != 27 && wp != '\b' && wp != '\t') app_char((int)wp);
        return 0;
    case WM_SYSCHAR: return 0;
    case WM_SYSCOMMAND: if ((wp & 0xfff0) == SC_KEYMENU) return 0; break;
    case WM_KILLFOCUS:
        for (int k = 1; k < AK_COUNT; k++) app_key(k, 0);
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        UINT n = DragQueryFileA(d, 0xffffffff, NULL, 0);
        for (UINT i = 0; i < n; i++) { char p[MAX_PATH]; if (DragQueryFileA(d, i, p, MAX_PATH)) app_drop_file(p); }
        DragFinish(d);
        return 0;
    }
    }
    return DefWindowProcA(h, msg, wp, lp);
}

/* ---------------- XInput (loaded dynamically) ---------------- */
typedef struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } XPAD;
typedef struct { DWORD dwPacketNumber; XPAD Gamepad; } XSTATE;
typedef DWORD(WINAPI *xinput_get_fn)(DWORD, XSTATE *);
static xinput_get_fn g_xget;
static void xinput_load(void) {
    const char *dlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
    for (int i = 0; i < 3 && !g_xget; i++) { HMODULE m = LoadLibraryA(dlls[i]); if (m) g_xget = (xinput_get_fn)(void *)GetProcAddress(m, "XInputGetState"); }
}
static void poll_pad(void) {
    app_pad p; memset(&p, 0, sizeof p);
    if (g_xget) {
        for (DWORD i = 0; i < 4; i++) {
            XSTATE s;
            if (g_xget(i, &s) != ERROR_SUCCESS) continue;
            WORD b = s.Gamepad.wButtons;
            p.connected = 1;
            float lx = s.Gamepad.sThumbLX / 32767.0f, ly = s.Gamepad.sThumbLY / 32767.0f;
            if (fabsf(lx) < 0.24f) lx = 0; if (fabsf(ly) < 0.24f) ly = 0;
            p.lx = lx; p.ly = ly;
            p.up = (b & 0x0001) != 0; p.down = (b & 0x0002) != 0; p.left = (b & 0x0004) != 0; p.right = (b & 0x0008) != 0;
            p.start = (b & 0x0010) != 0; p.back = (b & 0x0020) != 0; p.ls = (b & 0x0040) != 0; p.rs = (b & 0x0080) != 0;
            p.lb = (b & 0x0100) != 0; p.rb = (b & 0x0200) != 0;
            p.a = (b & 0x1000) != 0; p.b = (b & 0x2000) != 0; p.x = (b & 0x4000) != 0; p.y = (b & 0x8000) != 0;
            p.lt = s.Gamepad.bLeftTrigger / 255.0f; p.rt = s.Gamepad.bRightTrigger / 255.0f;
            break; /* first connected pad */
        }
    }
    app_pad_state(&p);
}

/* ---------------- audio (waveOut) ---------------- */
#define NBUF 8
#define BUF_FRAMES 1024
static HWAVEOUT g_wo;
static WAVEHDR g_hdr[NBUF];
static short g_buf[NBUF][BUF_FRAMES * 2];
static short g_stage[BUF_FRAMES * 2];
static int g_stage_n, g_next;
static int audio_open(int rate) {
    WAVEFORMATEX f; memset(&f, 0, sizeof f);
    f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = (DWORD)rate; f.wBitsPerSample = 16;
    f.nBlockAlign = 4; f.nAvgBytesPerSec = (DWORD)rate * 4;
    if (waveOutOpen(&g_wo, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { g_wo = NULL; return -1; }
    for (int i = 0; i < NBUF; i++) {
        memset(&g_hdr[i], 0, sizeof g_hdr[i]);
        g_hdr[i].lpData = (LPSTR)g_buf[i]; g_hdr[i].dwBufferLength = BUF_FRAMES * 4;
        waveOutPrepareHeader(g_wo, &g_hdr[i], sizeof g_hdr[i]);
        g_hdr[i].dwFlags |= WHDR_DONE;
    }
    return 0;
}
static int audio_queued_buffers(void) {
    int q = 0;
    for (int i = 0; i < NBUF; i++) if (!(g_hdr[i].dwFlags & WHDR_DONE)) q++;
    return q;
}
static void audio_push(const float *s, int n) {
    if (!g_wo) return;
    for (int i = 0; i < n; i++) {
        float v = s[i]; if (v > 1) v = 1; if (v < -1) v = -1;
        short x = (short)(v * 32000);
        g_stage[g_stage_n * 2] = x; g_stage[g_stage_n * 2 + 1] = x;
        if (++g_stage_n == BUF_FRAMES) {
            WAVEHDR *h = &g_hdr[g_next];
            if (h->dwFlags & WHDR_DONE) {
                memcpy(g_buf[g_next], g_stage, sizeof g_stage);
                h->dwFlags &= ~WHDR_DONE;
                waveOutWrite(g_wo, h, sizeof *h);
                g_next = (g_next + 1) % NBUF;
            } /* else: queue full -> drop (only happens if we run ahead) */
            g_stage_n = 0;
        }
    }
}

/* ---------------- main ---------------- */
int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)cmd;
    char base[MAX_PATH];
    GetModuleFileNameA(NULL, base, MAX_PATH);
    char *sl = strrchr(base, '\\'); if (sl) *sl = 0;
    for (char *p = base; *p; p++) if (*p == '\\') *p = '/';
    timeBeginPeriod(1);
    xinput_load();
    app_init(base, __argc, __argv);

    WNDCLASSA wc; memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = "Force7Recomp";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassA(&wc);
    int scale = app_window_scale(); if (scale < 2 || scale > 4) scale = 3;
    int w, h; client_size_for_scale(scale, &w, &h);
    RECT r = {0, 0, w, h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    g_hwnd = CreateWindowExA(WS_EX_ACCEPTFILES, wc.lpszClassName, "Force 7 - Windows Recomp (v1.0.1)", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    g_cur_scale = scale;
    ShowWindow(g_hwnd, show);
    DragAcceptFiles(g_hwnd, TRUE);
    if (app_fullscreen_pref()) plat_set_fullscreen(1);

    int have_audio = audio_open(app_audio_rate()) == 0;
    LARGE_INTEGER freq, last, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    double acc = 0;
    while (g_running) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) g_running = 0;
            TranslateMessage(&m); DispatchMessageA(&m);
        }
        if (!g_running) break;
        int run = 0;
        if (have_audio) {
            /* audio is the master clock: keep ~3 buffers (70 ms) queued */
            run = audio_queued_buffers() < 3;
        } else {
            QueryPerformanceCounter(&now);
            acc += (double)(now.QuadPart - last.QuadPart) / (double)freq.QuadPart;
            last = now;
            double ft = 1.0 / app_frame_rate();
            if (acc >= ft) { acc -= ft; if (acc > 0.25) acc = 0; run = 1; }
        }
        if (run) {
            poll_pad();
            app_frame();
            int n; const float *a = app_audio(&n);
            audio_push(a, n);
            HDC dc = GetDC(g_hwnd); present(dc); ReleaseDC(g_hwnd, dc);
            if (app_wants_quit()) g_running = 0;
            if (!g_fullscreen && app_window_scale() != g_cur_scale && app_window_scale() >= 2 && app_window_scale() <= 4) set_window_scale(app_window_scale());
        } else Sleep(1);
    }
    app_shutdown();
    if (g_wo) { waveOutReset(g_wo); for (int i = 0; i < NBUF; i++) waveOutUnprepareHeader(g_wo, &g_hdr[i], sizeof g_hdr[i]); waveOutClose(g_wo); }
    timeEndPeriod(1);
    DestroyWindow(g_hwnd);
    return 0;
}
