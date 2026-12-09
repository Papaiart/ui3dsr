# UI3DSR Windows demo

The menus and the HUD of a small game, Star Catcher, in a plain Win32 window, drawn by UI3DSR's framebuffer
backend with no renderer at all. It is a separate project: it uses the library only through its public headers and
links `ui3dsr::ui3dsr`, the way an application would.

What it shows:

- a main menu, settings in four tabs (picture, sound, controls, language), an about screen, a pause menu, and
  questions in modal windows that keep the focus (quit, leave the game, game over)
- the mouse and its wheel, the keyboard and an XInput gamepad, all at once; the button hints at the bottom follow
  the last one used (key names or pad buttons)
- key bindings the game really uses: choose one, press a key, and the catcher moves with it; Esc keeps the old one
- menu sounds played from the list of what happened each frame (`ui.events`): a tick when the focus moves, a click
  when something is pressed or changed, a lower note going back, a knock when an action did nothing. They are
  short WAV files made in memory at start-up and played with `PlaySound`
- a 320 x 180 or 640 x 360 design drawn at the largest whole multiple that fits the window, centred, every pixel
  sharp; the sky behind it is drawn in the same design pixels
- a skin from a 64 x 64 texture made texel by texel at start-up (stone and brass frames, a gold focus ring, the
  tick, pad buttons and the game's sprites), or the built-in colours
- animations on or off: widgets fading under the focus, a flash when pressed, screens sliding in, notices sliding out
- the main and pause menus in English, French, German or Spanish; their buttons keep their IDs (`ui3_next_id`), so
  the focus stays on the same button when the language changes
- a HUD: health that shows the damage just taken, a dash bar, a star counter with an icon, the level, notices
- every frame recorded, then drawn in one go or in four bands of rows, each from the same blend phase (as four
  threads would draw them), with the same pixels
- an "Inside" panel (F1): the number of commands and bytes of text a frame took, what building and drawing the UI
  cost, and the events of the last frames. It is a second `ui3` of its own, at the buffer's own pixel size, drawn
  into the same buffer

The demo draws one frame per display refresh and sleeps the rest of the time: `DwmFlush` waits for
the desktop compositor, which runs in step with the display; where it does not run, a timer keeps to the refresh
rate.

The RGB565 buffer is the window's size and goes straight to it through GDI (`StretchDIBits` with `BI_BITFIELDS`),
with no conversion pass. When the window changes size, the buffer, the framebuffer backend and the UI follow it.

## Build and run

```powershell
cmake -S win32_demo -B win32_demo/build
cmake --build win32_demo/build --config Release
win32_demo/build/Release/ui3dsr_win32_demo.exe
```

It needs nothing but the library and Windows, and downloads nothing: UI3DSR built as a subproject leaves out the
R3DSR backend and the tests. `UI3DSR_ROOT` (CMake cache variable) points at the library's folder, so this folder can
also live anywhere else. XInput is loaded when the demo starts (`xinput1_4`, `xinput1_3` or `xinput9_1_0`); without
it the demo runs with the mouse and the keyboard.

## Controls

| Key | In the menus | In the game |
|---|---|---|
| Arrow keys | Move the focus; left and right change sliders, checkboxes and choices | Move |
| Enter, Space | Press | Space: dash (while moving) |
| Esc, Backspace | Back, or close the window | Pause |
| Page Up / Page Down, Tab / Shift+Tab | Change tabs | |
| A, D, Space, P | | Move left, move right, dash, pause (changed in Settings, Controls) |
| Mouse, wheel | Point, click, scroll a list | |
| Pad: stick or d-pad, A, B, LB / RB, Start | Move the focus, press, back, change tabs | Move, dash, pause |
| F1 | The inside panel | |
| F11, Alt+Enter | Full screen (borderless, on the window's monitor) | |
| F12 | Save a BMP screenshot next to the exe | |

## Capture

`ui3dsr_win32_demo.exe --capture` opens no window and plays no sound. At 1280 x 720 it walks through the menus and
ten seconds of a game, as a player would, and saves `capture_menu.bmp`, `capture_settings.bmp`,
`capture_binding.bmp` (a binding waiting for its key), `capture_controls.bmp`, `capture_french.bmp`,
`capture_game.bmp` and `capture_pause.bmp` next to the exe. Then it times a frame of the pause menu over the HUD at
1280 x 720, 1920 x 1080 and 3840 x 2160, saves `capture_inside.bmp`, and writes `capture.txt`: what building the UI,
drawing it and drawing the sky behind it cost, in milliseconds.
