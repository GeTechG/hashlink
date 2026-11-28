#!/usr/bin/env bash
set -euo pipefail

# Run after building HashLink and its SDL library. The probe uses Xvfb,
# xwd and ImageMagick, and needs SDL's OpenGL and Vulkan X11 backends.
# An optional directory containing an older sdl.hdll checks bytecode fallback.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
script="$root/other/tests/sdl-window-context.sh"

wait_for_frame() {
    local stage=$1 deadline=$((SECONDS + 10))
    until [[ -f "$scratch/$stage.ready" ]]; do
        if ! kill -0 "$app" 2>/dev/null; then
            wait "$app"
            return 1
        fi
        if (( SECONDS >= deadline )); then
            echo "Timed out waiting for the $stage frame" >&2
            return 1
        fi
        sleep 0.05
    done
}

check_pixel() {
    local title=$1 expected=$2 actual
    actual=$(xwd -silent -name "$title" | convert xwd:- -format '%[hex:p{16,16}]' info:)
    printf '%s pixel: %s\n' "$title" "$actual"
    [[ "${actual^^}" == "$expected" || "${actual^^}" == "${expected}FF" ]]
}

if [[ ${1:-} == --capture ]]; then
    scratch=$2
    "$root/hl" "$scratch/test.hl" "$scratch" &
    app=$!
    trap 'kill "$app" 2>/dev/null || true; wait "$app" 2>/dev/null || true' EXIT

    wait_for_frame both
    check_pixel 'HL GL Source' 0000FF
    check_pixel 'HL GL Target' 00FF00
    touch "$scratch/both.captured"
    wait_for_frame closed
    check_pixel 'HL GL Source' FF00FF
    touch "$scratch/closed.captured"
    wait "$app"
    trap - EXIT
    exit
fi

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SDL_VIDEO_DRIVER=x11 LIBGL_ALWAYS_SOFTWARE=1
export __GLX_VENDOR_LIBRARY_NAME=${__GLX_VENDOR_LIBRARY_NAME:-mesa}
if [[ -z ${__EGL_VENDOR_LIBRARY_FILENAMES:-} && -r /usr/share/glvnd/egl_vendor.d/50_mesa.json ]]; then
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
fi

timeout 30 haxe -cp "$root/libs/sdl" -cp "$root/other/tests" -main SdlWindowContext -hl "$scratch/test.hl"
(cd "$root" && timeout 35 xvfb-run -a -s '-screen 0 768x512x24' bash "$script" --capture "$scratch")

if [[ $# -gt 0 ]]; then
    legacy=$(cd -- "$1" && pwd)
    (cd "$legacy" && LD_LIBRARY_PATH="$legacy:$LD_LIBRARY_PATH" \
        timeout 20 xvfb-run -a "$root/hl" "$scratch/test.hl" --legacy-library)
fi
