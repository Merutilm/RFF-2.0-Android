//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port. Replaces the real GLFW header: RFF and vulkan-helper are written against
//   GLFW, and keeping that API lets the desktop code run unchanged on Android.
//
// Minimal GLFW-compatible shim for Android (NativeActivity + android_native_app_glue).
// Implements only the subset of GLFW used by RFF / vulkan-helper, plus touch extensions.
#pragma once

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <vulkan/vulkan.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GLFW_TRUE 1
#define GLFW_FALSE 0
#define GLFW_DONT_CARE (-1)
#define GLFW_PRESS 1
#define GLFW_RELEASE 0
#define GLFW_MOUSE_BUTTON_LEFT 0
#define GLFW_MOUSE_BUTTON_RIGHT 1
#define GLFW_ICONIFIED 0x00020002
#define GLFW_RESIZABLE 0x00020003
#define GLFW_VISIBLE 0x00020004
#define GLFW_CLIENT_API 0x00022001
#define GLFW_NO_API 0
#define GLFW_ARROW_CURSOR 0x00036001
#define GLFW_CROSSHAIR_CURSOR 0x00036003
#define GLFW_HAND_CURSOR 0x00036004

typedef struct GLFWwindow GLFWwindow;
typedef struct GLFWcursor GLFWcursor;
typedef struct GLFWimage {
    int width;
    int height;
    unsigned char *pixels;
} GLFWimage;

typedef void (*GLFWkeyfun)(GLFWwindow *, int, int, int, int);
typedef void (*GLFWcursorenterfun)(GLFWwindow *, int);
typedef void (*GLFWcursorposfun)(GLFWwindow *, double, double);
typedef void (*GLFWmousebuttonfun)(GLFWwindow *, int, int, int);
typedef void (*GLFWscrollfun)(GLFWwindow *, double, double);
typedef void (*GLFWwindowsizefun)(GLFWwindow *, int, int);
typedef void (*GLFWwindowmaximizefun)(GLFWwindow *, int);
typedef void (*GLFWwindowiconifyfun)(GLFWwindow *, int);
typedef void (*GLFWdropfun)(GLFWwindow *, int, const char **);
typedef void (*GLFWwindowfocusfun)(GLFWwindow *, int);

int glfwInit(void);
void glfwTerminate(void);
void glfwWindowHint(int hint, int value);
int glfwVulkanSupported(void);
const char **glfwGetRequiredInstanceExtensions(uint32_t *count);

GLFWwindow *glfwCreateWindow(int width, int height, const char *title, void *monitor, GLFWwindow *share);
void glfwDestroyWindow(GLFWwindow *window);
int glfwWindowShouldClose(GLFWwindow *window);
void glfwPollEvents(void);
void glfwGetWindowSize(GLFWwindow *window, int *width, int *height);
void glfwSetWindowSize(GLFWwindow *window, int width, int height);
void glfwSetWindowSizeLimits(GLFWwindow *window, int minw, int minh, int maxw, int maxh);
int glfwGetWindowAttrib(GLFWwindow *window, int attrib);
void glfwSetWindowAttrib(GLFWwindow *window, int attrib, int value);
void glfwSetWindowIcon(GLFWwindow *window, int count, const GLFWimage *images);
void glfwSetWindowUserPointer(GLFWwindow *window, void *pointer);
void *glfwGetWindowUserPointer(GLFWwindow *window);
VkResult glfwCreateWindowSurface(VkInstance instance, GLFWwindow *window, const VkAllocationCallbacks *allocator,
                                 VkSurfaceKHR *surface);

void glfwGetCursorPos(GLFWwindow *window, double *x, double *y);
void glfwSetCursorPos(GLFWwindow *window, double x, double y);
GLFWcursor *glfwCreateStandardCursor(int shape);
void glfwDestroyCursor(GLFWcursor *cursor);
void glfwSetCursor(GLFWwindow *window, GLFWcursor *cursor);

GLFWkeyfun glfwSetKeyCallback(GLFWwindow *w, GLFWkeyfun f);
GLFWcursorenterfun glfwSetCursorEnterCallback(GLFWwindow *w, GLFWcursorenterfun f);
GLFWcursorposfun glfwSetCursorPosCallback(GLFWwindow *w, GLFWcursorposfun f);
GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow *w, GLFWmousebuttonfun f);
GLFWscrollfun glfwSetScrollCallback(GLFWwindow *w, GLFWscrollfun f);
GLFWwindowsizefun glfwSetWindowSizeCallback(GLFWwindow *w, GLFWwindowsizefun f);
GLFWwindowmaximizefun glfwSetWindowMaximizeCallback(GLFWwindow *w, GLFWwindowmaximizefun f);
GLFWwindowiconifyfun glfwSetWindowIconifyCallback(GLFWwindow *w, GLFWwindowiconifyfun f);
GLFWdropfun glfwSetDropCallback(GLFWwindow *w, GLFWdropfun f);
GLFWwindowfocusfun glfwSetWindowFocusCallback(GLFWwindow *w, GLFWwindowfocusfun f);

// ---- Android extensions ----
typedef void (*GLFWAndroidPinchfun)(GLFWwindow *, float scale, double centerX, double centerY);
void glfwAndroidSetPinchCallback(GLFWwindow *w, GLFWAndroidPinchfun f);
// Returns non-zero (once) if the native window was destroyed and re-created since the last call.
int glfwAndroidConsumeSurfaceRecreated(GLFWwindow *w);
// Non-zero while a native window is available (app in foreground).
int glfwAndroidHasNativeWindow(GLFWwindow *w);
// Safe-area insets in pixels (top, bottom, left, right).
void glfwAndroidGetInsets(GLFWwindow *w, int *top, int *bottom, int *left, int *right);
// Display density scale (dpi / 160).
float glfwAndroidGetDensityScale(void);
// Pump events while blocking (e.g. waiting for a file picker). Returns 0 when the app is asked to quit.
int glfwAndroidPump(int timeoutMs);
// Same, but window destroy/create notifications to the application are deferred until the next glfwPollEvents().
// Use while blocking inside a frame (e.g. waiting for the system file picker).
int glfwAndroidPumpDeferred(int timeoutMs);
struct android_app *glfwAndroidGetApp(void);
void glfwAndroidSetApp(struct android_app *app);
// Soft keyboard control and unicode text input polling (implemented via JNI on the activity).
void glfwAndroidShowSoftInput(int show);
// Hit test callback: returns non-zero if (x,y) is over UI that should capture the touch.
typedef int (*GLFWAndroidUiHitTest)(float x, float y);
void glfwAndroidSetUiHitTest(GLFWAndroidUiHitTest f);

#ifdef __cplusplus
}
#endif
