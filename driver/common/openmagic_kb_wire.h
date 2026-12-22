#pragma once
/*
 * Keyboard settings pushed from the keyboard app to the driver's raw PDO
 * (IOCTL_MAGICKB_SET_SETTINGS). Fixed-size ULONG fields so the layout is
 * identical in kernel and user mode. Modifier values use ModifierMapId.
 */

#define KB_WIRE_VERSION 2

typedef struct _KB_WIRE_SETTINGS {
    ULONG Version;
    ULONG DirectFKeys;
    ULONG IsoSwapKeys;
    ULONG F13PrintScreen;
    ULONG F14ScrollLock;
    ULONG F15PauseBreak;
    ULONG Layout;
    ULONG MkShiftLeft;
    ULONG MkShiftRight;
    ULONG MkControlLeft;
    ULONG MkControlRight;
    ULONG MkOptionLeft;
    ULONG MkOptionRight;
    ULONG MkCommandLeft;
    ULONG MkCommandRight;
    ULONG EjectKeyUsage;   // HID usage the Eject key emits; 0 = passthrough, 0xFF = disabled
} KB_WIRE_SETTINGS, *PKB_WIRE_SETTINGS;
