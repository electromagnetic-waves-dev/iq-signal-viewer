// Logic for ImGui / RmlUi / OpenGL 
#pragma once 

#include <memory>

// Forward declarations: the header only needs to know these types EXIST (we only store pointers).
// The full RmlUi/GLFW headers are included in guiEngine.cpp --> main() stays free of them.
struct GLFWwindow;
class SystemInterface_GLFW;
class RenderInterface_GL3;
namespace Rml { class Context; class ElementDocument; }
struct SourceListener;      // Wire up the buttons RmlUi

/**
 * @brief Window (GLFW), layout (RmlUi) and immediate GUI (ImGui/ImPlot) on one OpenGl context
 * 
 */
class GuiEngine
{
public:
    GuiEngine(int _windowWidth = 1280,
        int _windowHeight = 720,
        const char* _windowTitle = "Digital Signal Processing CAD-like viewer 3D");

    ~GuiEngine();

    // Owns the window and the GL context --> no copies (a copy would destroy the window twice)
    GuiEngine(const GuiEngine&) = delete;
    GuiEngine& operator=(const GuiEngine&) = delete;

    // GLFW + RmlUi + ImGui/ImPlot. Returns false if GLFW or the window failed (was: return -1)
    bool initialize();

    bool shouldClose() const;

    // true = "Simulte noise" button is active, false = "Folder: data/live.iq"
    bool isSimulationActive() const;

    // Poll events, RmlUi layout + render, start a new ImGui/ImPlot frame
    void beginFrame();

    // Put an ImGui window over an RmlUi cell. The caller musr call ImGui::End() afterwards
    void placeInCell(const char* _cellId);

    // ImGui render + swap buffers
    void endFrame();

private: 
    void shutdown();

    // Window settings
    int requestedWidth;
    int requestedHeight;
    const char* windowTitle;

    GLFWwindow* window = nullptr;

    // RmlUi (unique_ptr: they need the GL context, so they are created inside initialize())
    std::unique_ptr<SystemInterface_GLFW> rmlSystem;
    std::unique_ptr<RenderInterface_GL3> rmlRender;
    Rml::Context* rmlContext = nullptr;             // owned by RmlUi
    Rml::ElementDocument* rmlDocument = nullptr;    // owned by RmlUi
    std::unique_ptr<SourceListener> listener;

    // Sizes read once at startup (Retina: framebuffer pixels vs window points)
    int frameBufferWidth = 0;
    int frameBufferHeight = 0;
    int windowWidth = 0;
    int windowHeight = 0;

    bool glfwReady = false;
    bool initialized = false;
};
