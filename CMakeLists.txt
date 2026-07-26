cmake_minimum_required(VERSION 3.24)

project(MandelbrotExplorer
    VERSION 0.1.0
    DESCRIPTION "Deep-zoom Mandelbrot explorer (Win32 + Vulkan)"
    LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "MandelbrotExplorer targets Windows only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Vulkan REQUIRED COMPONENTS glslc)

enable_testing()

# --- Shaders -----------------------------------------------------------------
# glslc -mfmt=c emits a braced C initialiser, which is #included into a
# uint32_t array so the SPIR-V ships inside the executable and there is nothing
# to load at runtime.

set(SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
file(MAKE_DIRECTORY "${SHADER_GEN_DIR}")

set(SHADER_SOURCES
    shaders/mandelbrot.comp
    shaders/fullscreen.vert
    shaders/colorize.frag
)

set(SHADER_OUTPUTS "")
foreach(shader ${SHADER_SOURCES})
    get_filename_component(shader_name "${shader}" NAME)
    set(shader_out "${SHADER_GEN_DIR}/${shader_name}.inc")
    add_custom_command(
        OUTPUT "${shader_out}"
        COMMAND "${Vulkan_GLSLC_EXECUTABLE}"
                -O --target-env=vulkan1.2 -mfmt=c
                -o "${shader_out}"
                "${CMAKE_CURRENT_SOURCE_DIR}/${shader}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${shader}"
        COMMENT "glslc ${shader_name}"
        VERBATIM)
    list(APPEND SHADER_OUTPUTS "${shader_out}")
endforeach()

add_custom_target(shaders DEPENDS ${SHADER_OUTPUTS} SOURCES ${SHADER_SOURCES})

# --- Core library (shared by the app and the tests) --------------------------

add_library(mex-core STATIC
    src/math/BigFloat.cpp
    src/math/OrbitWorker.cpp
    src/math/ReferenceOrbit.cpp
    src/math/Viewport.cpp
    src/util/LocationText.cpp
)
target_include_directories(mex-core PUBLIC src)
target_compile_definitions(mex-core PUBLIC NOMINMAX)
if(MSVC)
    target_compile_options(mex-core PRIVATE /W4 /permissive- /utf-8)
endif()

# --- Application -------------------------------------------------------------

add_executable(mandelbrot-explorer WIN32
    src/main.cpp
    src/app/Application.cpp
    src/app/InputController.cpp
    src/platform/ControlPanel.cpp
    src/platform/FileDialogs.cpp
    src/platform/GotoDialog.cpp
    src/platform/MainWindow.cpp
    src/platform/MenuBuilder.cpp
    src/platform/StatusBarView.cpp
    src/platform/UiSupport.cpp
    src/platform/WindowCapture.cpp
    src/render/ColorPass.cpp
    src/render/IterationPass.cpp
    src/render/PaletteLut.cpp
    src/render/RenderEngine.cpp
    src/render/Swapchain.cpp
    src/render/VulkanContext.cpp
    src/util/BmpWriter.cpp
    src/util/Log.cpp
    res/app.rc
    ${SHADER_OUTPUTS}
)

add_dependencies(mandelbrot-explorer shaders)

target_include_directories(mandelbrot-explorer PRIVATE src "${SHADER_GEN_DIR}")

target_link_libraries(mandelbrot-explorer PRIVATE
    mex-core
    Vulkan::Vulkan
    user32
    gdi32
    comctl32
    comdlg32
    shell32
)

target_compile_definitions(mandelbrot-explorer PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    VK_USE_PLATFORM_WIN32_KHR
    $<$<CONFIG:Debug>:MEX_ENABLE_VALIDATION=1>
)

if(MSVC)
    target_compile_options(mandelbrot-explorer PRIVATE /W4 /permissive- /utf-8 /MP)
    # res/app.rc embeds our own RT_MANIFEST, so the linker must not also emit one.
    target_link_options(mandelbrot-explorer PRIVATE /MANIFEST:NO)
endif()

set_target_properties(mandelbrot-explorer PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:mandelbrot-explorer>")

source_group("Shaders" FILES ${SHADER_SOURCES})

# --- Tests -------------------------------------------------------------------
# BigFloat is the highest-risk hand-rolled component (design §8), so it gets
# unit tests independent of any GPU.

add_executable(test-bigfloat tests/test_bigfloat.cpp)
target_link_libraries(test-bigfloat PRIVATE mex-core)

add_executable(test-orbit tests/test_orbit.cpp)
target_link_libraries(test-orbit PRIVATE mex-core)

add_executable(test-location tests/test_location.cpp)
target_link_libraries(test-location PRIVATE mex-core)

if(MSVC)
    target_compile_options(test-bigfloat PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(test-orbit PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(test-location PRIVATE /W4 /permissive- /utf-8)
endif()

add_test(NAME bigfloat COMMAND test-bigfloat)
add_test(NAME orbit COMMAND test-orbit)
add_test(NAME location COMMAND test-location)
