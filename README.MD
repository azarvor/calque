# Calque

Calque turns raster images into editable vector graphics. Trace a logo or
illustration, adjust its colors and export it as SVG, PDF, EPS, AI, EMF or DXF.
All processing happens on your device, even in the browser.

![Calque comparing the original Git logo with its vector version](calque.gif)

## Build from source

Run the commands from the directory containing the `Makefile`. Use GNU Make
(`gmake` on FreeBSD) in a POSIX shell. Add `NDEBUG=1` to any build command
to disable C assertions. The WebAssembly build and the macOS app bundle
also require `src/LICENSE`.

### Desktop

Use GCC or Clang with C17 support. Nuklear is included.

| Platform | Requirements | Build command |
| --- | --- | --- |
| Linux | X11 development files (`libx11-dev` on Debian and Ubuntu) | `make -j4` |
| FreeBSD | `gmake` and `libX11` | `gmake -j4` |
| Windows x64 | MSYS2 MINGW64 shell with GCC, `make` and `windres` | `make -j4 TARGET=Windows CC=gcc` |
| macOS | Clang, SDL3 and `pkg-config` | `make -j4` |

The editor and command-line tool are `build/calque-studio` and `build/calque`.
On Windows, both filenames end in `.exe`. For Windows XP x64, use a MinGW-w64
toolchain targeting MSVCRT. On macOS, run `make bundle` to create
`build/Calque.app`.

### WebAssembly

Install Emscripten and Node.js. Make sure `emcc`, `emar` and `node` are on
your `PATH`.

```sh
make -j4 web
```

Open `build/calque.html` directly for offline use, or serve `build/web/`
from a web server.
