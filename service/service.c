/*
 * OpenMagic Windows Service
 *
 * Runs as LocalSystem. Creates named pipes (MM, MK, MT) for IPC between
 * the user-mode GUI apps and the kernel drivers. Acts as a broker so the
 * GUI apps don't need direct kernel PDO access and can run as standard user.
 *
 * Brokers settings and device events between the drivers and the tray apps.
 */

#include "service.h"
#include <stdio.h>

static SERVICE_STATUS        g_ServiceStatus = {0};
static SERVICE_STATUS_HANDLE g_StatusHandle = NULL;
static HANDLE                g_StopEvent = NULL;
static PipeServer            g_Pipes[3] = {0};

// ---------------------------------------------------------------------------
// Service entry point
// ---------------------------------------------------------------------------
int wmain(int argc, wchar_t* argv[])
{
    SERVICE_TABLE_ENTRY serviceTable[] = {
        { SERVICE_NAME, ServiceMain },
        { NULL, NULL }
    };

    if (argc > 1 && wcscmp(argv[1], L"--console") == 0) {
        // Debug: run in console mode
        g_StopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        InitializePipeServers();
        wprintf(L"OpenMagic Service running in console mode. Press Ctrl+C to stop.\n");
        WaitForSingleObject(g_StopEvent, INFINITE);
        ShutdownPipeServers();
        return 0;
    }

    StartServiceCtrlDispatcher(serviceTable);
    return 0;
}

// ---------------------------------------------------------------------------
// ServiceMain
// ---------------------------------------------------------------------------
void WINAPI ServiceMain(DWORD argc, LPWSTR* argv)
{
    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);

    g_StatusHandle = RegisterServiceCtrlHandler(SERVICE_NAME, ServiceCtrlHandler);
    if (!g_StatusHandle) return;

    g_ServiceStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_ServiceStatus.dwCurrentState = SERVICE_START_PENDING;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    g_StopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!g_StopEvent) {
        g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
        g_ServiceStatus.dwWin32ExitCode = GetLastError();
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        return;
    }

    if (!InitializePipeServers()) {
        g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
        g_ServiceStatus.dwWin32ExitCode = ERROR_SERVICE_SPECIFIC_ERROR;
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        return;
    }

    g_ServiceStatus.dwCurrentState = SERVICE_RUNNING;
    g_ServiceStatus.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    WaitForSingleObject(g_StopEvent, INFINITE);

    ShutdownPipeServers();

    g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
}

// ---------------------------------------------------------------------------
// ServiceCtrlHandler
// ---------------------------------------------------------------------------
void WINAPI ServiceCtrlHandler(DWORD ctrlCode)
{
    switch (ctrlCode) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        g_ServiceStatus.dwCurrentState = SERVICE_STOP_PENDING;
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        SetEvent(g_StopEvent);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Pipe server management
// ---------------------------------------------------------------------------
BOOL InitializePipeServers(void)
{
    static LPCWSTR pipeNames[] = { PIPE_MOUSE, PIPE_KEYBOARD, PIPE_TRACKPAD };

    for (int i = 0; i < 3; i++) {
        g_Pipes[i].pipeName = pipeNames[i];
        g_Pipes[i].running = TRUE;
        g_Pipes[i].thread = CreateThread(NULL, 0, PipeServerThread,
                                          &g_Pipes[i], 0, NULL);
        if (!g_Pipes[i].thread) return FALSE;
    }
    return TRUE;
}

void ShutdownPipeServers(void)
{
    for (int i = 0; i < 3; i++) {
        g_Pipes[i].running = FALSE;
        if (g_Pipes[i].pipeHandle != INVALID_HANDLE_VALUE) {
            // Unblock ConnectNamedPipe by connecting to our own pipe
            HANDLE hTemp = CreateFile(g_Pipes[i].pipeName,
                                       GENERIC_READ | GENERIC_WRITE,
                                       0, NULL, OPEN_EXISTING, 0, NULL);
            if (hTemp != INVALID_HANDLE_VALUE) CloseHandle(hTemp);
            DisconnectNamedPipe(g_Pipes[i].pipeHandle);
            CloseHandle(g_Pipes[i].pipeHandle);
        }
        if (g_Pipes[i].thread) {
            WaitForSingleObject(g_Pipes[i].thread, 5000);
            CloseHandle(g_Pipes[i].thread);
        }
    }
}

// ---------------------------------------------------------------------------
// PipeServerThread — Accept connections on a named pipe
// ---------------------------------------------------------------------------
DWORD WINAPI PipeServerThread(LPVOID param)
{
    PipeServer* server = (PipeServer*)param;

    // Create DACL allowing all users to connect
    SECURITY_ATTRIBUTES sa = {0};
    SECURITY_DESCRIPTOR sd;
    InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&sd, TRUE, NULL, FALSE);
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;

    while (server->running) {
        server->pipeHandle = CreateNamedPipe(
            server->pipeName,
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            PIPE_BUFFER_SIZE,
            PIPE_BUFFER_SIZE,
            0,
            &sa);

        if (server->pipeHandle == INVALID_HANDLE_VALUE) {
            Sleep(1000);
            continue;
        }

        OVERLAPPED ol = {0};
        ol.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

        ConnectNamedPipe(server->pipeHandle, &ol);
        DWORD err = GetLastError();

        if (err == ERROR_IO_PENDING) {
            HANDLE waitHandles[] = { ol.hEvent, g_StopEvent };
            DWORD wait = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);

            if (wait != WAIT_OBJECT_0) {
                CancelIo(server->pipeHandle);
                CloseHandle(ol.hEvent);
                CloseHandle(server->pipeHandle);
                break;
            }
        } else if (err != ERROR_PIPE_CONNECTED) {
            CloseHandle(ol.hEvent);
            CloseHandle(server->pipeHandle);
            continue;
        }

        CloseHandle(ol.hEvent);

        // Spawn thread to handle this client
        HANDLE clientPipe = server->pipeHandle;
        server->pipeHandle = INVALID_HANDLE_VALUE;
        HANDLE clientThread = CreateThread(NULL, 0, PipeClientThread,
                                            (LPVOID)clientPipe, 0, NULL);
        if (clientThread) {
            CloseHandle(clientThread);
        } else {
            CloseHandle(clientPipe);
        }
    }

    return 0;
}

// ---------------------------------------------------------------------------
// PipeClientThread — Handle a single pipe client connection
// ---------------------------------------------------------------------------
DWORD WINAPI PipeClientThread(LPVOID param)
{
    HANDLE pipe = (HANDLE)param;
    IPC_MESSAGE msg;
    DWORD bytesRead, bytesWritten;

    while (TRUE) {
        BOOL ok = ReadFile(pipe, &msg, sizeof(msg), &bytesRead, NULL);
        if (!ok || bytesRead < sizeof(IPC_HEADER)) break;

        switch (msg.header.type) {

        case MSG_HELLO:
            msg.header.type = MSG_HELLO;
            msg.header.size = sizeof(IPC_HEADER);
            WriteFile(pipe, &msg, sizeof(IPC_HEADER), &bytesWritten, NULL);
            break;

        case MSG_SETTINGS_CHANGED:
            // TODO: Forward settings update to kernel driver PDO
            msg.header.type = MSG_SETTINGS_CHANGED;
            msg.header.size = sizeof(IPC_HEADER);
            WriteFile(pipe, &msg, sizeof(IPC_HEADER), &bytesWritten, NULL);
            break;

        case MSG_SHUTDOWN:
            goto ClientDone;

        default:
            break;
        }
    }

ClientDone:
    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    return 0;
}
