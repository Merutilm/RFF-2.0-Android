# RFF 2.0 for Android

An Android port of **[RFF 2.0](https://github.com/Merutilm/RFF-2.0)** (*Ridiculously Fast Fractal*), the Vulkan
Mandelbrot deep-zoom renderer by **Merutilm**. The renderer, its algorithms and its file formats are the
original's. This fork adds what a phone needs: touch controls, a mobile UI, the Android platform layer, and
fallbacks for mobile GPUs.

> This is an independent fork. It tracks the original project and pulls in its updates (see
> [Keeping up with RFF 2.0](#keeping-up-with-rff-20)). It is not a replacement for the desktop version.

---

## Authors

| | |
|---|---|
| **Merutilm** | Author of RFF / RFF 2.0: the renderer, its algorithms (FPG, MPA, SRPC, HNRE) and everything not listed below. For this fork: the requirements, the design decisions, and all on-device testing and bug reports. |
| **Claude Opus 5.5** (Anthropic AI model, `claude-opus-5-5`) | Wrote the Android port in December 2026, working with Merutilm: the platform layer, the mobile UI, the GPU fallbacks, the bug fixes, the build system and this README. |

Every file the port added or changed carries a header such as

```
// Created by Merutilm on 2025-08-08.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: ...
```

and every changed section has a comment that explains what changed and why. Run `git diff` against the original
repository to see the exact changes.

---

## Requirements

- Android 10 (API 29) or newer, **arm64-v8a**
- A GPU with **Vulkan 1.0**
- Tested on: Samsung Galaxy S21 (Exynos 2100, Mali-G78 MP14, Android 15)

GPUs without `shaderFloat64` (most phone GPUs, including Mali) are fully supported: the app switches to float32
shader variants by itself. See [GPU differences](#gpu-differences).

## Controls

| Desktop RFF 2.0 | Android |
|---|---|
| Mouse wheel zoom | **Two-finger pinch** (zooms around the midpoint of the fingers) |
| Mouse drag | One-finger drag |
| Click | Tap |
| Control window (ImGui) | **⋮ button (top right)** opens a translucent black settings panel |
| Status window | **Status bar at the bottom**, toggle with *Show Status* in the settings panel |
| File dialogs | Android system file picker (Storage Access Framework) |

---

## What changed compared to RFF 2.0

### Platform layer (new)
- **`android/src/glfw_android.cpp`, `android/include/GLFW/glfw3.h`**: a small GLFW-compatible layer on top of
  `NativeActivity` / `android_native_app_glue`. RFF and vulkan-helper are written against GLFW. Keeping that API
  means the desktop code runs nearly unchanged. It handles:
  - the window lifecycle (background/foreground)
  - touch → mouse and pinch events
  - routing touches either to the UI or to the fractal
  - display density and system-bar insets
  - the soft keyboard
  - offscreen windows for video export (`AImageReader`)
- **`RffActivity.java`**: the system file picker, text typed on the soft keyboard, immersive full screen, and log
  dumps (`Android/data/com.merutilm.rff/files/prev_run_log.txt`) for bug reports.
- **`Main.cpp` → `android_main`**:
  - Extracts the shaders and resources from the APK to the app's data directory.
  - Sets a virtual executable path (`<filesDir>/bin/RFF`) so RFF's relative paths keep working.
- **Background/foreground**: the swapchain and surface are released when the window disappears and rebuilt when it
  returns. If no image can be acquired, the frame is skipped instead of throwing.
- **File open/save** go through temp files. Saved files are copied to the chosen document once they are
  complete.

### Mobile UI
- Pinch zoom, the ⋮ menu button, the translucent settings panel and the bottom status bar (see above).
- All sizes scale with display density, so touch targets have the same physical size on every phone.
- ImGui uses **the phone's own Korean system font**, found through `/system/etc/fonts.xml`. Every candidate font
  is checked with stb_truetype first, because some system fonts load but render no glyphs. No font is bundled.
- **Default clarity is 0.5** (half-resolution iteration buffer) for smooth exploration on phones.

### GPU differences
- **Float32 shader variants**: every shader is compiled twice.
  - `shaders/out` is the original, using `double`.
  - `shaders/out_fp32` is compiled with `-DRFF_FP32`.
  - `shaders/include/real.glsl` defines `real` (double or float) and `dstore`. Buffers keep the CPU's 64-bit
    doubles, and in fp32 mode they are read as raw bits.
- **Exact palette colors without float64**: a float can't hold the fraction of large iteration counts, which
  breaks the palette into noise. The palette position is therefore computed in double-float arithmetic straight
  from the raw 64-bit value (`shaders/include/df.glsl`, `palette_get_color_raw`). In a CPU emulation, the error
  stayed at 0 up to 8.8e7 iterations and was about 2e-6 of a palette cycle at 1.2e9.
- **Compute-shader iteration** needs Float64 + Int64. It is turned off (CPU iteration) on GPUs without them.
- **Render target format**: Mali can't linear-filter `R16G16B16A16_UNORM`, so the app falls back to
  `R16G16B16A16_SFLOAT`. Every fragment output is clamped to [0, 1] at build time (`android/compile-shaders.sh`)
  to keep the UNORM behaviour.
- The swapchain present mode, transform and composite alpha are picked from what the surface supports (MAILBOX is
  optional, IDENTITY transform, OPAQUE or INHERIT).

### Video export
- H.264 / MP4 through the NDK `MediaCodec` + `MediaMuxer` (`android/src/AndroidVideoEncoder.cpp`) instead of
  OpenCV/FFmpeg. Frames are rendered offscreen.
- The zoom caption is drawn with a built-in 5×7 bitmap font.
- Keyframes go to an app-private folder (`<filesDir>/keyframes`).

### Bug fixes
- **Deadlock while zooming** (`ParallelRenderState::createThread`):
  - A new render thread waited for a mutex that the main thread held while joining that same thread.
  - Pinch zoom triggers this many times per second.
  - The thread now waits for a one-shot signal instead. Upstream applied the same fix in `c363e42`.
- **Use after unmap in video export**: the read-back buffer was unmapped before the frame was read. Also fixed
  upstream in `c363e42`.
- **"Cannot save file"**: the parent directory of an export is now created when missing.
- **Shared images sized from the requested window** instead of the real swapchain: a GPU fault (device lost) when
  the two differ, which is always the case on Android.

### Build and portability
- **`MiniCV`** replaces OpenCV. It covers the small subset RFF uses: `cv::Mat`, PNG read/write and channel swap.
- **`X86Compat.hpp`** provides arm64 versions of the x86 intrinsics.
- vulkan-helper is **vendored** as a plain folder (`extern/vulkan-helper`), because the port changes it too.
- `windows_dependency/` (Windows DLLs stored with Git LFS) is **filtered out of the whole history**. Android
  does not use it, and GitHub refuses pushes that reference LFS objects the repository does not hold. As a
  result, commit hashes differ from the original repository (the original `e70831e` is `c8ec559` here), while
  messages, authors and dates are unchanged. Later upstream changes are ported by hand (see below), so the LFS
  history never comes back.

### Not changed
The fractal math, references, approximation tables, compression, settings and `.rfs` / `.rfm` file formats are the
original's. Files are compatible with desktop RFF 2.0.

## Known limitations
- The **desktop build of this fork is not maintained**: MiniCV has no `cv::VideoWriter`. Use the original
  repository for desktop.
- Without float64, values other than the palette position (stripes, 3D surface) use float precision. The 3D
  fractal pass and the GPU iterator are not available there.
- Video export is implemented but has not been tested on a device yet.

---

## Building

Needs: Android SDK (platform 34), NDK **27.2.12479018**, CMake 3.30.5, JDK 17, Gradle 8.x, Python 3 with Pillow.

```bash
git clone --recursive https://github.com/Merutilm/RFF-2.0-Android
cd RFF-2.0-Android/android
export ANDROID_HOME=~/Android/Sdk
./build-deps.sh            # GMP 6.3.0 for arm64 + GLM -> android/deps
./prepare-assets.sh        # shaders (fp64 + fp32), icon, asset list
gradle assembleRelease     # -> app/build/outputs/apk/release/app-release.apk
```

Run `prepare-assets.sh` again after changing anything under `shaders/` or `res/`.

## Keeping up with RFF 2.0

Upstream updates are **not merged**. Each change in the original is reviewed and ported by hand, so that it is
checked against the Android and fp32 modifications (a plain merge could silently undo one of them, e.g. new
`double` code in a shader would break the fp32 build).

```bash
android/upstream-changes.sh   # new upstream commits + changed files since the last sync, full diff to a file
```

- `android/UPSTREAM_SYNC` holds the upstream commit (original hash) this fork is synced to. After porting a set
  of changes, update it to the new upstream commit in the same commit as the port, and mention the upstream
  commits in the message.
- **Shaders**: new `double` code becomes `real` / `dstore`. The output of `prepare-assets.sh` lists every shader
  skipped for fp32, so anything new in that list needs a look.
- **vulkan-helper**: the original keeps it as a submodule. When upstream moves the submodule, port the
  vulkan-helper changes into `extern/vulkan-helper`.
- **windows_dependency/** changes are ignored.
- **Line endings**: the original stores files with mixed CRLF/LF. Ported files keep their own line ending.

---

## Google Play

### Store listing (draft)

**App name:** RFF 2.0: Fractal Deep Zoom

**Short description** (80 characters max)
- EN: Explore the Mandelbrot set to extreme depths, rendered on your phone's GPU.
- KO: 휴대폰 GPU로 만델브로트 집합을 끝없이 깊이 확대해 보세요.

**Full description (EN)**

> RFF 2.0 is a Mandelbrot set explorer built for extreme depth. It uses perturbation theory and its own
> acceleration algorithms (MPA, SRPC, HNRE), which keep zooms far beyond 10^300 practical, even on a phone.
>
> • Pinch to zoom anywhere, drag to look around
> • Hundreds of millions of iterations, with smooth and exact coloring
> • Palettes, stripes, surface lighting, bloom and more post effects
> • Save and load locations and render settings (compatible with RFF 2.0 for desktop)
> • Export zoom videos (H.264 MP4)
>
> Rendering uses Vulkan. GPUs without double precision are supported. The app has no ads and no tracking,
> and it does not collect any data.
>
> RFF 2.0 for Android is free software (GPL-3.0). The original RFF 2.0 is by Merutilm. The Android port
> was written by Claude Opus 5.5 with Merutilm. Source code: https://github.com/Merutilm/RFF-2.0-Android

**전체 설명 (KO)**

> RFF 2.0은 극한의 깊이까지 들어가는 만델브로트 집합 탐색기입니다. 섭동 이론과 자체 가속 알고리즘(MPA, SRPC, HNRE)을
> 사용해 10^300을 훨씬 넘는 배율도 휴대폰에서 현실적인 시간 안에 렌더링합니다.
>
> • 두 손가락으로 원하는 곳을 확대하고, 한 손가락으로 둘러보기
> • 수억 회의 반복 계산과 부드럽고 정확한 색 표현
> • 팔레트, 스트라이프, 표면 조명, 블룸 등 다양한 후처리 효과
> • 위치와 렌더링 설정 저장·불러오기 (데스크톱 RFF 2.0과 호환)
> • 확대 영상 내보내기 (H.264 MP4)
>
> 렌더링에는 Vulkan을 사용하며, 배정밀도를 지원하지 않는 GPU에서도 동작합니다. 광고와 추적이 없고, 어떤 데이터도
> 수집하지 않습니다.
>
> RFF 2.0 for Android는 자유 소프트웨어(GPL-3.0)입니다. 원작 RFF 2.0의 제작자는 Merutilm이며, 안드로이드 포팅은
> Claude Opus 5.5가 Merutilm과 함께 작성했습니다. 소스 코드: https://github.com/Merutilm/RFF-2.0-Android

**Category:** Education (or Art & Design) · **Tags:** fractal, mandelbrot, math, zoom

### Data safety
- **No data collected, no data shared.** No network access (the manifest has no INTERNET permission), no
  analytics, no ads.
- Files are only read or written where the user picks them in the system file picker.
- Log files stay in the app's own storage and are never sent anywhere.
- Play still requires a privacy policy URL. A short page that states the above is enough.

### Before the first upload (checklist)
- [ ] **Target API level**: since 31 Aug 2026, Google Play requires new apps and updates to target **Android 16
      (API 36)**. The project currently targets 34. Raise `targetSdk`/`compileSdk` in `android/app/build.gradle`
      and test, especially edge-to-edge insets and large-screen/resizing behaviour.
- [ ] **Android App Bundle**: Play takes `.aab`, not `.apk` → `gradle bundleRelease`.
- [ ] **Upload key**: `release` is signed with the debug key right now. Create an upload keystore, add a
      `signingConfigs.release`, and use Play App Signing.
- [ ] Remove or keep the startup log dump (`RffActivity.dumpLog`). It writes only to app-private storage.
- [ ] `versionCode` must increase with every upload.
- [ ] Store graphics: 512×512 icon (from `res/icon.png`), 1024×500 feature graphic, phone screenshots.
- [ ] GPL-3.0: keep the source link in the listing and the app, and ship the license texts (GMP is LGPL-3.0).

---

## License

GPL-3.0, the same as RFF 2.0 (see `LICENSE`). Third-party components keep their own licenses:

| Component | License |
|---|---|
| GMP | LGPL-3.0 / GPL-2.0 |
| Dear ImGui | MIT |
| stb | MIT / public domain |
| GLM | MIT |
| Vulkan headers | Apache-2.0 / MIT |

See `THIRD-PARTY-LICENSE` and `NOTICE`.
