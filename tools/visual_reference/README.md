# CrossOver visual reference workflow

These helpers compare the native macOS host with the original `ORE_TUBA.EXE`
running through CrossOver. They are development-only tools: screenshots and
game data stay in the ignored `build/visual-ref/` directory and are never
packaged or committed.

Requirements used for the 2026-12-30 baseline:

* CrossOver 26.3 (Wine running a separate 32-bit WinXP bottle).
* `i686-w64-mingw32-gcc` for the small Wine-side mouse/dialog helpers.
* Player-owned `data/` (the installed Windows files in `data/SET_UP`).
* macOS Retina display; `imgref` restores the 2x window capture to 800x600.

## 1. Build helpers

```sh
tools/visual_reference/build.sh
```

This creates `build/visual-ref/tools/{capture_window,imgref,winclick.exe,winpress.exe}`.

## 2. Start an isolated original-game reference

The bottle and game files copied here are disposable test data. Never point
the helpers at a personal bottle or the player's real save directory.

```sh
mkdir -p build/visual-ref
cp -Rc data build/visual-ref/win-original
chmod -R u+rwX build/visual-ref/win-original/SET_UP
CO="/Applications/CrossOver.app/Contents/SharedSupport/CrossOver"
"$CO/CrossOver-Hosted Application/cxbottle" \
  --bottle OretsubaRef --create --template winxp \
  --description 'Isolated visual reference for Oretsuba'
LANG=ja_JP.UTF-8 LC_ALL=ja_JP.UTF-8 \
  "$CO/CrossOver-Hosted Application/cxstart" --bottle OretsubaRef --no-wait --no-gui \
  --workdir "$PWD/build/visual-ref/win-original/SET_UP" \
  "$PWD/build/visual-ref/win-original/SET_UP/ORE_TUBA.EXE"
```

On the first launch the original asks for a save-data folder. Its default is
fine in the isolated bottle; accept it with:

```sh
"$CO/CrossOver-Hosted Application/cxstart" --bottle OretsubaRef --wait --no-gui \
  "$PWD/build/visual-ref/tools/winpress.exe" OK
```

`winpress.exe` only sends messages inside the Wine desktop. The reference runs
at real-time speed, not the host's deterministic 60 Hz clock.

## 3. Capture and crop

Find the Wine window owned by `ORE_TUBA.EXE`:

```sh
swift tools/visual_reference/list_windows.swift
```

Use only that window ID:

```sh
build/visual-ref/tools/capture_window WINDOW_ID build/visual-ref/captures/ref.png
build/visual-ref/tools/imgref crop build/visual-ref/captures/ref.png \
  build/visual-ref/captures/ref-800.png
```

The CrossOver capture is 1608x1264 pixels: an 804x632-point window on a 2x
Retina display. The 800x600 game client begins at `(4,60)` pixels; `crop`
averages each 2x2 block to compare at the host's logical 800x600 size.
If the window layout differs, pass explicit client offsets:
`imgref crop REF OUT OX OY`.

Advance dialogue without clicking a choice item by using a point below the
choice window, for example:

```sh
"$CO/CrossOver-Hosted Application/cxstart" --bottle OretsubaRef --wait --no-gui \
  "$PWD/build/visual-ref/tools/winclick.exe" 400 380 110
```

Wait for fades, character entry and sprite motion to settle before capturing;
otherwise the comparison measures different animation times, not a rendering
defect. The first dialogue frames and opening-sequence animations are dynamic
and need matching phases before a pixel comparison is meaningful.

## 4. Capture the native host at a controlled frame

The original-language run uses the same engine as the products:

```sh
build/host/playthrough data/SET_UP --original --policy first --click-interval 3 \
  --max-frames 20995 --pause-click 20920-20995 --progress 0 \
  --shots build/visual-ref/host-original/laugh-settled \
  --shot-frames 20920,20930,20950,20975,20995 \
  --report build/visual-ref/host-original/laugh-settled.json
```

`--shot-frames` writes exact frames; `--pause-click A-B` stops advancing clicks
in that inclusive interval so motion/fades can settle. The frame numbers depend
on the policy, script and input schedule; compare by the displayed line and
settled image, not by assuming equal wall-clock times in Wine.

## 5. Compare

```sh
build/visual-ref/tools/imgref compare \
  build/visual-ref/captures/ref-choice1-800.png \
  build/visual-ref/host-original/laugh-settled/frame-020975.png \
  build/visual-ref/captures laugh
```

`imgref` reports full-frame, graphics (`y < 425`) and UI/text (`y >= 425`)
absolute RGB errors, signed channel bias `reference - host`, the maximum channel
difference, and thresholds. It writes `<name>-diff.png` with differences
amplified 4x; only the geometric alignment of the difference matters, not its
dark magenta/pink coloring.

The capture is a compositor window screenshot, not the original DirectDraw
surface. Retina downscaling and color management produce a small, spatially
uniform channel bias, and CoreText glyphs cannot be bit-identical to Windows
GDI/Unicode font rasterization. The useful criteria are therefore:

* no layer, position, crop, size, alpha or effect geometry mismatch;
* graphics region error near capture noise, without isolated high-error pixels;
* expected glyph differences confined to the Windows GDI vs CoreText text area.

Do not describe the result as bit-exact equality with the Windows framebuffer.
