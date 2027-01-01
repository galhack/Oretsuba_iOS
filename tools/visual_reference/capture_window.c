/*
 * Capture one macOS window through CoreGraphics, including the CrossOver
 * window of our isolated reference game. This avoids needing foreground focus
 * or whole-screen capture; it only reads our own Wine window.
 *
 *   clang -framework CoreGraphics -framework ImageIO -framework CoreFoundation \
 *       tools/visual_reference/capture_window.c -o build/visual-ref/tools/capture_window
 *   build/visual-ref/tools/capture_window WINDOW_ID OUT.png
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef CGImageRef (*CaptureWindowFn)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: capture_window WINDOW_ID OUT.png\n");
		return 2;
	}
	CaptureWindowFn capture = (CaptureWindowFn)dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
	if (!capture) {
		fprintf(stderr, "CGWindowListCreateImage is unavailable\n");
		return 3;
	}
	CGImageRef image = capture(CGRectNull, kCGWindowListOptionIncludingWindow, (CGWindowID)atoi(argv[1]),
	                           kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution);
	if (!image) {
		fprintf(stderr, "window %s is not capturable\n", argv[1]);
		return 4;
	}
	CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)argv[2], strlen(argv[2]), false);
	CGImageDestinationRef destination = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
	int ok = 0;
	if (destination) {
		CGImageDestinationAddImage(destination, image, NULL);
		ok = CGImageDestinationFinalize(destination);
	}
	printf("captured %zux%zu -> %s\n", CGImageGetWidth(image), CGImageGetHeight(image), argv[2]);
	if (destination) CFRelease(destination);
	CFRelease(url);
	CGImageRelease(image);
	return ok ? 0 : 5;
}
