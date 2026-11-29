#include "guiEngine.hpp"

#include <iostream>
#include <GLFW/glfw3.h>         // Include the GLFW library for window management and OpenGL context creation.
#include "imgui.h"              // Include the Dear ImGui library for creating graphical user interfaces.
#include "imgui_impl_glfw.h"    // Include the Dear ImGui GLFW backend for integration with GLFW.
#include "imgui_impl_opengl3.h" // Include the Dear ImGui OpenGL3 backend for rendering with OpenGL 3.
#include "implot.h"             // Include the ImPlot library for creating plots and graphs within Dear ImGui.

#include <RmlUi/Core.h>
#include <RmlUi_Platform_GLFW.h>
#include <RmlUi_Renderer_GL3.h>

#ifndef ASSET_DIR
#define ASSET_DIR "."           // Fall back to the current working directory
#endif

// --------------------------------------
// Wire up the buttons RmlUi
// --------------------------------------
struct SourceListener : Rml::EventListener 
{
    Rml::ElementDocument* rmlDocument;
    bool useSimulation = false;       // flag that picks noise vs. /data/live.iq. false = /data/live.iq (matches class="active" in index.rml)
    void ProcessEvent(Rml::Event& _event) override
    {
        bool simulate = _event.GetCurrentElement()->GetId() == "buttonSimulation";
        rmlDocument->GetElementById("buttonSimulation") ->SetClass("active", simulate);
        rmlDocument->GetElementById("buttonFile")       ->SetClass("active", !simulate);
        useSimulation = simulate;   // Store the choice; main() reads it via GuiEngine::isSimulationActive()
    }
};

GuiEngine::GuiEngine(int _windowWidth, int _windowHeight, const char* _windowTitle) : requestedWidth(_windowWidth), requestedHeight(_windowHeight), windowTitle(_windowTitle)
{
}

GuiEngine::~GuiEngine()
{
    shutdown();
}

bool GuiEngine::initialize()
{
    // 1. Initialize the window via GLFW and set up the OpenGL context for rendering.
    if(!glfwInit())
    {
        return false; // Initialization failed
    }
    glfwReady = true;

    // macOS only provides OpenGL 3.2+ as a forward-compatible core profile (otherwise you get legacy OpenGL 2.1)
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

    window = glfwCreateWindow(requestedWidth, requestedHeight, windowTitle.c_str(), NULL, NULL);
    if(!window)
    {
        return false;       // The destructor calls glfwTerminate()
    }
    glfwMakeContextCurrent(window);         // Create an OpenGL context and make it current for the window
    glfwSwapInterval(1);                    // Enable V-Sync (60 FPS)
    
    // RmlUi 
    Rml::String openGLMessage; 
    RmlGL3::Initialize(&openGLMessage);     // Loads the GL functions for RmlUi's renderer

    rmlSystem = std::make_unique<SystemInterface_GLFW>(window);
    rmlRender = std::make_unique<RenderInterface_GL3>();
    Rml::SetSystemInterface(rmlSystem.get());
    Rml::SetRenderInterface(rmlRender.get());
    Rml::Initialise();

    Rml::LoadFontFace(ASSET_DIR "/fonts/Lato-Regular.ttf");  // Put the .ttf here

    glfwGetFramebufferSize(window, &frameBufferWidth, &frameBufferHeight);
    rmlRender->SetViewport(frameBufferWidth, frameBufferHeight);
    rmlContext = Rml::CreateContext("main", {frameBufferWidth, frameBufferHeight});
    glfwGetWindowSize(window, &windowWidth, &windowHeight);

    rmlDocument = rmlContext->LoadDocument(ASSET_DIR "/index.rml");
    rmlDocument->Show();        // the <link> loads auroraStyle.rcss automatically 
    
    listener = std::make_unique<SourceListener>();
    listener->rmlDocument = rmlDocument;        // plain assignment, no designated initializer 
    rmlDocument->GetElementById("buttonSimulation") ->AddEventListener(Rml::EventId::Click, listener.get());
    rmlDocument->GetElementById("buttonFile")       ->AddEventListener(Rml::EventId::Click, listener.get());

    // Install the GLFW callbacks before ImGUI's init 
    glfwSetWindowUserPointer(window, rmlContext);
    glfwSetCursorPosCallback(window, [](GLFWwindow* _window, double _xPos, double _yPos)
    {
        auto* context = (Rml::Context*)glfwGetWindowUserPointer(_window);
        RmlGLFW::ProcessCursorPosCallback(context, _window, _xPos, _yPos, 0);
    });

    glfwSetMouseButtonCallback(window, [](GLFWwindow* _window, int _button, int _action, int _mods)
    {
        RmlGLFW::ProcessMouseButtonCallback((Rml::Context*) glfwGetWindowUserPointer(_window), _button, _action, _mods);
    });

    glfwSetFramebufferSizeCallback(window, [](GLFWwindow* _window, int _width, int _height)
    {
        RmlGLFW::ProcessFramebufferSizeCallback((Rml::Context*) glfwGetWindowUserPointer(_window), _width, _height);
    });

    // 2. Initialize Dear ImGui and set up ImPlot for plotting.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true); 
    ImGui_ImplOpenGL3_Init("#version 150");     // GLSL 1.50 matches OpenGL 3.2 core (required on macOS)

    initialized = true;

    return true;
}

bool GuiEngine::shouldClose() const 
{
    return glfwWindowShouldClose(window);
}

bool GuiEngine::isSimulationActive() const 
{
    // listener is nullptr until initialize() has run -> default to file mode
    return listener && listener->useSimulation; 
}

void GuiEngine::beginFrame()
{
    glfwPollEvents();       // Poll for and process events (keyboard, mouse, etc.)
    rmlContext->Update();   // runs the layout, so cell positions are current

    glClear(GL_COLOR_BUFFER_BIT);
    rmlRender->BeginFrame();
    rmlContext->Render();       // Aurora background, panel, cells
    rmlRender->EndFrame();

    // Start a new graphical frame for Dear ImGui and ImPlot
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame(); 
}

void GuiEngine::placeInCell(const char* _cellId)
{
    Rml::Element* cell = rmlDocument->GetElementById(_cellId);
    Rml::Vector2f position = cell->GetAbsoluteOffset(Rml::BoxArea::Content);
    Rml::Vector2f size = cell->GetBox().GetSize(Rml::BoxArea::Content);
    float scaleFactor = frameBufferWidth / (float)windowWidth;    // Retina: RmlUi uses pixels, ImGui uses points
    ImGui::SetNextWindowPos({position.x / scaleFactor, position.y / scaleFactor});
    ImGui::SetNextWindowSize({size.x / scaleFactor, size.y / scaleFactor});
    ImGui::Begin(_cellId, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
}

void GuiEngine::endFrame()
{
    // --------------------------------------
    // SWAP BUFFERS AND RENDER WITH THE GPU
    // --------------------------------------
    ImGui::Render();
    int displayWidth;
    int displayHeight;
    glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
    glViewport(0, 0, displayWidth, displayHeight);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window);
}

/**
 * @brief MEMORY MANAGEMENT & CLEANUP 
 * 
 */
void GuiEngine::shutdown()
{
    bool wasRunning = initialized;

    if(initialized)
    {        
        Rml::Shutdown();                    // before ImGui shutdown and glfwTerminate 
        rmlContext = nullptr;               // Clear/reset pointer
        rmlDocument = nullptr;              // Clear/reset pointer
        ImGui_ImplOpenGL3_Shutdown();       // Shut down the renderer backend (releases its GPU resources)
        ImGui_ImplGlfw_Shutdown();          // Shut down the platform backend (removes its GLFW callbacks)
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        rmlRender.reset();                  // GL resources freed while the context still exists
        rmlSystem.reset();
        initialized = false;
    }

    if(window)
    {
        glfwDestroyWindow(window);
        window = nullptr;
    }

    if(glfwReady)
    {
        glfwTerminate();
        glfwReady = false;
    }

    if(wasRunning)
    {
        std::cout << "--- SYSTEM STATUS: clean shutdown complete ---" << std::endl;
    }
}
