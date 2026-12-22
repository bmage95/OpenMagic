#pragma once
/*
 * User-mode compatible Apple HID definitions.
 * Mirrors driver/common/apple_hid.h but uses Windows SDK types only.
 */
#include <windows.h>

// Apple Vendor IDs
#define APPLE_VID_OLD      0x05AC
#define APPLE_VID_NEW      0x004C

// Magic Mouse Product IDs
#define MM1_PID            0x030D
#define MM1_PID_ALT        0x0310
#define MM2_PID            0x0269
#define MM3_PID            0x0323

// Magic Keyboard Product IDs
#define MK1_PID            0x0267
#define MKN1_PID           0x026C
#define MK2_PID            0x029C
#define MK2T_PID           0x029A
#define MKN2T_PID          0x029F
#define MK3_PID            0x0320
#define MK3T_PID           0x0321
#define MKN3T_PID          0x0322

// HID report IDs (mirrors driver/common/apple_hid.h)
#define MM1_TOUCH_REPORT_ID  0x29
#define MM2_TOUCH_REPORT_ID  0x12
#define TOUCH_REPORT_ID      MM2_TOUCH_REPORT_ID
#define BATTERY_REPORT_ID    0x90

#define TOUCH_STATE_NONE   0x00
#define TOUCH_STATE_START  0x30
#define TOUCH_STATE_DRAG   0x40

#define MM1_MIN_X  (-1100)
#define MM1_MAX_X  1258
#define MM1_MIN_Y  (-1589)
#define MM1_MAX_Y  2047
#define MM2_MIN_X  (-3678)
#define MM2_MAX_X  3934
#define MM2_MIN_Y  (-2478)
#define MM2_MAX_Y  2587

#define MAX_TOUCHES        16

#pragma pack(push, 1)

typedef struct _APPLE_TOUCH_POINT {
    BYTE   id;
    BYTE   state;
    SHORT  x;
    SHORT  y;
    SHORT  size;
    SHORT  orientation;
    SHORT  minor_axis;
    SHORT  major_axis;
} APPLE_TOUCH_POINT, *PAPPLE_TOUCH_POINT;

typedef struct _MM2_TOUCH_REPORT {
    BYTE   report_id;
    BYTE   button;
    BYTE   touch_count;
    BYTE   reserved;
    ULONG  sequence;
    SHORT  mouse_dx;
    SHORT  mouse_dy;
    APPLE_TOUCH_POINT touches[MAX_TOUCHES];
} MM2_TOUCH_REPORT, *PMM2_TOUCH_REPORT;

typedef struct _APPLE_MOUSE_REPORT {
    BYTE   report_id;
    BYTE   buttons;
    SHORT  x;
    SHORT  y;
    char   scroll_v;
    char   scroll_h;
} APPLE_MOUSE_REPORT, *PAPPLE_MOUSE_REPORT;

typedef struct _APPLE_BATTERY_REPORT {
    BYTE   report_id;
    BYTE   level;
    BYTE   charging;
} APPLE_BATTERY_REPORT, *PAPPLE_BATTERY_REPORT;

#pragma pack(pop)

typedef enum _APPLE_CONNECTION_TYPE {
    CONNECTION_BLUETOOTH = 0,
    CONNECTION_USB = 1
} APPLE_CONNECTION_TYPE;

typedef enum _APPLE_MOUSE_MODEL {
    MODEL_MM1 = 1,
    MODEL_MM2 = 2,
    MODEL_MM3 = 3
} APPLE_MOUSE_MODEL;

// Modifier mapping IDs (mirrors driver/keyboard/magickeyboard.h)
typedef enum {
    MODMAP_SHIFT_LEFT     = 1,
    MODMAP_SHIFT_RIGHT    = 2,
    MODMAP_CTRL_LEFT      = 3,
    MODMAP_CTRL_RIGHT     = 4,
    MODMAP_ALT_LEFT       = 5,
    MODMAP_ALT_RIGHT      = 6,
    MODMAP_WIN_LEFT       = 7,
    MODMAP_WIN_RIGHT      = 8,
    MODMAP_FN             = 9,
    MODMAP_CAPSLOCK       = 10
} ModifierMapId;

typedef enum {
    KB_LAYOUT_ANSI = 0,
    KB_LAYOUT_ISO  = 1,
    KB_LAYOUT_JIS  = 2
} KeyboardLayoutType;

// User-mode keyboard settings (mirrors KB_SETTINGS from driver)
typedef struct _KB_SETTINGS_UM {
    BOOL directFKeys;
    BOOL isoSwapKeys;
    BOOL sleepShortcut;
    BYTE ejectMapping;
    BOOL fnEmojis;
    BOOL fnNumpadEnter;
    BOOL f13PrintScreen;
    BOOL f14ScrollLock;
    BOOL f15PauseBreak;

    ModifierMapId mkShiftLeft;
    ModifierMapId mkShiftRight;
    ModifierMapId mkControlLeft;
    ModifierMapId mkControlRight;
    ModifierMapId mkOptionLeft;
    ModifierMapId mkOptionRight;
    ModifierMapId mkCommandLeft;
    ModifierMapId mkCommandRight;
    ModifierMapId mkFn;
    ModifierMapId mkCapsLock;

    BOOL f16InApp;
    BOOL f17InApp;
    BOOL f18InApp;
    BOOL f19InApp;

    KeyboardLayoutType layout;

    // F16-F19 launch targets (user-mode only)
    WCHAR f16App[MAX_PATH];
    WCHAR f17App[MAX_PATH];
    WCHAR f18App[MAX_PATH];
    WCHAR f19App[MAX_PATH];
} KB_SETTINGS_UM;

// IPC message types (mirrors service/service.h)
typedef enum {
    MSG_HELLO = 0,
    MSG_SETTINGS_CHANGED,
    MSG_DEVICE_CONNECTED,
    MSG_DEVICE_DISCONNECTED,
    MSG_BATTERY_UPDATE,
    MSG_GESTURE_EVENT,
    MSG_KEY_EVENT,
    MSG_SHUTDOWN
} IpcMessageType;

#define PIPE_MOUSE      L"\\\\.\\pipe\\OpenMagic_MM"
#define PIPE_KEYBOARD   L"\\\\.\\pipe\\OpenMagic_MK"
#define PIPE_BUFFER_SIZE  4096

#pragma pack(push, 1)
typedef struct {
    ULONG  size;
    ULONG  type;
    ULONG  deviceId;
} IPC_HEADER;

typedef struct {
    IPC_HEADER header;
    BYTE       data[PIPE_BUFFER_SIZE - sizeof(IPC_HEADER)];
} IPC_MESSAGE;
#pragma pack(pop)
