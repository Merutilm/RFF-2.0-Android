//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: the GLFW subset used by RFF, implemented on NativeActivity +
//   android_native_app_glue (window lifecycle, touch -> mouse/pinch, soft keyboard, SAF export polling).
//
// GLFW-compatible shim for Android. See include/GLFW/glfw3.h.
#include <media/NdkImageReader.h>
#include <GLFW/glfw3.h>

#include <android/configuration.h>
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <jni.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <string>

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_android.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "RFF", __VA_ARGS__)

struct GLFWcursor {
    int shape;
};

// One GLFWwindow per glfwCreateWindow(). The first one is the on-screen window (g_win, backed by the activity's
// ANativeWindow); later ones are offscreen windows backed by an AImageReader (used by the video exporter).
struct GLFWwindow {
    ANativeWindow *native = nullptr; // nullptr while the app is in the background (no surface can be created)
    AImageReader *offscreen = nullptr; // secondary (offscreen) windows, e.g. the video renderer
    bool shouldClose = false;
    bool recreated = false;  // a new native window arrived after the first one (back from background)
    bool iconified = false;
    void *userPointer = nullptr;
    double cursorX = 0;
    double cursorY = 0;
    int lastW = 0;
    int lastH = 0;

    GLFWkeyfun key = nullptr;
    GLFWcursorenterfun cursorEnter = nullptr;
    GLFWcursorposfun cursorPos = nullptr;
    GLFWmousebuttonfun mouseButton = nullptr;
    GLFWscrollfun scroll = nullptr;
    GLFWwindowsizefun size = nullptr;
    GLFWwindowmaximizefun maximize = nullptr;
    GLFWwindowiconifyfun iconify = nullptr;
    GLFWdropfun drop = nullptr;
    GLFWwindowfocusfun focus = nullptr;
    GLFWAndroidPinchfun pinch = nullptr;
};

namespace {
    android_app *g_app = nullptr;
    GLFWwindow *g_win = nullptr;
    GLFWAndroidUiHitTest g_uiHitTest = nullptr;

    // Touch gesture state, decided when the first finger goes down:
    //   UI              : the finger started on an ImGui window -> only ImGui gets the touch (via its Android backend)
    //   ONE_FINGER      : one finger on the fractal -> emulated left mouse button + cursor (drag = pan, tap = click)
    //   PINCH           : a second finger joined -> the mouse button is released and pinch events are emitted
    //   IGNORE_UNTIL_UP : the pinch ended but one finger is still down -> ignored, otherwise the view would jump
    //                     from the pinch midpoint to that finger as a sudden drag
    enum class TouchState { NONE, ONE_FINGER, PINCH, UI, IGNORE_UNTIL_UP };
    // While the SAF file picker is open, IOUtilities pumps the looper from inside an ImGui callback (in the middle
    // of a frame). Destroying the swapchain there would pull it out from under the running frame, so window
    // init/term notifications are only recorded (g_pending*) and delivered at the next glfwPollEvents().
    bool g_defer = false;
    bool g_pendingTerm = false;
    bool g_pendingInit = false;
    TouchState g_touch = TouchState::NONE;
    bool g_hoverEntered = false;
    double g_pinchLastDist = 0;
    double g_pinchAccumLog = 0;
    bool g_wantTextInput = false;
    // The finger distance changes by a pixel or two per move event. Emitting each of those would restart the render
    // for a 0.1% zoom, so the change is accumulated as ln(scale) (ratios multiply -> logarithms add) and a pinch
    // event is emitted once |ln(scale)| >= 0.004, i.e. a 0.4% zoom step.
    constexpr double PINCH_EMIT_LOG_STEP = 0.004;

    // true when (x, y) lies on a visible ImGui window (menu button, Control panel, status bar). Uses the windows of
    // the last frame, which is what the user sees when touching.
    bool uiHitTest(float x, float y) {
        if (g_uiHitTest) return g_uiHitTest(x, y) != 0;
        if (!ImGui::GetCurrentContext()) return false;
        ImGuiContext &g = *ImGui::GetCurrentContext();
        for (ImGuiWindow *w: g.Windows) {
            if (!w->Active || w->Hidden) continue;
            if (w->Flags & ImGuiWindowFlags_NoInputs) continue;
            if (w->Rect().Contains(ImVec2(x, y))) return true;
        }
        return false;
    }

    void updateSize(bool force) {
        if (!g_win || !g_win->native) return;
        const int w = ANativeWindow_getWidth(g_win->native);
        const int h = ANativeWindow_getHeight(g_win->native);
        if (force || w != g_win->lastW || h != g_win->lastH) {
            g_win->lastW = w;
            g_win->lastH = h;
            if (g_win->size) g_win->size(g_win, w, h);
        }
    }

    // Activity lifecycle -> GLFW-style window events.
    //   INIT_WINDOW : a native window exists (start, or back from background) -> size + iconify(false)
    //   TERM_WINDOW : the native window is about to be destroyed -> iconify(true); vulkan-helper destroys the
    //                 swapchain and surface in that callback (it must happen before this function returns)
    //   DESTROY     : the activity is finishing -> glfwWindowShouldClose returns true
    void onAppCmd(android_app *app, int32_t cmd) {
        switch (cmd) {
            case APP_CMD_INIT_WINDOW:
                if (g_win) {
                    g_win->native = app->window;
                    if (g_win->lastW != 0) g_win->recreated = true; // not the very first window
                    g_win->iconified = false;
                    if (g_defer) {
                        g_pendingInit = true;
                    } else {
                        updateSize(true);
                        if (g_win->iconify) g_win->iconify(g_win, GLFW_FALSE);
                    }
                }
                break;
            case APP_CMD_TERM_WINDOW:
                if (g_win) {
                    g_win->iconified = true;
                    // Let the app destroy swapchain/surface before the native window goes away.
                    if (g_defer) {
                        g_pendingTerm = true;
                    } else if (g_win->iconify) {
                        g_win->iconify(g_win, GLFW_TRUE);
                    }
                    g_win->native = nullptr;
                }
                break;
            case APP_CMD_WINDOW_RESIZED:
            case APP_CMD_CONFIG_CHANGED:
            case APP_CMD_CONTENT_RECT_CHANGED:
                updateSize(false);
                break;
            case APP_CMD_GAINED_FOCUS:
                if (g_win && g_win->focus) g_win->focus(g_win, GLFW_TRUE);
                break;
            case APP_CMD_LOST_FOCUS:
                if (g_win && g_win->focus) g_win->focus(g_win, GLFW_FALSE);
                break;
            case APP_CMD_DESTROY:
                if (g_win) g_win->shouldClose = true;
                break;
            default:
                break;
        }
    }

    // Touch -> GLFW mouse / pinch events. See TouchState above. Pointer 0 is the first finger, pointer 1 the second.
    void handleMotion(AInputEvent *ev) {
        GLFWwindow *w = g_win;
        const int32_t actionRaw = AMotionEvent_getAction(ev);
        const int32_t action = actionRaw & AMOTION_EVENT_ACTION_MASK;
        const size_t count = AMotionEvent_getPointerCount(ev);
        const float x0 = AMotionEvent_getX(ev, 0);
        const float y0 = AMotionEvent_getY(ev, 0);

        switch (action) {
            case AMOTION_EVENT_ACTION_DOWN: {
                if (!g_hoverEntered) {
                    g_hoverEntered = true;
                    if (w->cursorEnter) w->cursorEnter(w, GLFW_TRUE);
                }
                if (uiHitTest(x0, y0)) {
                    g_touch = TouchState::UI;
                    break;
                }
                g_touch = TouchState::ONE_FINGER;
                w->cursorX = x0;
                w->cursorY = y0;
                if (w->cursorPos) w->cursorPos(w, x0, y0);
                if (w->mouseButton) w->mouseButton(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
                break;
            }
            case AMOTION_EVENT_ACTION_POINTER_DOWN: {
                if (g_touch == TouchState::ONE_FINGER && count >= 2) {
                    // cancel the one-finger drag, switch to pinch
                    if (w->mouseButton) w->mouseButton(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
                    g_touch = TouchState::PINCH;
                    const double dx = AMotionEvent_getX(ev, 1) - x0;
                    const double dy = AMotionEvent_getY(ev, 1) - y0;
                    g_pinchLastDist = std::max(1.0, std::hypot(dx, dy));
                    g_pinchAccumLog = 0;
                }
                break;
            }
            case AMOTION_EVENT_ACTION_MOVE: {
                if (g_touch == TouchState::ONE_FINGER) {
                    w->cursorX = x0;
                    w->cursorY = y0;
                    if (w->cursorPos) w->cursorPos(w, x0, y0);
                } else if (g_touch == TouchState::PINCH && count >= 2) {
                    const double x1 = AMotionEvent_getX(ev, 1);
                    const double y1 = AMotionEvent_getY(ev, 1);
                    const double dist = std::max(1.0, std::hypot(x1 - x0, y1 - y0));
                    // ln(d2/d0) = ln(d2/d1) + ln(d1/d0): summing the per-event log ratios gives the total ratio
                    g_pinchAccumLog += std::log(dist / g_pinchLastDist);
                    g_pinchLastDist = dist;
                    if (std::abs(g_pinchAccumLog) >= PINCH_EMIT_LOG_STEP && w->pinch) {
                        const float scale = static_cast<float>(std::exp(g_pinchAccumLog));
                        g_pinchAccumLog = 0;
                        const double cx = (x0 + x1) * 0.5;
                        const double cy = (y0 + y1) * 0.5;
                        w->cursorX = cx;
                        w->cursorY = cy;
                        w->pinch(w, scale, cx, cy);
                    }
                }
                break;
            }
            case AMOTION_EVENT_ACTION_POINTER_UP: {
                if (g_touch == TouchState::PINCH && count <= 2) {
                    g_touch = TouchState::IGNORE_UNTIL_UP; // avoid a jump when one finger remains
                }
                break;
            }
            case AMOTION_EVENT_ACTION_UP:
            case AMOTION_EVENT_ACTION_CANCEL: {
                if (g_touch == TouchState::ONE_FINGER) {
                    w->cursorX = x0;
                    w->cursorY = y0;
                    if (w->cursorPos) w->cursorPos(w, x0, y0);
                    if (w->mouseButton) w->mouseButton(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
                }
                g_touch = TouchState::NONE;
                break;
            }
            default:
                break;
        }
    }

    // Every input event goes to ImGui's Android backend first (it tracks touches/keys for the UI); motion events are
    // then also routed by handleMotion(). Returning 1 = consumed.
    int32_t onInputEvent(android_app *, AInputEvent *ev) {
        if (ImGui::GetCurrentContext()) ImGui_ImplAndroid_HandleInputEvent(ev);
        if (!g_win) return 0;
        const int32_t type = AInputEvent_getType(ev);
        if (type == AINPUT_EVENT_TYPE_MOTION) {
            handleMotion(ev);
            return 1;
        }
        return 0; // key events: ImGui handled them; let the system handle back/volume etc.
    }

    // ---- JNI: unicode char polling + soft keyboard ----
    // NativeActivity does not deliver text input to native code. RffActivity.dispatchKeyEvent collects the
    // characters typed on the soft keyboard into a queue, and they are polled here once per frame.
    jmethodID g_pollUnicode = nullptr;

    // JNI needs a JNIEnv of the current thread: attach the native thread to the JVM if necessary (*attached = true
    // means the caller has to detach again).
    JNIEnv *attachEnv(bool *attached) {
        JNIEnv *env = nullptr;
        *attached = false;
        if (!g_app) return nullptr;
        JavaVM *vm = g_app->activity->vm;
        if (vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) {
            if (vm->AttachCurrentThread(&env, nullptr) == JNI_OK) *attached = true;
        }
        return env;
    }

    void pollUnicodeChars() {
        if (!g_app || !ImGui::GetCurrentContext()) return;
        bool attached;
        JNIEnv *env = attachEnv(&attached);
        if (!env) return;
        jobject act = g_app->activity->clazz;
        if (!g_pollUnicode) {
            jclass cls = env->GetObjectClass(act);
            g_pollUnicode = env->GetMethodID(cls, "pollUnicodeChar", "()I");
            env->DeleteLocalRef(cls);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                g_pollUnicode = nullptr;
            }
        }
        if (g_pollUnicode) {
            ImGuiIO &io = ImGui::GetIO();
            for (int guard = 0; guard < 64; ++guard) {
                const jint c = env->CallIntMethod(act, g_pollUnicode);
                if (c == 0) break;
                if (c >= 32 || c == '\t') io.AddInputCharacter(static_cast<unsigned int>(c));
            }
        }
        if (attached) g_app->activity->vm->DetachCurrentThread();
    }

    jmethodID g_commitExports = nullptr;
    int64_t g_lastCommitMs = 0;

    // Copies finished save files to their SAF destinations (about once per second).
    void commitExports() {
        if (!g_app) return;
        using namespace std::chrono;
        const int64_t now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        if (now - g_lastCommitMs < 1000) return;
        g_lastCommitMs = now;
        bool attached;
        JNIEnv *env = attachEnv(&attached);
        if (!env) return;
        jobject act = g_app->activity->clazz;
        if (!g_commitExports) {
            jclass cls = env->GetObjectClass(act);
            g_commitExports = env->GetMethodID(cls, "commitExports", "()V");
            env->DeleteLocalRef(cls);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                g_commitExports = nullptr;
            }
        }
        if (g_commitExports) {
            env->CallVoidMethod(act, g_commitExports);
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (attached) g_app->activity->vm->DetachCurrentThread();
    }

    // Shows the soft keyboard while an ImGui text field is active and hides it afterwards.
    void updateSoftKeyboard() {
        if (!g_app || !ImGui::GetCurrentContext()) return;
        const bool want = ImGui::GetIO().WantTextInput;
        if (want != g_wantTextInput) {
            g_wantTextInput = want;
            glfwAndroidShowSoftInput(want ? 1 : 0);
        }
    }
} // namespace

extern "C" {

void glfwAndroidSetApp(android_app *app) {
    g_app = app;
    app->onAppCmd = onAppCmd;
    app->onInputEvent = onInputEvent;
}

android_app *glfwAndroidGetApp(void) { return g_app; }

// Blocks until the activity has a native window: vulkan-helper creates the surface right after glfwCreateWindow.
int glfwInit(void) {
    // Wait for the first window (APP_CMD_INIT_WINDOW) to arrive.
    // The window object is not created yet, so handle the command through app->window directly.
    while (g_app && g_app->window == nullptr && !g_app->destroyRequested) {
        int events;
        android_poll_source *source;
        if (ALooper_pollOnce(-1, nullptr, &events, reinterpret_cast<void **>(&source)) >= 0 && source) {
            source->process(g_app, source);
        }
    }
    return g_app && g_app->window ? GLFW_TRUE : GLFW_FALSE;
}

void glfwTerminate(void) {}
void glfwWindowHint(int, int) {}
int glfwVulkanSupported(void) { return GLFW_TRUE; }

const char **glfwGetRequiredInstanceExtensions(uint32_t *count) {
    static const char *exts[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
    *count = 2;
    return exts;
}

static void onOffscreenImage(void *, AImageReader *reader) {
    // nobody looks at offscreen frames: release them right away so the swapchain never starves
    AImage *image = nullptr;
    while (AImageReader_acquireNextImage(reader, &image) == AMEDIA_OK && image) {
        AImage_delete(image);
        image = nullptr;
    }
}

// width/height are ignored for the on-screen window: its size is the activity's window size.
GLFWwindow *glfwCreateWindow(int width, int height, const char *, void *, GLFWwindow *) {
    if (g_win != nullptr) {
        // Android has a single on-screen window. Further windows are offscreen surfaces (AImageReader)
        // that Vulkan can render and present to; the app reads results back itself.
        auto *w = new GLFWwindow();
        width = std::max(1, width);
        height = std::max(1, height);
        if (AImageReader_newWithUsage(width, height, AIMAGE_FORMAT_RGBA_8888,
                                      AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
                                      4, &w->offscreen) != AMEDIA_OK) {
            __android_log_print(ANDROID_LOG_ERROR, "RFF", "offscreen window: AImageReader failed");
            delete w;
            return nullptr;
        }
        AImageReader_ImageListener listener{nullptr, onOffscreenImage};
        AImageReader_setImageListener(w->offscreen, &listener);
        AImageReader_getWindow(w->offscreen, &w->native);
        w->lastW = width;
        w->lastH = height;
        return w;
    }
    g_win = new GLFWwindow();
    g_win->native = g_app->window;
    g_win->lastW = ANativeWindow_getWidth(g_win->native);
    g_win->lastH = ANativeWindow_getHeight(g_win->native);
    return g_win;
}

void glfwDestroyWindow(GLFWwindow *window) {
    if (g_win == window) g_win = nullptr;
    if (window && window->offscreen) {
        AImageReader_delete(window->offscreen); // also releases its ANativeWindow
        window->native = nullptr;
    }
    delete window;
}

// Offscreen windows are closed by their owner only, not when the activity is being destroyed.
int glfwWindowShouldClose(GLFWwindow *w) {
    if (w->offscreen) return w->shouldClose ? 1 : 0;
    return (w->shouldClose || (g_app && g_app->destroyRequested)) ? 1 : 0;
}

static void flushDeferredWindowEvents() {
    if (!g_win) return;
    if (g_pendingTerm) {
        g_pendingTerm = false;
        if (g_win->iconify) g_win->iconify(g_win, GLFW_TRUE);
    }
    if (g_pendingInit) {
        g_pendingInit = false;
        updateSize(true);
        if (g_win->iconify) g_win->iconify(g_win, GLFW_FALSE);
    }
}

// Pumps the looper while lifecycle notifications are deferred (see g_defer). Used while waiting for the SAF picker.
int glfwAndroidPumpDeferred(int timeoutMs) {
    g_defer = true;
    const int r = glfwAndroidPump(timeoutMs);
    g_defer = false;
    return r;
}

void glfwPollEvents(void) {
    flushDeferredWindowEvents();
    glfwAndroidPump(0);
    pollUnicodeChars();
    updateSoftKeyboard();
    commitExports();
}

// Processes pending looper events (lifecycle commands, input). Waits up to timeoutMs for the first one, then drains
// the rest without waiting. Returns 0 once the activity is being destroyed.
int glfwAndroidPump(int timeoutMs) {
    if (!g_app) return 0;
    int events;
    android_poll_source *source;
    while (ALooper_pollOnce(timeoutMs, nullptr, &events, reinterpret_cast<void **>(&source)) >= 0) {
        if (source) source->process(g_app, source);
        timeoutMs = 0;
        if (g_app->destroyRequested) return 0;
    }
    return g_app->destroyRequested ? 0 : 1;
}

void glfwGetWindowSize(GLFWwindow *w, int *width, int *height) {
    if (w->native) {
        *width = ANativeWindow_getWidth(w->native);
        *height = ANativeWindow_getHeight(w->native);
    } else {
        *width = w->lastW;
        *height = w->lastH;
    }
}

void glfwSetWindowSize(GLFWwindow *, int, int) {}
void glfwSetWindowSizeLimits(GLFWwindow *, int, int, int, int) {}

int glfwGetWindowAttrib(GLFWwindow *w, int attrib) {
    if (attrib == GLFW_ICONIFIED) return w->iconified ? 1 : 0;
    if (attrib == GLFW_VISIBLE) return w->native ? 1 : 0;
    return 0;
}

void glfwSetWindowAttrib(GLFWwindow *, int, int) {}
void glfwSetWindowIcon(GLFWwindow *, int, const GLFWimage *) {}
void glfwSetWindowUserPointer(GLFWwindow *w, void *p) { w->userPointer = p; }
void *glfwGetWindowUserPointer(GLFWwindow *w) { return w->userPointer; }

VkResult glfwCreateWindowSurface(VkInstance instance, GLFWwindow *window, const VkAllocationCallbacks *allocator,
                                 VkSurfaceKHR *surface) {
    if (!window->native) return VK_ERROR_INITIALIZATION_FAILED;
    VkAndroidSurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    info.window = window->native;
    return vkCreateAndroidSurfaceKHR(instance, &info, allocator, surface);
}

void glfwGetCursorPos(GLFWwindow *w, double *x, double *y) {
    if (x) *x = w->cursorX;
    if (y) *y = w->cursorY;
}
void glfwSetCursorPos(GLFWwindow *w, double x, double y) {
    w->cursorX = x;
    w->cursorY = y;
}
GLFWcursor *glfwCreateStandardCursor(int shape) { return new GLFWcursor{shape}; }
void glfwDestroyCursor(GLFWcursor *c) { delete c; }
void glfwSetCursor(GLFWwindow *, GLFWcursor *) {}

#define RFF_SETTER(Name, Type, Field)            \
    Type Name(GLFWwindow *w, Type f) {           \
        Type old = w->Field;                     \
        w->Field = f;                            \
        return old;                              \
    }
RFF_SETTER(glfwSetKeyCallback, GLFWkeyfun, key)
RFF_SETTER(glfwSetCursorEnterCallback, GLFWcursorenterfun, cursorEnter)
RFF_SETTER(glfwSetCursorPosCallback, GLFWcursorposfun, cursorPos)
RFF_SETTER(glfwSetMouseButtonCallback, GLFWmousebuttonfun, mouseButton)
RFF_SETTER(glfwSetScrollCallback, GLFWscrollfun, scroll)
RFF_SETTER(glfwSetWindowSizeCallback, GLFWwindowsizefun, size)
RFF_SETTER(glfwSetWindowMaximizeCallback, GLFWwindowmaximizefun, maximize)
RFF_SETTER(glfwSetWindowIconifyCallback, GLFWwindowiconifyfun, iconify)
RFF_SETTER(glfwSetDropCallback, GLFWdropfun, drop)
RFF_SETTER(glfwSetWindowFocusCallback, GLFWwindowfocusfun, focus)

void glfwAndroidSetPinchCallback(GLFWwindow *w, GLFWAndroidPinchfun f) { w->pinch = f; }

int glfwAndroidConsumeSurfaceRecreated(GLFWwindow *w) {
    const bool r = w->recreated;
    w->recreated = false;
    return r ? 1 : 0;
}

int glfwAndroidHasNativeWindow(GLFWwindow *w) { return w->native ? 1 : 0; }

// Space taken by system bars / the camera cutout on each side: the difference between the window and the content
// rectangle reported by the activity. The UI keeps its buttons inside the content rectangle.
void glfwAndroidGetInsets(GLFWwindow *w, int *top, int *bottom, int *left, int *right) {
    int t = 0, b = 0, l = 0, r = 0;
    if (g_app && w->native) {
        const ARect &rc = g_app->contentRect;
        const int W = ANativeWindow_getWidth(w->native);
        const int H = ANativeWindow_getHeight(w->native);
        if (rc.right > rc.left && rc.bottom > rc.top) {
            l = std::max(0, rc.left);
            t = std::max(0, rc.top);
            r = std::max(0, W - rc.right);
            b = std::max(0, H - rc.bottom);
        }
    }
    if (top) *top = t;
    if (bottom) *bottom = b;
    if (left) *left = l;
    if (right) *right = r;
}

// Display density relative to 160 dpi (Android's "mdpi" baseline): 2.0 on a 320 dpi screen. UI sizes are
// multiplied by it so that buttons have the same physical size everywhere.
float glfwAndroidGetDensityScale(void) {
    if (!g_app || !g_app->config) return 2.0f;
    const int d = AConfiguration_getDensity(g_app->config);
    if (d <= 0) return 2.0f;
    return static_cast<float>(d) / 160.0f;
}

void glfwAndroidShowSoftInput(int show) {
    if (!g_app) return;
    if (show) ANativeActivity_showSoftInput(g_app->activity, ANATIVEACTIVITY_SHOW_SOFT_INPUT_FORCED);
    else ANativeActivity_hideSoftInput(g_app->activity, 0);
}

void glfwAndroidSetUiHitTest(GLFWAndroidUiHitTest f) { g_uiHitTest = f; }

} // extern "C"
