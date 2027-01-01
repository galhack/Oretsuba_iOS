/*
 * CrossOver/Wine-side mouse helper for the isolated original-game reference.
 * It finds the visible 800x600 game client window and sends real mouse input.
 *
 *   i686-w64-mingw32-gcc -Os -s -o build/visual-ref/tools/winclick.exe \
 *       tools/visual_reference/winclick.c -luser32
 *   cxstart --bottle OretsubaRef --wait --no-gui winclick.exe X Y [REPEAT [DELAY_MS]]
 *
 * For ordinary dialogue use a point outside the choice window, e.g. (400,380).
 * Do not spam clicks over a visible choice item: that selects it.
 */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND game = NULL;
static int delay_ms = 80;

static BOOL CALLBACK find_game(HWND h, LPARAM unused) {
    (void)unused;
    if (!IsWindowVisible(h)) return TRUE;
    RECT r;
    GetClientRect(h, &r);
    int w = r.right - r.left, hh = r.bottom - r.top;
    if (w >= 780 && hh >= 580) {
        char cls[256] = {0};
        GetClassNameA(h, cls, 255);
        if (strcmp(cls, "IME")) {
            game = h;
            return FALSE;
        }
    }
    return TRUE;
}

static void click_once(int x, int y) {
    POINT p = {x, y};
    ClientToScreen(game, &p);
    printf("click client=%d,%d screen=%ld,%ld hwnd=%p\n", x, y, p.x, p.y, (void *)game);
    SetForegroundWindow(game);
    SetCursorPos(p.x, p.y);
    Sleep(delay_ms);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(delay_ms);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
}

int main(int argc, char **argv) {
    EnumWindows(find_game, 0);
    if (!game) {
        puts("game window not found");
        return 1;
    }
    if (argc >= 5 && atoi(argv[4]) > 0) delay_ms = atoi(argv[4]);
    if (argc < 3) {
        puts("usage: winclick X Y [REPEAT [DELAY_MS]]");
        return 2;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]);
    int repeat = argc >= 4 ? atoi(argv[3]) : 1;
    for (int i = 0; i < repeat; ++i) {
        click_once(x, y);
        Sleep(delay_ms);
    }
    return 0;
}
