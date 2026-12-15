#!/bin/bash
#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: compiles every shader twice (fp64 and RFF_FP32) and clamps fragment outputs.
#
# Compiles every shader twice: default (fp64) -> $OUT/out, and RFF_FP32 -> $OUT/out_fp32.
# Shaders that need Float64/Int64 by nature (compute iterate etc.) are skipped for the fp32 variant.
set -u
# glslc ships with the NDK. Order: $GLSLC, the NDK's shader-tools, glslc on PATH.
if [[ -z "${GLSLC:-}" ]]; then
  for sdk in "${ANDROID_NDK_HOME:-}" "${ANDROID_HOME:-}/ndk/27.2.12479018" "${ANDROID_SDK_ROOT:-}/ndk/27.2.12479018"; do
    for g in "$sdk"/shader-tools/*/glslc; do [[ -x "$g" ]] && GLSLC="$g" && break 2; done
  done
fi
GLSLC=${GLSLC:-glslc}
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT=${1:-$ROOT/android/app/src/main/assets/shaders}
mkdir -p "$OUT/out" "$OUT/out_fp32"
fail=0
# Fragment outputs are clamped to [0,1] (NaN -> 0) like a UNORM attachment would store them.
# How: the shader's `out vec4 color` becomes a plain global, its main() is renamed rff_main(), and a new main() calls
# it and writes the clamped value to the real output. The shader sources stay untouched (a temp copy is compiled).
# Needed because GPUs without linear filtering of R16G16B16A16_UNORM (Mali) get an SFLOAT render target,
# which would otherwise keep >1 / NaN values between passes (over-exposed image).
TMP=$(mktemp -d)
for f in "$ROOT"/shaders/src/*; do
  n=$(basename "$f")
  if [[ "$n" == *.frag ]]; then
    python3 - "$f" "$TMP/$n" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
pat = re.compile(r'layout\s*\(\s*location\s*=\s*0\s*\)\s*out\s+vec4\s+color\s*;')
if pat.search(s) and 'void main()' in s:
    s = pat.sub('layout (location = 0) out vec4 rff_out_color;\nvec4 color;', s, 1)
    s = s.replace('void main()', 'void rff_main()', 1)
    s += '\nvoid main() { rff_main(); vec4 c = mix(color, vec4(0.0), isnan(color)); rff_out_color = clamp(c, 0.0, 1.0); }\n'
open(sys.argv[2], 'w').write(s)
PY
    f="$TMP/$n"
  fi
  $GLSLC -O --target-env=vulkan1.0 -I "$ROOT/shaders/include" "$f" -o "$OUT/out/$n.spv" || { echo "FAIL fp64 $n"; fail=1; }
  if $GLSLC -O --target-env=vulkan1.0 -DRFF_FP32=1 -I "$ROOT/shaders/include" "$f" -o "$OUT/out_fp32/$n.spv" 2>/dev/null; then
    :
  else
    echo "skip fp32 $n"; rm -f "$OUT/out_fp32/$n.spv"
  fi
done
rm -rf "$TMP"
exit $fail
