#!/bin/sh
# Stage a fresh build for the release archive. Run from the repository root.
set -eu

out=build/package
mkdir "$out"
cp README.MD calque.gif "$out/"
cp -R build/languages "$out/"
mkdir "$out/examples"
cp build/examples/tiger.png "$out/examples/"
cp src/examples/ghostscript/original.svg "$out/examples/tiger-original.svg"
cat src/LICENSE src/vendor/nuklear/LICENSE src/examples/ghostscript/NOTICE.txt \
    src/examples/ghostscript/AGPL-3.0.txt > "$out/Licenses.txt"

case "$1" in
    Windows)
        cp build/calque.exe build/calque-studio.exe "$out/"
        x86_64-w64-mingw32-strip "$out/calque.exe" "$out/calque-studio.exe"
        exit 0
        ;;
    Linux|FreeBSD)
        cp build/calque-studio "$out/"
        editor="$out/calque-studio"
        strip "$editor"
        ;;
    Darwin)
        # Keep the application usable after moving it off the build machine.
        cp -R build/Calque.app "$out/"
        app="$out/Calque.app"
        editor="$app/Contents/MacOS/calque-studio"
        libs="$app/Contents/Frameworks"
        mkdir "$libs"
        strip "$editor"
        dependencies=$(otool -L "$editor")
        linked=$(printf '%s\n' "$dependencies" | awk '
            {
                sub(/^[[:space:]]+/, "")
                sub(/[[:space:]]+\(compatibility version .*/, "")
            }
            /\/libSDL3([.-][0-9]+)*\.dylib$/ { print; exit }
        ')
        if [ -z "$linked" ]; then
            printf 'SDL3 not found in the linked libraries:\n%s\n' "$dependencies" >&2
            exit 1
        fi
        file=${linked##*/}
        libdir=$(pkg-config --variable=libdir sdl3)
        cp -L "$libdir/$file" "$libs/$file"
        chmod u+w "$libs/$file"
        install_name_tool -id "@rpath/$file" "$libs/$file"
        install_name_tool -change "$linked" \
            "@executable_path/../Frameworks/$file" "$editor"
        codesign --force --sign - "$libs/$file"
        codesign --force --sign - "$app"
        codesign --verify --deep --strict "$app"
        ;;
    *)
        printf 'Unknown platform %s\n' "$1" >&2
        exit 1
        ;;
esac

cp build/calque "$out/"
strip "$out/calque"
if [ "$1" = Darwin ]; then
    codesign --force --sign - "$out/calque"
fi
"$out/calque" --version
"$editor" --screenshot build/preview.png
test -s build/preview.png
