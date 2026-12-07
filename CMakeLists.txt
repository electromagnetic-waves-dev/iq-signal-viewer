cmake_minimum_required(VERSION 3.21)

# Use vcpkg's toolchain so find_package() locates the libraries installed with vcpkg.
# Must be set before project().
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "vcpkg toolchain file")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(onboardingProject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(FFTW3 CONFIG REQUIRED)     # vcpkg install fftw3
find_package(glfw3 CONFIG REQUIRED)     # vcpkg install glfw3
find_package(imgui CONFIG REQUIRED)     # vcpkg install "imgui[glfw-binding,opengl3-binding]"
find_package(implot CONFIG REQUIRED)    # vcpkg install implot
find_package(OpenGL REQUIRED)
find_package(RmlUi CONFIG REQUIRED)     # vcpkg install rmlui 

add_executable(onboardingProject onboardingProject.cpp source/signalProcessor.cpp source/guiEngine.cpp source/iqHelixView.cpp source/auroraRenderer.cpp source/spectrumRidgeView.cpp library/rmlui/RmlUi_Platform_GLFW.cpp library/rmlui/RmlUi_Renderer_GL3.cpp)

target_include_directories(onboardingProject PRIVATE include library/rmlui)

target_link_libraries(onboardingProject PRIVATE
    FFTW3::fftw3
    glfw
    imgui::imgui
    implot::implot
    OpenGL::GL
    RmlUi::RmlUi
)

# The exe runs from build/, so a relative "index.rml" would not be found
target_compile_definitions(onboardingProject PRIVATE ASSET_DIR="${CMAKE_SOURCE_DIR}")

# Hide Apple's "OpenGL is deprecated" warnings
if(APPLE)
    target_compile_definitions(onboardingProject PRIVATE GL_SILENCE_DEPRECATION)
endif()

# -------- Unit tests --------
include(FetchContent)
FetchContent_Declare(googletest 
    URL 
    https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(googletest)

# to enable test
enable_testing()

# defining executable target and its source file
add_executable(
    unitTests
    tests/unit/signalProcessorTest.cpp
    tests/unit/iqHelixViewTest.cpp
    source/signalProcessor.cpp
    source/iqHelixView.cpp
)

target_include_directories(unitTests PRIVATE include)

# to link the executable with GoogleTest main library
target_link_libraries(unitTests PRIVATE 
    FFTW3::fftw3
    imgui::imgui
    implot::implot
    GTest::gtest_main
)

# to include GoogleTest module
include(GoogleTest)

# to discover and register all tests in the executable
gtest_discover_tests(unitTests)
