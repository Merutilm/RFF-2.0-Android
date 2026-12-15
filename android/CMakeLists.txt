#
# Modified by Claude Opus 5.5 on 2026-12-15.
#   New file for the Android port: builds librff.so (RFF + vulkan-helper + ImGui + the GLFW shim) for arm64-v8a.
#   Dependencies (GMP for arm64, GLM) come from android/build-deps.sh.
#
cmake_minimum_required(VERSION 3.22)
project(rff LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
# GMP (arbitrary precision, used for the reference orbit) cross-compiled for arm64, and the GLM headers.
# Both are produced by android/build-deps.sh in android/deps; override with -DGMP_ROOT=... / -DGLM_ROOT=... or the
# environment variables of the same name.
set(GMP_ROOT "$ENV{GMP_ROOT}" CACHE PATH "arm64 GMP prefix (include/, lib/libgmp.a)")
if (NOT GMP_ROOT)
    set(GMP_ROOT "${CMAKE_CURRENT_LIST_DIR}/deps/gmp-arm64")
endif ()
set(GLM_ROOT "$ENV{GLM_ROOT}" CACHE PATH "GLM source directory (contains glm/glm.hpp)")
if (NOT GLM_ROOT)
    set(GLM_ROOT "${CMAKE_CURRENT_LIST_DIR}/deps/glm")
endif ()
if (NOT EXISTS "${GMP_ROOT}/lib/libgmp.a" OR NOT EXISTS "${GLM_ROOT}/glm/glm.hpp")
    message(FATAL_ERROR "GMP/GLM not found (GMP_ROOT=${GMP_ROOT}, GLM_ROOT=${GLM_ROOT}). Run android/build-deps.sh first.")
endif ()

file(GLOB_RECURSE VKH_SOURCES CONFIGURE_DEPENDS "${REPO}/extern/vulkan-helper/src/vulkan-helper/*.cpp")
file(GLOB_RECURSE RFF_SOURCES CONFIGURE_DEPENDS "${REPO}/src/rff2/*.cpp")

# android_native_app_glue runs android_main() on its own thread and turns activity callbacks into looper events.
set(NATIVE_APP_GLUE "${ANDROID_NDK}/sources/android/native_app_glue")

add_library(native_app_glue STATIC "${NATIVE_APP_GLUE}/android_native_app_glue.c")
target_include_directories(native_app_glue PUBLIC "${NATIVE_APP_GLUE}")

add_library(rff SHARED
        ${VKH_SOURCES}
        ${RFF_SOURCES}
        ${CMAKE_CURRENT_LIST_DIR}/src/glfw_android.cpp
        ${CMAKE_CURRENT_LIST_DIR}/src/AndroidVideoEncoder.cpp
        ${CMAKE_CURRENT_LIST_DIR}/src/stb_impl.c
        ${REPO}/extern/imgui/imgui.cpp
        ${REPO}/extern/imgui/imgui_draw.cpp
        ${REPO}/extern/imgui/imgui_tables.cpp
        ${REPO}/extern/imgui/imgui_widgets.cpp
        ${REPO}/extern/imgui/misc/cpp/imgui_stdlib.cpp
        ${REPO}/extern/imgui/backends/imgui_impl_android.cpp
        ${REPO}/extern/imgui/backends/imgui_impl_vulkan.cpp
)

target_include_directories(rff PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/src
        ${REPO}/extern
        ${REPO}/extern/stb
        ${REPO}/extern/imgui
        ${REPO}/extern/imgui/backends
        ${REPO}/extern/vulkan-helper/include
        ${GMP_ROOT}/include
        ${GLM_ROOT}
)

target_compile_definitions(rff PRIVATE
        VKH_USE_IMGUI
        VK_USE_PLATFORM_ANDROID_KHR
        RFF_SIMD_CHUNK_SIZE=16
        IMGUI_IMPL_VULKAN_NO_PROTOTYPES_NOT
)

# -fexperimental-library: NDK 27's libc++ hides some C++20 library parts (e.g. std::jthread / std::stop_token)
# behind this flag. -Bsymbolic: resolve the library's own symbols internally.
target_compile_options(rff PRIVATE
        -O3 -ffast-math -funroll-loops
        -Wno-deprecated-declarations
        -fexperimental-library
)

target_link_options(rff PRIVATE -fexperimental-library -Wl,-Bsymbolic)

# the glue's exported symbol must survive
set_target_properties(rff PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate")

target_link_libraries(rff PRIVATE
        native_app_glue
        ${GMP_ROOT}/lib/libgmp.a
        android log vulkan mediandk
)
