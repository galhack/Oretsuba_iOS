/*
 * Click a named Win32 dialog button in the CrossOver bottle (for example the
 * initial save-folder picker's "OK"). Intended for our isolated reference
 * bottle only.
 *
 *   i686-w64-mingw32-gcc -Os -s -o build/visual-ref/tools/winpress.exe \
 *       tools/visual_reference/winpress.c -luser32
 *   cxstart --bottle OretsubaRef --wait --no-gui winpress.exe OK
 */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char *target = "OK";
static HWND found = NULL;

static BOOL CALLBACK find_button(HWND h, LPARAM unused) {
    (void)unused;
    char text[256] = {0};
    GetWindowTextA(h, text, 255);
    if (!strcmp(text, target)) {
        found = h;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK find_dialog(HWND h, LPARAM unused) {
    (void)unused;
    if (!IsWindowVisible(h)) return TRUE;
    char cls[128] = {0};
    GetClassNameA(h, cls, 127);
    if (strcmp(cls, "#32770")) return TRUE;
    EnumChildWindows(h, find_button, 0);
    if (!found) return TRUE;
    int id = GetDlgCtrlID(found);
    SendMessageW(found, BM_CLICK, 0, 0);
    PostMessageW(h, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)found);
    printf("pressed [%s] id=%d in hwnd=%p\n", target, id, (void *)h);
    return FALSE;
}

int main(int argc, char **argv) {
    if (argc > 1) target = argv[1];
    EnumWindows(find_dialog, 0);
    if (!found) {
        printf("not found: %s\n", target);
        return 1;
    }
    return 0;
}
