cmake_minimum_required(VERSION 3.21)

# Use vcpkg's toolchain so find_package() locates the libraries installed with vcpkg.
# Must be set before project().
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "vcpkg toolchain file")
endif()

project(onboardingProject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(FFTW3 CONFIG REQUIRED)   # vcpkg install fftw3
find_package(glfw3 CONFIG REQUIRED)   # vcpkg install glfw3
find_package(imgui CONFIG REQUIRED)   # vcpkg install "imgui[glfw-binding,opengl3-binding]"
find_package(implot CONFIG REQUIRED)   # vcpkg install implot
find_package(OpenGL REQUIRED)

add_executable(onboardingProject onboardingProject.cpp)

target_link_libraries(onboardingProject PRIVATE
    FFTW3::fftw3
    glfw
    imgui::imgui
    implot::implot
    OpenGL::GL
)

# Hide Apple's "OpenGL is deprecated" warnings
if(APPLE)
    target_compile_definitions(onboardingProject PRIVATE GL_SILENCE_DEPRECATION)
endif()
