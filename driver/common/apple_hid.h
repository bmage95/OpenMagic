#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <hidport.h>

// Apple Vendor IDs
#define APPLE_VID_OLD      0x05AC  // Apple (older BT SIG format)
#define APPLE_VID_NEW      0x004C  // Apple (newer BT SIG vendor ID)

// Magic Mouse Product IDs
#define MM1_PID            0x030D  // Magic Mouse 2009
#define MM1_PID_ALT        0x0310  // Magic Mouse 2009 alternate
#define MM2_PID            0x0269  // Magic Mouse 2015 (Magic Mouse 2)
#define MM3_PID            0x0323  // Magic Mouse 2024 (USB-C)

// Magic Keyboard Product IDs
#define MK1_PID            0x0267  // Magic Keyboard 2015
#define MKN1_PID           0x026C  // Magic Keyboard w/ Numpad 2017
#define MK2_PID            0x029C  // Magic Keyboard 2021
#define MK2T_PID           0x029A  // Magic Keyboard w/ Touch ID 2021
#define MKN2T_PID          0x029F  // MK w/ Touch ID + Numpad 2021
#define MK3_PID            0x0320  // Magic Keyboard 2024
#define MK3T_PID           0x0321  // MK w/ Touch ID 2024
#define MKN3T_PID          0x0322  // MK w/ Touch ID + Numpad 2024

// Report IDs as sent over Bluetooth (see Linux hid-magicmouse.c)
#define MM1_TOUCH_REPORT_ID  0x29   // Magic Mouse 2009: 6-byte header + 8 bytes/touch
#define MM2_TOUCH_REPORT_ID  0x12   // Magic Mouse 2015/2024: 8-byte plain, or 14-byte header + 8 bytes/touch
#define MM2_PLAIN_REPORT_LEN 8      // Length the stock HID descriptor declares for 0x12
#define TOUCH_REPORT_ID      MM2_TOUCH_REPORT_ID
#define KB_INPUT_REPORT_ID   0x01
#define BATTERY_REPORT_ID    0x90   // [0x90][flags][level %]

// Raw touch state nibble (byte 7 & 0xF0)
#define TOUCH_STATE_NONE   0x00
#define TOUCH_STATE_START  0x30
#define TOUCH_STATE_DRAG   0x40

// Touch surface ranges in device units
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
    UCHAR  id;            // Finger ID (0-15)
    UCHAR  state;         // TOUCH_STATE_*
    SHORT  x;             // Device units, left negative
    SHORT  y;             // Device units, grows toward the palm
    SHORT  size;
    SHORT  orientation;
    SHORT  minor_axis;
    SHORT  major_axis;
} APPLE_TOUCH_POINT, *PAPPLE_TOUCH_POINT;

// One touch frame handed to user mode through the raw PDO
typedef struct _MM2_TOUCH_REPORT {
    UCHAR  report_id;     // Report the frame came from (0x12 or 0x29)
    UCHAR  button;        // Physical click bits
    UCHAR  touch_count;
    UCHAR  reserved;
    ULONG  sequence;      // Increments per frame
    SHORT  mouse_dx;      // Pointer motion carried by the same report
    SHORT  mouse_dy;
    APPLE_TOUCH_POINT touches[MAX_TOUCHES];
} MM2_TOUCH_REPORT, *PMM2_TOUCH_REPORT;

// Standard mouse report
typedef struct _APPLE_MOUSE_REPORT {
    UCHAR  report_id;
    UCHAR  buttons;
    SHORT  x;
    SHORT  y;
    CHAR   scroll_v;
    CHAR   scroll_h;
} APPLE_MOUSE_REPORT, *PAPPLE_MOUSE_REPORT;

// Battery status as returned to user mode
typedef struct _APPLE_BATTERY_REPORT {
    UCHAR  report_id;     // 0x90
    UCHAR  level;         // Battery percentage 0-100
    UCHAR  charging;      // 1 = charging
} APPLE_BATTERY_REPORT, *PAPPLE_BATTERY_REPORT;

#pragma pack(pop)

// Connection type
typedef enum _APPLE_CONNECTION_TYPE {
    CONNECTION_BLUETOOTH = 0,
    CONNECTION_USB = 1
} APPLE_CONNECTION_TYPE;

// Device model
typedef enum _APPLE_MOUSE_MODEL {
    MODEL_MM1 = 1,  // Magic Mouse 2009
    MODEL_MM2 = 2,  // Magic Mouse 2015
    MODEL_MM3 = 3   // Magic Mouse 2024
} APPLE_MOUSE_MODEL;
