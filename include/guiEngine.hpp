// Logic for ImGui / RmlUi / OpenGL 
#pragma once 

#include <memory>
#include <string>

// Forward declarations: the header only needs to know these types EXIST (we only store pointers).
// The full RmlUi/GLFW headers are included in guiEngine.cpp --> main() stays free of them.
struct GLFWwindow;
class SystemInterface_GLFW;
class RenderInterface_GL3;
namespace Rml { class Context; class ElementDocument; }
struct SourceListener;      // RmlUi click handler for the source buttons (defined in guiEngine.cpp). Wire up the buttons RmlUi

/**
 * @brief Window (GLFW), layout (RmlUi) and immediate GUI (ImGui/ImPlot) on one OpenGL context
 * 
 * @details
 * Owns the whole presentation layer, so main() never includes GLFW or RmlUi headers:
 *   - GLFW      Window, OpenGL 3.2 core context, V-Sync (60 FPS), mouse/resize callbacks.
 *   - RmlUi     HTML/CSS-like layout from index.rml + auroraStyle.rcss: background, control panel
 *               (buttons "Simulate noise" / "Folder: data/live.iq") and the 4 grid cells
 *               (viewFront, viewLeft, viewTop, view3D).
 *   - ImGui     Immediate-mode windows placed exactly over the RmlUi cells; ImPlot and the 3D draw list
 *               render inside them.
 * 
 * Draw order per frame: RmlUi (background layer) first, then ImGui/ImPlot on top.
 * placeInCell() converts RmlUi framebuffer pixels to ImGui window points (Retina scale factor).
 * 
 * Lifecycle:
 *   1. Constructor   Stores the window settings only (no GLFW/GL calls).
 *   2. initialize()  Creates the window, GL context, RmlUi and ImGui/ImPlot. Returns false on failure.
 *   3. Per frame     beginFrame() --> placeInCell() + ImGui/ImPlot drawing + ImGui::End() --> endFrame()
 *   4. Destructor    Shuts down ImGui/ImPlot, RmlUi and GLFW in reverse order.
 * 
 * @note  Non-copyable: owns the GLFW window and GL context (a copy would destroy the window twice).
 * @note  Use one instance only, on the main thread. GLFW and RmlUi (Rml::Initialise) are global, process-wide state.
 * 
 * @par Usage
 * @code
 * GuiEngine guiEngine;                 // 1280x720, default title
 * if(!guiEngine.initialize())
 * {
 *     return -1;
 * }
 * 
 * while(!guiEngine.shouldClose())
 * {
 *     guiEngine.beginFrame();
 * 
 *     guiEngine.placeInCell("viewFront");      // ImGui window over the RmlUi cell
 *     // ... ImPlot::BeginPlot() / PlotLine() / EndPlot() ...
 *     ImGui::End();                            // required after every placeInCell()
 * 
 *     bool simulate = guiEngine.isSimulationActive();   // state of the RmlUi buttons
 * 
 *     guiEngine.endFrame();                    // ImGui render + swap buffers
 * }
 * @endcode
 * 
 * @see SignalProcessor
 */
class GuiEngine
{
public:
    /**
     * @brief Construct a new Gui Engine object
     *        Stores the window settings only. No window, GL context, RmlUi or ImGui is created here (see initialize()).
     * 
     * @param _windowWidth = 1280       Requested window width in screen points (not pixels; on Retina the framebuffer is 2x)
     * @param _windowHeight = 720       Requested window height in screen points
     * @param _windowTitle              Text in the window's title bar (default "Digital Signal Processing CAD-like viewer 3D").
     *                                  Copied into a std::string, so the caller's string may be temporary.
     * 
     * @throws std::bad_alloc           Only if copying the title fails (out of memory). No GLFW/GL calls are made here.
     * 
     * @par Usage
     * @code
     * GuiEngine guiEngine;                              // 1280x720, default title
     * GuiEngine guiEngine(1920, 1080, "DSP viewer");    // custom size and title
     * 
     * if(!guiEngine.initialize())                       // the window is created here, not in the constructor
     * {
     *     return -1;
     * }
     * @endcode
     */
    GuiEngine(int _windowWidth = 1280,
        int _windowHeight = 720,
        const char* _windowTitle = "Digital Signal Processing CAD-like viewer 3D");

    /**
     * @brief Destroy the Gui Engine object
     *        Shuts down RmlUi, ImGui/ImPlot and GLFW in reverse order of initialize() (calls shutdown()).
     * 
     * @details Cleanup order (each step needs the GL context to still exist):
     *   1. Rml::Shutdown()                 Releases documents, the context and fonts (before ImGui and glfwTerminate).
     *   2. ImGui OpenGL3 + GLFW backends   Free GPU resources and remove GLFW callbacks.
     *   3. ImPlot + ImGui contexts         Destroyed.
     *   4. rmlRender, rmlSystem            GL resources freed while the context is still alive.
     *   5. glfwDestroyWindow()             Destroys the window and its OpenGL context.
     *   6. glfwTerminate()                 Releases GLFW.
     * 
     *   Safe after a failed or partial initialize(): each step runs only if its part was created
     *   (initialized, window != nullptr, glfwReady). Prints "clean shutdown complete" only after a full run.
     * 
     * @throws None. The destructor is implicitly noexcept.
     * @warning Destroy it on the main thread (GLFW requirement), after all ImGui/ImPlot calls for the last frame.
     */
    ~GuiEngine();

    // Owns the window and the GL context --> no copies (a copy would destroy the window twice)
    GuiEngine(const GuiEngine&) = delete;
    GuiEngine& operator=(const GuiEngine&) = delete;
    
    /**
     * @brief Create the window, OpenGL 3.2 context, RmlUi (index.rml) and ImGui/ImPlot. Call once, before the render loop.
     * 
     * @return true     Everything is ready; the render loop can start
     * @return false    GLFW or the window failed. The destructor still cleans up whatever was created.
     */
    bool initialize();

    /// true when the user closed the window (end condition for the render loop).
    bool shouldClose() const;

    /// true = "Simulate noise" button is active, false = "Folder: data/live.iq" button is active.
    bool isSimulationActive() const;

    /// Poll events, run the RmlUi layout + render (background layer), and start a new ImGui/ImPlot frame.
    void beginFrame();
    
    /**
     * @brief Open an ImGui window exactly over an RmlUi grid cell (no decoration, transparent background).
     *        Put an ImGui window over an RmlUi cell. The caller must call ImGui::End() afterwards
     * 
     * @param _cellId   id of the cell in index.rml: "viewFront", "viewLeft", "viewTop" or "view3D"
     * 
     * @pre   Called between beginFrame() and endFrame(), and _cellId exists in index.rml.
     * @post  The caller must call ImGui::End() afterwards.
     * 
     * @par Usage
     * @code
     * guiEngine.placeInCell("viewFront");
     * // ... ImPlot::BeginPlot() / EndPlot() ...
     * ImGui::End();
     * @endcode
     */
    void placeInCell(const char* _cellId);
    
    /// Render ImGui/ImPlot on top of RmlUi and swap buffers (V-Sync, 60 FPS).
    void endFrame();

private: 
    /// Release RmlUi, ImGui/ImPlot and GLFW in reverse order of initialize(). Safe after a partial init and safe to call twice (flags reset). Called by the destructor.
    void shutdown();

    // Window settings
    int requestedWidth;
    int requestedHeight;
    const std::string windowTitle;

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
