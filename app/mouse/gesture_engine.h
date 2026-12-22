#pragma once
#include <windows.h>
#include "apple_hid_um.h"

// Gesture types (matches log format: gtSwipe, gtScroll, gtTap)
typedef enum {
    GESTURE_NONE = 0,
    GESTURE_SCROLL,
    GESTURE_SWIPE,
    GESTURE_TAP,
    GESTURE_DOUBLE_TAP,
    GESTURE_PINCH,
    GESTURE_MIDDLE_CLICK
} GestureType;

// Gesture directions
typedef enum {
    DIR_NONE = 0,
    DIR_LEFT,
    DIR_RIGHT,
    DIR_UP,
    DIR_DOWN
} GestureDirection;

// Gesture event (matches log: [Gesture = gtSwipe, gdLeft, 2, dV=0, dH=0])
typedef struct {
    GestureType     type;
    GestureDirection direction;
    int             fingerCount;
    int             deltaV;
    int             deltaH;
} GestureEvent;

// Engine gesture-tuning settings (HKCU\SOFTWARE\OpenMagic\MagicMouse)
typedef struct {
    // Scroll settings
    BOOL    scrollEnabled;
    BOOL    smoothScroll;
    BOOL    invertVertical;
    BOOL    invertHorizontal;
    BOOL    orthogonalOnly;
    BOOL    noHorizontalScroll;
    BOOL    accelerated;
    int     scrollSpeed;          // 0-100, default 65

    // Swipe settings
    BOOL    swipeNavigateLeft;
    BOOL    swipeNavigateRight;
    BOOL    swapNavigate;         // swap direction
    BOOL    swipeUp;
    BOOL    swipeDown;

    // Tap settings
    BOOL    tapToClick;
    BOOL    doubleTapDrag;

    // Pointer
    int     basePointerSpeed;
    BOOL    leftHanded;
    int     leftRightSplit;       // percentage, default 55

    // Middle click
    BOOL    middleClick;
    int     middleClickKind;
} GestureSettings;

// Engine tuning — extracted from EngineSettings registry
typedef struct {
    int     swipeHoriOffset;      // 75 — horizontal swipe threshold
    int     swipeVertiOffset;     // 45 — vertical swipe threshold
    int     scrollStepFactor;     // 120 — matches WHEEL_DELTA
    int     scrollHoriOffset;     // 46
    int     scrollVertiOffset;    // 46
    int     tapDelay;             // 200ms
    int     tapOffset;            // 80 — max movement during tap
    int     tapSense;             // 7
    int     doubleTapMinDelay;    // 100ms
    int     doubleTapMaxDelay;    // 200ms
    int     blockAfterReset;      // 80ms
    int     swipeBlockTime;       // 300ms
    int     ignoreSideLeft;       // 150 — left edge dead zone
    int     ignoreSideRight;      // 150
    int     ignoreBottom;         // 900 — bottom dead zone
    int     tapFromTop;           // 1600
    int     middleClickStart;     // 819
    int     middleClickEnd;       // 1638
    int     stopScrollMoveOffset; // 2
} EngineTuning;

// Touch positions are normalized to 0..4096 on both axes;
// y grows from the front edge toward the palm.
#define TOUCH_NORM 4096

typedef struct {
    int     count;          // usable touches this frame
    int     id[MAX_TOUCHES];
    int     x[MAX_TOUCHES];
    int     y[MAX_TOUCHES];
} TouchSet;

typedef enum { AXIS_NONE = 0, AXIS_VERTICAL, AXIS_HORIZONTAL } ScrollAxis;

typedef struct {
    HANDLE          pdoHandle;
    GestureSettings settings;
    EngineTuning    tuning;

    // One-finger scroll
    int             scrollId;       // finger driving the scroll, -1 when none
    int             startX, startY;
    int             lastX, lastY;
    BOOL            scrolling;
    ScrollAxis      axis;
    float           remV, remH;     // fractional wheel units not sent yet
    float           velV, velH;     // smoothed wheel units per frame
    BOOL            momentum;

    // Two-finger swipe
    int             prevCount;
    int             swipeStartX, swipeStartY;
    BOOL            swipeFired;

    BOOL            connected;
    HANDLE          ioThread;
    volatile BOOL   running;
    CRITICAL_SECTION lock;
} GestureEngine;

BOOL GestureEngineInit(GestureEngine* engine);
void GestureEngineDestroy(GestureEngine* engine);
BOOL GestureEngineStart(GestureEngine* engine);
void GestureEngineStop(GestureEngine* engine);
void GestureEngineLoadSettings(GestureEngine* engine);
void GestureEngineLoadTuning(GestureEngine* engine);

DWORD WINAPI GestureEngineIoThread(LPVOID param);
void ProcessTouchData(GestureEngine* engine, PMM2_TOUCH_REPORT report);
void InjectScroll(int deltaX, int deltaY);
void InjectSwipeNavigation(GestureDirection dir);
void InjectMouseClick(int button);
