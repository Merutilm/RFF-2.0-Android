#!/bin/bash
#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: generates the APK assets (run before gradle).
#
# Generates app assets: shaders (fp64 + fp32), res/, asset_list.txt, launcher icons.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
A="$ROOT/android/app/src/main/assets"
rm -rf "$A"; mkdir -p "$A/res"
# fails the build if a shader does not compile (fp64); "skip fp32" lines are expected
"$ROOT/android/compile-shaders.sh" "$A/shaders"
# the ImGui font comes from the phone (system Korean font), so no font is bundled
cp "$ROOT/res/icon.png" "$A/res/"
(cd "$A" && find shaders res -type f | sort > asset_list.txt)
python3 - "$ROOT" <<'PY'
import sys, os
from PIL import Image
root=sys.argv[1]
im=Image.open(os.path.join(root,'res','icon.png')).convert('RGBA')
for d,s in {'mdpi':48,'hdpi':72,'xhdpi':96,'xxhdpi':144,'xxxhdpi':192}.items():
    p=os.path.join(root,'android/app/src/main/res','mipmap-'+d); os.makedirs(p,exist_ok=True)
    im.resize((s,s),Image.LANCZOS).save(os.path.join(p,'ic_launcher.png'))
PY
