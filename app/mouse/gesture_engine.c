/*
 * OpenMagic Gesture Engine
 *
 * User-mode component that reads raw multi-touch data from the kernel driver's
 * PDO via DeviceIoControl, classifies touch patterns into gestures, and injects
 * Windows input events (scroll, swipe navigation, tap-to-click, etc.)
 *
 * Reads touch frames from the driver PDO and classifies them into gestures.
 * All thresholds match the values extracted from their registry configuration.
 */

#include "gesture_engine.h"
#include <setupapi.h>
#include <cfgmgr32.h>
#include <math.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

// {7D55502A-2C87-441F-9993-0761990E0C7A}
static const GUID GUID_DEVINTERFACE_MAGICMOUSE_PDO = {
    0x7D55502A, 0x2C87, 0x441F,
    {0x99, 0x93, 0x07, 0x61, 0x99, 0x0E, 0x0C, 0x7A}
};

#define IOCTL_MAGICMOUSE_GET_TOUCH_DATA  \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICMOUSE_HELLO_DRIVER    \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)

// ---------------------------------------------------------------------------
// Find and open the kernel PDO device interface
// ---------------------------------------------------------------------------
static HANDLE OpenMagicMousePdo(void)
{
    HDEVINFO devInfo;
    SP_DEVICE_INTERFACE_DATA interfaceData;
    PSP_DEVICE_INTERFACE_DETAIL_DATA detailData = NULL;
    DWORD requiredSize;
    HANDLE hDevice = INVALID_HANDLE_VALUE;

    devInfo = SetupDiGetClassDevs(&GUID_DEVINTERFACE_MAGICMOUSE_PDO,
                                   NULL, NULL,
                                   DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    interfaceData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    if (SetupDiEnumDeviceInterfaces(devInfo, NULL,
                                     &GUID_DEVINTERFACE_MAGICMOUSE_PDO,
                                     0, &interfaceData)) {

        SetupDiGetDeviceInterfaceDetail(devInfo, &interfaceData,
                                         NULL, 0, &requiredSize, NULL);

        detailData = (PSP_DEVICE_INTERFACE_DETAIL_DATA)
            HeapAlloc(GetProcessHeap(), 0, requiredSize);
        if (detailData) {
            detailData->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);

            if (SetupDiGetDeviceInterfaceDetail(devInfo, &interfaceData,
                                                 detailData, requiredSize,
                                                 NULL, NULL)) {

                hDevice = CreateFile(detailData->DevicePath,
                                      GENERIC_READ | GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      NULL, OPEN_EXISTING,
                                      FILE_FLAG_OVERLAPPED, NULL);
            }
            HeapFree(GetProcessHeap(), 0, detailData);
        }
    }

    SetupDiDestroyDeviceInfoList(devInfo);
    return hDevice;
}

// ---------------------------------------------------------------------------
// Initialize engine
// ---------------------------------------------------------------------------
BOOL GestureEngineInit(GestureEngine* engine)
{
    ZeroMemory(engine, sizeof(GestureEngine));
    engine->pdoHandle = INVALID_HANDLE_VALUE;
    engine->scrollId = -1;
    InitializeCriticalSection(&engine->lock);
    GestureEngineLoadSettings(engine);
    GestureEngineLoadTuning(engine);
    return TRUE;
}

void GestureEngineDestroy(GestureEngine* engine)
{
    GestureEngineStop(engine);
    DeleteCriticalSection(&engine->lock);
}

// ---------------------------------------------------------------------------
// Load user settings from registry (HKCU\SOFTWARE\OpenMagic)
// ---------------------------------------------------------------------------
void GestureEngineLoadSettings(GestureEngine* engine)
{
    HKEY hKey;
    DWORD val, size = sizeof(DWORD);

    // Defaults matching your current config
    engine->settings.scrollEnabled = TRUE;
    engine->settings.smoothScroll = TRUE;
    engine->settings.invertVertical = TRUE;
    engine->settings.invertHorizontal = TRUE;
    engine->settings.orthogonalOnly = TRUE;
    engine->settings.noHorizontalScroll = TRUE;
    engine->settings.accelerated = TRUE;
    engine->settings.scrollSpeed = 65;
    engine->settings.swipeNavigateLeft = TRUE;
    engine->settings.swipeNavigateRight = TRUE;
    engine->settings.swapNavigate = TRUE;
    engine->settings.swipeUp = FALSE;
    engine->settings.swipeDown = FALSE;
    engine->settings.tapToClick = FALSE;
    engine->settings.doubleTapDrag = FALSE;
    engine->settings.basePointerSpeed = 2;
    engine->settings.leftHanded = FALSE;
    engine->settings.leftRightSplit = 55;
    engine->settings.middleClick = FALSE;

    if (RegOpenKeyEx(HKEY_CURRENT_USER,
        L"SOFTWARE\\OpenMagic\\MagicMouse\\UserSettings",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {

        #define READ_BOOL(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) == ERROR_SUCCESS) \
                engine->settings.field = (BOOL)val;

        #define READ_INT(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) == ERROR_SUCCESS) \
                engine->settings.field = (int)val;

        READ_BOOL("usScrolling", scrollEnabled);
        READ_BOOL("usScrollingSmooth", smoothScroll);
        READ_BOOL("usScrollingInverseVerti", invertVertical);
        READ_BOOL("usScrollingInverseHori", invertHorizontal);
        READ_BOOL("usScrollOrthogonalOnly", orthogonalOnly);
        READ_BOOL("usScrollingNoHorizontal", noHorizontalScroll);
        READ_BOOL("usScrollAccelerated", accelerated);
        READ_INT("usScrollSpeed", scrollSpeed);
        READ_BOOL("usSwipeNavigateLeft", swipeNavigateLeft);
        READ_BOOL("usSwipeNavigateRight", swipeNavigateRight);
        READ_BOOL("usSwapNavigate", swapNavigate);
        READ_BOOL("m1TapToClick", tapToClick);
        READ_INT("usBasePointerSpeed", basePointerSpeed);
        READ_BOOL("dsLeftHanded", leftHanded);
        READ_INT("dsLeftRightButtonSplit", leftRightSplit);

        #undef READ_BOOL
        #undef READ_INT
        RegCloseKey(hKey);
    }
}

// ---------------------------------------------------------------------------
// Load engine tuning parameters
// ---------------------------------------------------------------------------
void GestureEngineLoadTuning(GestureEngine* engine)
{
    // Defaults from your registry â€” exact values extracted by REA analysis
    engine->tuning.swipeHoriOffset = 75;
    engine->tuning.swipeVertiOffset = 45;
    engine->tuning.scrollStepFactor = 120;  // WHEEL_DELTA
    engine->tuning.scrollHoriOffset = 46;
    engine->tuning.scrollVertiOffset = 46;
    engine->tuning.tapDelay = 200;
    engine->tuning.tapOffset = 80;
    engine->tuning.tapSense = 7;
    engine->tuning.doubleTapMinDelay = 100;
    engine->tuning.doubleTapMaxDelay = 200;
    engine->tuning.blockAfterReset = 80;
    engine->tuning.swipeBlockTime = 300;
    engine->tuning.ignoreSideLeft = 150;
    engine->tuning.ignoreSideRight = 150;
    engine->tuning.ignoreBottom = 900;
    engine->tuning.tapFromTop = 1600;
    engine->tuning.middleClickStart = 819;
    engine->tuning.middleClickEnd = 1638;
    engine->tuning.stopScrollMoveOffset = 2;

    HKEY hKey;
    DWORD val, size;
    if (RegOpenKeyEx(HKEY_CURRENT_USER,
        L"SOFTWARE\\OpenMagic\\MagicMouse\\EngineSettings",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {

        #define READ_TUNE(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) == ERROR_SUCCESS) \
                engine->tuning.field = (int)val;

        READ_TUNE("esSwipeHoriOffset", swipeHoriOffset);
        READ_TUNE("esSwipeVertiOffset", swipeVertiOffset);
        READ_TUNE("esScrollStepFactor", scrollStepFactor);
        READ_TUNE("esScrollHoriOffset", scrollHoriOffset);
        READ_TUNE("esScrollVertiOffset", scrollVertiOffset);
        READ_TUNE("esTapDelay", tapDelay);
        READ_TUNE("esTapOffsetAllowed", tapOffset);
        READ_TUNE("esTapSense", tapSense);
        READ_TUNE("esDoubleTapDragMinDelay", doubleTapMinDelay);
        READ_TUNE("esDoubleTapDragMaxDelay", doubleTapMaxDelay);
        READ_TUNE("esBlockTimeAfterReset", blockAfterReset);
        READ_TUNE("esSwipeNaviBlockTime", swipeBlockTime);
        READ_TUNE("esIgnoreSideTouchesLeft", ignoreSideLeft);
        READ_TUNE("esIgnoreSideTouchesRight", ignoreSideRight);
        READ_TUNE("esIgnoreBottomTouches", ignoreBottom);
        READ_TUNE("esTapToClickFromTop", tapFromTop);
        READ_TUNE("esMiddleClick1Start", middleClickStart);
        READ_TUNE("esMiddleClick1End", middleClickEnd);
        READ_TUNE("esStopScrollMoveOffset", stopScrollMoveOffset);

        #undef READ_TUNE
        RegCloseKey(hKey);
    }
}

// ---------------------------------------------------------------------------
// I/O thread: (re)opens the driver PDO and keeps one touch read in flight.
// Between frames it runs scroll momentum on a ~16 ms tick.
// ---------------------------------------------------------------------------
static void MomentumStep(GestureEngine* engine);

DWORD WINAPI GestureEngineIoThread(LPVOID param)
{
    GestureEngine* engine = (GestureEngine*)param;
    MM2_TOUCH_REPORT frame;
    OVERLAPPED ol;
    DWORD bytes;
    BOOL pending = FALSE;

    ZeroMemory(&ol, sizeof(ol));
    ol.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

    while (engine->running) {
        if (engine->pdoHandle == INVALID_HANDLE_VALUE) {
            engine->connected = FALSE;
            engine->pdoHandle = OpenMagicMousePdo();
            if (engine->pdoHandle == INVALID_HANDLE_VALUE) {
                Sleep(2000);
                continue;
            }
            // Tells the driver a client is attached so it (re)enables multi-touch
            ResetEvent(ol.hEvent);
            DeviceIoControl(engine->pdoHandle, IOCTL_MAGICMOUSE_HELLO_DRIVER,
                            NULL, 0, NULL, 0, &bytes, &ol);
            WaitForSingleObject(ol.hEvent, 1000);
            engine->connected = TRUE;
        }

        if (!pending) {
            ResetEvent(ol.hEvent);
            if (DeviceIoControl(engine->pdoHandle, IOCTL_MAGICMOUSE_GET_TOUCH_DATA,
                                NULL, 0, &frame, sizeof(frame), &bytes, &ol)) {
                if (bytes >= sizeof(frame)) ProcessTouchData(engine, &frame);
                continue;
            }
            if (GetLastError() != ERROR_IO_PENDING) {
                CloseHandle(engine->pdoHandle);
                engine->pdoHandle = INVALID_HANDLE_VALUE;
                continue;
            }
            pending = TRUE;
        }

        if (WaitForSingleObject(ol.hEvent, engine->momentum ? 16 : 250) == WAIT_TIMEOUT) {
            if (engine->momentum) MomentumStep(engine);
            continue;
        }

        pending = FALSE;
        if (GetOverlappedResult(engine->pdoHandle, &ol, &bytes, FALSE)) {
            if (bytes >= sizeof(frame)) ProcessTouchData(engine, &frame);
        } else {
            // Device went away (mouse off / out of range): reconnect later
            CloseHandle(engine->pdoHandle);
            engine->pdoHandle = INVALID_HANDLE_VALUE;
        }
    }

    if (pending && engine->pdoHandle != INVALID_HANDLE_VALUE) {
        CancelIoEx(engine->pdoHandle, &ol);
        GetOverlappedResult(engine->pdoHandle, &ol, &bytes, TRUE);
    }
    CloseHandle(ol.hEvent);
    return 0;
}

BOOL GestureEngineStart(GestureEngine* engine)
{
    if (engine->ioThread) return TRUE;
    engine->running = TRUE;
    engine->ioThread = CreateThread(NULL, 0, GestureEngineIoThread, engine, 0, NULL);
    return engine->ioThread != NULL;
}

void GestureEngineStop(GestureEngine* engine)
{
    engine->running = FALSE;
    if (engine->ioThread) {
        if (engine->pdoHandle != INVALID_HANDLE_VALUE) CancelIoEx(engine->pdoHandle, NULL);
        WaitForSingleObject(engine->ioThread, 5000);
        CloseHandle(engine->ioThread);
        engine->ioThread = NULL;
    }
    if (engine->pdoHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(engine->pdoHandle);
        engine->pdoHandle = INVALID_HANDLE_VALUE;
    }
}

// ---------------------------------------------------------------------------
// Frame processing
// ---------------------------------------------------------------------------
static int Normalize(int v, int lo, int hi)
{
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return (int)(((long long)(v - lo) * TOUCH_NORM) / (hi - lo));
}

static void CollectTouches(GestureEngine* engine, PMM2_TOUCH_REPORT r, TouchSet* set)
{
    BOOL mm1 = (r->report_id == MM1_TOUCH_REPORT_ID);
    int i, nx, ny;

    set->count = 0;
    for (i = 0; i < r->touch_count && i < MAX_TOUCHES; i++) {
        PAPPLE_TOUCH_POINT t = &r->touches[i];
        if (t->state != TOUCH_STATE_START && t->state != TOUCH_STATE_DRAG) continue;

        nx = mm1 ? Normalize(t->x, MM1_MIN_X, MM1_MAX_X) : Normalize(t->x, MM2_MIN_X, MM2_MAX_X);
        ny = mm1 ? Normalize(t->y, MM1_MIN_Y, MM1_MAX_Y) : Normalize(t->y, MM2_MIN_Y, MM2_MAX_Y);

        // Edge and palm dead zones (EngineSettings esIgnore*)
        if (nx < engine->tuning.ignoreSideLeft) continue;
        if (nx > TOUCH_NORM - engine->tuning.ignoreSideRight) continue;
        if (ny > TOUCH_NORM - engine->tuning.ignoreBottom) continue;

        set->id[set->count] = t->id;
        set->x[set->count] = nx;
        set->y[set->count] = ny;
        set->count++;
    }
}

static float ScrollGain(GestureEngine* engine, int delta)
{
    // ~20 notches for a full-length stroke at the default speed (65)
    float gain = 0.6f * (float)engine->settings.scrollSpeed / 65.0f;
    if (engine->settings.accelerated) {
        float a = 1.0f + ((float)abs(delta) - 8.0f) / 24.0f;
        if (a < 1.0f) a = 1.0f;
        if (a > 4.0f) a = 4.0f;
        gain *= a;
    }
    return gain;
}

static void EmitWheel(GestureEngine* engine, float v, float h)
{
    int iv, ih;

    engine->remV += v;
    engine->remH += h;

    if (engine->settings.smoothScroll) {
        iv = (int)engine->remV;
        ih = (int)engine->remH;
    } else {
        iv = ((int)engine->remV / WHEEL_DELTA) * WHEEL_DELTA;
        ih = ((int)engine->remH / WHEEL_DELTA) * WHEEL_DELTA;
    }
    engine->remV -= (float)iv;
    engine->remH -= (float)ih;

    if (iv != 0 || ih != 0) InjectScroll(ih, iv);
}

static void EndScroll(GestureEngine* engine, BOOL allowMomentum)
{
    if (allowMomentum && engine->scrolling && engine->settings.smoothScroll &&
        (fabsf(engine->velV) > 6.0f || fabsf(engine->velH) > 6.0f)) {
        engine->momentum = TRUE;
    } else {
        engine->momentum = FALSE;
        engine->velV = engine->velH = 0;
    }
    engine->scrollId = -1;
    engine->scrolling = FALSE;
    engine->axis = AXIS_NONE;
}

static void MomentumStep(GestureEngine* engine)
{
    EnterCriticalSection(&engine->lock);
    if (engine->momentum) {
        EmitWheel(engine, engine->velV, engine->velH);
        engine->velV *= 0.94f;
        engine->velH *= 0.94f;
        if (fabsf(engine->velV) < 0.5f && fabsf(engine->velH) < 0.5f) {
            engine->momentum = FALSE;
            engine->remV = engine->remH = 0;
        }
    }
    LeaveCriticalSection(&engine->lock);
}

// Two-finger gesture: vertical motion scrolls, a sideways stroke navigates
// (back/forward) since horizontal scrolling is off. Uses the centroid of
// the two fingers; the pair is identified by both touch ids.
static void HandleTwoFinger(GestureEngine* engine, TouchSet* set)
{
    int a = set->id[0], b = set->id[1];
    int key = (a < b) ? ((a << 4) | b) : ((b << 4) | a);
    int x = (set->x[0] + set->x[1]) / 2;
    int y = (set->y[0] + set->y[1]) / 2;
    int dx, dy;
    float v = 0, h = 0;

    if (engine->scrollId != key) {
        engine->scrollId = key;
        engine->startX = engine->lastX = x;
        engine->startY = engine->lastY = y;
        engine->scrolling = FALSE;
        engine->swipeFired = FALSE;
        engine->axis = AXIS_NONE;
        engine->momentum = FALSE;
        engine->velV = engine->velH = 0;
        engine->remV = engine->remH = 0;
        return;
    }

    if (!engine->scrolling) {
        int tx = abs(x - engine->startX), ty = abs(y - engine->startY);
        if (engine->swipeFired) return;

        // Sideways stroke -> back/forward
        if (tx > ty * 2 && tx >= engine->tuning.swipeHoriOffset * 8 &&
            (engine->settings.noHorizontalScroll || engine->settings.orthogonalOnly)) {
            GestureDirection dir;
            int sdx = x - engine->startX;
            if (sdx < 0) dir = engine->settings.swapNavigate ? DIR_RIGHT : DIR_LEFT;
            else         dir = engine->settings.swapNavigate ? DIR_LEFT : DIR_RIGHT;
            if ((dir == DIR_LEFT && engine->settings.swipeNavigateLeft) ||
                (dir == DIR_RIGHT && engine->settings.swipeNavigateRight))
                InjectSwipeNavigation(dir);
            engine->swipeFired = TRUE;
            return;
        }

        if (ty >= engine->tuning.scrollVertiOffset && ty >= tx) {
            engine->scrolling = TRUE;
            engine->axis = AXIS_VERTICAL;
        } else if (!engine->settings.noHorizontalScroll &&
                   tx >= engine->tuning.scrollHoriOffset && tx > ty) {
            engine->scrolling = TRUE;
            engine->axis = engine->settings.orthogonalOnly ? AXIS_HORIZONTAL : AXIS_NONE;
        } else {
            return;
        }
        engine->lastX = x;
        engine->lastY = y;
        return;
    }

    dx = x - engine->lastX;
    dy = y - engine->lastY;
    engine->lastX = x;
    engine->lastY = y;

    if (engine->axis != AXIS_HORIZONTAL) {
        // Fingers toward the palm (dy > 0) scroll up when "natural" is on
        v = (float)dy * ScrollGain(engine, dy);
        if (!engine->settings.invertVertical) v = -v;
    }
    if (engine->axis != AXIS_VERTICAL && !engine->settings.noHorizontalScroll) {
        h = (float)dx * ScrollGain(engine, dx);
        if (engine->settings.invertHorizontal) h = -h;
    }

    engine->velV = engine->velV * 0.7f + v * 0.3f;
    engine->velH = engine->velH * 0.7f + h * 0.3f;
    EmitWheel(engine, v, h);
}

void ProcessTouchData(GestureEngine* engine, PMM2_TOUCH_REPORT report)
{
    TouchSet set;

    EnterCriticalSection(&engine->lock);

    CollectTouches(engine, report, &set);

    if (report->button != 0) {
        // Physical click: fingers are pressing, not scrolling
        EndScroll(engine, FALSE);
    } else if (set.count == 2 && engine->settings.scrollEnabled) {
        HandleTwoFinger(engine, &set);
    } else if (set.count == 3 && engine->settings.scrollEnabled && engine->scrolling) {
        // A third finger brushing the surface mid-scroll: keep the first two
        HandleTwoFinger(engine, &set);
    } else {
        // 0 fingers: lift -> momentum; 1 finger: just pointing
        if (engine->scrollId != -1) EndScroll(engine, TRUE);
    }

    engine->prevCount = set.count;
    LeaveCriticalSection(&engine->lock);
}

// ---------------------------------------------------------------------------
// Input injection
// ---------------------------------------------------------------------------
void InjectScroll(int deltaX, int deltaY)
{
    INPUT in[2];
    UINT n = 0;

    ZeroMemory(in, sizeof(in));
    if (deltaY != 0) {
        in[n].type = INPUT_MOUSE;
        in[n].mi.dwFlags = MOUSEEVENTF_WHEEL;
        in[n].mi.mouseData = (DWORD)deltaY;
        n++;
    }
    if (deltaX != 0) {
        in[n].type = INPUT_MOUSE;
        in[n].mi.dwFlags = MOUSEEVENTF_HWHEEL;
        in[n].mi.mouseData = (DWORD)deltaX;
        n++;
    }
    if (n) SendInput(n, in, sizeof(INPUT));
}

void InjectSwipeNavigation(GestureDirection dir)
{
    // Browser back/forward via Alt+Left / Alt+Right
    INPUT inputs[4];
    WORD key = (dir == DIR_LEFT) ? VK_LEFT : VK_RIGHT;

    ZeroMemory(inputs, sizeof(inputs));
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_MENU;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = key;
    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = key;     inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_MENU; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, inputs, sizeof(INPUT));
}

void InjectMouseClick(int button)
{
    INPUT inputs[2];

    ZeroMemory(inputs, sizeof(inputs));
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dwFlags = button;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = button << 1;
    SendInput(2, inputs, sizeof(INPUT));
}
